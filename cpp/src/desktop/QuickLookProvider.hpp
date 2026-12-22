#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SQuickLookEntry {
        std::string name;
        std::string path;
        bool        isDir = false;
        std::string icon;
        std::string thumbId;
        std::string imageUrl;
    };

    struct SQuickLook {
        std::string                  name;
        std::string                  path;
        std::string                  kind = "none";
        std::string                  language;
        std::string                  text;
        bool                         truncated = false;
        std::string                  imageUrl;
        std::string                  mediaUrl;
        std::string                  thumbId;
        std::string                  sizeStr;
        std::int64_t                 modified = 0;
        std::string                  mime;
        std::string                  note;
        std::string                  title;
        std::string                  artist;
        std::string                  album;
        std::uint32_t                pageCount = 0;
        std::vector<SQuickLookEntry> entries;
    };

    struct SReadHeadResult {
        std::string text;
        bool        truncated   = false;
        bool        looksBinary = false;
    };

    class CQuickLookProvider {
      public:
        static constexpr std::uint64_t        kPreviewBytes     = 256 * 1024;
        static constexpr std::size_t          kMaxFolderEntries = 600;

        [[nodiscard]] static std::string_view previewLanguage(std::string_view ext);
        [[nodiscard]] static std::string_view previewLanguageName(std::string_view name, std::string_view ext);
        [[nodiscard]] static std::string_view guessKind(std::string_view path);
        [[nodiscard]] static SReadHeadResult  readHead(const std::filesystem::path& path);
        [[nodiscard]] static SQuickLook       quickLook(const std::filesystem::path& path);
        [[nodiscard]] static std::string      resolveNoteLink(const std::filesystem::path& sourcePath, std::string_view target);
    };

} // namespace loaf
