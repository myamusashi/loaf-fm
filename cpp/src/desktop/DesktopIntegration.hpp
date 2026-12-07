#pragma once

#include "../core/Error.hpp"
#include "DesktopAppRegistry.hpp"

#include <filesystem>
#include <vector>

namespace loaf {

    class CDesktopIntegration {
      public:
        [[nodiscard]] static TResult<void> launchApp(const SDesktopApp& app, const std::vector<std::filesystem::path>& files);
    };

} // namespace loaf
