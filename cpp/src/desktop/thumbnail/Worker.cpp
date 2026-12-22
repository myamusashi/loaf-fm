#include "Worker.hpp"

#include "../../core/AsyncProcess.hpp"
#include "../../core/Util.hpp"
#include "../FfmpegThumbnailRenderer.hpp"
#include "../LayeredImageExtractor.hpp"
#include "../mupdf/ThumbnailRenderer.hpp"
#include "DiskCache.hpp"
#include "MemoryCache.hpp"
#include "PngCodec.hpp"

#include "qbrush.h"
#include "qcryptographichash.h"
#include "qdatetime.h"
#include "qfile.h"
#include "qimageiohandler.h"
#include "qimagereader.h"
#include "qmimedatabase.h"
#include "qpainter.h"

#include <chrono>

namespace loaf {
    namespace {

        constexpr std::int64_t kStreamingPngPixelThreshold = 4LL * 1024LL * 1024LL;
        constexpr auto         kNativeRendererTimeout      = std::chrono::milliseconds(10000);

        void                   ensureImageReaderAllocationLimit() {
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

    } // namespace

    CThumbnailWork::CThumbnailWork(const QByteArray& rawPath, qint64 mtimeHint, const QSize& requested, bool cover, bool roundCorners, const std::atomic<bool>& cancelled,
                                   const std::atomic<bool>& shutdown) :
        mRawPath(rawPath), mMtimeHint(mtimeHint), mPath(QFile::decodeName(rawPath)), mRequested(requested), mCover(cover), mRoundCorners(roundCorners), mCancelled(cancelled),
        mShutdown(shutdown) {}

    bool CThumbnailWork::stopped() const {
        return mCancelled.load(std::memory_order_relaxed) || mShutdown.load(std::memory_order_relaxed) || workerStopRequested();
    }

    QImage CThumbnailWork::takeImage() {
        return std::move(mImage);
    }

    QString CThumbnailWork::takeError() {
        return std::move(mError);
    }

    bool CThumbnailWork::didUncachedDecode() const noexcept {
        return mDidUncachedDecode;
    }

    const QString& CThumbnailWork::deferredCacheKey() const noexcept {
        return mDeferredCacheKey;
    }

    std::optional<SExternalThumbnailTask> CThumbnailWork::takeExternalTask() {
        return std::move(mExternalTask);
    }

    void CThumbnailWork::produce() {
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

    void CThumbnailWork::completeExternal(const SExternalThumbnailTask& task, const SAsyncProcessResult& procResult) {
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

    void CThumbnailWork::setEmptyFallback() {
        // 1x1 transparent sentinel keeps QQuickImage silent while FileGridCard falls back to the icon.
        mImage = QImage(1, 1, QImage::Format_ARGB32);
        mImage.fill(Qt::transparent);
        mError.clear();
    }

    CThumbnailWork::EGenResult CThumbnailWork::generate(const QFileInfo& info, int size, const QByteArray& uri, QImage& img) {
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

    void CThumbnailWork::loadPlain(const QFileInfo& info) {
        ensureImageReaderAllocationLimit();
        QImageReader reader(info.absoluteFilePath());
        const QSize  sz = reader.size();
        if (sz.isValid() && (sz.width() > CThumbnailPngCodec::kMaxImageDimension || sz.height() > CThumbnailPngCodec::kMaxImageDimension))
            return;
        finish(reader.read());
    }

    void CThumbnailWork::finish(const QImage& img) {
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

    QImage CThumbnailWork::rounded(const QImage& img) const {
        if (!mRoundCorners || img.isNull())
            return img;
        return roundedCropped(img, 0, 0, img.width(), img.height());
    }

    QImage CThumbnailWork::roundedCropped(const QImage& img, int cropX, int cropY, int width, int height) {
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

} // namespace loaf
