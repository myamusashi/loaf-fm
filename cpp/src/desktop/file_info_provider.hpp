#pragma once

#include "../core/error.hpp"

#include "qjsonobject.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>

namespace loaf {

    struct SQuickLook {
        std::string  name;
        std::string  path;
        std::string  kind = "none";
        std::string  language;
        std::string  text;
        bool         truncated = false;
        std::string  imageUrl;
        std::string  thumbId;
        std::string  sizeStr;
        std::int64_t modified = 0;
        std::string  mime;
        std::string  note;
    };

    struct SReadHeadResult {
        std::string text;
        bool        truncated   = false;
        bool        looksBinary = false;
    };

    class CFileInfoProvider {
      public:
        static constexpr std::uint64_t                                                        kPreviewBytes = 256 * 1024;

        [[nodiscard]] static std::string_view                                                 previewLanguage(std::string_view ext);
        [[nodiscard]] static SReadHeadResult                                                  readHead(const std::filesystem::path& path);
        [[nodiscard]] static SQuickLook                                                       quickLook(const std::filesystem::path& path);
        [[nodiscard]] static std::string                                                      modeString(std::uint32_t mode, bool isDir, bool isLink);
        [[nodiscard]] static std::optional<std::tuple<std::string, std::string, std::string>> matchMountFromTable(std::string_view target, std::string_view mountsContent);
        [[nodiscard]] static QJsonObject                                                      itemInfo(const std::filesystem::path& path);
        [[nodiscard]] static TResult<void>                                                    setPermissions(const std::filesystem::path& path, std::uint32_t mode, bool recursive);
    };

} // namespace loaf
