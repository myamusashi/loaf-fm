#pragma once

#include "../core/error.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SDesktopApp {
        std::string              id;
        std::string              name;
        std::string              exec;
        std::string              icon;
        std::vector<std::string> mimes;
        bool                     terminal  = false;
        bool                     noDisplay = false;
        std::filesystem::path    path;
    };

    class CDesktopAppRegistry {
      public:
        [[nodiscard]] static std::vector<std::filesystem::path>              appDirs();
        [[nodiscard]] static std::optional<SDesktopApp>                      parseDesktopFile(const std::filesystem::path& path, std::string_view id);
        [[nodiscard]] static std::vector<SDesktopApp>                        allApps();
        [[nodiscard]] static std::shared_ptr<const std::vector<SDesktopApp>> allAppsShared();
        static void                                                          invalidateApps();
        [[nodiscard]] static std::optional<SDesktopApp>                      findApp(std::string_view id);
        [[nodiscard]] static bool                                            mimeCovers(std::string_view declared, std::string_view mime);
        [[nodiscard]] static std::optional<SDesktopApp>                      defaultFor(std::string_view mime);
        [[nodiscard]] static std::optional<SDesktopApp>                      defaultForIn(const std::vector<SDesktopApp>& apps, std::string_view mime);
        [[nodiscard]] static std::vector<SDesktopApp>                        appsForMime(std::string_view mime);
        [[nodiscard]] static TResult<void>                                   setDefaultApp(std::string_view mime, std::string_view id);
        [[nodiscard]] static std::optional<std::string>                      userDefaultApp(std::string_view mime);
        [[nodiscard]] static TResult<void>                                   clearDefaultApp(std::string_view mime);
        [[nodiscard]] static std::string                                     clearDefaultIn(std::string_view existing, std::string_view mime);
        [[nodiscard]] static std::string                                     setDefaultIn(std::string_view existing, std::string_view mime, std::string_view desktop);
    };

} // namespace loaf
