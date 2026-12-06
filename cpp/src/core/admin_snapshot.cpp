#include "admin_snapshot.hpp"

#include "settings_store.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qjsonvalue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <format>
#include <unistd.h>

namespace loaf {
    namespace {

        constexpr std::array<std::string_view, 68> kAllowlist = {
            "themeMode",
            "systemDark",
            "accentName",
            "wallpaperPaletteSource",
            "backgroundOpacity",
            "panelOpacity",
            "cornerRadius",
            "density",
            "highContrast",
            "showBackgroundShapes",
            "showOutlines",
            "outlineIntensity",
            "reduceMotion",
            "lowPower",
            "bookshelfArt",
            "fontChoice",
            "customFontFamily",
            "monoFontFamily",
            "fontScale",
            "fontWeight",
            "iconSource",
            "customIconTheme",
            "customIcons",
            "iconColor",
            "iconColorMode",
            "phosphorWeight",
            "showExperimentalIcons",
            "systemIconTheme",
            "pcName",
            "pcSectionConfig",
            "pcSectionOrder",
            "sidebarCollapsedSections",
            "sidebarCustomTabs",
            "sidebarHiddenDrives",
            "sidebarShowInternalDrives",
            "sidebarTab",
            "hideTrashWhenEmpty",
            "pathBarMode",
            "showNewTabButton",
            "showNewTabWindowButtons",
            "showNewWindowButton",
            "toolbarOperations",
            "showTooltips",
            "showThumbnails",
            "thumbnailShape",
            "scrollStrength",
            "zoomIndex",
            "listColumnWidths",
            "listVisibleColumns",
            "view_mode",
            "sort_by",
            "sort_ascending",
            "group_by",
            "group_ascending",
            "folder_position",
            "show_hidden",
            "disambiguate_duplicates",
            "clickToOpen",
            "clickToRename",
            "openFolderMode",
            "dragAction",
            "archiveOpenAction",
            "showAdvancedArchives",
            "searchContents",
            "disabledMenuItems",
            "keybindings",
            "contextMenuMode",
            "language",
        };

        bool isAllowlistedKey(std::string_view key) {
            return std::ranges::find(kAllowlist, key) != kAllowlist.end();
        }

    } // namespace

    bool CAdminSnapshot::isEffectiveRoot() {
        return ::geteuid() == 0;
    }

    std::span<const std::string_view> CAdminSnapshot::allowlist() {
        return kAllowlist;
    }

    TResult<std::string> CAdminSnapshot::build(std::optional<std::string> wallpaperColorsJson, std::optional<bool> systemDark, std::optional<std::string> fontFamily,
                                               std::optional<double> fontFactor, std::optional<std::string> placesJson) {
        std::map<std::string, std::string> settings;
        for (const auto key : kAllowlist) {
            if (auto val = CSettingsStore::get(key); val.has_value())
                settings.insert_or_assign(std::string(key), std::move(*val));
        }
        filterSettings(settings);

        QJsonObject settingsObj;
        for (const auto& [k, v] : settings)
            settingsObj.insert(QString::fromStdString(k), QString::fromStdString(v));

        QJsonObject root;
        root.insert(QStringLiteral("version"), static_cast<int>(kAdminSnapshotVersion));
        root.insert(QStringLiteral("settings"), settingsObj);
        if (wallpaperColorsJson.has_value())
            root.insert(QStringLiteral("wallpaper_colors_json"), QString::fromStdString(*wallpaperColorsJson));
        if (systemDark.has_value())
            root.insert(QStringLiteral("system_dark"), *systemDark);
        if (fontFamily.has_value())
            root.insert(QStringLiteral("font_family"), QString::fromStdString(*fontFamily));
        if (fontFactor.has_value())
            root.insert(QStringLiteral("font_factor"), *fontFactor);
        if (placesJson.has_value())
            root.insert(QStringLiteral("places_json"), QString::fromStdString(*placesJson));

        const std::string json = QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
        if (json.size() > kAdminSnapshotMaxBytes)
            return std::unexpected(SError{EErrorCode::InvalidArgument, std::format("admin settings snapshot exceeds {} bytes ({} bytes)", kAdminSnapshotMaxBytes, json.size())});
        return json;
    }

    std::optional<SAdminSnapshot> CAdminSnapshot::parse(std::string_view raw) {
        if (raw.empty() || raw.size() > kAdminSnapshotMaxBytes)
            return std::nullopt;

        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(raw.data(), static_cast<qsizetype>(raw.size())));
        if (!doc.isObject())
            return std::nullopt;
        const QJsonObject root = doc.object();

        if (!root.value(QStringLiteral("version")).isDouble())
            return std::nullopt;
        const auto version = static_cast<std::uint32_t>(root.value(QStringLiteral("version")).toInteger(-1));
        if (version != kAdminSnapshotVersion)
            return std::nullopt;

        SAdminSnapshot snap;
        snap.version = version;

