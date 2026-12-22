#pragma once

#include "../DirectoryScanner.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SArchiveListEntry {
        std::string   path;
        bool          isDir = false;
        std::uint64_t size  = 0;
        std::string   modified;
    };

    [[nodiscard]] std::vector<SFileEntry>        archiveChildren(const std::filesystem::path& archiveFile, std::string_view innerDir, std::span<const SArchiveListEntry> entries);
    [[nodiscard]] std::vector<SArchiveListEntry> withImpliedArchiveDirs(std::vector<SArchiveListEntry> entries);
    [[nodiscard]] std::vector<SArchiveListEntry> parse7zArchiveListing(std::string_view output);
    [[nodiscard]] std::vector<SArchiveListEntry> parseTarArchiveListing(std::string_view output);

} // namespace loaf
