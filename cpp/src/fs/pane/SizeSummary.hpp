#pragma once

#include "../../utils/GuiDispatcher.hpp"
#include "../file/Entry.hpp"
#include "Selection.hpp"

#include "qstring.h"
#include "qstringlist.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace loaf {

    struct SSizeSummaryResult {
        QString text;
        QString state;
    };

    class CPaneSizeSummary {
      public:
        CPaneSizeSummary();

        void                                    cancel();

        [[nodiscard]] static SSizeSummaryResult directorySummary(const std::vector<EntryPtr>& visibleRows);
        [[nodiscard]] static SSizeSummaryResult selectionSummary(const CPaneSelection& selection, const std::vector<EntryPtr>& visibleRows);

        void                                    computeForPaths(const QStringList& paths, const std::vector<EntryPtr>& visibleRows, const CGuiDispatcher& dispatcher,
                                                                std::function<void(SSizeSummaryResult)> onResult);

      private:
        std::shared_ptr<std::atomic<std::uint64_t>> mGeneration;
    };

} // namespace loaf
