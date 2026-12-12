#pragma once

// Asynchronous QuickLook document page image provider: image://docpage/<hex-path>-<mtime>/<1-based-page>/<width>

#include "qquickimageprovider.h"
#include "qsize.h"
#include "qstring.h"

#include <atomic>
#include <cstddef>
#include <memory>

namespace loaf {

    // Registered on QQmlEngine via addImageProvider("docpage", new CDocumentPageProvider()); engine takes ownership.
    class CDocumentPageProvider : public QQuickAsyncImageProvider {
      public:
        CDocumentPageProvider();
        ~CDocumentPageProvider() override;

        QQuickImageResponse*             requestImageResponse(const QString& id, const QSize& requestedSize) override;

        static void                      clearMemoryCache();
        [[nodiscard]] static std::size_t memoryCacheBytes();

      private:
        std::shared_ptr<std::atomic<bool>> mShutdown;
    };

} // namespace loaf
