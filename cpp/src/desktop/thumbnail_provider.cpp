#include "thumbnail_provider.hpp"

#include "../core/async_process.hpp"
#include "../core/gui_dispatcher.hpp"
#include "../core/util.hpp"
#include "ffmpeg_thumbnail_renderer.hpp"
#include "mupdf_thumbnail_renderer.hpp"
#include "thumbnail_memory_cache.hpp"
#include "thumbnail_png_codec.hpp"

#include "qbrush.h"
#include "qcryptographichash.h"
#include "qdatetime.h"
#include "qdir.h"
#include "qdiriterator.h"
#include "qfile.h"
#include "qfileinfo.h"
#include "qimageiohandler.h"
#include "qimagereader.h"
#include "qmetaobject.h"
#include "qmimedatabase.h"
#include "qmutex.h"
#include "qpainter.h"
#include "qpointer.h"
#include "qsavefile.h"
#include "qset.h"
#include "qstandardpaths.h"
#include "qtemporarydir.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace loaf {
    namespace {

        QString cacheRoot() {
            QString base = qEnvironmentVariable("XDG_CACHE_HOME");
            if (base.isEmpty())
                base = QDir::homePath() + QStringLiteral("/.cache");
            return base + QStringLiteral("/thumbnails");
        }

        struct SFlavor {
            const char* directory = "normal";
            int         size      = 128;
        };

        SFlavor flavorFor(int wanted) {
            if (wanted <= 128)
                return {"normal", 128};
            if (wanted <= 256)
                return {"large", 256};
            if (wanted <= 512)
                return {"x-large", 512};
            return {"xx-large", 1024};
        }

        struct SThumbnailer {
            QString     exec;
            QStringList mimes;
        };

        QList<SThumbnailer> loadThumbnailers() {
            QList<SThumbnailer> out;
            const QStringList   dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("thumbnailers"), QStandardPaths::LocateDirectory);
            QSet<QString>       seen;
            for (const QString& dir : dirs) {
                const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.thumbnailer")}, QDir::Files);
                for (const QFileInfo& info : files) {
                    if (seen.contains(info.fileName()))
                        continue;
                    seen.insert(info.fileName());
                    QFile file(info.absoluteFilePath());
                    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
                        continue;
                    SThumbnailer thumbnailer;
                    QString      tryExec;
                    bool         inGroup = false;
                    while (!file.atEnd()) {
                        const QString line = QString::fromUtf8(file.readLine()).trimmed();
                        if (line.startsWith(QLatin1Char('['))) {
                            inGroup = line == QLatin1StringView("[Thumbnailer Entry]");
                            continue;
                        }
                        if (!inGroup)
                            continue;
                        const qsizetype eq = line.indexOf(QLatin1Char('='));
                        if (eq < 0)
                            continue;
                        const QString key   = line.left(eq).trimmed();
                        const QString value = line.mid(eq + 1).trimmed();
                        if (key == QLatin1StringView("Exec"))
                            thumbnailer.exec = value;
                        else if (key == QLatin1StringView("TryExec"))
                            tryExec = value;
                        else if (key == QLatin1StringView("MimeType"))
                            thumbnailer.mimes = value.split(QLatin1Char(';'), Qt::SkipEmptyParts);
                    }
                    if (!tryExec.isEmpty() && QStandardPaths::findExecutable(tryExec).isEmpty() && !QFileInfo(tryExec).isExecutable())
                        continue;
                    if (!thumbnailer.exec.isEmpty() && !thumbnailer.mimes.isEmpty())
                        out.append(thumbnailer);
                }
            }
            return out;
        }

        const QList<SThumbnailer>& thumbnailers() {
            static const QList<SThumbnailer> list = loadThumbnailers();
            return list;
        }

        const SThumbnailer* thumbnailerFor(const QMimeType& mime) {
            for (const SThumbnailer& t : thumbnailers()) {
                for (const QString& m : t.mimes) {
                    if (mime.inherits(m))
                        return &t;
                }
            }
            return nullptr;
        }

        QStringList expandExec(const QString& exec, const QString& input, const QString& uri, const QString& output, int size) {
            QStringList args;
            QString     current;
            bool        inQuote  = false;
            bool        hasToken = false;
            for (qsizetype i = 0; i < exec.size(); ++i) {
                const QChar c = exec.at(i);
                if (c == QLatin1Char('"')) {
                    inQuote  = !inQuote;
                    hasToken = true;
                } else if (c.isSpace() && !inQuote) {
                    if (hasToken || !current.isEmpty())
                        args << current;
                    current.clear();
                    hasToken = false;
                } else if (c == QLatin1Char('%') && i + 1 < exec.size()) {
                    const QChar code = exec.at(++i);
                    switch (code.toLatin1()) {
                        case 'i': current += input; break;
                        case 'u': current += uri; break;
                        case 'o': current += output; break;
                        case 's': current += QString::number(size); break;
                        case '%': current += QLatin1Char('%'); break;
                        default: break;
                    }
                    hasToken = true;
                } else {
                    current += c;
                }
            }
            if (hasToken || !current.isEmpty())
                args << current;
            return args;
        }

        QMutex                                                                        gInflightMutex;
        QSet<QString>                                                                 gInflight;
        std::unordered_map<std::string, std::vector<std::move_only_function<void()>>> gInflightWaiters;

        void                                                                          releaseInflightAndWake(const QString& cached) {
            std::vector<std::move_only_function<void()>> waiters;
            {
                QMutexLocker lock(&gInflightMutex);
                gInflight.remove(cached);
                if (const auto it = gInflightWaiters.find(cached.toStdString()); it != gInflightWaiters.end()) {
                    waiters = std::move(it->second);
                    gInflightWaiters.erase(it);
                }
            }
            for (auto& waiter : waiters)
                runBulk(std::move(waiter));
        }
        std::atomic<std::uint64_t> gThumbnailStoreCount{0};
        std::atomic<bool>          gThumbnailEvictRunning{false};
        std::atomic<std::int64_t>  gActiveThumbJobs{0};
        std::atomic<bool>          gNeedsHeapTrim{false};
        std::atomic<std::int64_t>  gLastHeapTrimMs{0};
        constexpr std::uint64_t    kEvictEveryNStores          = 256;
        constexpr std::int64_t     kStreamingPngPixelThreshold = 4LL * 1024LL * 1024LL;
        constexpr auto             kNativeRendererTimeout      = std::chrono::milliseconds(10000);
        constexpr std::int64_t     kHeapTrimCooldownMs         = 2000;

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

        const CFfmpegThumbnailRenderer& ffmpegRenderer() {
            static const CFfmpegThumbnailRenderer instance;
            return instance;
        }

        const CMupdfThumbnailRenderer& mupdfRenderer() {
            static const CMupdfThumbnailRenderer instance;
            return instance;
        }

        QByteArray glibFileUri(const QByteArray& rawPath) {
            static constexpr const char* kSafe = "-_.!~*'()/&=:@+$,";
            QByteArray                   out("file://");
            for (const char raw : rawPath) {
                const auto c = static_cast<unsigned char>(raw);
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c != 0 && std::strchr(kSafe, c) != nullptr)) {
                    out.append(static_cast<char>(c));
                } else {
                    out.append('%');
                    out.append(QByteArray::number(c, 16).toUpper().rightJustified(2, '0'));
                }
            }
            return out;
        }

        void makePrivateDir(const QString& dir) {
            if (QFileInfo(dir).isDir())
                return;
            makePrivateDir(QFileInfo(dir).absolutePath());
            QDir().mkdir(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }

        enum class EGenResult {
            Ok,
            Failed,
            Transient,
            ExternalTool,
        };

        struct SExternalThumbTask {
            QString                        program;
            QStringList                    args;
            std::shared_ptr<QTemporaryDir> tempDir;
            QString                        outPath;
            QString                        cached;
            QString                        failMarker;
            QByteArray                     uri;
            QString                        mtime;
            qint64                         mtimeSecs  = 0;
            int                            flavorSize = 128;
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

            QImage                            mImage;
            QString                           mError;
            bool                              mDidUncachedDecode = false;
            std::optional<SExternalThumbTask> mExternalTask;
            QString                           mDeferredCacheKey;

            void                              setEmptyFallback() {
                // 1x1 transparent sentinel keeps QQuickImage silent while FileGridCard falls back to the icon.
                mImage = QImage(1, 1, QImage::Format_ARGB32);
                mImage.fill(Qt::transparent);
                mError.clear();
            }

            void produce() {
                const QFileInfo info(mPath);
                if (!info.isFile() || !info.isReadable()) {
                    setEmptyFallback();
                    return;
                }
                const QString root = cacheRoot();
                if (info.absoluteFilePath().startsWith(root + QLatin1Char('/'))) {
                    mDidUncachedDecode = true;
                    loadPlain(info);
                    return;
                }

                const int        wanted     = qMax(mRequested.width(), mRequested.height()) > 0 ? qMax(mRequested.width(), mRequested.height()) : 128;
                const int        targetWant = mCover ? (wanted <= 256 ? qMin(wanted * 2, 256) : wanted) : wanted;
                const SFlavor    flavor     = flavorFor(targetWant);
                const QByteArray uri        = glibFileUri(mRawPath);
                const QString    md5        = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex());
                const qint64     mtimeSecs  = info.lastModified().toSecsSinceEpoch();
                const QString    mtime      = QString::number(mtimeSecs);
                const QString    cached     = root + QLatin1Char('/') + QLatin1StringView(flavor.directory) + QLatin1Char('/') + md5 + QStringLiteral(".png");
                const QString    failMarker = root + QStringLiteral("/fail/loaf-1.0/") + md5 + QStringLiteral(".png");

                auto             cacheFinished = [&]() {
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

                {
                    QMutexLocker lock(&gInflightMutex);
                    if (gInflight.contains(cached)) {
                        mDeferredCacheKey = cached;
                        return;
                    }
                    gInflight.insert(cached);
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
                releaseInflightAndWake(cached);
                if (stopped())
                    return;

                if (result != EGenResult::Ok) {
                    if (result == EGenResult::Failed) {
                        QImage marker(1, 1, QImage::Format_ARGB32);
                        marker.fill(Qt::transparent);
                        store(marker, failMarker, uri, mtime);
                    }
                    setEmptyFallback();
                    return;
                }
                if (img.width() > flavor.size || img.height() > flavor.size)
                    img = img.scaled(flavor.size, flavor.size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                if (stopped())
                    return;
                store(img, cached, uri, mtime);
                finish(img);
                cacheFinished();
            }

            void completeExternal(const SExternalThumbTask& task, const SAsyncProcessResult& procResult) {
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
                        store(marker, task.failMarker, task.uri, task.mtime);
                    }
                    setEmptyFallback();
                    return;
                }
                if (img.width() > task.flavorSize || img.height() > task.flavorSize)
                    img = img.scaled(task.flavorSize, task.flavorSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                if (stopped())
                    return;
                store(img, task.cached, task.uri, task.mtime);
                finish(img);
                if (!stopped() && !mImage.isNull() && mImage.width() > 1 && mImage.height() > 1) {
                    const qint64 cacheMtime = mMtimeHint > 0 ? mMtimeHint : task.mtimeSecs;
                    CThumbnailMemoryCache::shared().insert(SThumbnailCacheKey{mRawPath, cacheMtime, mRequested.width(), mRequested.height(), mCover, mRoundCorners}, mImage);
                }
            }

            EGenResult generate(const QFileInfo& info, int size, const QByteArray& uri, QImage& img) {
                static const bool kLimitSet = []() {
                    QImageReader::setAllocationLimit(64);
                    return true;
                }();
                (void)kLimitSet;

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

                const SThumbnailer* thumbnailer = thumbnailerFor(mime);
                if (!thumbnailer)
                    return EGenResult::Failed;
                auto tempDir = std::make_shared<QTemporaryDir>();
                if (!tempDir->isValid())
                    return EGenResult::Transient;
                const QString outPath = tempDir->filePath(QStringLiteral("thumb.png"));
                QStringList   args    = expandExec(thumbnailer->exec, info.absoluteFilePath(), QString::fromLatin1(uri), outPath, size);
                if (args.isEmpty())
                    return EGenResult::Failed;

                SExternalThumbTask task;
                task.program  = args.takeFirst();
                task.args     = std::move(args);
                task.tempDir  = std::move(tempDir);
                task.outPath  = outPath;
                mExternalTask = std::move(task);
                return EGenResult::ExternalTool;
            }

            static void store(const QImage& src, const QString& file, const QByteArray& uri, const QString& mtime) {
                QImage img = CThumbnailPngCodec::stripTextChunks(src);
                img.setText(QStringLiteral("Thumb::URI"), QString::fromLatin1(uri));
                img.setText(QStringLiteral("Thumb::MTime"), mtime);
                img.setText(QStringLiteral("Software"), QStringLiteral("Loaf"));
                makePrivateDir(QFileInfo(file).absolutePath());
                QSaveFile out(file);
                if (!out.open(QIODevice::WriteOnly))
                    return;
                out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
                if (img.save(&out, "PNG")) {
                    out.commit();
                    const std::uint64_t count = gThumbnailStoreCount.fetch_add(1, std::memory_order_relaxed) + 1;
                    if (count % kEvictEveryNStores == 0 && !gThumbnailEvictRunning.exchange(true, std::memory_order_acq_rel)) {
                        const QString root = cacheRoot();
                        runBulk([root]() {
                            CThumbnailProvider::evictCache(root);
                            gThumbnailEvictRunning.store(false, std::memory_order_release);
                        });
                    }
                } else {
                    out.cancelWriting();
                }
            }

            void loadPlain(const QFileInfo& info) {
                QImageReader::setAllocationLimit(64);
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
                    const QSize crop = mRequested.scaled(out.size(), Qt::KeepAspectRatio).boundedTo(mRequested);
                    mImage           = rounded(out.copy((out.width() - crop.width()) / 2, (out.height() - crop.height()) / 2, crop.width(), crop.height()));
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
                QImage out(img.size(), QImage::Format_ARGB32_Premultiplied);
                out.fill(Qt::transparent);
                QPainter painter(&out);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QBrush(img));
                const qreal radius = qMin(img.width(), img.height()) / 6.0;
                painter.drawRoundedRect(QRectF(0, 0, img.width(), img.height()), radius, radius);
                return out;
            }

            QByteArray               mRawPath;
            qint64                   mMtimeHint = 0;
            QString                  mPath;
            QSize                    mRequested;
            bool                     mCover        = false;
            bool                     mRoundCorners = false;
            const std::atomic<bool>& mCancelled;
            const std::atomic<bool>& mShutdown;
        };

        struct SParsedThumbId {
            QByteArray rawPath;
            qint64     mtime        = 0;
            bool       cover        = false;
            bool       roundCorners = false;
        };

        SParsedThumbId parseThumbId(const QString& id) {
            SParsedThumbId parsed;
            parsed.cover           = id.contains(QLatin1StringView("/cover"));
            parsed.roundCorners    = id.endsWith(QLatin1StringView("/round"));
            const qsizetype  slash = id.indexOf(QLatin1Char('/'));
            const QString    head  = slash >= 0 ? id.left(slash) : id;
            const qsizetype  dash  = head.indexOf(QLatin1Char('-'));
            const QByteArray hex   = (dash >= 0 ? head.left(dash) : head).toLatin1();
            parsed.rawPath         = QByteArray::fromHex(hex);
            if (dash >= 0 && dash + 1 < head.size()) {
                bool         ok = false;
                const qint64 mt = head.mid(dash + 1).toLongLong(&ok);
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
            if (work.mDidUncachedDecode)
                gNeedsHeapTrim.store(true, std::memory_order_relaxed);

            if (!work.mDeferredCacheKey.isEmpty()) {
                auto retry = [rawPath = std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, cancelled = std::move(cancelled), shutdown = std::move(shutdown),
                              responseToken = std::move(responseToken), response = std::move(response)]() mutable {
                    runThumbnailJob(std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, std::move(cancelled), std::move(shutdown), std::move(responseToken),
                                    std::move(response));
                };
                bool queuedAsWaiter = false;
                {
                    QMutexLocker lock(&gInflightMutex);
                    if (gInflight.contains(work.mDeferredCacheKey)) {
                        gInflightWaiters[work.mDeferredCacheKey.toStdString()].push_back(std::move(retry));
                        queuedAsWaiter = true;
                    }
                }
                releaseJobSlot();
                if (!queuedAsWaiter)
                    runBulk(std::move(retry));
                return;
            }

            if (work.mExternalTask.has_value()) {
                SExternalThumbTask task = std::move(*work.mExternalTask);
                SAsyncProcessSpec  spec;
                spec.program       = task.program;
                spec.args          = task.args;
                spec.timeoutMs     = 15000;
                spec.discardOutput = true;
                spec.cancelFlag    = cancelled;
                spec.cancelCheck   = [shutdown]() { return shutdown->load(std::memory_order_relaxed); };

                CAsyncProcess::start(std::move(spec),
                                     [task = std::move(task), rawPath = std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners, cancelled = std::move(cancelled),
                                      shutdown = std::move(shutdown), responseToken = std::move(responseToken), response = std::move(response),
                                      releaseJobSlot](SAsyncProcessResult procResult) mutable {
                                         auto finishExternalJob = [task = std::move(task), rawPath = std::move(rawPath), mtimeHint, requestedSize, cover, roundCorners,
                                                                   cancelled = std::move(cancelled), shutdown = std::move(shutdown), responseToken = std::move(responseToken),
                                                                   response = std::move(response), procResult = std::move(procResult), releaseJobSlot]() mutable {
                                             CThumbnailWork extWork(rawPath, mtimeHint, requestedSize, cover, roundCorners, *cancelled, *shutdown);
                                             extWork.completeExternal(task, procResult);
                                             releaseInflightAndWake(task.cached);
                                             CGuiDispatcher::post(responseToken,
                                                                  [response = std::move(response), image = std::move(extWork.mImage), error = std::move(extWork.mError)]() mutable {
                                                                      if (response)
                                                                          response->handleDone(image, error);
                                                                  });
                                             releaseJobSlot();
                                         };
                                         if (shutdown->load(std::memory_order_relaxed)) {
                                             releaseInflightAndWake(task.cached);
                                             releaseJobSlot();
                                             return;
                                         }
                                         runBulk(std::move(finishExternalJob));
                                     });
                return;
            }

            CGuiDispatcher::post(responseToken, [response = std::move(response), image = std::move(work.mImage), error = std::move(work.mError)]() mutable {
                if (response)
                    response->handleDone(image, error);
            });
            releaseJobSlot();
        }

    } // namespace

    CThumbnailProvider::CThumbnailProvider() : mShutdown(std::make_shared<std::atomic<bool>>(false)) {}

    CThumbnailProvider::~CThumbnailProvider() {
        mShutdown->store(true, std::memory_order_seq_cst);
        QMutexLocker lock(&gInflightMutex);
        gInflightWaiters.clear();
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
        if (root.isEmpty() || maxBytes <= 0)
            return;
        const qint64 effectiveTarget = std::clamp<qint64>(targetBytes, 0, maxBytes);

        struct SCachedEntry {
            QString path;
            qint64  mtime = 0;
            qint64  size  = 0;
        };

        std::vector<SCachedEntry>    entries;
        qint64                       totalBytes = 0;

        static constexpr const char* kSubDirs[] = {"normal", "large", "x-large", "xx-large", "fail/loaf-1.0"};
        for (const char* sub : kSubDirs) {
            const QString dirPath = root + QLatin1Char('/') + QLatin1StringView(sub);
            QDirIterator  it(dirPath, {QStringLiteral("*.png")}, QDir::Files);
            while (it.hasNext()) {
                it.next();
                const QFileInfo fi = it.fileInfo();
                const qint64    sz = fi.size();
                if (sz <= 0)
                    continue;
                totalBytes += sz;
                entries.push_back(SCachedEntry{fi.absoluteFilePath(), fi.lastModified().toMSecsSinceEpoch(), sz});
            }
        }

        if (totalBytes <= maxBytes)
            return;

        std::ranges::sort(entries, [](const SCachedEntry& a, const SCachedEntry& b) { return a.mtime < b.mtime; });
        for (const SCachedEntry& entry : entries) {
            if (totalBytes <= effectiveTarget)
                break;
            if (QFile::remove(entry.path))
                totalBytes -= entry.size;
        }
    }

} // namespace loaf
