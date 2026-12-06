#include "thumbnail_disk_cache.hpp"

#include "../core/util.hpp"
#include "thumbnail_png_codec.hpp"

#include "qdatetime.h"
#include "qdir.h"
#include "qdiriterator.h"
#include "qfile.h"
#include "qfileinfo.h"
#include "qmutex.h"
#include "qsavefile.h"
#include "qset.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace loaf {
    namespace {

        QMutex                                                                        gInflightMutex;
        QSet<QString>                                                                 gInflight;
        std::unordered_map<std::string, std::vector<std::move_only_function<void()>>> gInflightWaiters;

        std::atomic<std::uint64_t>                                                    gThumbnailStoreCount{0};
        std::atomic<bool>                                                             gThumbnailEvictRunning{false};
        constexpr std::uint64_t                                                       kEvictEveryNStores = 256;

    } // namespace

    QString CThumbnailDiskCache::cacheRoot() {
        QString base = qEnvironmentVariable("XDG_CACHE_HOME");
        if (base.isEmpty())
            base = QDir::homePath() + QStringLiteral("/.cache");
        return base + QStringLiteral("/thumbnails");
    }

    SThumbnailFlavor CThumbnailDiskCache::flavorFor(int wanted) {
        if (wanted <= 128)
            return {"normal", 128};
        if (wanted <= 256)
            return {"large", 256};
        if (wanted <= 512)
            return {"x-large", 512};
        return {"xx-large", 1024};
    }

    QByteArray CThumbnailDiskCache::glibFileUri(const QByteArray& rawPath) {
        static constexpr auto kSafeTable = []() consteval {
            std::array<bool, 256> table{};
            for (int c = 'A'; c <= 'Z'; ++c)
                table[static_cast<std::size_t>(c)] = true;
            for (int c = 'a'; c <= 'z'; ++c)
                table[static_cast<std::size_t>(c)] = true;
            for (int c = '0'; c <= '9'; ++c)
                table[static_cast<std::size_t>(c)] = true;
            for (const char ch : std::string_view("-_.!~*'()/&=:@+$,"))
                table[static_cast<unsigned char>(ch)] = true;
            return table;
        }();
        static constexpr char kHexUpper[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};

        QByteArray            out;
        out.reserve(7 + rawPath.size() + 16);
        out.append("file://", 7);
        for (const char raw : rawPath) {
            const auto c = static_cast<unsigned char>(raw);
            if (kSafeTable[c]) {
                out.append(static_cast<char>(c));
            } else {
                const char esc[3] = {'%', kHexUpper[c >> 4U], kHexUpper[c & 0x0FU]};
                out.append(esc, 3);
            }
        }
        return out;
    }

    void CThumbnailDiskCache::makePrivateDir(const QString& dir) {
        if (dir.isEmpty() || QFileInfo(dir).isDir())
            return;
        const QString parent = QFileInfo(dir).absolutePath();
        if (parent != dir)
            makePrivateDir(parent);
        QDir().mkdir(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    void CThumbnailDiskCache::store(const QImage& src, const QString& file, const QByteArray& uri, const QString& mtime) {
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
                    evictCache(root);
                    gThumbnailEvictRunning.store(false, std::memory_order_release);
                });
            }
        } else {
            out.cancelWriting();
        }
    }

    void CThumbnailDiskCache::evictCache(const QString& root, qint64 maxBytes, qint64 targetBytes) {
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

    bool CThumbnailDiskCache::tryAcquireInflight(const QString& cachePath) {
        QMutexLocker lock(&gInflightMutex);
        if (gInflight.contains(cachePath))
            return false;
        gInflight.insert(cachePath);
        return true;
    }

    bool CThumbnailDiskCache::enqueueInflightWaiter(const QString& cachePath, std::move_only_function<void()>& waiter) {
        QMutexLocker lock(&gInflightMutex);
        if (!gInflight.contains(cachePath))
            return false;
        gInflightWaiters[cachePath.toStdString()].push_back(std::move(waiter));
        return true;
    }

    void CThumbnailDiskCache::releaseInflightAndWake(const QString& cachePath) {
        std::vector<std::move_only_function<void()>> waiters;
        {
            QMutexLocker lock(&gInflightMutex);
            gInflight.remove(cachePath);
            if (const auto it = gInflightWaiters.find(cachePath.toStdString()); it != gInflightWaiters.end()) {
                waiters = std::move(it->second);
                gInflightWaiters.erase(it);
            }
        }
        for (auto& waiter : waiters)
            runBulk(std::move(waiter));
    }

    void CThumbnailDiskCache::clearInflightWaiters() {
        QMutexLocker lock(&gInflightMutex);
        gInflightWaiters.clear();
    }

} // namespace loaf
