#include "BandHitTester.hpp"

#include "qstring.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace loaf {

    void CBandHitTester::computeListGroupSpans(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx,
                                               std::vector<SListGroupSpan>& outSpans) {
        outSpans.clear();
        if (sortSpec.groupBy == "none" || visibleRows.empty())
            return;

        std::string currentLabel;
        for (std::size_t i = 0; i < visibleRows.size(); ++i) {
            const std::string label = CFileSorter::groupLabel(*visibleRows[i], sortSpec.groupBy, dateCtx);
            if (outSpans.empty() || label != currentLabel) {
                currentLabel = label;
                outSpans.push_back(SListGroupSpan{static_cast<int>(i), 1});
            } else {
                ++outSpans.back().count;
            }
        }
    }

    QList<int> CBandHitTester::gridBandHits(int count, double x, double y, double w, double h, double cellW, double cellH, int cols) {
        QList<int> hits;
        if (count <= 0 || cellW <= 0.0 || cellH <= 0.0 || cols <= 0)
            return hits;
        const int r1 = std::max(0, static_cast<int>(std::floor(y / cellH)));
        const int r2 = static_cast<int>(std::floor((y + h) / cellH));
        const int c1 = std::max(0, static_cast<int>(std::floor(x / cellW)));
        const int c2 = std::min(cols - 1, static_cast<int>(std::floor((x + w) / cellW)));
        for (int r = r1; r <= r2; ++r) {
            for (int c = c1; c <= c2; ++c) {
                const int idx = r * cols + c;
                if (idx >= count)
                    break;
                const double l = static_cast<double>(c) * cellW + 4.0;
                const double t = static_cast<double>(r) * cellH + 4.0;
                if (x < l + cellW - 8.0 && x + w > l && y < t + cellH - 8.0 && y + h > t)
                    hits.append(idx);
            }
        }
        return hits;
    }

    QList<int> CBandHitTester::listBandHits(int count, bool grouped, const std::vector<SListGroupSpan>& spans, double y, double h, double rowH, double spacing,
                                            double sectionHeaderH, double originY, const QVariantMap& materializedYs) {
        QList<int> hits;
        if (count <= 0 || rowH <= 0.0)
            return hits;
        const double pitch = rowH + spacing;
        if (pitch <= 0.0)
            return hits;

        auto lookupItemY = [&materializedYs](int idx, double fallback) -> double {
            const auto it = materializedYs.constFind(QString::number(idx));
            return it != materializedYs.constEnd() ? it.value().toDouble() : fallback;
        };

        if (grouped) {
            for (std::size_t g = 0; g < spans.size(); ++g) {
                const SListGroupSpan& grp          = spans[g];
                const double          headerOffset = originY + static_cast<double>(g + 1) * sectionHeaderH;
                const int             minRow       = std::max(grp.start, static_cast<int>(std::floor((y - headerOffset) / pitch)));
                const int             maxRow       = std::min(grp.start + grp.count - 1, static_cast<int>(std::floor((y + h - headerOffset) / pitch)));
                for (int r = minRow; r <= maxRow; ++r) {
                    const double itemTop = lookupItemY(r, static_cast<double>(r) * pitch + headerOffset);
                    if (y + h > itemTop && y < itemTop + rowH)
                        hits.append(r);
                }
            }
            return hits;
        }

        const int r1 = std::max(0, static_cast<int>(std::floor((y - originY) / pitch)));
        const int r2 = std::min(count - 1, static_cast<int>(std::floor((y + h - originY) / pitch)));
        for (int r = r1; r <= r2; ++r) {
            const double itemTop = lookupItemY(r, originY + static_cast<double>(r) * pitch);
            if (y + h > itemTop && y < itemTop + rowH)
                hits.append(r);
        }
        return hits;
    }

} // namespace loaf
