#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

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

    class CQuickLookProvider {
      public:
        static constexpr std::uint64_t        kPreviewBytes = 256 * 1024;

        [[nodiscard]] static std::string_view previewLanguage(std::string_view ext);
        [[nodiscard]] static SReadHeadResult  readHead(const std::filesystem::path& path);
        [[nodiscard]] static SQuickLook       quickLook(const std::filesystem::path& path);
    };

} // namespace loaf
