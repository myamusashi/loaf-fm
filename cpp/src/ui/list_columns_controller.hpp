#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

#include <vector>

namespace loaf {

    // Manages tabular list-view column catalog, widths, visibility, and persistence.
    // Ownership: QML-parented when instantiated in FilePane, or C++-parented in tests.
    class CListColumnsController : public QObject {
        Q_OBJECT

        Q_PROPERTY(QVariantMap columnWidths READ columnWidths NOTIFY columnsChanged)
        Q_PROPERTY(QStringList visibleColumnKeys READ visibleColumnKeys NOTIFY columnsChanged)
        Q_PROPERTY(QVariantList activeHeaderColumns READ activeHeaderColumns NOTIFY columnsChanged)
        Q_PROPERTY(QVariantList activeOptionalColumns READ activeOptionalColumns NOTIFY columnsChanged)
        Q_PROPERTY(QVariantList allOptionalColumns READ allOptionalColumns NOTIFY columnsChanged)
        Q_PROPERTY(QString extraColumnsJson READ extraColumnsJson NOTIFY columnsChanged)

      public:
        struct SColumnDef {
            QString key;
            QString label;
            QString category;
            int     defaultWidth = 120;
            bool    quick        = false;
            bool    defaultAsc   = true;
        };

        explicit CListColumnsController(QObject* parent = nullptr);

        [[nodiscard]] QVariantMap columnWidths() const {
            return mColumnWidths;
        }
        [[nodiscard]] QStringList visibleColumnKeys() const {
            return mVisibleColumnKeys;
        }
        [[nodiscard]] QVariantList             activeHeaderColumns() const;
        [[nodiscard]] QVariantList             activeOptionalColumns() const;
        [[nodiscard]] QVariantList             allOptionalColumns() const;
        [[nodiscard]] QString                  extraColumnsJson() const;

        Q_INVOKABLE void                       initialize(const QString& extraCatalogJson);
        [[nodiscard]] Q_INVOKABLE int          defaultColumnWidth(const QString& key) const;
        [[nodiscard]] Q_INVOKABLE int          colWidth(const QString& key) const;
        Q_INVOKABLE void                       setColWidth(const QString& key, double width, bool persist);
        Q_INVOKABLE void                       resetColWidth(const QString& key);
        Q_INVOKABLE void                       toggleColumn(const QString& key);
        Q_INVOKABLE void                       resetColumns();
        [[nodiscard]] Q_INVOKABLE QVariantMap  findColumnDef(const QString& key) const;
        [[nodiscard]] Q_INVOKABLE QVariantList filterColumns(const QString& category, const QString& query) const;
        [[nodiscard]] Q_INVOKABLE bool         isColumnVisible(const QString& key) const;

      signals:
        void columnsChanged();

      private:
        [[nodiscard]] const SColumnDef*  findDef(const QString& key) const;
        [[nodiscard]] static QVariantMap toVariantMap(const SColumnDef& def);
        void                             loadPersisted();
        void                             saveWidths() const;
        void                             saveVisibleColumns() const;

        std::vector<SColumnDef>          mCatalog;
        QVariantMap                      mColumnWidths;
        QStringList                      mVisibleColumnKeys;
    };

} // namespace loaf
