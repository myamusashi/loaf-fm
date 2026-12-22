#include "Model.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"

namespace loaf {

    namespace {

        QVariantList parseJsonArray(const QString& json) {
            if (json.isEmpty())
                return {};
            const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
            return doc.isArray() ? doc.array().toVariantList() : QVariantList{};
        }

        bool isCollapsed(const QVariantMap& collapsedSections, const QString& key) {
            return !key.isEmpty() && collapsedSections.value(key).toBool();
        }

        bool isHidden(const QVariantMap& hiddenDrives, const QString& key) {
            return !key.isEmpty() && hiddenDrives.value(key).toBool();
        }

        QString entryIdOf(const QVariant& item) {
            return item.toMap().value(QStringLiteral("id")).toString();
        }

    } // namespace

    CSidebarModel::CSidebarModel(QObject* parent) : QAbstractListModel(parent) {}

    int CSidebarModel::rowCount(const QModelIndex& parent) const {
        if (parent.isValid())
            return 0;
        return static_cast<int>(mEntries.size());
    }

    QVariant CSidebarModel::data(const QModelIndex& index, int role) const {
        if (!index.isValid() || index.row() < 0 || index.row() >= mEntries.size())
            return {};
        const QVariantMap entry = mEntries.at(index.row()).toMap();
        switch (role) {
            case EntryDataRole: return entry;
            case IdRole: return entry.value(QStringLiteral("id"));
            case KindRole: return entry.value(QStringLiteral("kind"));
            case NameRole: return entry.value(QStringLiteral("name"));
            case IconRole: return entry.value(QStringLiteral("icon"));
            case SystemIconRole: return entry.value(QStringLiteral("system_icon"));
            case PathRole: return entry.value(QStringLiteral("path"));
            case SectionKeyRole: return entry.value(QStringLiteral("sectionKey"));
            case IsCustomRole: return entry.value(QStringLiteral("isCustom")).toBool();
            default: return {};
        }
    }

    QHash<int, QByteArray> CSidebarModel::roleNames() const {
        return {
            {EntryDataRole, "entryData"}, {IdRole, "entryId"},
            {KindRole, "kind"},           {NameRole, "name"},
            {IconRole, "icon"},           {SystemIconRole, "systemIcon"},
            {PathRole, "path"},           {SectionKeyRole, "sectionKey"},
            {IsCustomRole, "isCustom"},
        };
    }

    QVariantMap CSidebarModel::trashPlace() const {
        for (const QVariant& item : mPlaces) {
            const QVariantMap map = item.toMap();
            if (map.value(QStringLiteral("id")).toString() == QLatin1StringView("trash"))
                return map;
        }
        return QVariantMap{
            {QStringLiteral("id"), QStringLiteral("trash")},
            {QStringLiteral("kind"), QStringLiteral("trash")},
            {QStringLiteral("name"), tr("Trash")},
            {QStringLiteral("path"), QStringLiteral("trash:///")},
            {QStringLiteral("icon"), QStringLiteral("trash")},
            {QStringLiteral("system_icon"), QStringLiteral("user-trash-symbolic")},
        };
    }

    QVariantMap CSidebarModel::entryAt(int index) const {
        if (index < 0 || index >= mEntries.size())
            return {};
        return mEntries.at(index).toMap();
    }

    int CSidebarModel::indexOfId(const QString& entryId) const {
        return mIdToRow.value(entryId, -1);
    }

    void CSidebarModel::rebuildIndexMap() {
        mIdToRow.clear();
        mIdToRow.reserve(static_cast<qsizetype>(mEntries.size()));
        for (qsizetype i = 0; i < mEntries.size(); ++i)
            mIdToRow.insert(entryIdOf(mEntries.at(i)), static_cast<int>(i));
    }

