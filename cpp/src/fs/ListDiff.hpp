#pragma once

#include "file/FileEntry.hpp"

#include <cstddef>
#include <span>
#include <variant>
#include <vector>

namespace loaf {

    template <typename T>
    struct SChangeRemove {
        std::size_t at    = 0;
        std::size_t count = 0;

        bool        operator==(const SChangeRemove&) const = default;
    };

    template <typename T>
    struct SChangeInsert {
        std::size_t    at = 0;
        std::vector<T> items;

        bool           operator==(const SChangeInsert&) const = default;
    };

    template <typename T>
    struct SChangeUpdate {
        std::size_t at = 0;
        T           item;

        bool        operator==(const SChangeUpdate&) const = default;
    };

    template <typename T>
    using TListChange = std::variant<SChangeRemove<T>, SChangeInsert<T>, SChangeUpdate<T>>;

    class CListDiff {
      public:
        [[nodiscard]] static std::vector<TListChange<SFileEntry>> diff(std::span<const SFileEntry> oldList, std::span<const SFileEntry> newList);
        static void                                               apply(std::vector<SFileEntry>& list, std::span<const TListChange<SFileEntry>> changes);

        [[nodiscard]] static std::vector<TListChange<EntryPtr>>   diffShared(std::span<const EntryPtr> oldList, std::span<const EntryPtr> newList);
        static void                                               applyShared(std::vector<EntryPtr>& list, std::span<const TListChange<EntryPtr>> changes);
    };

} // namespace loaf
