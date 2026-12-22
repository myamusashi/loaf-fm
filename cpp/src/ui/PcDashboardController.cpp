#include "PcDashboardController.hpp"

#include "../core/SettingsStore.hpp"

#include "qcoreapplication.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <array>

namespace loaf {

    namespace {

        constexpr std::array<QLatin1StringView, 6> kKnownSections = {
            QLatin1StringView("places"),   QLatin1StringView("frequent"), QLatin1StringView("internal"),
            QLatin1StringView("external"), QLatin1StringView("remotes"),  QLatin1StringView("network"),
        };

        bool isKnownSection(const QString& key) {
            return std::ranges::any_of(kKnownSections, [&](QLatin1StringView k) { return key == k; });
        }

        QVariantMap makeSectionEntry(bool visible, QLatin1StringView view) {
            return {
                {QStringLiteral("visible"), visible},
                {QStringLiteral("view"), QString(view)},
            };
        }

        QJsonArray parseJsonArray(const QString& json) {
            if (json.isEmpty())
                return {};
            const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
            return doc.isArray() ? doc.array() : QJsonArray{};
        }

    } // namespace

    CPcDashboardController::CPcDashboardController(QObject* parent) : QObject(parent), mSectionOrder(defaultSectionOrder()), mSectionConfig(defaultSectionConfig()) {}

    QStringList CPcDashboardController::defaultSectionOrder() {
        QStringList out;
        out.reserve(static_cast<qsizetype>(kKnownSections.size()));
        for (const QLatin1StringView key : kKnownSections)
            out.append(QString(key));
        return out;
    }

    QVariantMap CPcDashboardController::defaultSectionConfig() {
        return {
            {QStringLiteral("places"), makeSectionEntry(true, QLatin1StringView("grid"))},    {QStringLiteral("frequent"), makeSectionEntry(true, QLatin1StringView("carousel"))},
            {QStringLiteral("internal"), makeSectionEntry(true, QLatin1StringView("cards"))}, {QStringLiteral("external"), makeSectionEntry(true, QLatin1StringView("cards"))},
            {QStringLiteral("remotes"), makeSectionEntry(true, QLatin1StringView("grid"))},   {QStringLiteral("network"), makeSectionEntry(true, QLatin1StringView("grid"))},
        };
    }

    QStringList CPcDashboardController::normalizeOrder(const QVariantList& saved) {
        QStringList out;
        out.reserve(static_cast<qsizetype>(kKnownSections.size()));
        for (const QVariant& v : saved) {
            const QString key = v.toString();
            if (isKnownSection(key) && !out.contains(key))
                out.append(key);
        }
        for (const QLatin1StringView key : kKnownSections) {
            const QString keyStr(key);
            if (!out.contains(keyStr))
                out.append(keyStr);
        }
        return out;
    }

    QVariantMap CPcDashboardController::normalizeConfig(const QVariantMap& saved) {
        QVariantMap base = defaultSectionConfig();
        for (auto it = base.begin(); it != base.end(); ++it) {
            const QVariant savedVal = saved.value(it.key());
            if (savedVal.typeId() != QMetaType::QVariantMap)
                continue;
            const QVariantMap savedObj = savedVal.toMap();
            QVariantMap       entry    = it.value().toMap();
            if (savedObj.contains(QStringLiteral("visible")))
                entry.insert(QStringLiteral("visible"), savedObj.value(QStringLiteral("visible")).toBool());
            const QString view = savedObj.value(QStringLiteral("view")).toString();
            if (view == QLatin1StringView("carousel") || view == QLatin1StringView("grid"))
                entry.insert(QStringLiteral("view"), view);
            it.value() = entry;
        }
        return base;
    }

    void CPcDashboardController::saveCustomization() const {
        QJsonArray orderArr;
        for (const QString& key : mSectionOrder)
            orderArr.append(key);
        CSettingsStore::set("pcSectionOrder", QJsonDocument(orderArr).toJson(QJsonDocument::Compact).toStdString());
        CSettingsStore::set("pcSectionConfig", QJsonDocument(QJsonObject::fromVariantMap(mSectionConfig)).toJson(QJsonDocument::Compact).toStdString());
    }

    void CPcDashboardController::loadCustomization() {
        const auto    orderRaw = CSettingsStore::get("pcSectionOrder");
        const auto    cfgRaw   = CSettingsStore::get("pcSectionConfig");
        const QString orderStr = orderRaw ? QString::fromStdString(*orderRaw) : QString{};
        const QString cfgStr   = cfgRaw ? QString::fromStdString(*cfgRaw) : QString{};
        applyCustomizationJson(orderStr, cfgStr);
    }

    void CPcDashboardController::applyCustomizationJson(const QString& orderJson, const QString& configJson) {
        QStringList nextOrder = defaultSectionOrder();
        if (!orderJson.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(orderJson.toUtf8());
            if (doc.isArray())
                nextOrder = normalizeOrder(doc.array().toVariantList());
        }
        QVariantMap nextConfig = defaultSectionConfig();
        if (!configJson.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(configJson.toUtf8());
            if (doc.isObject())
                nextConfig = normalizeConfig(doc.object().toVariantMap());
        }
        mSectionOrder  = std::move(nextOrder);
        mSectionConfig = std::move(nextConfig);
        Q_EMIT customizationChanged();
    }

