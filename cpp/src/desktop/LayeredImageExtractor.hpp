#pragma once

#include "thumbnail/ThumbnailRenderer.hpp"

#include "qimage.h"
#include "qstring.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace loaf {

    class CLayeredImageExtractor {
      public:
        [[nodiscard]] static bool   isZipBasedExt(std::string_view ext) noexcept;
        [[nodiscard]] static bool   isRenderBasedExt(std::string_view ext) noexcept;
        [[nodiscard]] static bool   isLayeredExt(std::string_view ext) noexcept;

        [[nodiscard]] static QImage extractImage(const std::filesystem::path& path, int targetSize, const std::atomic<bool>& cancelled, std::stop_token stopToken = {});

        [[nodiscard]] static std::optional<std::string> extractToCacheFile(const std::filesystem::path& path, std::int64_t mtime);
    };

    class CLayeredImageThumbnailRenderer final : public IThumbnailRenderer {
      public:
        ~CLayeredImageThumbnailRenderer() override = default;

        [[nodiscard]] bool                   supportsMime(const QString& mimeType) const override;
        [[nodiscard]] static bool            supportsPath(const QString& filePath);

        [[nodiscard]] SThumbnailRenderResult render(const QString& filePath, int targetSize, std::chrono::milliseconds timeout, const std::atomic<bool>& cancelled,
                                                    std::stop_token stopToken = {}) const override;
    };

} // namespace loaf
