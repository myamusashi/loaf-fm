#pragma once

#include "../file/FileEntry.hpp"
#include "PaneLocation.hpp"

#include "qstring.h"

#include <functional>
#include <vector>

namespace loaf {

    struct SPaneLoadResult {
        std::vector<EntryPtr> entries;
        QString               errorText;
    };

    class CPaneDataLoader {
      public:
        using TCancelPredicate = std::function<bool()>;
        using TLoadCallback    = std::move_only_function<void(SPaneLoadResult)>;
        using TSearchCallback  = std::move_only_function<void(std::vector<EntryPtr>)>;

        // Invokes onDone on the worker thread (unless cancelled before completion).
        static void startSearch(const SPaneLocation& loc, bool showHidden, TCancelPredicate cancelled, TSearchCallback onDone);

        // Loads Archive, MTP, Dir, Trash, Recent, or Starred locations and invokes onDone on the worker thread.
        static void startLoad(const SPaneLocation& loc, TCancelPredicate cancelled, TLoadCallback onDone);
    };

} // namespace loaf
