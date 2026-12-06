#pragma once

#include "file_entry.hpp"

#include "qlist.h"
#include "qstring.h"
#include "qstringlist.h"

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace loaf {

    class CGroupedRowsModel;

    struct SShallowSizeSummary {
        std::uint64_t totalBytes   = 0;
        bool          hasDirectory = false;
        bool          hasRegular   = false;
    };

    class CPaneSelection {
      public:
        [[nodiscard]] int                 count() const noexcept;
        [[nodiscard]] bool                empty() const noexcept;
        [[nodiscard]] int                 revision() const noexcept;
        [[nodiscard]] bool                contains(const std::string& path) const;
        [[nodiscard]] bool                isSelected(const QString& path) const;
        [[nodiscard]] QStringList         selectedPaths(const std::vector<EntryPtr>& visibleRows) const;
        [[nodiscard]] SShallowSizeSummary computeShallowSize(const std::vector<EntryPtr>& visibleRows) const;

        bool                              clear();
        bool                              clearWithBand();
        void                              resetAll();
        bool                              selectSingle(const QString& path);
        bool                              toggle(const QString& path);
        void                              selectPaths(const QStringList& paths);
        void                              selectAll(const std::vector<EntryPtr>& visibleRows);
        void                              invert(const std::vector<EntryPtr>& visibleRows);
        void                              selectPattern(const QString& pattern, const std::vector<EntryPtr>& visibleRows);
        void                              selectRange(int a, int b, const std::vector<EntryPtr>& visibleRows);
        void selectGridRect(int fromRow, int toRow, int cols, bool grouped, const std::vector<EntryPtr>& visibleRows, const CGroupedRowsModel* groupedRowsModel);
        bool trim(const std::vector<EntryPtr>& visibleRows);
        void beginBand(bool additive);
        bool updateBandRows(const QList<int>& hitRows, const std::vector<EntryPtr>& visibleRows);
        void endBand();

      private:
        std::unordered_set<std::string> mSelectedPaths;
        std::unordered_set<std::string> mBandBasePaths;
        int                             mRevision = 0;
    };

} // namespace loaf
