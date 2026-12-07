#pragma once

#include "file/FileEntry.hpp"
#include "file/FileSorter.hpp"

#include "qabstractitemmodel.h"
#include "qlist.h"
#include "qstring.h"
#include "qvariant.h"

#include <vector>

namespace loaf {

    // Virtualized visual-row projection for grouped grid view. Owned by CFilePaneModel.
    class CGroupedRowsModel : public QAbstractListModel {
        Q_OBJECT
        Q_PROPERTY(int count READ rowCount NOTIFY layoutUpdated)
        Q_PROPERTY(int revision READ revision NOTIFY layoutUpdated)

      public:
        enum ERole : int {
            IsHeaderRole   = Qt::UserRole,
            TitleRole      = Qt::UserRole + 1,
            GroupIndexRole = Qt::UserRole + 2,
            StartIndexRole = Qt::UserRole + 3,
            CountRole      = Qt::UserRole + 4,
            YRole          = Qt::UserRole + 5,
            HeightRole     = Qt::UserRole + 6,
        };

        struct SVisualRow {
            bool    isHeader = false;
            QString title;
            int     groupIndex = 0;
            int     startIndex = 0;
            int     count      = 0;
            double  y          = 0.0;
            double  height     = 0.0;

            bool    operator==(const SVisualRow&) const = default;
        };

        struct SGroupSpan {
            QString title;
            int     start          = 0;
            int     count          = 0;
            int     firstVisualRow = 0;
            int     visualRowCount = 0;
            double  topY           = 0.0;

            bool    operator==(const SGroupSpan&) const = default;
        };

        explicit CGroupedRowsModel(QObject* parent = nullptr);

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] int revision() const {
            return mRevision;
        }
        [[nodiscard]] QVariant               data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        void rebuild(const std::vector<EntryPtr>& visibleRows, const SSortSpec& sortSpec, const SDateGroupContext& dateCtx, int cols, double cellH, double sectionHeaderH);
        void clear();

        Q_INVOKABLE QVariantMap mapFile(int fileIndex) const;
        Q_INVOKABLE QVariantMap rowInfo(int visualRow) const;
        Q_INVOKABLE QList<int> visibleFileIndices(double contentY, double viewportH, double cellH) const;
        Q_INVOKABLE QList<int>                       filesInRect(double x, double y, double w, double h, double cellW, double cellH) const;
        Q_INVOKABLE int                              moveFile(int currentFile, int dx, int dy, int cols) const;
        [[nodiscard]] QList<int>                     rectFiles(int fromRow, int toRow, int cols) const;
        Q_INVOKABLE double                           groupTop(int groupIndex) const;
        [[nodiscard]] const std::vector<SVisualRow>& rows() const noexcept {
            return mRows;
        }

      signals:
        void layoutUpdated();

      private:
        [[nodiscard]] int       groupIndexForFile(int fileIndex) const;

        std::vector<SVisualRow> mRows;
        std::vector<SGroupSpan> mGroups;
        int                     mCols     = 1;
        int                     mRevision = 0;
    };

} // namespace loaf
