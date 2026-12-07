#pragma once

#include "qimage.h"
#include "qstring.h"

#include <atomic>
#include <chrono>
#include <stop_token>

namespace loaf {

    enum class EThumbnailRenderStatus {
        Ok,
        Unsupported,
        Failed,
        Cancelled,
        TransientError,
    };

    struct SThumbnailRenderResult {
        EThumbnailRenderStatus status = EThumbnailRenderStatus::Unsupported;
        QImage                 image;
    };

    class IThumbnailRenderer {
      public:
        IThumbnailRenderer()                                                              = default;
        virtual ~IThumbnailRenderer()                                                     = default;
        IThumbnailRenderer(const IThumbnailRenderer&)                                     = delete ("IThumbnailRenderer is polymorphic and non-copyable");
        IThumbnailRenderer&                          operator=(const IThumbnailRenderer&) = delete ("IThumbnailRenderer is polymorphic and non-copyable");

        [[nodiscard]] virtual bool                   supportsMime(const QString& mimeType) const = 0;

        [[nodiscard]] virtual SThumbnailRenderResult render(const QString& filePath, int targetSize, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled,
                                                            std::stop_token stopToken = {}) const = 0;
    };

} // namespace loaf
