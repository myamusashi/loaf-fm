#pragma once

#include "../file/Entry.hpp"
#include "../file/Sorter.hpp"

#include "qlist.h"
#include "qvariant.h"

#include <vector>

namespace loaf {

    struct SListGroupSpan {
        int start = 0;
        int count = 0;
    };

    class CBandHitTester {
      public:
        static void                     computeListGroupSpans(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx,
                                                              std::vector<SListGroupSpan>& outSpans);
        [[nodiscard]] static QList<int> gridBandHits(int count, double x, double y, double w, double h, double cellW, double cellH, int cols);
        [[nodiscard]] static QList<int> listBandHits(int count, bool grouped, const std::vector<SListGroupSpan>& spans, double y, double h, double rowH, double spacing,
                                                     double sectionHeaderH, double originY, const QVariantMap& materializedYs);
    };

} // namespace loaf
