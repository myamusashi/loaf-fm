#pragma once

#include "../thumbnail/ThumbnailRenderer.hpp"

#include <cstddef>

namespace loaf {

    class CMupdfThumbnailRenderer final : public IThumbnailRenderer {
      public:
        explicit CMupdfThumbnailRenderer(std::size_t storeLimitBytes = 32U * 1024U * 1024U);
        ~CMupdfThumbnailRenderer() override = default;

        [[nodiscard]] bool                   supportsMime(const QString& mimeType) const override;

        [[nodiscard]] SThumbnailRenderResult render(const QString& filePath, int targetSize, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled,
                                                    std::stop_token stopToken = {}) const override;

      private:
        std::size_t mStoreLimitBytes = 32U * 1024U * 1024U;
    };

} // namespace loaf
