#pragma once

#include "thumbnail/ThumbnailRenderer.hpp"

namespace loaf {

    class CFfmpegThumbnailRenderer final : public IThumbnailRenderer {
      public:
        CFfmpegThumbnailRenderer();
        ~CFfmpegThumbnailRenderer() override = default;

        [[nodiscard]] bool                   supportsMime(const QString& mimeType) const override;

        [[nodiscard]] SThumbnailRenderResult render(const QString& filePath, int targetSize, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled,
                                                    std::stop_token stopToken = {}) const override;
    };

} // namespace loaf
