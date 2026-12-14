#pragma once

#include "../core/Error.hpp"

#include "qjsonobject.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

namespace loaf {

    struct SPathProbe {
        bool        exists = false;
        bool        isDir  = false;
        std::string parent;
    };

    class CFileInfoProvider {
      public:
        [[nodiscard]] static std::string                                                      modeString(std::uint32_t mode, bool isDir, bool isLink);
        [[nodiscard]] static std::optional<std::tuple<std::string, std::string, std::string>> mountOf(const std::filesystem::path& path);
        [[nodiscard]] static std::optional<std::tuple<std::string, std::string, std::string>> matchMountFromTable(std::string_view target, std::string_view mountsContent);
        [[nodiscard]] static SPathProbe                                                       probePath(const std::filesystem::path& path);
        [[nodiscard]] static QJsonObject                                                      itemInfo(const std::filesystem::path& path);
        [[nodiscard]] static TResult<void>                                                    setPermissions(const std::filesystem::path& path, std::uint32_t mode, bool recursive);
    };

} // namespace loaf
