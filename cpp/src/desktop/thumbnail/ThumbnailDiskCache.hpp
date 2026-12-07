#pragma once

#include "qbytearray.h"
#include "qimage.h"
#include "qstring.h"
#include "qtypes.h"

#include <functional>

namespace loaf {

    struct SThumbnailFlavor {
        const char* directory = "normal";
        int         size      = 128;
    };

    class CThumbnailDiskCache {
      public:
        [[nodiscard]] static QString          cacheRoot();
        [[nodiscard]] static SThumbnailFlavor flavorFor(int wanted);
        [[nodiscard]] static QByteArray       glibFileUri(const QByteArray& rawPath);
        static void                           makePrivateDir(const QString& dir);

        static void                           store(const QImage& src, const QString& file, const QByteArray& uri, const QString& mtime);
        static void                           evictCache(const QString& root, qint64 maxBytes = 256LL * 1024 * 1024, qint64 targetBytes = 200LL * 1024 * 1024);

        [[nodiscard]] static bool             tryAcquireInflight(const QString& cachePath);
        // Queues waiter if cachePath is still in-flight (moving from waiter) and returns true; otherwise leaves waiter intact and returns false.
        [[nodiscard]] static bool enqueueInflightWaiter(const QString& cachePath, std::move_only_function<void()>& waiter);
        static void               releaseInflightAndWake(const QString& cachePath);
        static void               clearInflightWaiters();
    };

} // namespace loaf
