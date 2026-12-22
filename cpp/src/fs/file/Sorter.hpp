#pragma once

#include "DateBucketing.hpp"
#include "Entry.hpp"

#include <compare>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace loaf {

    class CFileSorter {
      public:
        [[nodiscard]] static std::strong_ordering naturalCmp(std::string_view a, std::string_view b);
        [[nodiscard]] static std::int64_t         daysFromCivil(std::int32_t y, std::uint32_t m, std::uint32_t d);
        [[nodiscard]] static SDateBucketKey       dateBucketKey(std::int64_t ts, const SDateGroupContext& ctx);
        [[nodiscard]] static std::string          dateGroupLabel(std::int64_t ts, const SDateGroupContext& ctx);
        [[nodiscard]] static SDateGroupInfo       dateGroupInfo(std::int64_t ts, std::int64_t nowTs = 0);
        [[nodiscard]] static std::strong_ordering compareDateGroupKeys(SDateBucketKey a, SDateBucketKey b, bool ascending);

        [[nodiscard]] static std::string          nameGroupLabel(std::string_view name);
        [[nodiscard]] static std::string          sizeGroupLabel(const SFileEntry& entry);
        [[nodiscard]] static std::string          typeGroupLabel(std::string_view category, bool isDir);
        [[nodiscard]] static std::string          groupLabel(const SFileEntry& entry, std::string_view groupBy, const SDateGroupContext& ctx);

        [[nodiscard]] static std::strong_ordering compare(const SFileEntry& a, const SFileEntry& b, const SSortSpec& spec);
        [[nodiscard]] static std::strong_ordering compareWithCtx(const SFileEntry& a, const SFileEntry& b, const SSortSpec& spec, const SDateGroupContext& ctx);

        static void                               sort(std::span<SFileEntry> entries, const SSortSpec& spec);
        static void                               sortWithCtx(std::span<SFileEntry> entries, const SSortSpec& spec, const SDateGroupContext& ctx);
        static void                               sortShared(std::span<EntryPtr> entries, const SSortSpec& spec, const SDateGroupContext& ctx);
    };

} // namespace loaf
