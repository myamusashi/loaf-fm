#pragma once

#include "Error.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace loaf {

    inline constexpr const char*   kAdminSettingsEnv      = "LOAF_ADMIN_SETTINGS";
    inline constexpr std::uint32_t kAdminSnapshotVersion  = 1;
    inline constexpr std::size_t   kAdminSnapshotMaxBytes = 64 * 1024;

    struct SAdminSnapshot {
        std::uint32_t                      version = kAdminSnapshotVersion;
        std::map<std::string, std::string> settings;
        std::optional<std::string>         wallpaperColorsJson;
        std::optional<bool>                systemDark;
        std::optional<std::string>         fontFamily;
        std::optional<double>              fontFactor;
        std::optional<std::string>         placesJson;
    };

    class CAdminSnapshot {
      public:
        [[nodiscard]] static bool                              isEffectiveRoot();
        [[nodiscard]] static std::span<const std::string_view> allowlist();
        [[nodiscard]] static TResult<std::string> build(std::optional<std::string> wallpaperColorsJson, std::optional<bool> systemDark, std::optional<std::string> fontFamily,
                                                        std::optional<double> fontFactor, std::optional<std::string> placesJson);
        [[nodiscard]] static std::optional<SAdminSnapshot>        parse(std::string_view raw);
        [[nodiscard]] static std::optional<std::string>           filterLocalPlacesJson(std::string_view raw);
        static void                                               filterSettings(std::map<std::string, std::string>& settings);
        [[nodiscard]] static const std::optional<SAdminSnapshot>& imported();
    };

} // namespace loaf
