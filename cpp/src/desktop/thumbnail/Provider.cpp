#include "Provider.hpp"

#include "../../core/AsyncProcess.hpp"
#include "../../core/Util.hpp"
#include "../../utils/GuiDispatcher.hpp"
#include "../ExternalThumbnailerRunner.hpp"
#include "DiskCache.hpp"
#include "MemoryCache.hpp"
#include "Worker.hpp"

#include "qmetaobject.h"
#include "qmutex.h"
#include "qpointer.h"

#include <chrono>
#include <memory>
#include <string_view>
#include <vector>

namespace loaf {
    namespace {

        std::atomic<std::int64_t> gActiveThumbJobs{0};
        std::atomic<bool>         gNeedsHeapTrim{false};
        std::atomic<std::int64_t> gLastHeapTrimMs{0};
        constexpr std::int64_t    kHeapTrimCooldownMs = 2000;

        struct SActiveThumbRequest {
            QByteArray                       directory;
            std::weak_ptr<std::atomic<bool>> cancelled;
        };

        QMutex                           gActiveRequestsMutex;
        std::vector<SActiveThumbRequest> gActiveRequests;

        QByteArray                       parentDirectoryBytes(const QByteArray& rawPath) {
            const qsizetype slash = rawPath.lastIndexOf('/');
            if (slash < 0)
                return {};
            if (slash == 0)
                return QByteArrayLiteral("/");
            return rawPath.left(slash);
        }

        void registerActiveRequest(const QByteArray& rawPath, const std::shared_ptr<std::atomic<bool>>& cancelled) {
            QMutexLocker lock(&gActiveRequestsMutex);
            if (gActiveRequests.size() >= 128U) {
                std::erase_if(gActiveRequests, [](const SActiveThumbRequest& req) { return req.cancelled.expired(); });
            }
            gActiveRequests.push_back(SActiveThumbRequest{parentDirectoryBytes(rawPath), cancelled});
        }

        std::int64_t monotonicMillis() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        class CThumbnailResponse : public QQuickImageResponse {
          public:
            explicit CThumbnailResponse(std::shared_ptr<std::atomic<bool>> cancelled) : mCancelled(std::move(cancelled)), mDispatcher(this) {}

            explicit CThumbnailResponse(QImage readyImage) : mImage(std::move(readyImage)), mDispatcher(this) {}

            ~CThumbnailResponse() override {
                mDispatcher.invalidate();
            }

            [[nodiscard]] CGuiDispatcher::Token dispatcherToken() const noexcept {
                return mDispatcher.token();
            }

            QQuickTextureFactory* textureFactory() const override {
                return QQuickTextureFactory::textureFactoryForImage(mImage);
            }

            QString errorString() const override {
                return mError;
            }

            void cancel() override {
                if (mCancelled)
                    mCancelled->store(true, std::memory_order_relaxed);
            }

            void handleDone(const QImage& image, const QString& error) {
                mImage = image;
                mError = image.isNull() && error.isEmpty() ? QStringLiteral("no thumbnail") : error;
                Q_EMIT finished();
            }

            void emitFinished() {
                Q_EMIT finished();
            }

          private:
            std::shared_ptr<std::atomic<bool>> mCancelled;
            QImage                             mImage;
            QString                            mError;
            CGuiDispatcher                     mDispatcher;
        };

        struct SParsedThumbId {
            QByteArray rawPath;
            qint64     mtime        = 0;
            bool       cover        = false;
            bool       roundCorners = false;
        };

        [[nodiscard]] QByteArray decodeHexAscii(QStringView hex) {
            auto nibble = [](char16_t ch) noexcept -> int {
                if (ch >= u'0' && ch <= u'9')
                    return static_cast<int>(ch - u'0');
                if (ch >= u'a' && ch <= u'f')
                    return 10 + static_cast<int>(ch - u'a');
                if (ch >= u'A' && ch <= u'F')
                    return 10 + static_cast<int>(ch - u'A');
                return -1;
            };
            QByteArray out;
            out.reserve((hex.size() + 1) / 2);
            bool odd     = true;
            int  current = 0;
            for (const QChar qc : hex) {
                const int val = nibble(qc.unicode());
                if (val < 0)
                    continue;
                if (odd) {
                    current = val << 4;
                    odd     = false;
                } else {
                    out.append(static_cast<char>(current | val));
                    odd = true;
                }
            }
            if (!odd)
                out.append(static_cast<char>(current >> 4));
            return out;
        }

