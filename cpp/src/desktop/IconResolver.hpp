#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    enum class EIconDirType : std::uint8_t {
        Fixed,
        Scalable,
        Threshold,
    };

    struct SIconSubDir {
        std::string   path;
        std::uint32_t size      = 48;
        std::uint32_t minSize   = 48;
        std::uint32_t maxSize   = 48;
        std::uint32_t threshold = 2;
        EIconDirType  kind      = EIconDirType::Threshold;
        std::uint32_t scale     = 1;
    };

    struct SIconTheme {
        std::vector<std::filesystem::path> roots;
        std::vector<SIconSubDir>           dirs;
        std::vector<std::string>           inherits;
    };

    class CIconResolver {
      public:
        [[nodiscard]] static std::vector<std::filesystem::path>                            baseDirs();
        [[nodiscard]] static std::pair<std::vector<SIconSubDir>, std::vector<std::string>> parseIndex(std::string_view content);
        [[nodiscard]] static bool                                                          matchesSize(const SIconSubDir& dir, std::uint32_t size);
        [[nodiscard]] static std::uint32_t                                                 sizeDistance(const SIconSubDir& dir, std::uint32_t size);
        [[nodiscard]] static std::optional<SIconTheme>                                     loadTheme(std::string_view name);
        [[nodiscard]] static std::vector<std::string>                                      fallbackNames(std::string_view name);
        [[nodiscard]] static std::string                                                   resolve(std::string_view theme, std::string_view name, std::uint32_t size);
        [[nodiscard]] static std::vector<std::pair<std::string, std::string>>              installedThemes();
        [[nodiscard]] static std::vector<std::string>                                      themeIconNames(std::string_view theme);
        static void                                                                        reloadSystemTheme();
        [[nodiscard]] static std::string                                                   systemTheme(std::string_view qtThemeHint = {});
        [[nodiscard]] static std::string systemThemeWithPortalHint(std::string_view qtThemeHint, std::optional<std::string> portalHint);
        [[nodiscard]] static std::size_t cacheSize();
        static void                      clearCache();
    };

} // namespace loaf
