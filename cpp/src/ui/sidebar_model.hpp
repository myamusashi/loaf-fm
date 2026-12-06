#pragma once

#include "qabstractitemmodel.h"
#include "qhash.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    // Incremental QAbstractListModel for Sidebar.qml combining places, custom tabs, drives, and network entries.
    // Ownership: QML-parented when instantiated inside Sidebar, or C++-parented in tests.
    class CSidebarModel : public QAbstractListModel {
        Q_OBJECT

        Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
        Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
        Q_PROPERTY(QVariantMap trashPlace READ trashPlace NOTIFY placesChanged)
        Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
        Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

      public:
        enum ERoles {
            EntryDataRole = Qt::UserRole + 1,
            IdRole,
            KindRole,
            NameRole,
            IconRole,
            SystemIconRole,
            PathRole,
            SectionKeyRole,
            IsCustomRole,
        };

        explicit CSidebarModel(QObject* parent = nullptr);

        [[nodiscard]] int                    rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant               data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        [[nodiscard]] QVariantList           places() const {
            return mPlaces;
        }
        [[nodiscard]] QVariantList drives() const {
            return mDrives;
        }
        [[nodiscard]] QVariantMap  trashPlace() const;
        [[nodiscard]] QVariantList entries() const {
            return mEntries;
        }

        Q_INVOKABLE void rebuild(const QString& placesJson, const QString& drivesJson, bool pickerMode, bool showInternalDrives, const QVariantMap& hiddenDrives,
                                 const QVariantMap& collapsedSections, const QVariantList& customTabs);
        [[nodiscard]] Q_INVOKABLE QVariantMap entryAt(int index) const;
        [[nodiscard]] Q_INVOKABLE int         indexOfId(const QString& entryId) const;

      Q_SIGNALS:
        void placesChanged();
        void drivesChanged();
        void entriesChanged();
        void countChanged();

      private:
        void                applyEntries(QVariantList nextEntries);
        void                rebuildIndexMap();

        QVariantList        mPlaces;
        QVariantList        mDrives;
        QVariantList        mEntries;
        QHash<QString, int> mIdToRow;
        QString             mLastPlacesJson;
        QString             mLastDrivesJson;
    };

} // namespace loaf
