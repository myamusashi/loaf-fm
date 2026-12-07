#include "PaneSelection.hpp"

#include "../file/FileFilter.hpp"
#include "../GroupedRowsModel.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace loaf {

    int CPaneSelection::count() const noexcept {
        return static_cast<int>(mSelectedPaths.size());
    }

    bool CPaneSelection::empty() const noexcept {
        return mSelectedPaths.empty();
    }

    int CPaneSelection::revision() const noexcept {
        return mRevision;
    }

    bool CPaneSelection::contains(std::string_view path) const {
        return !mSelectedPaths.empty() && mSelectedPaths.contains(path);
    }

    bool CPaneSelection::isSelected(const QString& path) const {
        if (mSelectedPaths.empty() || path.isEmpty())
            return false;
        const QByteArray utf8 = path.toUtf8();
        return mSelectedPaths.contains(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
    }

    QStringList CPaneSelection::selectedPaths(const std::vector<EntryPtr>& visibleRows) const {
        QStringList out;
        out.reserve(static_cast<qsizetype>(mSelectedPaths.size()));
        std::unordered_set<std::string_view> added;
        added.reserve(mSelectedPaths.size());
        for (const auto& entry : visibleRows) {
            if (mSelectedPaths.contains(entry->path)) {
                out.append(QString::fromStdString(entry->path));
                added.insert(entry->path);
            }
        }
        if (added.size() < mSelectedPaths.size()) {
            for (const std::string& p : mSelectedPaths) {
                if (!added.contains(p))
                    out.append(QString::fromStdString(p));
            }
        }
        return out;
    }

    SShallowSizeSummary CPaneSelection::computeShallowSize(const std::vector<EntryPtr>& visibleRows) const {
        SShallowSizeSummary summary;
        for (const auto& entry : visibleRows) {
            if (!mSelectedPaths.contains(entry->path))
                continue;
            if (entry->isDir) {
                summary.hasDirectory = true;
            } else if (!entry->isSymlink) {
                summary.totalBytes += entry->size;
                summary.hasRegular = true;
            }
        }
        return summary;
    }

    bool CPaneSelection::clear() {
        if (mSelectedPaths.empty())
            return false;
        mSelectedPaths.clear();
        ++mRevision;
        return true;
    }

    bool CPaneSelection::clearWithBand() {
        mBandBasePaths.clear();
        if (mSelectedPaths.empty())
            return false;
        mSelectedPaths.clear();
        ++mRevision;
        return true;
    }

    void CPaneSelection::resetAll() {
        mSelectedPaths.clear();
        mBandBasePaths.clear();
    }

    bool CPaneSelection::selectSingle(const QString& path) {
        const std::string p = path.toStdString();
        if (mSelectedPaths.size() == 1 && mSelectedPaths.contains(p))
            return false;
        mSelectedPaths.clear();
        if (!p.empty())
            mSelectedPaths.insert(p);
        ++mRevision;
        return true;
    }

    bool CPaneSelection::toggle(const QString& path) {
        const std::string p = path.toStdString();
        if (p.empty())
            return false;
        if (const auto it = mSelectedPaths.find(p); it != mSelectedPaths.end())
            mSelectedPaths.erase(it);
        else
            mSelectedPaths.insert(p);
        ++mRevision;
        return true;
    }

    void CPaneSelection::selectPaths(const QStringList& paths) {
        mSelectedPaths.clear();
        mSelectedPaths.reserve(static_cast<std::size_t>(paths.size()));
        for (const QString& p : paths) {
            if (!p.isEmpty())
                mSelectedPaths.insert(p.toStdString());
        }
        ++mRevision;
    }

    void CPaneSelection::selectAll(const std::vector<EntryPtr>& visibleRows) {
        mSelectedPaths.clear();
        mSelectedPaths.reserve(visibleRows.size());
        for (const auto& e : visibleRows)
            mSelectedPaths.insert(e->path);
        ++mRevision;
    }

    void CPaneSelection::invert(const std::vector<EntryPtr>& visibleRows) {
        TPathSet next;
        next.reserve(visibleRows.size());
        for (const auto& e : visibleRows) {
            if (!mSelectedPaths.contains(e->path))
                next.insert(e->path);
        }
        mSelectedPaths = std::move(next);
        ++mRevision;
    }

    void CPaneSelection::selectPattern(const QString& pattern, const std::vector<EntryPtr>& visibleRows) {
        const std::string patLower = CFileFilter::lowerFilter(pattern.toStdString());
        mSelectedPaths.clear();
        for (const auto& e : visibleRows) {
            if (CFileFilter::fnmatchGlob(patLower, e->nameLower))
                mSelectedPaths.insert(e->path);
        }
        ++mRevision;
    }

    void CPaneSelection::selectRange(int a, int b, const std::vector<EntryPtr>& visibleRows) {
        mSelectedPaths.clear();
        if (!visibleRows.empty()) {
            const int lo = std::max(0, std::min(a, b));
            const int hi = std::min(static_cast<int>(visibleRows.size()) - 1, std::max(a, b));
            mSelectedPaths.reserve(static_cast<std::size_t>(std::max(0, hi - lo + 1)));
            for (int i = lo; i <= hi; ++i)
                mSelectedPaths.insert(visibleRows[static_cast<std::size_t>(i)]->path);
        }
        ++mRevision;
    }

    void CPaneSelection::selectGridRect(int fromRow, int toRow, int cols, bool grouped, const std::vector<EntryPtr>& visibleRows, const CGroupedRowsModel* groupedRowsModel) {
        mSelectedPaths.clear();
        if (visibleRows.empty()) {
            ++mRevision;
            return;
        }
        const int safeCols = std::max(1, cols);
        if (grouped && groupedRowsModel != nullptr) {
            const QList<int> rows = groupedRowsModel->rectFiles(fromRow, toRow, safeCols);
            mSelectedPaths.reserve(static_cast<std::size_t>(rows.size()));
            for (const int idx : rows) {
                if (idx >= 0 && static_cast<std::size_t>(idx) < visibleRows.size())
                    mSelectedPaths.insert(visibleRows[static_cast<std::size_t>(idx)]->path);
            }
        } else {
            const int r1   = fromRow / safeCols;
            const int r2   = toRow / safeCols;
            const int c1   = fromRow % safeCols;
            const int c2   = toRow % safeCols;
            const int minR = std::min(r1, r2);
            const int maxR = std::max(r1, r2);
            const int minC = std::min(c1, c2);
            const int maxC = std::max(c1, c2);
            mSelectedPaths.reserve(static_cast<std::size_t>(maxR - minR + 1) * static_cast<std::size_t>(maxC - minC + 1));
            for (int r = minR; r <= maxR; ++r) {
                for (int c = minC; c <= maxC; ++c) {
                    const int idx = r * safeCols + c;
                    if (idx >= 0 && static_cast<std::size_t>(idx) < visibleRows.size())
                        mSelectedPaths.insert(visibleRows[static_cast<std::size_t>(idx)]->path);
                }
            }
        }
        ++mRevision;
    }

    bool CPaneSelection::trim(const std::vector<EntryPtr>& visibleRows) {
        if (mSelectedPaths.empty())
            return false;
        std::unordered_set<std::string_view> present;
        present.reserve(visibleRows.size());
        for (const auto& e : visibleRows)
            present.insert(e->path);
        const std::size_t before = mSelectedPaths.size();
        std::erase_if(mSelectedPaths, [&](const std::string& p) { return !present.contains(p); });
        if (mSelectedPaths.size() == before)
            return false;
        ++mRevision;
        return true;
    }

    void CPaneSelection::beginBand(bool additive) {
        if (additive)
            mBandBasePaths = mSelectedPaths;
        else
            mBandBasePaths.clear();
    }

    bool CPaneSelection::updateBandRows(const QList<int>& hitRows, const std::vector<EntryPtr>& visibleRows) {
        TPathSet next = mBandBasePaths;
        next.reserve(next.size() + static_cast<std::size_t>(hitRows.size()));
        for (const int row : hitRows) {
            if (row >= 0 && static_cast<std::size_t>(row) < visibleRows.size())
                next.insert(visibleRows[static_cast<std::size_t>(row)]->path);
        }
        if (next == mSelectedPaths)
            return false;
        mSelectedPaths = std::move(next);
        ++mRevision;
        return true;
    }

    void CPaneSelection::endBand() {
        mBandBasePaths.clear();
    }

} // namespace loaf
