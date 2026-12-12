#include "ThumbnailProvider.hpp"

#include "../../core/GuiDispatcher.hpp"
#include "../../core/Util.hpp"
#include "../ExternalThumbnailerRunner.hpp"
#include "../FfmpegThumbnailRenderer.hpp"
#include "../LayeredImageExtractor.hpp"
#include "../mupdf/MupdfThumbnailRenderer.hpp"
#include "ThumbnailDiskCache.hpp"
#include "ThumbnailMemoryCache.hpp"
#include "ThumbnailPngCodec.hpp"

#include "qbrush.h"
#include "qcryptographichash.h"
#include "qdatetime.h"
#include "qfile.h"
#include "qfileinfo.h"
#include "qimageiohandler.h"
#include "qimagereader.h"
#include "qmetaobject.h"
#include "qmimedatabase.h"
#include "qmutex.h"
#include "qpainter.h"
#include "qpointer.h"

#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace loaf {
    namespace {

        std::atomic<std::int64_t> gActiveThumbJobs{0};
        std::atomic<bool>         gNeedsHeapTrim{false};
        std::atomic<std::int64_t> gLastHeapTrimMs{0};
        constexpr std::int64_t    kStreamingPngPixelThreshold = 4LL * 1024LL * 1024LL;
        constexpr auto            kNativeRendererTimeout      = std::chrono::milliseconds(10000);
        constexpr std::int64_t    kHeapTrimCooldownMs         = 2000;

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

        void ensureImageReaderAllocationLimit() {
            static const bool kLimitSet = []() {
                QImageReader::setAllocationLimit(64);
                return true;
            }();
            (void)kLimitSet;
        }

        const CFfmpegThumbnailRenderer& ffmpegRenderer() {
            static const CFfmpegThumbnailRenderer instance;
            return instance;
        }

        const CMupdfThumbnailRenderer& mupdfRenderer() {
            static const CMupdfThumbnailRenderer instance;
            return instance;
        }

        const CLayeredImageThumbnailRenderer& layeredImageRenderer() {
            static const CLayeredImageThumbnailRenderer instance;
            return instance;
        }

        enum class EGenResult {
            Ok,
            Failed,
            Transient,
            ExternalTool,
        };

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

        class CThumbnailWork {
          public:
            CThumbnailWork(const QByteArray& rawPath, qint64 mtimeHint, const QSize& requested, bool cover, bool roundCorners, const std::atomic<bool>& cancelled,
                           const std::atomic<bool>& shutdown) :
                mRawPath(rawPath), mMtimeHint(mtimeHint), mPath(QFile::decodeName(rawPath)), mRequested(requested), mCover(cover), mRoundCorners(roundCorners),
                mCancelled(cancelled), mShutdown(shutdown) {}

            [[nodiscard]] bool stopped() const {
                return mCancelled.load(std::memory_order_relaxed) || mShutdown.load(std::memory_order_relaxed) || workerStopRequested();
            }

            [[nodiscard]] QImage takeImage() {
                return std::move(mImage);
            }

            [[nodiscard]] QString takeError() {
                return std::move(mError);
            }

            [[nodiscard]] bool didUncachedDecode() const noexcept {
                return mDidUncachedDecode;
            }

            [[nodiscard]] const QString& deferredCacheKey() const noexcept {
                return mDeferredCacheKey;
            }

            [[nodiscard]] std::optional<SExternalThumbnailTask> takeExternalTask() {
                return std::move(mExternalTask);
            }

            void produce() {
                const QFileInfo info(mPath);
                if (!info.isFile() || !info.isReadable()) {
                    setEmptyFallback();
                    return;
                }
                const QString root = CThumbnailDiskCache::cacheRoot();
                if (info.absoluteFilePath().startsWith(root + QLatin1Char('/'))) {
                    mDidUncachedDecode = true;
                    loadPlain(info);
                    return;
                }

                const int              wanted     = qMax(mRequested.width(), mRequested.height()) > 0 ? qMax(mRequested.width(), mRequested.height()) : 128;
                const int              targetWant = mCover ? (wanted <= 256 ? qMin(wanted * 2, 256) : wanted) : wanted;
                const SThumbnailFlavor flavor     = CThumbnailDiskCache::flavorFor(targetWant);
                const QByteArray       uri        = CThumbnailDiskCache::glibFileUri(mRawPath);
                const QString          md5        = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex());
                const qint64           mtimeSecs  = info.lastModified().toSecsSinceEpoch();
                const QString          mtime      = QString::number(mtimeSecs);
                const QString          cached     = root + QLatin1Char('/') + QLatin1StringView(flavor.directory) + QLatin1Char('/') + md5 + QStringLiteral(".png");
                const QString          failMarker = root + QStringLiteral("/fail/loaf-1.0/") + md5 + QStringLiteral(".png");

                auto                   cacheFinished = [&]() {
                    if (stopped() || mImage.isNull() || mImage.width() <= 1 || mImage.height() <= 1)
                        return;
                    const qint64 cacheMtime = mMtimeHint > 0 ? mMtimeHint : mtimeSecs;
                    CThumbnailMemoryCache::shared().insert(SThumbnailCacheKey{mRawPath, cacheMtime, mRequested.width(), mRequested.height(), mCover, mRoundCorners}, mImage);
                };

                if (QImage cachedImg; CThumbnailPngCodec::loadCachedThumbnail(cached, mtime, cachedImg)) {
                    finish(cachedImg);
                    cacheFinished();
                    return;
                }
                if (QImage failImg; CThumbnailPngCodec::loadCachedThumbnail(failMarker, mtime, failImg)) {
                    setEmptyFallback();
                    return;
                }
                if (stopped())
                    return;

                if (!CThumbnailDiskCache::tryAcquireInflight(cached)) {
                    mDeferredCacheKey = cached;
                    return;
                }

                mDidUncachedDecode = true;
                QImage           img;
                const EGenResult result = generate(info, flavor.size, uri, img);
                if (result == EGenResult::ExternalTool && mExternalTask.has_value()) {
                    mExternalTask->cached     = cached;
                    mExternalTask->failMarker = failMarker;
                    mExternalTask->uri        = uri;
                    mExternalTask->mtime      = mtime;
                    mExternalTask->mtimeSecs  = mtimeSecs;
                    mExternalTask->flavorSize = flavor.size;
                    return;
                }
                CThumbnailDiskCache::releaseInflightAndWake(cached);
                if (stopped())
                    return;

                if (result != EGenResult::Ok) {
                    if (result == EGenResult::Failed) {
                        QImage marker(1, 1, QImage::Format_ARGB32);
                        marker.fill(Qt::transparent);
                        CThumbnailDiskCache::store(marker, failMarker, uri, mtime);
                    }
                    setEmptyFallback();
                    return;
                }
                if (img.width() > flavor.size || img.height() > flavor.size)
                    img = img.scaled(flavor.size, flavor.size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                if (stopped())
                    return;
                CThumbnailDiskCache::store(img, cached, uri, mtime);
                finish(img);
                cacheFinished();
            }

            void completeExternal(const SExternalThumbnailTask& task, const SAsyncProcessResult& procResult) {
                if (stopped())
                    return;
                EGenResult result = EGenResult::Failed;
                QImage     img;
                if (procResult.cancelled || procResult.timedOut || procResult.failedToStart) {
                    result = EGenResult::Transient;
                } else if (procResult.ok) {
                    QImageReader outReader(task.outPath);
                    const QSize  outSize = outReader.size();
                    if (!outSize.isValid() || (outSize.width() <= CThumbnailPngCodec::kMaxImageDimension && outSize.height() <= CThumbnailPngCodec::kMaxImageDimension)) {
                        img = outReader.read();
                        if (!img.isNull())
                            result = EGenResult::Ok;
                    }
                }

                if (result != EGenResult::Ok) {
                    if (result == EGenResult::Failed) {
                        QImage marker(1, 1, QImage::Format_ARGB32);
                        marker.fill(Qt::transparent);
                        CThumbnailDiskCache::store(marker, task.failMarker, task.uri, task.mtime);
                    }
                    setEmptyFallback();
                    return;
                }
                if (img.width() > task.flavorSize || img.height() > task.flavorSize)
                    img = img.scaled(task.flavorSize, task.flavorSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                if (stopped())
                    return;
                CThumbnailDiskCache::store(img, task.cached, task.uri, task.mtime);
                finish(img);
                if (!stopped() && !mImage.isNull() && mImage.width() > 1 && mImage.height() > 1) {
                    const qint64 cacheMtime = mMtimeHint > 0 ? mMtimeHint : task.mtimeSecs;
                    CThumbnailMemoryCache::shared().insert(SThumbnailCacheKey{mRawPath, cacheMtime, mRequested.width(), mRequested.height(), mCover, mRoundCorners}, mImage);
                }
            }

          private:
            void setEmptyFallback() {
                // 1x1 transparent sentinel keeps QQuickImage silent while FileGridCard falls back to the icon.
                mImage = QImage(1, 1, QImage::Format_ARGB32);
                mImage.fill(Qt::transparent);
                mError.clear();
            }

            EGenResult generate(const QFileInfo& info, int size, const QByteArray& uri, QImage& img) {
                ensureImageReaderAllocationLimit();

                QImageReader reader(info.absoluteFilePath());
                reader.setAutoTransform(true);
                if (reader.canRead()) {
                    const QSize full = reader.size();
                    if (full.isValid() && (full.width() > CThumbnailPngCodec::kMaxImageDimension || full.height() > CThumbnailPngCodec::kMaxImageDimension))
                        return EGenResult::Failed;

                    const std::int64_t pixels = full.isValid() ? static_cast<std::int64_t>(full.width()) * static_cast<std::int64_t>(full.height()) : 0;
                    if (pixels > kStreamingPngPixelThreshold && !reader.supportsOption(QImageIOHandler::ScaledSize) && reader.format().compare("png", Qt::CaseInsensitive) == 0) {
                        bool wasCancelled = false;
                        img               = CThumbnailPngCodec::readPngScaled(info.absoluteFilePath(), size, mCancelled, mShutdown, wasCancelled);
                        if (wasCancelled)
                            return EGenResult::Transient;
                        if (!img.isNull())
                            return EGenResult::Ok;
                    }

                    if (full.isValid() && (full.width() > size || full.height() > size))
                        reader.setScaledSize(full.scaled(size, size, Qt::KeepAspectRatio));
                    img = reader.read();
                    if (!img.isNull())
                        return EGenResult::Ok;
                }
                if (stopped())
                    return EGenResult::Transient;

                // Defer QMimeDatabase probing until QImageReader cannot handle the file.
                thread_local QMimeDatabase mimeDb;
                const QMimeType            mime     = mimeDb.mimeTypeForFile(info);
                const QString              mimeName = mime.name();

                auto                       tryNative = [&](const IThumbnailRenderer& renderer) -> std::optional<EGenResult> {
                    if (!renderer.supportsMime(mimeName))
                        return std::nullopt;
                    SThumbnailRenderResult rendered = renderer.render(info.absoluteFilePath(), size, kNativeRendererTimeout, mCancelled, workerStopToken());
                    if (rendered.status == EThumbnailRenderStatus::Ok && !rendered.image.isNull()) {
                        img = std::move(rendered.image);
                        return EGenResult::Ok;
                    }
                    if (rendered.status == EThumbnailRenderStatus::Cancelled || rendered.status == EThumbnailRenderStatus::TransientError)
                        return EGenResult::Transient;
                    return EGenResult::Failed;
                };

                if (const auto nativeVideo = tryNative(ffmpegRenderer()); nativeVideo.has_value())
                    return *nativeVideo;
                if (const auto nativePdf = tryNative(mupdfRenderer()); nativePdf.has_value())
                    return *nativePdf;

                if (CLayeredImageThumbnailRenderer::supportsPath(info.absoluteFilePath())) {
                    SThumbnailRenderResult rendered = layeredImageRenderer().render(info.absoluteFilePath(), size, kNativeRendererTimeout, mCancelled, workerStopToken());
                    if (rendered.status == EThumbnailRenderStatus::Ok && !rendered.image.isNull()) {
                        img = std::move(rendered.image);
                        return EGenResult::Ok;
                    }
                    if (rendered.status == EThumbnailRenderStatus::Cancelled || rendered.status == EThumbnailRenderStatus::TransientError)
                        return EGenResult::Transient;
                }

                auto prepared = CExternalThumbnailerRunner::prepareTask(mime, info.absoluteFilePath(), uri, size);
                if (prepared.status == EExternalThumbnailPrepareStatus::TransientError)
                    return EGenResult::Transient;
                if (prepared.status != EExternalThumbnailPrepareStatus::Ready || !prepared.task.has_value())
                    return EGenResult::Failed;

                mExternalTask = std::move(*prepared.task);
                return EGenResult::ExternalTool;
            }

            void loadPlain(const QFileInfo& info) {
                ensureImageReaderAllocationLimit();
                QImageReader reader(info.absoluteFilePath());
                const QSize  sz = reader.size();
                if (sz.isValid() && (sz.width() > CThumbnailPngCodec::kMaxImageDimension || sz.height() > CThumbnailPngCodec::kMaxImageDimension))
                    return;
                finish(reader.read());
            }

            void finish(const QImage& img) {
                if (img.isNull())
                    return;
                if (mCover && mRequested.isValid() && !mRequested.isEmpty()) {
                    QImage out = img;
                    if (img.width() > mRequested.width() && img.height() > mRequested.height())
                        out = img.scaled(mRequested, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
                    const QSize crop  = mRequested.scaled(out.size(), Qt::KeepAspectRatio).boundedTo(mRequested);
                    const int   cropX = (out.width() - crop.width()) / 2;
                    const int   cropY = (out.height() - crop.height()) / 2;
                    if (mRoundCorners)
                        mImage = roundedCropped(out, cropX, cropY, crop.width(), crop.height());
                    else
                        mImage = out.copy(cropX, cropY, crop.width(), crop.height());
                    return;
                }
                if (mRequested.isValid() && !mRequested.isEmpty() && (img.width() > mRequested.width() || img.height() > mRequested.height()))
                    mImage = rounded(img.scaled(mRequested, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                else
                    mImage = rounded(img);
            }

            [[nodiscard]] QImage rounded(const QImage& img) const {
                if (!mRoundCorners || img.isNull())
                    return img;
                return roundedCropped(img, 0, 0, img.width(), img.height());
            }

            [[nodiscard]] static QImage roundedCropped(const QImage& img, int cropX, int cropY, int width, int height) {
                if (img.isNull() || width <= 0 || height <= 0)
                    return {};
                QImage out(width, height, QImage::Format_ARGB32_Premultiplied);
                out.fill(Qt::transparent);
                QPainter painter(&out);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                QBrush brush(img);
                if (cropX != 0 || cropY != 0)
                    brush.setTransform(QTransform::fromTranslate(-cropX, -cropY));
                painter.setBrush(brush);
                const qreal radius = qMin(width, height) / 6.0;
                painter.drawRoundedRect(QRectF(0, 0, width, height), radius, radius);
                return out;
            }

            QByteArray                            mRawPath;
            qint64                                mMtimeHint = 0;
            QString                               mPath;
            QSize                                 mRequested;
            bool                                  mCover        = false;
            bool                                  mRoundCorners = false;
            const std::atomic<bool>&              mCancelled;
            const std::atomic<bool>&              mShutdown;

            QImage                                mImage;
            QString                               mError;
            bool                                  mDidUncachedDecode = false;
            std::optional<SExternalThumbnailTask> mExternalTask;
            QString                               mDeferredCacheKey;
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