    void CPcDashboardController::setSectionOrderList(const QStringList& order) {
        QVariantList list;
        list.reserve(order.size());
        for (const QString& key : order)
            list.append(key);
        mSectionOrder = normalizeOrder(list);
        saveCustomization();
        Q_EMIT customizationChanged();
    }

    void CPcDashboardController::reorderSection(int fromIndex, int toIndex) {
        if (fromIndex < 0 || fromIndex >= mSectionOrder.size() || toIndex < 0 || toIndex >= mSectionOrder.size() || fromIndex == toIndex)
            return;
        mSectionOrder.move(fromIndex, toIndex);
        saveCustomization();
        Q_EMIT customizationChanged();
    }

    void CPcDashboardController::toggleSectionVisibility(const QString& sectionKey) {
        if (!mSectionConfig.contains(sectionKey))
            return;
        QVariantMap entry = mSectionConfig.value(sectionKey).toMap();
        entry.insert(QStringLiteral("visible"), !entry.value(QStringLiteral("visible"), true).toBool());
        mSectionConfig.insert(sectionKey, entry);
        saveCustomization();
        Q_EMIT customizationChanged();
    }

    void CPcDashboardController::toggleSectionView(const QString& sectionKey) {
        if (!mSectionConfig.contains(sectionKey))
            return;
        QVariantMap   entry = mSectionConfig.value(sectionKey).toMap();
        const QString cur   = entry.value(QStringLiteral("view")).toString();
        entry.insert(QStringLiteral("view"), cur == QLatin1StringView("carousel") ? QStringLiteral("grid") : QStringLiteral("carousel"));
        mSectionConfig.insert(sectionKey, entry);
        saveCustomization();
        Q_EMIT customizationChanged();
    }

    void CPcDashboardController::setSectionView(const QString& sectionKey, const QString& view) {
        if (sectionView(sectionKey) != view)
            toggleSectionView(sectionKey);
    }

    bool CPcDashboardController::isSectionVisible(const QString& sectionKey) const {
        if (!mSectionConfig.contains(sectionKey))
            return true;
        return mSectionConfig.value(sectionKey).toMap().value(QStringLiteral("visible"), true).toBool();
    }

    QString CPcDashboardController::sectionView(const QString& sectionKey) const {
        if (!mSectionConfig.contains(sectionKey))
            return QStringLiteral("grid");
        const QString v = mSectionConfig.value(sectionKey).toMap().value(QStringLiteral("view")).toString();
        return v == QLatin1StringView("carousel") ? QStringLiteral("carousel") : QStringLiteral("grid");
    }

    void CPcDashboardController::updateDrivesJson(const QString& json) {
        mAllDrives.clear();
        mInternalDrives.clear();
        mExternalDrives.clear();
        mTotalInternalBytes = 0.0;
        mUsedInternalBytes  = 0.0;

        const QJsonArray arr = parseJsonArray(json);
        mAllDrives.reserve(arr.size());
        for (const QJsonValue& val : arr) {
            if (!val.isObject())
                continue;
            const QVariantMap drive = val.toObject().toVariantMap();
            mAllDrives.append(drive);
            if (drive.value(QStringLiteral("is_external")).toBool()) {
                mExternalDrives.append(drive);
            } else {
                mInternalDrives.append(drive);
                mTotalInternalBytes += drive.value(QStringLiteral("total_bytes")).toDouble();
                mUsedInternalBytes += drive.value(QStringLiteral("used_bytes")).toDouble();
            }
        }
        mFreeInternalBytes = std::max(0.0, mTotalInternalBytes - mUsedInternalBytes);
        mOverallUsage      = mTotalInternalBytes > 0.0 ? (mUsedInternalBytes / mTotalInternalBytes) : 0.0;
        Q_EMIT drivesChanged();
    }

    void CPcDashboardController::updateFrequentDirsJson(const QString& json) {
        mFrequentDirs = parseJsonArray(json).toVariantList();
        Q_EMIT frequentDirsChanged();
    }

    void CPcDashboardController::updateDiscoveredServersJson(const QString& json) {
        mDiscoveredServers.clear();
        const QJsonArray arr = parseJsonArray(json);
        for (const QJsonValue& val : arr) {
            if (!val.isObject())
                continue;
            const QJsonObject obj = val.toObject();
            if (obj.value(QStringLiteral("ignored")).toBool())
                continue;
            mDiscoveredServers.append(obj.toVariantMap());
        }
        Q_EMIT discoveredServersChanged();
    }