    void CSidebarModel::applyEntries(QVariantList nextEntries) {
        const qsizetype oldSize = mEntries.size();
        const qsizetype newSize = nextEntries.size();

        qsizetype       prefix = 0;
        while (prefix < oldSize && prefix < newSize && entryIdOf(mEntries.at(prefix)) == entryIdOf(nextEntries.at(prefix)))
            ++prefix;

        qsizetype suffix = 0;
        while (suffix < (oldSize - prefix) && suffix < (newSize - prefix) && entryIdOf(mEntries.at(oldSize - 1 - suffix)) == entryIdOf(nextEntries.at(newSize - 1 - suffix)))
            ++suffix;

        const qsizetype oldMidEnd = oldSize - suffix;
        const qsizetype newMidEnd = newSize - suffix;

        bool            structureChanged = false;
        bool            anyChanged       = false;

        // Update matching prefix rows in place if their payload changed.
        for (qsizetype i = 0; i < prefix; ++i) {
            if (mEntries.at(i) != nextEntries.at(i)) {
                mEntries[i]           = nextEntries.at(i);
                const QModelIndex idx = index(static_cast<int>(i), 0);
                emit              dataChanged(idx, idx);
                anyChanged = true;
            }
        }

        // Replace middle slice using minimal remove/insert/update operations.
        const qsizetype oldMidCount = oldMidEnd - prefix;
        const qsizetype newMidCount = newMidEnd - prefix;
        if (oldMidCount > 0 || newMidCount > 0) {
            if (oldMidCount > 0) {
                beginRemoveRows(QModelIndex(), static_cast<int>(prefix), static_cast<int>(oldMidEnd - 1));
                mEntries.erase(mEntries.begin() + prefix, mEntries.begin() + oldMidEnd);
                endRemoveRows();
                structureChanged = true;
                anyChanged       = true;
            }
            if (newMidCount > 0) {
                beginInsertRows(QModelIndex(), static_cast<int>(prefix), static_cast<int>(prefix + newMidCount - 1));
                for (qsizetype k = 0; k < newMidCount; ++k)
                    mEntries.insert(prefix + k, nextEntries.at(prefix + k));
                endInsertRows();
                structureChanged = true;
                anyChanged       = true;
            }
        }

        // Update matching suffix rows in place if their payload changed.
        for (qsizetype s = 0; s < suffix; ++s) {
            const qsizetype rowIdx = newMidEnd + s;
            if (mEntries.at(rowIdx) != nextEntries.at(rowIdx)) {
                mEntries[rowIdx]      = nextEntries.at(rowIdx);
                const QModelIndex idx = index(static_cast<int>(rowIdx), 0);
                emit              dataChanged(idx, idx);
                anyChanged = true;
            }
        }

        if (structureChanged) {
            rebuildIndexMap();
            emit countChanged();
        }
        if (anyChanged)
            emit entriesChanged();
    }