        SParsedThumbId parseThumbId(const QString& id) {
            SParsedThumbId    parsed;
            const QStringView view(id);
            parsed.cover            = view.contains(QLatin1StringView("/cover"));
            parsed.roundCorners     = view.endsWith(QLatin1StringView("/round"));
            const qsizetype   slash = view.indexOf(QLatin1Char('/'));
            const QStringView head  = slash >= 0 ? view.first(slash) : view;
            const qsizetype   dash  = head.indexOf(QLatin1Char('-'));
            const QStringView hex   = dash >= 0 ? head.first(dash) : head;
            parsed.rawPath          = decodeHexAscii(hex);
            if (dash >= 0 && dash + 1 < head.size()) {
                bool         ok = false;
                const qint64 mt = head.sliced(dash + 1).toLongLong(&ok);
                if (ok && mt > 0)
                    parsed.mtime = mt;
            }
            return parsed;
        }

        void runThumbnailJob(QByteArray rawPath, qint64 mtimeHint, QSize requestedSize, bool cover, bool roundCorners, std::shared_ptr<std::atomic<bool>> cancelled,
                             std::shared_ptr<std::atomic<bool>> shutdown, CGuiDispatcher::Token responseToken, QPointer<CThumbnailResponse> response) {
            gActiveThumbJobs.fetch_add(1, std::memory_order_relaxed);
            auto releaseJobSlot = []() {
                if (gActiveThumbJobs.fetch_sub(1, std::memory_order_acq_rel) == 1 && gNeedsHeapTrim.load(std::memory_order_relaxed)) {
                    const std::int64_t nowMs  = monotonicMillis();
                    std::int64_t       lastMs = gLastHeapTrimMs.load(std::memory_order_relaxed);
                    if (nowMs - lastMs >= kHeapTrimCooldownMs && gLastHeapTrimMs.compare_exchange_strong(lastMs, nowMs, std::memory_order_acq_rel)) {
                        gNeedsHeapTrim.store(false, std::memory_order_relaxed);
                        releaseUnusedHeap();
                    }
                }
            };

            CThumbnailWork work(rawPath, mtimeHint, requestedSize, cover, roundCorners, *cancelled, *shutdown);
            if (!cancelled->load(std::memory_order_relaxed) && !shutdown->load(std::memory_order_relaxed))
                work.produce();
            if (work.didUncachedDecode())
                gNeedsHeapTrim.store(true, std::memory_order_relaxed);

            if (!work.deferredCacheKey().isEmpty()) {
                std::move_only_function<void()> retry = [rawPath = std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, cancelled = std::move(cancelled),
                                                         shutdown = std::move(shutdown), responseToken = std::move(responseToken), response = std::move(response)]() mutable {
                    if (cancelled->load(std::memory_order_relaxed) || shutdown->load(std::memory_order_relaxed) || workerStopRequested())
                        return;
                    runThumbnailJob(std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, std::move(cancelled), std::move(shutdown), std::move(responseToken),
                                    std::move(response));
                };
                const bool queuedAsWaiter = CThumbnailDiskCache::enqueueInflightWaiter(work.deferredCacheKey(), retry);
                releaseJobSlot();
                if (!queuedAsWaiter)
                    runBulk(std::move(retry));
                return;
            }

            if (auto externalTask = work.takeExternalTask(); externalTask.has_value()) {
                SExternalThumbnailTask task = std::move(*externalTask);
                SAsyncProcessSpec      spec = CExternalThumbnailerRunner::buildProcessSpec(task, cancelled, shutdown);

                CAsyncProcess::start(std::move(spec),
                                     [task = std::move(task), rawPath = std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, cancelled = std::move(cancelled),
                                      shutdown = std::move(shutdown), responseToken = std::move(responseToken), response = std::move(response),
                                      releaseJobSlot](SAsyncProcessResult procResult) mutable {
                                         auto finishExternalJob = [task = std::move(task), rawPath = std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners,
                                                                   cancelled = std::move(cancelled), shutdown = std::move(shutdown), responseToken = std::move(responseToken),
                                                                   response = std::move(response), procResult = std::move(procResult), releaseJobSlot]() mutable {
                                             CThumbnailWork extWork(rawPath, mtimeHint, requestedSize, cover, roundCorners, *cancelled, *shutdown);
                                             extWork.completeExternal(task, procResult);
                                             CThumbnailDiskCache::releaseInflightAndWake(task.cached);
                                             CGuiDispatcher::post(responseToken,
                                                                  [response = std::move(response), image = extWork.takeImage(), error = extWork.takeError()]() mutable {
                                                                      if (response)
                                                                          response->handleDone(image, error);
                                                                  });
                                             releaseJobSlot();
                                         };
                                         if (shutdown->load(std::memory_order_relaxed)) {
                                             CThumbnailDiskCache::releaseInflightAndWake(task.cached);
                                             releaseJobSlot();
                                             return;
                                         }
                                         runBulk(std::move(finishExternalJob));
                                     });
                return;
            }

            CGuiDispatcher::post(responseToken, [response = std::move(response), image = work.takeImage(), error = work.takeError()]() mutable {
                if (response)
                    response->handleDone(image, error);
            });
            releaseJobSlot();
        }

    } // namespace

