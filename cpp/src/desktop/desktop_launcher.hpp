#pragma once

#include "desktop_app_registry.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    class CDesktopLauncher {
      public:
        [[nodiscard]] static std::vector<std::string>                expandExec(const SDesktopApp& app, const std::vector<std::filesystem::path>& files);
        [[nodiscard]] static std::vector<std::string>                tokenize(std::string_view input);
        [[nodiscard]] static std::optional<std::vector<std::string>> tokenizeStrict(std::string_view input);
        [[nodiscard]] static bool                                    usesShellSyntax(std::string_view command);
        [[nodiscard]] static std::string                             commandScript(std::string_view command);
    };

} // namespace loaf