    void CPcDashboardController::updateNetworkAndPlacesJson(const QString& profilesJson, const QString& placesJson) {
        mRemoteItems.clear();
        mQuickPlaces.clear();
        mConnectedRemotes = 0;

        for (const QJsonValue& val : parseJsonArray(profilesJson)) {
            if (!val.isObject())
                continue;
            const QJsonObject p        = val.toObject();
            const QString     protocol = p.value(QStringLiteral("protocol")).toString(QStringLiteral("smb"));
            const QString     label    = p.value(QStringLiteral("label")).toString();
            const QString     name     = p.value(QStringLiteral("name")).toString();
            const QString     server   = p.value(QStringLiteral("server")).toString();
            QString           display  = !label.isEmpty() ? label : (!name.isEmpty() ? name : server);
            if (display.isEmpty())
                display = QCoreApplication::translate("PCView", "Network Drive");
            const bool    connected = p.value(QStringLiteral("connected")).toBool();
            const QString icon      = p.value(QStringLiteral("icon")).toString();
            const QString pathVal   = p.value(QStringLiteral("path")).toString();
            const QString mpVal     = p.value(QStringLiteral("mount_point")).toString();
            if (connected)
                ++mConnectedRemotes;
            mRemoteItems.append(QVariantMap{
                {QStringLiteral("id"), p.value(QStringLiteral("id")).toVariant()},
                {QStringLiteral("kind"), QStringLiteral("profile")},
                {QStringLiteral("protocol"), protocol.isEmpty() ? QStringLiteral("smb") : protocol},
                {QStringLiteral("name"), display},
                {QStringLiteral("server"), server},
                {QStringLiteral("share"), p.value(QStringLiteral("share")).toString()},
                {QStringLiteral("username"), p.value(QStringLiteral("username")).toString()},
                {QStringLiteral("domain"), p.value(QStringLiteral("domain")).toString()},
                {QStringLiteral("port"), p.value(QStringLiteral("port")).toInt()},
                {QStringLiteral("ssl"), p.contains(QStringLiteral("ssl")) ? p.value(QStringLiteral("ssl")).toBool() : true},
                {QStringLiteral("vfs_cache_mode"), p.value(QStringLiteral("vfs_cache_mode")).toString(QStringLiteral("writes"))},
                {QStringLiteral("connected"), connected},
                {QStringLiteral("path"), !pathVal.isEmpty() ? pathVal : mpVal},
                {QStringLiteral("icon"), icon.isEmpty() ? (protocol == QLatin1StringView("webdav") ? QStringLiteral("globe") : QStringLiteral("network")) : icon},
                {QStringLiteral("total_bytes"), p.value(QStringLiteral("total_bytes")).toDouble()},
                {QStringLiteral("used_bytes"), p.value(QStringLiteral("used_bytes")).toDouble()},
                {QStringLiteral("free_bytes"), p.value(QStringLiteral("free_bytes")).toDouble()},
                {QStringLiteral("percent"), p.value(QStringLiteral("percent")).toDouble()},
                {QStringLiteral("total_str"), p.value(QStringLiteral("total_str")).toString()},
                {QStringLiteral("used_str"), p.value(QStringLiteral("used_str")).toString()},
                {QStringLiteral("free_str"), p.value(QStringLiteral("free_str")).toString()},
            });
        }

        for (const QJsonValue& val : parseJsonArray(placesJson)) {
            if (!val.isObject())
                continue;
            const QJsonObject pl   = val.toObject();
            const QString     kind = pl.value(QStringLiteral("kind")).toString();
            if (kind == QLatin1StringView("place")) {
                mQuickPlaces.append(pl.toVariantMap());
            } else if (kind == QLatin1StringView("network") && pl.value(QStringLiteral("profile_id")).toString().isEmpty()) {
                const QString name    = pl.value(QStringLiteral("name")).toString();
                const QString path    = pl.value(QStringLiteral("path")).toString();
                QString       display = !name.isEmpty() ? name : path;
                if (display.isEmpty())
                    display = QCoreApplication::translate("PCView", "Remote URL");
                const QString icon = pl.value(QStringLiteral("icon")).toString();
                mRemoteItems.append(QVariantMap{
                    {QStringLiteral("id"), pl.value(QStringLiteral("id")).toVariant()},
                    {QStringLiteral("kind"), QStringLiteral("bookmark")},
                    {QStringLiteral("protocol"), QString{}},
                    {QStringLiteral("name"), display},
                    {QStringLiteral("server"), QString{}},
                    {QStringLiteral("share"), QString{}},
                    {QStringLiteral("username"), QString{}},
                    {QStringLiteral("domain"), QString{}},
                    {QStringLiteral("port"), 0},
                    {QStringLiteral("ssl"), false},
                    {QStringLiteral("connected"), false},
                    {QStringLiteral("path"), path},
                    {QStringLiteral("icon"), icon.isEmpty() ? QStringLiteral("globe") : icon},
                });
            }
        }
        Q_EMIT networkAndPlacesChanged();
    }

    QString CPcDashboardController::serverSubtitle(const QVariantMap& entry) const {
        QStringList   parts;
        const QString server  = entry.value(QStringLiteral("server")).toString();
        const QString name    = entry.value(QStringLiteral("name")).toString();
        const QString address = entry.value(QStringLiteral("address")).toString();
        if (!server.isEmpty() && server != name)
            parts.append(server);
        if (!address.isEmpty())
            parts.append(address);
        return parts.join(QStringLiteral("  ·  "));
    }

} // namespace loaf
