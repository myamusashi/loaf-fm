#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    // Persistent sidebar customization preferences (hidden drives, collapsed sections, custom tabs).
    // Ownership: QML-parented when instantiated inside Theme, or C++-parented in tests.
    class CSidebarPreferences : public QObject {
        Q_OBJECT

        Q_PROPERTY(bool showInternalDrives READ showInternalDrives WRITE setShowInternalDrives NOTIFY showInternalDrivesChanged)
        Q_PROPERTY(QVariantMap hiddenDrives READ hiddenDrives WRITE setHiddenDrives NOTIFY hiddenDrivesChanged)
        Q_PROPERTY(QString sidebarTab READ sidebarTab WRITE setSidebarTab NOTIFY sidebarTabChanged)
        Q_PROPERTY(QVariantMap collapsedSections READ collapsedSections WRITE setCollapsedSections NOTIFY collapsedSectionsChanged)
        Q_PROPERTY(QVariantList customTabs READ customTabs WRITE setCustomTabs NOTIFY customTabsChanged)
        Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)

      public:
        explicit CSidebarPreferences(QObject* parent = nullptr);

        [[nodiscard]] bool showInternalDrives() const {
            return mShowInternalDrives;
        }
        void                      setShowInternalDrives(bool show);

        [[nodiscard]] QVariantMap hiddenDrives() const {
            return mHiddenDrives;
        }
        void                  setHiddenDrives(const QVariantMap& hiddenDrives);

        [[nodiscard]] QString sidebarTab() const {
            return mSidebarTab;
        }
        void                      setSidebarTab(const QString& tab);

        [[nodiscard]] QVariantMap collapsedSections() const {
            return mCollapsedSections;
        }
        void                       setCollapsedSections(const QVariantMap& sections);

        [[nodiscard]] QVariantList customTabs() const {
            return mCustomTabs;
        }
        void               setCustomTabs(const QVariantList& tabs);

        [[nodiscard]] bool loaded() const {
            return mLoaded;
        }

        Q_INVOKABLE void               load();
        [[nodiscard]] Q_INVOKABLE bool isDriveHidden(const QString& deviceId) const;
        Q_INVOKABLE void               setDriveHidden(const QString& deviceId, bool hidden);
        [[nodiscard]] Q_INVOKABLE bool isSectionCollapsed(const QString& sectionKey) const;
        Q_INVOKABLE void               toggleSectionCollapsed(const QString& sectionKey);
        Q_INVOKABLE void               setSectionCollapsed(const QString& sectionKey, bool collapsed);
        Q_INVOKABLE QString            addCustomTab(const QString& name, const QString& icon = QStringLiteral("folder-simple"));
        Q_INVOKABLE void               removeCustomTab(const QString& tabId);
        Q_INVOKABLE void               renameCustomTab(const QString& tabId, const QString& newName);
        Q_INVOKABLE void               addCustomTabItem(const QString& tabId, const QVariantMap& item);
        Q_INVOKABLE void               removeCustomTabItem(const QString& tabId, const QString& itemId);

      Q_SIGNALS:
        void showInternalDrivesChanged();
        void hiddenDrivesChanged();
        void sidebarTabChanged();
        void collapsedSectionsChanged();
        void customTabsChanged();
        void loadedChanged();

      private:
        void         persistSetting(std::string_view key, const QString& value) const;

        bool         mShowInternalDrives = true;
        QVariantMap  mHiddenDrives;
        QString      mSidebarTab = QStringLiteral("all");
        QVariantMap  mCollapsedSections;
        QVariantList mCustomTabs;
        bool         mLoaded = false;
    };

} // namespace loaf
