#include "../src/core/Util.hpp"
#include "../src/desktop/DocumentPageProvider.hpp"
#include "../src/desktop/ExternalThumbnailerRunner.hpp"
#include "../src/desktop/FfmpegThumbnailRenderer.hpp"
#include "../src/desktop/mupdf/MupdfDocument.hpp"
#include "../src/desktop/mupdf/MupdfThumbnailRenderer.hpp"
#include "../src/desktop/thumbnail/ThumbnailDiskCache.hpp"
#include "../src/desktop/thumbnail/ThumbnailMemoryCache.hpp"
#include "../src/desktop/thumbnail/ThumbnailPngCodec.hpp"
#include "../src/desktop/thumbnail/ThumbnailProvider.hpp"

#include "qdir.h"
#include "qelapsedtimer.h"
#include "qfileinfo.h"
#include "qimage.h"
#include "qimagereader.h"
#include "qsignalspy.h"
#include "qtemporarydir.h"
#include "qtest.h"

#include <atomic>
#include <chrono>
#include <string_view>
#include <thread>

namespace loaf {

    namespace {

        constexpr std::string_view kMinimalPdf = "%PDF-1.4\n"
                                                 "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
                                                 "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
                                                 "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 300] >>\nendobj\n"
                                                 "xref\n0 4\n"
                                                 "0000000000 65535 f \n"
                                                 "0000000009 00000 n \n"
                                                 "0000000058 00000 n \n"
                                                 "0000000115 00000 n \n"
                                                 "trailer\n<< /Size 4 /Root 1 0 R >>\n"
                                                 "startxref\n190\n%%EOF\n";

    } // namespace

    class CThumbnailRenderersTest : public QObject {
        Q_OBJECT

      private slots:
        void mupdfRendersValidPdfAndRespectsCancellation();
        void documentPageProviderRendersAndCachesPdf();
        void ffmpegSupportsMediaMimesAndHandlesInvalidInput();
        void thumbnailProviderHitsDiskCacheWithoutRewriting();
        void thumbnailProviderMemoryCacheStripsForeignMetadataAndCancelsDirectory();
        void memoryCacheEvictsLeastRecentlyUsedWithinByteCap();
        void pngCodecStreamsScalesCachesAndStripsMetadata();
        void externalThumbnailerExpandsExecTokens();
        void diskCacheFlavorsUrisAndInflightDeduplication();
    };

    void CThumbnailRenderersTest::mupdfRendersValidPdfAndRespectsCancellation() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const auto pdfPath     = std::filesystem::path(tmpDir.path().toStdString()) / "sample.pdf";
        const auto corruptPath = std::filesystem::path(tmpDir.path().toStdString()) / "corrupt.pdf";
        QVERIFY(writeAtomic(pdfPath, kMinimalPdf).has_value());
        QVERIFY(writeAtomic(corruptPath, std::string_view{"not a pdf"}).has_value());

        CMupdfThumbnailRenderer renderer;
        QVERIFY(renderer.supportsMime(QStringLiteral("application/pdf")));
        QVERIFY(!renderer.supportsMime(QStringLiteral("image/png")));

        std::atomic<bool> cancelled{false};
        const auto        ok = renderer.render(QString::fromStdString(pdfPath.string()), 128, std::chrono::milliseconds(5000), cancelled);
        QCOMPARE(ok.status, EThumbnailRenderStatus::Ok);
        QVERIFY(!ok.image.isNull());
        QVERIFY(ok.image.width() <= 128);
        QVERIFY(ok.image.height() <= 128);
        QVERIFY(ok.image.height() > ok.image.width());

        const auto bad = renderer.render(QString::fromStdString(corruptPath.string()), 128, std::chrono::milliseconds(5000), cancelled);
        QCOMPARE(bad.status, EThumbnailRenderStatus::Failed);
        QVERIFY(bad.image.isNull());

