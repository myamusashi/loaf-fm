#include "SidebarPreferences.hpp"

#include "../../core/SettingsStore.hpp"

#include "qdatetime.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

namespace loaf {

    namespace {

        QString readSetting(std::string_view key) {
            const auto value = CSettingsStore::get(key);
            return value ? QString::fromStdString(*value) : QString{};
        }

        QString mapToJson(const QVariantMap& map) {
            return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
        }

        QString listToJson(const QVariantList& list) {
            return QString::fromUtf8(QJsonDocument(QJsonArray::fromVariantList(list)).toJson(QJsonDocument::Compact));
        }

        QVariantMap parseMap(const QString& raw) {
            const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
            return doc.isObject() ? doc.object().toVariantMap() : QVariantMap{};
        }

        QVariantList parseList(const QString& raw) {
            const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
            return doc.isArray() ? doc.array().toVariantList() : QVariantList{};
        }

    } // namespace

    CSidebarPreferences::CSidebarPreferences(QObject* parent) : QObject(parent) {}

    void CSidebarPreferences::persistSetting(std::string_view key, const QString& value) const {
        if (!mLoaded)
            return;
        CSettingsStore::set(key, value.toStdString());
    }

    void CSidebarPreferences::setShowInternalDrives(bool show) {
        if (mShowInternalDrives == show)
            return;
        mShowInternalDrives = show;
        persistSetting("sidebarShowInternalDrives", show ? QStringLiteral("true") : QStringLiteral("false"));
        emit showInternalDrivesChanged();
    }

    void CSidebarPreferences::setHiddenDrives(const QVariantMap& hiddenDrives) {
        if (mHiddenDrives == hiddenDrives)
            return;
        mHiddenDrives = hiddenDrives;
        persistSetting("sidebarHiddenDrives", mapToJson(mHiddenDrives));
        emit hiddenDrivesChanged();
    }

    void CSidebarPreferences::setSidebarTab(const QString& tab) {
        if (mSidebarTab == tab)
            return;
        mSidebarTab = tab;
        persistSetting("sidebarTab", mSidebarTab);
        emit sidebarTabChanged();
    }

    void CSidebarPreferences::setCollapsedSections(const QVariantMap& sections) {
        if (mCollapsedSections == sections)
            return;
        mCollapsedSections = sections;
        persistSetting("sidebarCollapsedSections", mapToJson(mCollapsedSections));
        emit collapsedSectionsChanged();
    }

    void CSidebarPreferences::setCustomTabs(const QVariantList& tabs) {
        if (mCustomTabs == tabs)
            return;
        mCustomTabs = tabs;
        persistSetting("sidebarCustomTabs", listToJson(mCustomTabs));
        emit customTabsChanged();
    }

    void CSidebarPreferences::load() {
        mLoaded = false;

        const QString showInternal = readSetting("sidebarShowInternalDrives");
        if (!showInternal.isEmpty())
            mShowInternalDrives = (showInternal == QLatin1StringView("true"));
        else
            mShowInternalDrives = true;

        const QString hiddenRaw = readSetting("sidebarHiddenDrives");
        mHiddenDrives           = hiddenRaw.isEmpty() ? QVariantMap{} : parseMap(hiddenRaw);

        const QString tabRaw = readSetting("sidebarTab");
        mSidebarTab          = tabRaw.isEmpty() ? QStringLiteral("all") : tabRaw;

        const QString collapsedRaw = readSetting("sidebarCollapsedSections");
        mCollapsedSections         = collapsedRaw.isEmpty() ? QVariantMap{} : parseMap(collapsedRaw);

        const QString customRaw = readSetting("sidebarCustomTabs");
        mCustomTabs             = customRaw.isEmpty() ? QVariantList{} : parseList(customRaw);

        mLoaded = true;
        emit showInternalDrivesChanged();
        emit hiddenDrivesChanged();
        emit sidebarTabChanged();
        emit collapsedSectionsChanged();
        emit customTabsChanged();
        emit loadedChanged();
    }

    bool CSidebarPreferences::isDriveHidden(const QString& deviceId) const {
        if (deviceId.isEmpty())
            return false;
        return mHiddenDrives.value(deviceId).toBool();
    }

    void CSidebarPreferences::setDriveHidden(const QString& deviceId, bool hidden) {
        if (deviceId.isEmpty())
            return;
        QVariantMap copy = mHiddenDrives;
        if (hidden)
            copy.insert(deviceId, true);
        else
            copy.remove(deviceId);
        setHiddenDrives(copy);
    }

    bool CSidebarPreferences::isSectionCollapsed(const QString& sectionKey) const {
        if (sectionKey.isEmpty())
            return false;
        return mCollapsedSections.value(sectionKey).toBool();
    }

    void CSidebarPreferences::toggleSectionCollapsed(const QString& sectionKey) {
        if (sectionKey.isEmpty())
            return;
        QVariantMap copy = mCollapsedSections;
        copy.insert(sectionKey, !copy.value(sectionKey).toBool());
        setCollapsedSections(copy);
    }

