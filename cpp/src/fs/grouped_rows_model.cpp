#include "grouped_rows_model.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>

namespace loaf {

    CGroupedRowsModel::CGroupedRowsModel(QObject* parent) : QAbstractListModel(parent) {}

    int CGroupedRowsModel::rowCount(const QModelIndex& parent) const {
        if (parent.isValid())
            return 0;
        return static_cast<int>(mRows.size());
    }

    QVariant CGroupedRowsModel::data(const QModelIndex& index, int role) const {
        if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= mRows.size())
            return {};
        const SVisualRow& r = mRows[static_cast<std::size_t>(index.row())];
        switch (role) {
            case IsHeaderRole: return r.isHeader;
            case TitleRole: return r.title;
            case GroupIndexRole: return r.groupIndex;
            case StartIndexRole: return r.startIndex;
            case CountRole: return r.count;
            case YRole: return r.y;
            case HeightRole: return r.height;
            default: return {};
        }
    }

    QHash<int, QByteArray> CGroupedRowsModel::roleNames() const {
        static const QHash<int, QByteArray> kRoles = {
            {IsHeaderRole, "isHeader"}, {TitleRole, "title"}, {GroupIndexRole, "groupIndex"}, {StartIndexRole, "startIndex"},
            {CountRole, "count"},       {YRole, "y"},         {HeightRole, "height"},
        };
        return kRoles;
    }

    void CGroupedRowsModel::clear() {
        if (mRows.empty() && mGroups.empty())
            return;
        beginResetModel();
        mRows.clear();
        mGroups.clear();
        ++mRevision;
        endResetModel();
        emit layoutUpdated();
    }

    void CGroupedRowsModel::rebuild(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx, int cols, double cellH,
                                    double sectionHeaderH) {
        const int safeCols = std::max(1, cols);
        mCols              = safeCols;
        if (sortSpec.groupBy == "none" || visibleRows.empty()) {
            clear();
            return;
        }

        std::vector<SGroupSpan> nextGroups;
        std::vector<SVisualRow> nextRows;
        double                  currentY = 0.0;

        auto                    flushGroup = [&](const std::string& title, int start, int count) {
            const int     gIdx           = static_cast<int>(nextGroups.size());
            const QString qTitle         = QString::fromStdString(title);
            const int     firstVisualRow = static_cast<int>(nextRows.size());
            nextRows.push_back(SVisualRow{true, qTitle, gIdx, start, 0, currentY, sectionHeaderH});
            currentY += sectionHeaderH;

            int cardRows = 0;
            for (int offset = 0; offset < count; offset += safeCols) {
                const int rowCountHere = std::min(safeCols, count - offset);
                nextRows.push_back(SVisualRow{false, {}, gIdx, start + offset, rowCountHere, currentY, cellH});
                currentY += cellH;
                ++cardRows;
            }
            nextGroups.push_back(SGroupSpan{qTitle, start, count, firstVisualRow, cardRows, nextRows[static_cast<std::size_t>(firstVisualRow)].y});
        };

        std::string curTitle;
        std::size_t curStart = 0;
        for (std::size_t i = 0; i < visibleRows.size(); ++i) {
            const std::string title = CFileSorter::groupLabel(*visibleRows[i], sortSpec.groupBy, dateCtx);
            if (i == 0) {
                curTitle = title;
                curStart = 0;
            } else if (title != curTitle) {
                flushGroup(curTitle, static_cast<int>(curStart), static_cast<int>(i - curStart));
                curTitle = title;
                curStart = i;
            }
        }
        flushGroup(curTitle, static_cast<int>(curStart), static_cast<int>(visibleRows.size() - curStart));

        if (nextRows == mRows && nextGroups == mGroups) {
            // Preserve existing visual delegates while still bumping revision so cards re-read reordered items.
            ++mRevision;
            emit layoutUpdated();
            return;
        }

        beginResetModel();
        mGroups = std::move(nextGroups);
        mRows   = std::move(nextRows);
        ++mRevision;
        endResetModel();
        emit layoutUpdated();
    }

    int CGroupedRowsModel::groupIndexForFile(int fileIndex) const {
        if (fileIndex < 0 || mGroups.empty())
            return -1;
        auto it = std::upper_bound(mGroups.begin(), mGroups.end(), fileIndex, [](int idx, const SGroupSpan& span) { return idx < span.start; });
        if (it == mGroups.begin())
            return -1;
        --it;
        if (fileIndex < it->start || fileIndex >= it->start + it->count)
            return -1;
        return static_cast<int>(std::distance(mGroups.begin(), it));
    }

    QVariantMap CGroupedRowsModel::mapFile(int fileIndex) const {
        const int gIdx = groupIndexForFile(fileIndex);
        if (gIdx < 0)
            return {{QStringLiteral("valid"), false}};
        const SGroupSpan& grp          = mGroups[static_cast<std::size_t>(gIdx)];
        const int         localIdx     = fileIndex - grp.start;
        const int         rowInGroup   = localIdx / mCols;
        const int         col          = localIdx % mCols;
        const int         visualRowIdx = grp.firstVisualRow + 1 + rowInGroup;
        if (visualRowIdx < 0 || static_cast<std::size_t>(visualRowIdx) >= mRows.size())
            return {{QStringLiteral("valid"), false}};
        const SVisualRow& vRow = mRows[static_cast<std::size_t>(visualRowIdx)];
        return {
            {QStringLiteral("valid"), true}, {QStringLiteral("visualRow"), visualRowIdx},     {QStringLiteral("groupIndex"), gIdx},  {QStringLiteral("col"), col},
            {QStringLiteral("y"), vRow.y},   {QStringLiteral("startIndex"), vRow.startIndex}, {QStringLiteral("count"), vRow.count},
        };
    }

    QVariantMap CGroupedRowsModel::rowInfo(int visualRow) const {
        if (visualRow < 0 || static_cast<std::size_t>(visualRow) >= mRows.size())
            return {{QStringLiteral("valid"), false}};
        const SVisualRow& r = mRows[static_cast<std::size_t>(visualRow)];
        return {
            {QStringLiteral("valid"), true},
            {QStringLiteral("isHeader"), r.isHeader},
            {QStringLiteral("title"), r.title},
            {QStringLiteral("groupIndex"), r.groupIndex},
            {QStringLiteral("startIndex"), r.startIndex},
            {QStringLiteral("count"), r.count},
            {QStringLiteral("y"), r.y},
            {QStringLiteral("height"), r.height},
        };
    }

    QList<int> CGroupedRowsModel::visibleFileIndices(double contentY, double viewportH, double cellH) const {
        QList<int> out;
        if (mRows.empty())
            return out;
        const double minY = contentY - cellH;
        const double maxY = contentY + viewportH + cellH;
        auto it = std::lower_bound(mRows.begin(), mRows.end(), minY, [cellH](const SVisualRow& r, double threshold) { return (r.y + std::max(r.height, cellH)) < threshold; });
        for (; it != mRows.end() && it->y <= maxY; ++it) {
            if (it->isHeader)
                continue;
            for (int c = 0; c < it->count; ++c)
                out.append(it->startIndex + c);
        }
        return out;
    }

    QList<int> CGroupedRowsModel::filesInRect(double x, double y, double w, double h, double cellW, double cellH) const {
        QList<int> out;
        if (mRows.empty() || cellW <= 0.0 || cellH <= 0.0)
            return out;
        auto it = std::lower_bound(mRows.begin(), mRows.end(), y, [cellH](const SVisualRow& r, double topY) { return (r.y + std::max(r.height, cellH)) <= topY; });
        for (; it != mRows.end() && it->y < y + h; ++it) {
            if (it->isHeader)
                continue;
            for (int c = 0; c < it->count; ++c) {
                const double cardX = static_cast<double>(c) * cellW + 4.0;
                const double cardY = it->y + 4.0;
                if (x < cardX + cellW - 8.0 && x + w > cardX && y < cardY + cellH - 8.0 && y + h > cardY)
                    out.append(it->startIndex + c);
            }
        }
        return out;
    }

    int CGroupedRowsModel::moveFile(int currentFile, int dx, int dy, int cols) const {
        const int safeCols = std::max(1, cols);
        const int gIdx     = groupIndexForFile(currentFile);
        if (gIdx < 0)
            return currentFile + (dy != 0 ? dy * safeCols : dx);
        if (dy == 0)
            return currentFile + dx;

        const SGroupSpan& grp            = mGroups[static_cast<std::size_t>(gIdx)];
        const int         localIdx       = currentFile - grp.start;
        const int         rowInGroup     = localIdx / safeCols;
        const int         col            = localIdx % safeCols;
        const int         numRowsInGroup = (grp.count + safeCols - 1) / safeCols;
        if (dy > 0) {
            if (rowInGroup + 1 < numRowsInGroup) {
                const int candidate = grp.start + (rowInGroup + 1) * safeCols + col;
                return std::min(candidate, grp.start + grp.count - 1);
            }
            if (static_cast<std::size_t>(gIdx + 1) < mGroups.size()) {
                const SGroupSpan& nextGrp = mGroups[static_cast<std::size_t>(gIdx + 1)];
                return nextGrp.start + std::min(col, nextGrp.count - 1);
            }
            return currentFile;
        }
        if (rowInGroup > 0)
            return grp.start + (rowInGroup - 1) * safeCols + col;
        if (gIdx > 0) {
            const SGroupSpan& prevGrp       = mGroups[static_cast<std::size_t>(gIdx - 1)];
            const int         lastRowInPrev = (prevGrp.count - 1) / safeCols;
            return prevGrp.start + std::min(prevGrp.count - 1, lastRowInPrev * safeCols + col);
        }
        return currentFile;
    }

    QList<int> CGroupedRowsModel::rectFiles(int fromRow, int toRow, int cols) const {
        QList<int> out;
        const int  safeCols = std::max(1, cols);
        const int  g1       = groupIndexForFile(fromRow);
        const int  g2       = groupIndexForFile(toRow);
        if (g1 >= 0 && g1 == g2) {
            const SGroupSpan& grp = mGroups[static_cast<std::size_t>(g1)];
            const int         r1  = (fromRow - grp.start) / safeCols;
            const int         r2  = (toRow - grp.start) / safeCols;
            const int         c1  = (fromRow - grp.start) % safeCols;
            const int         c2  = (toRow - grp.start) % safeCols;
            for (int r = std::min(r1, r2); r <= std::max(r1, r2); ++r) {
                for (int c = std::min(c1, c2); c <= std::max(c1, c2); ++c) {
                    const int idx = grp.start + r * safeCols + c;
                    if (idx < grp.start + grp.count)
                        out.append(idx);
                }
            }
            return out;
        }
        const int lo = std::min(fromRow, toRow);
        const int hi = std::max(fromRow, toRow);
        for (int i = lo; i <= hi; ++i)
            out.append(i);
        return out;
    }

    double CGroupedRowsModel::groupTop(int groupIndex) const {
        if (groupIndex < 0 || static_cast<std::size_t>(groupIndex) >= mGroups.size())
            return 0.0;
        return mGroups[static_cast<std::size_t>(groupIndex)].topY;
    }

} // namespace loaf
