#include "DocumentPageProvider.hpp"

#include "../core/GuiDispatcher.hpp"
#include "../core/Util.hpp"
#include "mupdf/MupdfDocument.hpp"
#include "thumbnail/ThumbnailMemoryCache.hpp"

#include "qfile.h"
#include "qmetaobject.h"
#include "qpointer.h"

#include <algorithm>
#include <utility>

namespace loaf {

    namespace {

        constexpr std::size_t  kDocPageCacheMaxBytes = 16ULL * 1024ULL * 1024ULL;
        constexpr int          kMinPageWidth         = 320;
        constexpr int          kMaxPageWidth         = 2000;

        CThumbnailMemoryCache& docPageCache() {
            static CThumbnailMemoryCache cache(kDocPageCacheMaxBytes);
            return cache;
        }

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

        struct SParsedDocPageId {
            QByteArray rawPath;
            qint64     mtime = 0;
            int        page  = 0;
            int        width = 1200;
            bool       valid = false;
        };

        SParsedDocPageId parseDocPageId(const QString& id, const QSize& requestedSize) {
            SParsedDocPageId  parsed;
            const QStringView view(id);
            const qsizetype   firstSlash = view.indexOf(QLatin1Char('/'));
            if (firstSlash <= 0)
                return parsed;

            const QStringView head = view.first(firstSlash);
            const qsizetype   dash = head.lastIndexOf(QLatin1Char('-'));
            const QStringView hex  = dash >= 0 ? head.first(dash) : head;
            parsed.rawPath         = decodeHexAscii(hex);
            if (parsed.rawPath.isEmpty())
                return parsed;

            if (dash >= 0 && dash + 1 < head.size()) {
                bool         ok = false;
                const qint64 mt = head.sliced(dash + 1).toLongLong(&ok);
                if (ok && mt > 0)
                    parsed.mtime = mt;
            }

            const QStringView rest        = view.sliced(firstSlash + 1);
            const qsizetype   secondSlash = rest.indexOf(QLatin1Char('/'));
            const QStringView pageView    = secondSlash >= 0 ? rest.first(secondSlash) : rest;
            bool              pageOk      = false;
            const int         oneBased    = pageView.toInt(&pageOk);
            if (!pageOk || oneBased < 1)
                return parsed;
            parsed.page = oneBased;

            int width = requestedSize.isValid() && requestedSize.width() > 0 ? requestedSize.width() : 1200;
            if (secondSlash >= 0 && secondSlash + 1 < rest.size()) {
                bool      widthOk = false;
                const int w       = rest.sliced(secondSlash + 1).toInt(&widthOk);
                if (widthOk && w > 0)
                    width = w;
            }
            parsed.width = std::clamp(width, kMinPageWidth, kMaxPageWidth);
            parsed.valid = true;
            return parsed;
        }

        class CDocumentPageResponse : public QQuickImageResponse {
          public:
            explicit CDocumentPageResponse(std::shared_ptr<std::atomic<bool>> cancelled) : mCancelled(std::move(cancelled)), mDispatcher(this) {}

            explicit CDocumentPageResponse(QImage readyImage) : mImage(std::move(readyImage)), mDispatcher(this) {}

            explicit CDocumentPageResponse(QString errorText) : mError(std::move(errorText)), mDispatcher(this) {}

            ~CDocumentPageResponse() override {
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
                mError = image.isNull() && error.isEmpty() ? QStringLiteral("document render failed") : error;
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

    } // namespace

    CDocumentPageProvider::CDocumentPageProvider() : mShutdown(std::make_shared<std::atomic<bool>>(false)) {}

    CDocumentPageProvider::~CDocumentPageProvider() {
        mShutdown->store(true, std::memory_order_seq_cst);
    }

    QQuickImageResponse* CDocumentPageProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
        const SParsedDocPageId parsed = parseDocPageId(id, requestedSize);
        if (!parsed.valid) {
            auto* response = new CDocumentPageResponse(QStringLiteral("invalid document page id"));
            QMetaObject::invokeMethod(response, &CDocumentPageResponse::emitFinished, Qt::QueuedConnection);
            return response;
        }

        const SThumbnailCacheKey cacheKey{parsed.rawPath, parsed.mtime, parsed.width, parsed.page, false, false};
        if (parsed.mtime > 0) {
            QImage cached;
            if (docPageCache().lookup(cacheKey, cached)) {
                auto* response = new CDocumentPageResponse(std::move(cached));
                QMetaObject::invokeMethod(response, &CDocumentPageResponse::emitFinished, Qt::QueuedConnection);
                return response;
            }
        }

        auto  cancelled = std::make_shared<std::atomic<bool>>(false);
        auto* response  = new CDocumentPageResponse(cancelled);
        runInteractive([parsed, cacheKey, cancelled = std::move(cancelled), shutdown = mShutdown, responseToken = response->dispatcherToken(),
                        responsePtr = QPointer<CDocumentPageResponse>(response)]() mutable {
            if (cancelled->load(std::memory_order_relaxed) || shutdown->load(std::memory_order_relaxed) || workerStopRequested()) {
                CGuiDispatcher::post(responseToken, [responsePtr = std::move(responsePtr)]() {
                    if (responsePtr)
                        responsePtr->handleDone({}, QStringLiteral("cancelled"));
                });
                return;
            }

            const QString          filePath = QFile::decodeName(parsed.rawPath);
            SThumbnailRenderResult rendered = CMupdfDocument::renderPage(filePath, parsed.page - 1, parsed.width, false, *cancelled, workerStopToken());

            QImage                 image;
            QString                error;
            if (rendered.status == EThumbnailRenderStatus::Ok && !rendered.image.isNull()) {
                image = std::move(rendered.image);
                if (parsed.mtime > 0)
                    docPageCache().insert(cacheKey, image);
            } else if (rendered.status == EThumbnailRenderStatus::Cancelled) {
                error = QStringLiteral("cancelled");
            } else {
                error = QStringLiteral("could not render document page");
            }

            CGuiDispatcher::post(responseToken, [responsePtr = std::move(responsePtr), image = std::move(image), error = std::move(error)]() {
                if (responsePtr)
                    responsePtr->handleDone(image, error);
            });
        });
        return response;
    }

    void CDocumentPageProvider::clearMemoryCache() {
        docPageCache().clear();
    }

    std::size_t CDocumentPageProvider::memoryCacheBytes() {
        return docPageCache().bytes();
    }

} // namespace loaf
