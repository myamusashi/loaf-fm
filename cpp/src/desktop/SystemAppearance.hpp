#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace loaf {

    [[nodiscard]] bool                       detectSystemDarkMode();
    [[nodiscard]] std::optional<bool>        detectDarkModeFromGtk();
    [[nodiscard]] std::optional<std::string> detectSystemIconTheme(bool allowPortalDbus, std::string_view qtThemeHint = {});
    [[nodiscard]] std::optional<std::string> detectSystemIconThemeCandidate(std::string_view qtThemeHint, const std::optional<std::string>& prefetchedPortal, bool allowPortalDbus);

} // namespace loaf