    void CSidebarModel::rebuild(const QString& placesJson, const QString& drivesJson, bool pickerMode, bool showInternalDrives, const QVariantMap& hiddenDrives,
                                const QVariantMap& collapsedSections, const QVariantList& customTabs) {
        if (placesJson != mLastPlacesJson) {
            mLastPlacesJson = placesJson;
            mPlaces         = parseJsonArray(placesJson);
            emit placesChanged();
        }
        if (drivesJson != mLastDrivesJson) {
            mLastDrivesJson = drivesJson;
            mDrives         = parseJsonArray(drivesJson);
            emit drivesChanged();
        }

        QVariantList standardPlaces;
        QVariantList networkPlaces;
        for (const QVariant& item : mPlaces) {
            const QVariantMap place = item.toMap();
            if (place.value(QStringLiteral("id")).toString() == QLatin1StringView("trash"))
                continue;
            const QString kind = place.value(QStringLiteral("kind")).toString();
            if (pickerMode &&
                (kind == QLatin1StringView("pc") || kind == QLatin1StringView("recent") || kind == QLatin1StringView("starred") || kind == QLatin1StringView("smb-discovery")))
                continue;
            if (kind == QLatin1StringView("network") || kind == QLatin1StringView("smb") || kind == QLatin1StringView("smb-discovery"))
                networkPlaces.append(place);
            else
                standardPlaces.append(place);
        }

        QVariantList list;

        // Places section
        if (!pickerMode) {
            list.append(QVariantMap{
                {QStringLiteral("id"), QStringLiteral("section:places")},
                {QStringLiteral("kind"), QStringLiteral("section")},
                {QStringLiteral("sectionKey"), QStringLiteral("places")},
                {QStringLiteral("name"), tr("Places")},
                {QStringLiteral("title"), tr("Places")},
                {QStringLiteral("icon"), QStringLiteral("folder")},
            });
        }
        if (pickerMode || !isCollapsed(collapsedSections, QStringLiteral("places")))
            list.append(standardPlaces);

        // Custom sections
        if (!pickerMode && !customTabs.isEmpty()) {
            for (const QVariant& tabVar : customTabs) {
                const QVariantMap tab = tabVar.toMap();
                if (tab.isEmpty())
                    continue;
                const QString tabId   = tab.value(QStringLiteral("id")).toString();
                const QString tabName = tab.value(QStringLiteral("name")).toString();
                const QString tabIcon = tab.value(QStringLiteral("icon")).toString();
                list.append(QVariantMap{
                    {QStringLiteral("id"), QStringLiteral("section:custom:") + tabId},
                    {QStringLiteral("kind"), QStringLiteral("section")},
                    {QStringLiteral("sectionKey"), tabId},
                    {QStringLiteral("name"), tabName},
                    {QStringLiteral("title"), tabName},
                    {QStringLiteral("icon"), tabIcon.isEmpty() ? QStringLiteral("tag") : tabIcon},
                    {QStringLiteral("isCustom"), true},
                    {QStringLiteral("tabData"), tab},
                });
                if (!isCollapsed(collapsedSections, tabId)) {
                    const QVariantList items = tab.value(QStringLiteral("items")).toList();
                    for (const QVariant& itemVar : items) {
                        const QVariantMap itm      = itemVar.toMap();
                        const QString     itemId   = itm.value(QStringLiteral("id")).toString();
                        const QString     itemIcon = itm.value(QStringLiteral("icon")).toString();
                        list.append(QVariantMap{
                            {QStringLiteral("id"), QStringLiteral("custom_item:") + tabId + QLatin1Char(':') + itemId},
                            {QStringLiteral("kind"), QStringLiteral("custom_place")},
                            {QStringLiteral("name"), itm.value(QStringLiteral("name")).toString()},
                            {QStringLiteral("icon"), itemIcon.isEmpty() ? QStringLiteral("folder") : itemIcon},
                            {QStringLiteral("system_icon"), QStringLiteral("folder-symbolic")},
                            {QStringLiteral("path"), itm.value(QStringLiteral("path")).toString()},
                            {QStringLiteral("customTabId"), tabId},
                            {QStringLiteral("customItemId"), itemId},
                        });
                    }
                }
            }
        }

        // Drives section
        QVariantList availableDrives;
        for (const QVariant& driveVar : mDrives) {
            const QVariantMap drive        = driveVar.toMap();
            const QString     provider     = drive.value(QStringLiteral("provider")).toString();
            const bool        isVirtualMtp = provider == QLatin1StringView("mtp");
            const bool        isGvfsMtp    = provider == QLatin1StringView("gvfs-mtp");
            const bool        isAdb        = provider == QLatin1StringView("adb");
            const bool        isLoop       = provider == QLatin1StringView("loop");
            const bool        isPhone      = isVirtualMtp || isGvfsMtp || isAdb;
            const bool        external     = drive.value(QStringLiteral("is_external")).toBool();
            if (pickerMode && (isVirtualMtp || isAdb))
                continue;
            if (!showInternalDrives && !external && !isPhone && !isLoop)
                continue;
            const QString device  = drive.value(QStringLiteral("device")).toString();
            const QString name    = drive.value(QStringLiteral("name")).toString();
            const QString driveId = !device.isEmpty() ? device : name;
            if (isHidden(hiddenDrives, driveId))
                continue;

            const QString rawIcon  = drive.value(QStringLiteral("icon")).toString();
            const QString iconName = !rawIcon.isEmpty() ?
                rawIcon :
                (isAdb ? QStringLiteral("android-logo") :
                         (isPhone ? QStringLiteral("device-mobile") : (isLoop ? QStringLiteral("disc") : (external ? QStringLiteral("usb") : QStringLiteral("hard-drive")))));
            const QString sysIcon  = isPhone ? QStringLiteral("phone-symbolic") :
                                               (isLoop ? QStringLiteral("media-optical") : (external ? QStringLiteral("drive-removable-media") : QStringLiteral("drive-harddisk")));
            availableDrives.append(QVariantMap{
                {QStringLiteral("id"), QStringLiteral("device:") + device},
                {QStringLiteral("kind"), QStringLiteral("device")},
                {QStringLiteral("name"), name},
                {QStringLiteral("icon"), iconName},
                {QStringLiteral("system_icon"), sysIcon},
                {QStringLiteral("path"), drive.value(QStringLiteral("mount_point")).toString()},
                {QStringLiteral("drive"), drive},
            });
        }

        if (!availableDrives.isEmpty()) {
            if (!pickerMode) {
                list.append(QVariantMap{
                    {QStringLiteral("id"), QStringLiteral("section:drives")},
                    {QStringLiteral("kind"), QStringLiteral("section")},
                    {QStringLiteral("sectionKey"), QStringLiteral("drives")},
                    {QStringLiteral("name"), tr("Drives")},
                    {QStringLiteral("title"), tr("Drives")},
                    {QStringLiteral("icon"), QStringLiteral("hard-drives")},
                });
            }
            if (pickerMode || !isCollapsed(collapsedSections, QStringLiteral("drives")))
                list.append(availableDrives);
        }

        // Network section
        QVariantList filteredNetwork;
        for (const QVariant& netVar : networkPlaces) {
            const QVariantMap np    = netVar.toMap();
            QString           netId = np.value(QStringLiteral("id")).toString();
            if (netId.isEmpty())
                netId = np.value(QStringLiteral("path")).toString();
            if (netId.isEmpty())
                netId = np.value(QStringLiteral("name")).toString();
            if (!isHidden(hiddenDrives, netId))
                filteredNetwork.append(np);
        }
        if (!filteredNetwork.isEmpty()) {
            if (!pickerMode) {
                list.append(QVariantMap{
                    {QStringLiteral("id"), QStringLiteral("section:network")},
                    {QStringLiteral("kind"), QStringLiteral("section")},
                    {QStringLiteral("sectionKey"), QStringLiteral("network")},
                    {QStringLiteral("name"), tr("Network")},
                    {QStringLiteral("title"), tr("Network")},
                    {QStringLiteral("icon"), QStringLiteral("network")},
                });
            }
            if (pickerMode || !isCollapsed(collapsedSections, QStringLiteral("network")))
                list.append(filteredNetwork);
        }

        // Drop open section dividers with nothing under them; collapsed sections stay so they can reopen.
        QVariantList filtered;
        filtered.reserve(list.size());
        for (qsizetype i = 0; i < list.size(); ++i) {
            const QVariantMap entry = list.at(i).toMap();
            if (entry.value(QStringLiteral("kind")).toString() != QLatin1StringView("section") ||
                isCollapsed(collapsedSections, entry.value(QStringLiteral("sectionKey")).toString())) {
                filtered.append(entry);
                continue;
            }
            if (i + 1 < list.size() && list.at(i + 1).toMap().value(QStringLiteral("kind")).toString() != QLatin1StringView("section"))
                filtered.append(entry);
        }

        applyEntries(std::move(filtered));
    }

} // namespace loaf
