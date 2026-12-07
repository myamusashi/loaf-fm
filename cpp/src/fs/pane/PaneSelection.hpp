#pragma once

#include "../../core/StringHash.hpp"
#include "../file/FileEntry.hpp"

#include "qlist.h"
#include "qstring.h"
#include "qstringlist.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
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
        using TPathSet = std::unordered_set<std::string, SStringHash, std::equal_to<>>;

        [[nodiscard]] int             count() const noexcept;
        [[nodiscard]] bool            empty() const noexcept;
        [[nodiscard]] int             revision() const noexcept;
        [[nodiscard]] const TPathSet& selectedPathsSet() const noexcept {
            return mSelectedPaths;
        }
        [[nodiscard]] bool                contains(std::string_view path) const;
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
        TPathSet mSelectedPaths;
        TPathSet mBandBasePaths;
        int      mRevision = 0;
    };

} // namespace loaf