    CThumbnailProvider::CThumbnailProvider() : mShutdown(std::make_shared<std::atomic<bool>>(false)) {}

    CThumbnailProvider::~CThumbnailProvider() {
        mShutdown->store(true, std::memory_order_seq_cst);
        CThumbnailDiskCache::clearInflightWaiters();
    }

    QQuickImageResponse* CThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
        const SParsedThumbId parsed = parseThumbId(id);
        if (parsed.mtime > 0) {
            QImage cached;
            if (CThumbnailMemoryCache::shared().lookup(
                    SThumbnailCacheKey{parsed.rawPath, parsed.mtime, requestedSize.width(), requestedSize.height(), parsed.cover, parsed.roundCorners}, cached)) {
                auto* response = new CThumbnailResponse(std::move(cached));
                QMetaObject::invokeMethod(response, &CThumbnailResponse::emitFinished, Qt::QueuedConnection);
                return response;
            }
        }
        auto cancelled = std::make_shared<std::atomic<bool>>(false);
        registerActiveRequest(parsed.rawPath, cancelled);
        auto* response = new CThumbnailResponse(cancelled);
        runBulk([rawPath = parsed.rawPath, mtimeHint = parsed.mtime, requestedSize, cover = parsed.cover, roundCorners = parsed.roundCorners, cancelled = std::move(cancelled),
                 shutdown = mShutdown, responseToken = response->dispatcherToken(), responsePtr = QPointer<CThumbnailResponse>(response)]() mutable {
            runThumbnailJob(std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, std::move(cancelled), std::move(shutdown), std::move(responseToken),
                            std::move(responsePtr));
        });
        return response;
    }

    void CThumbnailProvider::cancelDirectory(std::string_view directoryPath) {
        while (directoryPath.size() > 1U && directoryPath.back() == '/')
            directoryPath.remove_suffix(1);
        if (directoryPath.empty())
            return;
        const QByteArray target(directoryPath.data(), static_cast<qsizetype>(directoryPath.size()));
        QMutexLocker     lock(&gActiveRequestsMutex);
        std::erase_if(gActiveRequests, [&](const SActiveThumbRequest& req) {
            const auto flag = req.cancelled.lock();
            if (!flag)
                return true;
            if (req.directory == target) {
                flag->store(true, std::memory_order_relaxed);
                return true;
            }
            return false;
        });
    }

    void CThumbnailProvider::clearMemoryCache() {
        CThumbnailMemoryCache::shared().clear();
    }

    std::size_t CThumbnailProvider::memoryCacheBytes() {
        return CThumbnailMemoryCache::shared().bytes();
    }

    void CThumbnailProvider::evictCache(const QString& root, qint64 maxBytes, qint64 targetBytes) {
        CThumbnailDiskCache::evictCache(root, maxBytes, targetBytes);
    }

} // namespace loaf
