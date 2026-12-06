#pragma once

#include "../core/error.hpp"
#include "desktop_app_registry.hpp"

#include <filesystem>
#include <vector>

namespace loaf {

    class CDesktopIntegration {
      public:
        [[nodiscard]] static TResult<void> launchApp(const SDesktopApp& app, const std::vector<std::filesystem::path>& files);
    };

} // namespace loaf
