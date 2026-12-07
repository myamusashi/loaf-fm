#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"
#include "qvariant.h"

namespace loaf {

    // State, JSON parsing, storage aggregation, and section-customization persistence for PCView.
    // Ownership: QML-parented when instantiated inside PCView, or C++-parented in tests.
    class CPcDashboardController : public QObject {
        Q_OBJECT

        Q_PROPERTY(QStringList sectionOrder READ sectionOrder NOTIFY customizationChanged)
        Q_PROPERTY(QVariantMap sectionConfig READ sectionConfig NOTIFY customizationChanged)
        Q_PROPERTY(QVariantList allDrives READ allDrives NOTIFY drivesChanged)
        Q_PROPERTY(QVariantList internalDrives READ internalDrives NOTIFY drivesChanged)
        Q_PROPERTY(QVariantList externalDrives READ externalDrives NOTIFY drivesChanged)
        Q_PROPERTY(double totalInternalBytes READ totalInternalBytes NOTIFY drivesChanged)
        Q_PROPERTY(double usedInternalBytes READ usedInternalBytes NOTIFY drivesChanged)
        Q_PROPERTY(double freeInternalBytes READ freeInternalBytes NOTIFY drivesChanged)
        Q_PROPERTY(double overallUsage READ overallUsage NOTIFY drivesChanged)
        Q_PROPERTY(QVariantList frequentDirs READ frequentDirs NOTIFY frequentDirsChanged)
        Q_PROPERTY(QVariantList discoveredServers READ discoveredServers NOTIFY discoveredServersChanged)
        Q_PROPERTY(QVariantList remoteItems READ remoteItems NOTIFY networkAndPlacesChanged)
        Q_PROPERTY(int connectedRemotes READ connectedRemotes NOTIFY networkAndPlacesChanged)
        Q_PROPERTY(QVariantList quickPlaces READ quickPlaces NOTIFY networkAndPlacesChanged)

      public:
        explicit CPcDashboardController(QObject* parent = nullptr);

        [[nodiscard]] QStringList sectionOrder() const {
            return mSectionOrder;
        }
        [[nodiscard]] QVariantMap sectionConfig() const {
            return mSectionConfig;
        }
        [[nodiscard]] QVariantList allDrives() const {
            return mAllDrives;
        }
        [[nodiscard]] QVariantList internalDrives() const {
            return mInternalDrives;
        }
        [[nodiscard]] QVariantList externalDrives() const {
            return mExternalDrives;
        }
        [[nodiscard]] double totalInternalBytes() const {
            return mTotalInternalBytes;
        }
        [[nodiscard]] double usedInternalBytes() const {
            return mUsedInternalBytes;
        }
        [[nodiscard]] double freeInternalBytes() const {
            return mFreeInternalBytes;
        }
        [[nodiscard]] double overallUsage() const {
            return mOverallUsage;
        }
        [[nodiscard]] QVariantList frequentDirs() const {
            return mFrequentDirs;
        }
        [[nodiscard]] QVariantList discoveredServers() const {
            return mDiscoveredServers;
        }
        [[nodiscard]] QVariantList remoteItems() const {
            return mRemoteItems;
        }
        [[nodiscard]] int connectedRemotes() const {
            return mConnectedRemotes;
        }
        [[nodiscard]] QVariantList quickPlaces() const {
            return mQuickPlaces;
        }

        Q_INVOKABLE void                  loadCustomization();
        Q_INVOKABLE void                  applyCustomizationJson(const QString& orderJson, const QString& configJson);
        Q_INVOKABLE void                  setSectionOrderList(const QStringList& order);
        Q_INVOKABLE void                  reorderSection(int fromIndex, int toIndex);
        Q_INVOKABLE void                  toggleSectionVisibility(const QString& sectionKey);
        Q_INVOKABLE void                  toggleSectionView(const QString& sectionKey);
        Q_INVOKABLE void                  setSectionView(const QString& sectionKey, const QString& view);
        [[nodiscard]] Q_INVOKABLE bool    isSectionVisible(const QString& sectionKey) const;
        [[nodiscard]] Q_INVOKABLE QString sectionView(const QString& sectionKey) const;

        Q_INVOKABLE void                  updateDrivesJson(const QString& json);
        Q_INVOKABLE void                  updateFrequentDirsJson(const QString& json);
        Q_INVOKABLE void                  updateDiscoveredServersJson(const QString& json);
        Q_INVOKABLE void                  updateNetworkAndPlacesJson(const QString& profilesJson, const QString& placesJson);
        [[nodiscard]] Q_INVOKABLE QString serverSubtitle(const QVariantMap& entry) const;

      Q_SIGNALS:
        void customizationChanged();
        void drivesChanged();
        void frequentDirsChanged();
        void discoveredServersChanged();
        void networkAndPlacesChanged();

      private:
        [[nodiscard]] static QStringList defaultSectionOrder();
        [[nodiscard]] static QVariantMap defaultSectionConfig();
        [[nodiscard]] static QStringList normalizeOrder(const QVariantList& saved);
        [[nodiscard]] static QVariantMap normalizeConfig(const QVariantMap& saved);
        void                             saveCustomization() const;

        QStringList                      mSectionOrder;
        QVariantMap                      mSectionConfig;
        QVariantList                     mAllDrives;
        QVariantList                     mInternalDrives;
        QVariantList                     mExternalDrives;
        double                           mTotalInternalBytes = 0.0;
        double                           mUsedInternalBytes  = 0.0;
        double                           mFreeInternalBytes  = 0.0;
        double                           mOverallUsage       = 0.0;
        QVariantList                     mFrequentDirs;
        QVariantList                     mDiscoveredServers;
        QVariantList                     mRemoteItems;
        int                              mConnectedRemotes = 0;
        QVariantList                     mQuickPlaces;
    };

} // namespace loaf
