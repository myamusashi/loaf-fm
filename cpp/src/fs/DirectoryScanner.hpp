#pragma once

#include "../core/Error.hpp"
#include "file/Entry.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace loaf {

    class CDirectoryScanner {
      public:
        [[nodiscard]] static std::optional<SFileEntry> entryFor(const std::filesystem::path& path, std::string_view name, const std::unordered_set<std::string>& hiddenNames);
        [[nodiscard]] static TResult<std::vector<SFileEntry>> scan(const std::filesystem::path& dir, std::function_ref<bool()> cancelled);
        [[nodiscard]] static TResult<std::vector<EntryPtr>>   scanShared(const std::filesystem::path& dir, std::function_ref<bool()> cancelled);
        [[nodiscard]] static TResult<std::vector<EntryPtr>>   scanShared(const std::filesystem::path& dir, std::function_ref<bool()> cancelled,
                                                                         std::function_ref<void(SFileEntry&)> transform);
        [[nodiscard]] static std::vector<SFileEntry>          entriesForPaths(std::span<const std::filesystem::path> paths);

        static void                                           disambiguate(std::span<SFileEntry> entries);
        static void                                           disambiguateShared(std::span<EntryPtr> entries);
    };

} // namespace loaf