    void CSidebarPreferences::setSectionCollapsed(const QString& sectionKey, bool collapsed) {
        if (sectionKey.isEmpty())
            return;
        QVariantMap copy = mCollapsedSections;
        if (collapsed)
            copy.insert(sectionKey, true);
        else
            copy.remove(sectionKey);
        setCollapsedSections(copy);
    }

    QString CSidebarPreferences::addCustomTab(const QString& name, const QString& icon) {
        const QString trimmed = name.trimmed();
        if (trimmed.isEmpty())
            return {};
        const QString id   = QStringLiteral("tab_%1").arg(QDateTime::currentMSecsSinceEpoch());
        QVariantList  copy = mCustomTabs;
        copy.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), trimmed},
            {QStringLiteral("icon"), icon.isEmpty() ? QStringLiteral("folder-simple") : icon},
            {QStringLiteral("items"), QVariantList{}},
        });
        setCustomTabs(copy);
        return id;
    }

    void CSidebarPreferences::removeCustomTab(const QString& tabId) {
        if (tabId.isEmpty())
            return;
        QVariantList filtered;
        filtered.reserve(mCustomTabs.size());
        for (const QVariant& item : mCustomTabs) {
            const QVariantMap map = item.toMap();
            if (!map.isEmpty() && map.value(QStringLiteral("id")).toString() != tabId)
                filtered.append(item);
        }
        setCustomTabs(filtered);
    }

    void CSidebarPreferences::renameCustomTab(const QString& tabId, const QString& newName) {
        const QString trimmed = newName.trimmed();
        if (tabId.isEmpty() || trimmed.isEmpty())
            return;
        QVariantList updated;
        updated.reserve(mCustomTabs.size());
        for (const QVariant& item : mCustomTabs) {
            QVariantMap map = item.toMap();
            if (map.value(QStringLiteral("id")).toString() == tabId)
                map.insert(QStringLiteral("name"), trimmed);
            updated.append(map);
        }
        setCustomTabs(updated);
    }

    void CSidebarPreferences::addCustomTabItem(const QString& tabId, const QVariantMap& item) {
        const QString path = item.value(QStringLiteral("path")).toString();
        if (tabId.isEmpty() || path.isEmpty())
            return;
        QVariantList updated;
        updated.reserve(mCustomTabs.size());
        for (const QVariant& tabVar : mCustomTabs) {
            QVariantMap tab = tabVar.toMap();
            if (tab.value(QStringLiteral("id")).toString() == tabId) {
                QVariantList items  = tab.value(QStringLiteral("items")).toList();
                bool         exists = false;
                for (const QVariant& existing : items) {
                    if (existing.toMap().value(QStringLiteral("path")).toString() == path) {
                        exists = true;
                        break;
                    }
                }
                if (!exists) {
                    const qsizetype slash       = path.lastIndexOf(QLatin1Char('/'));
                    const QString   defaultName = (slash >= 0 && slash + 1 < path.size()) ? path.mid(slash + 1) : path;
                    const QString   customId    = item.value(QStringLiteral("id")).toString();
                    const QString   customName  = item.value(QStringLiteral("name")).toString();
                    const QString   customIcon  = item.value(QStringLiteral("icon")).toString();
                    items.append(QVariantMap{
                        {QStringLiteral("id"), customId.isEmpty() ? QStringLiteral("item_%1_%2").arg(QDateTime::currentMSecsSinceEpoch()).arg(items.size()) : customId},
                        {QStringLiteral("name"), customName.isEmpty() ? defaultName : customName},
                        {QStringLiteral("path"), path},
                        {QStringLiteral("icon"), customIcon.isEmpty() ? QStringLiteral("folder") : customIcon},
                    });
                    tab.insert(QStringLiteral("items"), items);
                }
            }
            updated.append(tab);
        }
        setCustomTabs(updated);
    }

    void CSidebarPreferences::removeCustomTabItem(const QString& tabId, const QString& itemId) {
        if (tabId.isEmpty() || itemId.isEmpty())
            return;
        QVariantList updated;
        updated.reserve(mCustomTabs.size());
        for (const QVariant& tabVar : mCustomTabs) {
            QVariantMap tab = tabVar.toMap();
            if (tab.value(QStringLiteral("id")).toString() == tabId) {
                QVariantList       filtered;
                const QVariantList items = tab.value(QStringLiteral("items")).toList();
                filtered.reserve(items.size());
                for (const QVariant& entryVar : items) {
                    const QVariantMap entry = entryVar.toMap();
                    if (!entry.isEmpty() && entry.value(QStringLiteral("id")).toString() != itemId && entry.value(QStringLiteral("path")).toString() != itemId)
                        filtered.append(entryVar);
                }
                tab.insert(QStringLiteral("items"), filtered);
            }
            updated.append(tab);
        }
        setCustomTabs(updated);
    }

} // namespace loaf