        cancelled.store(true);
        const auto aborted = renderer.render(QString::fromStdString(pdfPath.string()), 128, std::chrono::milliseconds(5000), cancelled);
        QCOMPARE(aborted.status, EThumbnailRenderStatus::Cancelled);
    }

    void CThumbnailRenderersTest::documentPageProviderRendersAndCachesPdf() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const auto pdfPath = std::filesystem::path(tmpDir.path().toStdString()) / "multi.pdf";
        QVERIFY(writeAtomic(pdfPath, kMinimalPdf).has_value());
        QCOMPARE(CMupdfDocument::countPages(QString::fromStdString(pdfPath.string())), 1);

        CDocumentPageProvider::clearMemoryCache();
        QCOMPARE(CDocumentPageProvider::memoryCacheBytes(), static_cast<std::size_t>(0));

        CDocumentPageProvider provider;
        const QString         pageId = QString::fromLatin1(QByteArray::fromStdString(pdfPath.string()).toHex()) + QStringLiteral("-42/1/400");
        auto                  fetch  = [&]() {
            QQuickImageResponse* response = provider.requestImageResponse(pageId, QSize(400, 0));
            QSignalSpy           spy(response, &QQuickImageResponse::finished);
            if (!spy.wait(5000)) {
                delete response;
                return QImage{};
            }
            std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
            QImage                                img = factory ? factory->image() : QImage{};
            delete response;
            return img;
        };

        const QImage first = fetch();
        QVERIFY(!first.isNull());
        QVERIFY(first.width() >= 320);
        QVERIFY(CDocumentPageProvider::memoryCacheBytes() > 0);

        const QImage second = fetch();
        QCOMPARE(second.size(), first.size());
        CDocumentPageProvider::clearMemoryCache();
        QCOMPARE(CDocumentPageProvider::memoryCacheBytes(), static_cast<std::size_t>(0));
    }

    void CThumbnailRenderersTest::ffmpegSupportsMediaMimesAndHandlesInvalidInput() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const auto badVideo = std::filesystem::path(tmpDir.path().toStdString()) / "broken.mp4";
        QVERIFY(writeAtomic(badVideo, std::string_view{"corrupt video bytes"}).has_value());

        CFfmpegThumbnailRenderer renderer;
        QVERIFY(renderer.supportsMime(QStringLiteral("video/mp4")));
        QVERIFY(renderer.supportsMime(QStringLiteral("audio/mpeg")));
        QVERIFY(!renderer.supportsMime(QStringLiteral("application/pdf")));

        std::atomic<bool> cancelled{false};
        const auto        bad = renderer.render(QString::fromStdString(badVideo.string()), 128, std::chrono::milliseconds(5000), cancelled);
        QCOMPARE(bad.status, EThumbnailRenderStatus::Failed);
        QVERIFY(bad.image.isNull());

        cancelled.store(true);
        const auto aborted = renderer.render(QString::fromStdString(badVideo.string()), 128, std::chrono::milliseconds(5000), cancelled);
        QCOMPARE(aborted.status, EThumbnailRenderStatus::Cancelled);
    }

    void CThumbnailRenderersTest::thumbnailProviderHitsDiskCacheWithoutRewriting() {
        QTemporaryDir tmpDir;
        QTemporaryDir cacheDir;
        QVERIFY(tmpDir.isValid() && cacheDir.isValid());

        const QByteArray oldCache = qgetenv("XDG_CACHE_HOME");
        qputenv("XDG_CACHE_HOME", cacheDir.path().toUtf8());

        const auto pdfPath = std::filesystem::path(tmpDir.path().toStdString()) / "cached.pdf";
        QVERIFY(writeAtomic(pdfPath, kMinimalPdf).has_value());

        CThumbnailProvider provider;
        const QString      thumbId = QString::fromLatin1(QByteArray::fromStdString(pdfPath.string()).toHex()) + QStringLiteral("-1");

        auto               fetchOnce = [&]() {
            QQuickImageResponse* response = provider.requestImageResponse(thumbId, QSize(96, 96));
            QSignalSpy           spy(response, &QQuickImageResponse::finished);
            if (!spy.wait(5000)) {
                delete response;
                return false;
            }
            std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
            const bool                            ok = factory != nullptr && !factory->image().isNull() && factory->image().width() > 1;
            delete response;
            return ok;
        };

        QVERIFY(fetchOnce());
        const QDir          normalDir(cacheDir.path() + QStringLiteral("/thumbnails/normal"));
        const QFileInfoList entries = normalDir.entryInfoList({QStringLiteral("*.png")}, QDir::Files);
        QCOMPARE(entries.size(), 1);
        const qint64 firstMtimeNs = entries.first().lastModified().toMSecsSinceEpoch();

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        QVERIFY(fetchOnce());
        QFileInfo refreshed(entries.first().absoluteFilePath());
        refreshed.refresh();
        QCOMPARE(refreshed.lastModified().toMSecsSinceEpoch(), firstMtimeNs);

        if (oldCache.isEmpty())
            qunsetenv("XDG_CACHE_HOME");
        else
            qputenv("XDG_CACHE_HOME", oldCache);
    }

    void CThumbnailRenderersTest::thumbnailProviderMemoryCacheStripsForeignMetadataAndCancelsDirectory() {
        QTemporaryDir tmpDir;
        QTemporaryDir cacheDir;
        QVERIFY(tmpDir.isValid() && cacheDir.isValid());

        const QByteArray oldCache = qgetenv("XDG_CACHE_HOME");
        qputenv("XDG_CACHE_HOME", cacheDir.path().toUtf8());
        CThumbnailProvider::clearMemoryCache();
        QCOMPARE(CThumbnailProvider::memoryCacheBytes(), static_cast<std::size_t>(0));

        const auto pngPath = std::filesystem::path(tmpDir.path().toStdString()) / "diagram.drawio.png";
        QImage     src(192, 192, QImage::Format_ARGB32);
        src.fill(QColor(40, 120, 210));
        src.setText(QStringLiteral("mxfile"), QString(64 * 1024, QLatin1Char('x')));
        QVERIFY(src.save(QString::fromStdString(pngPath.string()), "PNG"));

        const qint64       mtimeSec = QFileInfo(QString::fromStdString(pngPath.string())).lastModified().toSecsSinceEpoch();
        CThumbnailProvider provider;
        const QString      thumbId = QString::fromLatin1(QByteArray::fromStdString(pngPath.string()).toHex()) + QStringLiteral("-") + QString::number(mtimeSec);

        auto               fetchOnce = [&]() {
            QQuickImageResponse* response = provider.requestImageResponse(thumbId, QSize(96, 96));
            QSignalSpy           spy(response, &QQuickImageResponse::finished);
            if (!spy.wait(5000)) {
                delete response;
                return false;
            }
            std::unique_ptr<QQuickTextureFactory> factory(response->textureFactory());
            const bool                            ok = factory != nullptr && !factory->image().isNull() && factory->image().width() > 1;
            delete response;
            return ok;
        };

        QVERIFY(fetchOnce());
        const QDir          normalDir(cacheDir.path() + QStringLiteral("/thumbnails/normal"));
        const QFileInfoList entries = normalDir.entryInfoList({QStringLiteral("*.png")}, QDir::Files);
        QCOMPARE(entries.size(), 1);
        const qint64 firstMtimeMs = entries.first().lastModified().toMSecsSinceEpoch();

        // Cached thumbnail PNG must not preserve bloated foreign text chunks like mxfile.
        QImageReader cachedReader(entries.first().absoluteFilePath());
        QVERIFY(!cachedReader.textKeys().contains(QStringLiteral("mxfile")));
        QVERIFY(CThumbnailProvider::memoryCacheBytes() > 0);

        // Second fetch hits the in-memory decoded LRU cache without rewriting disk cache.
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        QElapsedTimer memTimer;
        memTimer.start();
        QVERIFY(fetchOnce());
        QVERIFY(memTimer.elapsed() < 50);

        // Clearing memory cache exercises the fast libpng disk-cache reader without rewriting disk cache.
        CThumbnailProvider::clearMemoryCache();
        QCOMPARE(CThumbnailProvider::memoryCacheBytes(), static_cast<std::size_t>(0));
        QVERIFY(fetchOnce());
        QVERIFY(CThumbnailProvider::memoryCacheBytes() > 0);

        QFileInfo refreshed(entries.first().absoluteFilePath());
        refreshed.refresh();
        QCOMPARE(refreshed.lastModified().toMSecsSinceEpoch(), firstMtimeMs);

        // Directory cancellation cancels active requests for that directory cleanly.
        CThumbnailProvider::clearMemoryCache();
        QQuickImageResponse* cancelledResponse = provider.requestImageResponse(thumbId, QSize(96, 96));
        QSignalSpy           cancelSpy(cancelledResponse, &QQuickImageResponse::finished);
        CThumbnailProvider::cancelDirectory(tmpDir.path().toStdString());
        QVERIFY(cancelSpy.wait(5000));
        delete cancelledResponse;

        if (oldCache.isEmpty())
            qunsetenv("XDG_CACHE_HOME");
        else
            qputenv("XDG_CACHE_HOME", oldCache);
    }

    void CThumbnailRenderersTest::memoryCacheEvictsLeastRecentlyUsedWithinByteCap() {
        // Each 16x16 ARGB32 image is 1024 bytes; cap at 4096 allows 4 entries (max single entry = cap / 4 = 1024).
        CThumbnailMemoryCache cache(4096U);

        auto                  makeImg = [](int red) {
            QImage img(16, 16, QImage::Format_ARGB32);
            img.fill(QColor(red, 0, 0));
            return img;
        };

        const SThumbnailCacheKey k1{QByteArrayLiteral("/a.png"), 1, 16, 16, false, false};
        const SThumbnailCacheKey k2{QByteArrayLiteral("/b.png"), 2, 16, 16, false, false};
        const SThumbnailCacheKey k3{QByteArrayLiteral("/c.png"), 3, 16, 16, false, false};
        const SThumbnailCacheKey k4{QByteArrayLiteral("/d.png"), 4, 16, 16, false, false};
        const SThumbnailCacheKey k5{QByteArrayLiteral("/e.png"), 5, 16, 16, false, false};

        // 1x1 sentinel and oversized images (> maxBytes / 4) are ignored.
        QImage sentinel(1, 1, QImage::Format_ARGB32);
        sentinel.fill(Qt::transparent);
        cache.insert(k1, sentinel);
        QCOMPARE(cache.bytes(), static_cast<std::size_t>(0));

        QImage oversized(32, 32, QImage::Format_ARGB32);
        oversized.fill(Qt::red);
        cache.insert(k1, oversized);
        QCOMPARE(cache.bytes(), static_cast<std::size_t>(0));

        cache.insert(k1, makeImg(10));
        cache.insert(k2, makeImg(20));
        cache.insert(k3, makeImg(30));
        cache.insert(k4, makeImg(40));
        QCOMPARE(cache.bytes(), static_cast<std::size_t>(4096));

        // Promote k1 to MRU so k2 becomes the eviction victim when k5 is inserted.
        QImage out;
        QVERIFY(cache.lookup(k1, out));
        QCOMPARE(out.pixelColor(0, 0).red(), 10);

        cache.insert(k5, makeImg(50));
        QCOMPARE(cache.bytes(), static_cast<std::size_t>(4096));
        QVERIFY(cache.lookup(k1, out));
        QVERIFY(!cache.lookup(k2, out));
        QVERIFY(cache.lookup(k5, out));
        QCOMPARE(out.pixelColor(0, 0).red(), 50);

        // Updating an existing key refreshes its value without growing byte accounting.
        cache.insert(k5, makeImg(99));
        QCOMPARE(cache.bytes(), static_cast<std::size_t>(4096));
        QVERIFY(cache.lookup(k5, out));
        QCOMPARE(out.pixelColor(0, 0).red(), 99);

        cache.clear();
        QCOMPARE(cache.bytes(), static_cast<std::size_t>(0));
        QVERIFY(!cache.lookup(k1, out));
    }

    void CThumbnailRenderersTest::pngCodecStreamsScalesCachesAndStripsMetadata() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());

        const QString srcPath = tmpDir.filePath(QStringLiteral("source.png"));
        QImage        src(128, 64, QImage::Format_ARGB32);
        src.fill(QColor(20, 140, 220));
        src.setText(QStringLiteral("Thumb::MTime"), QStringLiteral("123456"));
        src.setText(QStringLiteral("mxfile"), QStringLiteral("bloated"));
        QVERIFY(src.save(srcPath, "PNG"));

        std::atomic<bool> cancelled{false};
        std::atomic<bool> shutdown{false};
        bool              wasCancelled = false;
        const QImage      scaled       = CThumbnailPngCodec::readPngScaled(srcPath, 32, cancelled, shutdown, wasCancelled);
        QVERIFY(!wasCancelled);
        QCOMPARE(scaled.size(), QSize(32, 16));
        QCOMPARE(scaled.pixelColor(0, 0).red(), 20);
        QCOMPARE(scaled.pixelColor(0, 0).green(), 140);
        QCOMPARE(scaled.pixelColor(0, 0).blue(), 220);

        cancelled.store(true);
        const QImage aborted = CThumbnailPngCodec::readPngScaled(srcPath, 32, cancelled, shutdown, wasCancelled);
        QVERIFY(wasCancelled);
        QVERIFY(aborted.isNull());

        QImage cached;
        QVERIFY(CThumbnailPngCodec::loadCachedThumbnail(srcPath, QStringLiteral("123456"), cached));
        QCOMPARE(cached.size(), QSize(128, 64));
        QImage mismatch;
        QVERIFY(!CThumbnailPngCodec::loadCachedThumbnail(srcPath, QStringLiteral("999999"), mismatch));

        const QImage stripped = CThumbnailPngCodec::stripTextChunks(src);
        QVERIFY(stripped.textKeys().isEmpty());
        QCOMPARE(stripped.size(), src.size());
    }

    void CThumbnailRenderersTest::externalThumbnailerExpandsExecTokens() {
        const QStringList args = CExternalThumbnailerRunner::expandExec(QStringLiteral("/usr/bin/thumb-tool --size=%s --pct=%% \"%i\" %u %o"), QStringLiteral("/tmp/my file.txt"),
                                                                        QStringLiteral("file:///tmp/my%20file.txt"), QStringLiteral("/tmp/out.png"), 256);
        const QStringList expected{
            QStringLiteral("/usr/bin/thumb-tool"),       QStringLiteral("--size=256"),   QStringLiteral("--pct=%"), QStringLiteral("/tmp/my file.txt"),
            QStringLiteral("file:///tmp/my%20file.txt"), QStringLiteral("/tmp/out.png"),
        };
        QCOMPARE(args, expected);
    }

    void CThumbnailRenderersTest::diskCacheFlavorsUrisAndInflightDeduplication() {
        QCOMPARE(QString::fromLatin1(CThumbnailDiskCache::flavorFor(64).directory), QStringLiteral("normal"));
        QCOMPARE(CThumbnailDiskCache::flavorFor(64).size, 128);
        QCOMPARE(QString::fromLatin1(CThumbnailDiskCache::flavorFor(200).directory), QStringLiteral("large"));
        QCOMPARE(CThumbnailDiskCache::flavorFor(200).size, 256);
        QCOMPARE(QString::fromLatin1(CThumbnailDiskCache::flavorFor(400).directory), QStringLiteral("x-large"));
        QCOMPARE(CThumbnailDiskCache::flavorFor(400).size, 512);
        QCOMPARE(QString::fromLatin1(CThumbnailDiskCache::flavorFor(800).directory), QStringLiteral("xx-large"));
        QCOMPARE(CThumbnailDiskCache::flavorFor(800).size, 1024);

        QCOMPARE(CThumbnailDiskCache::glibFileUri(QByteArrayLiteral("/tmp/a b#1.png")), QByteArrayLiteral("file:///tmp/a%20b%231.png"));

        const QString key = QStringLiteral("/tmp/test-inflight-key.png");
        QVERIFY(CThumbnailDiskCache::tryAcquireInflight(key));
        QVERIFY(!CThumbnailDiskCache::tryAcquireInflight(key));

        std::atomic<bool>               woke{false};
        std::move_only_function<void()> waiter = [&woke]() { woke.store(true, std::memory_order_release); };
        QVERIFY(CThumbnailDiskCache::enqueueInflightWaiter(key, waiter));
        CThumbnailDiskCache::releaseInflightAndWake(key);

        QTRY_VERIFY_WITH_TIMEOUT(woke.load(std::memory_order_acquire), 3000);
        QVERIFY(CThumbnailDiskCache::tryAcquireInflight(key));
        CThumbnailDiskCache::releaseInflightAndWake(key);
    }

} // namespace loaf

QTEST_MAIN(loaf::CThumbnailRenderersTest)
#include "TestThumbnailRenderers.moc"
