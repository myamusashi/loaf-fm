#pragma once

#include "../../core/Error.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    struct SPlace {
        std::string id;
        std::string name;
        std::string path;
        std::string icon;
        std::string systemIcon;
        std::string kind;

        bool        operator==(const SPlace&) const = default;
    };

    struct SMenuFile {
        std::string            name;
        std::string            path;
        std::vector<SMenuFile> children;
    };

    class CXdgUserDirs {
      public:
        [[nodiscard]] static std::vector<std::pair<std::string, std::filesystem::path>> parseUserDirs(std::string_view content, const std::filesystem::path& home);
        [[nodiscard]] static std::vector<std::pair<std::string, std::filesystem::path>> userDirs();
        [[nodiscard]] static std::optional<std::filesystem::path>                       userDir(std::string_view key);
        [[nodiscard]] static std::vector<SPlace>                                        defaultPlaces();

        [[nodiscard]] static std::vector<SMenuFile>                                     templates();
        [[nodiscard]] static std::vector<std::filesystem::path>                         scriptDirs();
        [[nodiscard]] static std::vector<SMenuFile>                                     scripts();
        [[nodiscard]] static TResult<void>                                              runScript(const std::filesystem::path& script, const std::filesystem::path& currentDir,
                                                                                                  const std::vector<std::filesystem::path>& selected);
    };

} // namespace loaf