        if (const QJsonValue settingsVal = root.value(QStringLiteral("settings")); settingsVal.isObject()) {
            const QJsonObject obj = settingsVal.toObject();
            for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                if (it.value().isString())
                    snap.settings.insert_or_assign(it.key().toStdString(), it.value().toString().toStdString());
            }
        }
        filterSettings(snap.settings);

        if (const QJsonValue v = root.value(QStringLiteral("font_family")); v.isString()) {
            const std::string fam = v.toString().toStdString();
            if (fam.size() <= 256)
                snap.fontFamily = fam;
        }
        if (const QJsonValue v = root.value(QStringLiteral("font_factor")); v.isDouble()) {
            const double factor = v.toDouble();
            if (std::isfinite(factor) && factor >= 0.8 && factor <= 1.6)
                snap.fontFactor = factor;
        }
        if (const QJsonValue v = root.value(QStringLiteral("system_dark")); v.isBool())
            snap.systemDark = v.toBool();
        if (const QJsonValue v = root.value(QStringLiteral("wallpaper_colors_json")); v.isString()) {
            const QByteArray    wBytes = v.toString().toUtf8();
            const QJsonDocument wDoc   = QJsonDocument::fromJson(wBytes);
            if (wDoc.isObject())
                snap.wallpaperColorsJson = wBytes.toStdString();
        }
        if (const QJsonValue v = root.value(QStringLiteral("places_json")); v.isString())
            snap.placesJson = filterLocalPlacesJson(v.toString().toStdString());

        return snap;
    }

    std::optional<std::string> CAdminSnapshot::filterLocalPlacesJson(std::string_view raw) {
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(raw.data(), static_cast<qsizetype>(raw.size())));
        if (!doc.isArray())
            return std::nullopt;

        QJsonArray filtered;
        for (const QJsonValue& item : doc.array()) {
            if (!item.isObject())
                continue;
            const QJsonObject place = item.toObject();
            if (!place.value(QStringLiteral("path")).isString())
                continue;

            const QString path      = place.value(QStringLiteral("path")).toString();
            const QString id        = place.value(QStringLiteral("id")).toString();
            const bool    isBuiltin = (id == QLatin1StringView("pc") && (path.isEmpty() || path == QLatin1StringView("pc://"))) ||
                (id == QLatin1StringView("recent") && path == QLatin1StringView("recent:///")) ||
                (id == QLatin1StringView("starred") && path == QLatin1StringView("starred:///")) || (id == QLatin1StringView("trash") && path == QLatin1StringView("trash:///"));

            if (!isBuiltin && !(path.startsWith(QLatin1Char('/')) && !path.contains(QLatin1StringView("://"))))
                continue;

            QJsonObject cleaned;
            for (auto it = place.constBegin(); it != place.constEnd(); ++it) {
                const QString& k = it.key();
                if ((k == QLatin1StringView("id") || k == QLatin1StringView("kind") || k == QLatin1StringView("name") || k == QLatin1StringView("path") ||
                     k == QLatin1StringView("icon") || k == QLatin1StringView("system_icon")) &&
                    it.value().isString())
                    cleaned.insert(k, it.value());
                else if (k == QLatin1StringView("missing") && it.value().isBool())
                    cleaned.insert(k, it.value());
            }
            filtered.append(cleaned);
        }

        return QJsonDocument(filtered).toJson(QJsonDocument::Compact).toStdString();
    }

    void CAdminSnapshot::filterSettings(std::map<std::string, std::string>& settings) {
        for (auto it = settings.begin(); it != settings.end();) {
            if (!isAllowlistedKey(it->first))
                it = settings.erase(it);
            else
                ++it;
        }

        if (const auto tabIt = settings.find("sidebarCustomTabs"); tabIt != settings.end()) {
            const std::string raw = std::move(tabIt->second);
            settings.erase(tabIt);

            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(raw));
            if (doc.isArray()) {
                QJsonArray localTabs;
                for (const QJsonValue& tabVal : doc.array()) {
                    const QJsonObject src = tabVal.isObject() ? tabVal.toObject() : QJsonObject{};
                    QJsonArray        itemsArr;
                    if (src.contains(QStringLiteral("items")) && src.value(QStringLiteral("items")).isArray()) {
                        const QByteArray rawItems = QJsonDocument(src.value(QStringLiteral("items")).toArray()).toJson(QJsonDocument::Compact);
                        if (const auto filteredItems = filterLocalPlacesJson(std::string_view(rawItems.constData(), static_cast<std::size_t>(rawItems.size())));
                            filteredItems.has_value()) {
                            const QJsonDocument itemsDoc = QJsonDocument::fromJson(QByteArray::fromStdString(*filteredItems));
                            if (itemsDoc.isArray())
                                itemsArr = itemsDoc.array();
                        }
                    }

                    QJsonObject cleaned;
                    for (auto it = src.constBegin(); it != src.constEnd(); ++it) {
                        const QString& k = it.key();
                        if ((k == QLatin1StringView("id") || k == QLatin1StringView("name") || k == QLatin1StringView("icon")) && it.value().isString())
                            cleaned.insert(k, it.value());
                    }
                    cleaned.insert(QStringLiteral("items"), itemsArr);
                    localTabs.append(cleaned);
                }
                settings.insert_or_assign("sidebarCustomTabs", QJsonDocument(localTabs).toJson(QJsonDocument::Compact).toStdString());
            }
        }
    }

    const std::optional<SAdminSnapshot>& CAdminSnapshot::imported() {
        static const std::optional<SAdminSnapshot> kEmpty = std::nullopt;
        if (!isEffectiveRoot())
            return kEmpty;

        static const std::optional<SAdminSnapshot> kImported = []() -> std::optional<SAdminSnapshot> {
            const char* raw = std::getenv(kAdminSettingsEnv);
            if (!raw)
                return std::nullopt;
            return parse(raw);
        }();
        return kImported;
    }

} // namespace loaf
