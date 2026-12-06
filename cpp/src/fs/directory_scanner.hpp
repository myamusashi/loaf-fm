#pragma once

#include "../core/error.hpp"
#include "file_entry.hpp"
#include "list_diff.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace loaf {

    struct SDateGroupContext {
        std::int64_t                           nowTs     = 0;
        std::int32_t                           year      = 1970;
        std::int32_t                           mon       = 1;
        std::int32_t                           mday      = 1;
        std::int32_t                           isoWday   = 4;
        std::int64_t                           civilDays = 0;

        [[nodiscard]] static SDateGroupContext create(std::int64_t nowTs = 0);
        [[nodiscard]] static SDateGroupContext fromCivil(std::int32_t year, std::int32_t mon, std::int32_t mday, std::int32_t isoWday, std::int64_t nowTs);
    };

    struct SDateBucketKey {
        std::int64_t order     = std::numeric_limits<std::int64_t>::max();
        bool         isUnknown = true;

        bool         operator==(const SDateBucketKey&) const = default;
    };

    struct SDateGroupInfo {
        std::string  label;
        std::int64_t order = 0;
    };

    class CDirectoryScanner {
      public:
        [[nodiscard]] static std::string               extension(std::string_view name);
        [[nodiscard]] static bool                      isImageExt(std::string_view ext);
        [[nodiscard]] static bool                      isVideoExt(std::string_view ext);
        [[nodiscard]] static bool                      isAudioExt(std::string_view ext);
        [[nodiscard]] static SClassifyResult           classify(std::string_view name, bool isDir);

        [[nodiscard]] static std::optional<SFileEntry> entryFor(const std::filesystem::path& path, std::string_view name, const std::unordered_set<std::string>& hiddenNames);
        [[nodiscard]] static TResult<std::vector<SFileEntry>> scan(const std::filesystem::path& dir, std::function_ref<bool()> cancelled);
        [[nodiscard]] static std::vector<SFileEntry>          entriesForPaths(std::span<const std::filesystem::path> paths);

        [[nodiscard]] static std::strong_ordering             naturalCmp(std::string_view a, std::string_view b);
        [[nodiscard]] static std::int64_t                     daysFromCivil(std::int32_t y, std::uint32_t m, std::uint32_t d);
        [[nodiscard]] static SDateBucketKey                   dateBucketKey(std::int64_t ts, const SDateGroupContext& ctx);
        [[nodiscard]] static std::string                      dateGroupLabel(std::int64_t ts, const SDateGroupContext& ctx);
        [[nodiscard]] static SDateGroupInfo                   dateGroupInfo(std::int64_t ts, std::int64_t nowTs = 0);
        [[nodiscard]] static std::strong_ordering             compareDateGroupKeys(SDateBucketKey a, SDateBucketKey b, bool ascending);

        [[nodiscard]] static std::string                      nameGroupLabel(std::string_view name);
        [[nodiscard]] static std::string                      sizeGroupLabel(const SFileEntry& entry);
        [[nodiscard]] static std::string                      typeGroupLabel(std::string_view category, bool isDir);
        [[nodiscard]] static std::string                      groupLabel(const SFileEntry& entry, std::string_view groupBy, const SDateGroupContext& ctx);

        [[nodiscard]] static std::strong_ordering             compare(const SFileEntry& a, const SFileEntry& b, const SSortSpec& spec);
        [[nodiscard]] static std::strong_ordering             compareWithCtx(const SFileEntry& a, const SFileEntry& b, const SSortSpec& spec, const SDateGroupContext& ctx);

        static void                                           sort(std::span<SFileEntry> entries, const SSortSpec& spec);
        static void                                           sortWithCtx(std::span<SFileEntry> entries, const SSortSpec& spec, const SDateGroupContext& ctx);
        static void                                           sortShared(std::span<EntryPtr> entries, const SSortSpec& spec, const SDateGroupContext& ctx);

        [[nodiscard]] static std::string                      lowerFilter(std::string_view filter);
        [[nodiscard]] static bool                             visible(const SFileEntry& entry, bool showHidden, std::string_view filterLower);

        static void                                           disambiguate(std::span<SFileEntry> entries);
        static void                                           disambiguateShared(std::span<EntryPtr> entries);
    };

} // namespace loaf
