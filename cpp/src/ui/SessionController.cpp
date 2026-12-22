#include "SessionController.hpp"

#include "../core/SettingsStore.hpp"

#include "qfileinfo.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qurl.h"

#include <algorithm>
#include <cmath>

namespace loaf {

    namespace {

        bool isVirtualLocation(const QString& loc) {
            return loc.startsWith(QLatin1StringView("trash:")) || loc.startsWith(QLatin1StringView("recent:")) || loc.startsWith(QLatin1StringView("starred:")) ||
                loc.startsWith(QLatin1StringView("archive://")) || loc.startsWith(QLatin1StringView("mtp:")) || loc.startsWith(QLatin1StringView("adb:"));
        }

    } // namespace

    CSessionController::CSessionController(QObject* parent) : QObject(parent) {}

    void CSessionController::saveSession(const QVariantList& tabs, int currentTab, int width, int height, bool maximized, bool sidebarExpanded) const {
        if (tabs.isEmpty())
            return;

        QJsonArray tabArray;
        for (const QVariant& item : tabs) {
            const QVariantMap  tab    = item.toMap();
            const QVariantList states = tab.value(QStringLiteral("states")).toList();
            QJsonArray         stateArray;
            if (states.size() >= 2) {
                stateArray.append(states.at(0).toString());
                stateArray.append(states.at(1).toString());
            } else {
                stateArray.append(states.isEmpty() ? QString{} : states.at(0).toString());
                stateArray.append(QString{});
            }
            const QString view = tab.value(QStringLiteral("view")).toString();
            tabArray.append(QJsonObject{
                {QStringLiteral("states"), stateArray},
                {QStringLiteral("split"), tab.value(QStringLiteral("split")).toBool()},
                {QStringLiteral("active"), tab.value(QStringLiteral("active")).toInt() == 1 ? 1 : 0},
                {QStringLiteral("view"), view.isEmpty() ? QStringLiteral("files") : view},
            });
        }

        const QJsonObject session{
            {QStringLiteral("tabs"), tabArray}, {QStringLiteral("current"), currentTab},  {QStringLiteral("width"), width},
            {QStringLiteral("height"), height}, {QStringLiteral("maximized"), maximized}, {QStringLiteral("sidebar"), sidebarExpanded},
        };
        CSettingsStore::set("session", QJsonDocument(session).toJson(QJsonDocument::Compact).toStdString());
    }

    QString CSessionController::sanitizeState(const QString& stateJson, const QString& homeDir) const {
        if (stateJson.isEmpty())
            return {};
        const QJsonDocument doc = QJsonDocument::fromJson(stateJson.toUtf8());
        if (!doc.isObject())
            return {};
        QJsonObject   obj = doc.object();
        const QString loc = obj.value(QStringLiteral("location")).toString();
        if (loc.startsWith(QLatin1Char('/')) && !isVirtualLocation(loc)) {
            if (!QFileInfo(loc).isDir()) {
                obj.insert(QStringLiteral("location"), homeDir);
                return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
            }
        }
        return stateJson;
    }

    QString CSessionController::titleFromState(const QString& stateJson, const QString& homeDir) const {
        const QJsonDocument doc = QJsonDocument::fromJson(stateJson.toUtf8());
        if (!doc.isObject())
            return {};
        QString loc = doc.object().value(QStringLiteral("location")).toString();
        if (loc.startsWith(QLatin1StringView("trash:")))
            return tr("Trash");
        if (loc.startsWith(QLatin1StringView("recent:")))
            return tr("Recent");
        if (loc.startsWith(QLatin1StringView("starred:")))
            return tr("Starred");
        if (!homeDir.isEmpty() && loc == homeDir)
            return tr("Home");
        if (loc.startsWith(QLatin1StringView("archive://"))) {
            loc                 = loc.mid(10);
            const qsizetype sep = loc.indexOf(QLatin1Char('#'));
            if (sep >= 0)
                loc = loc.left(sep);
        }
        const QStringList parts = loc.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return parts.isEmpty() ? QStringLiteral("/") : parts.last();
    }

    QString CSessionController::resolveSavedDestination(const QString& stateJson, const QString& homeDir) const {
        if (stateJson.isEmpty())
            return {};
        const QJsonDocument doc = QJsonDocument::fromJson(stateJson.toUtf8());
        if (!doc.isObject())
            return {};
        const QJsonValue locVal = doc.object().value(QStringLiteral("location"));
        if (!locVal.isString())
            return {};
        QString loc = locVal.toString();
        if (loc.isEmpty())
            return {};

        if (loc.startsWith(QLatin1StringView("mtp:"))) {
            QString rest = loc.mid(4);
            if (rest.startsWith(QLatin1StringView("//loaf/"))) {
                rest = rest.mid(7);
            } else if (rest.startsWith(QLatin1StringView("//"))) {
                rest = rest.mid(2);
                if (rest.startsWith(QLatin1StringView("loaf/")))
                    rest = rest.mid(5);
            } else if (rest.startsWith(QLatin1Char('/'))) {
                rest = rest.mid(1);
            }
            const QStringList mtpParts = rest.split(QLatin1Char('/'), Qt::SkipEmptyParts);
            return mtpParts.size() >= 2 ? loc : QString{};
        }

        if (loc.startsWith(QLatin1StringView("file://"))) {
            const QString rawFile = loc.mid(7);
            loc                   = QUrl::fromPercentEncoding(rawFile.toUtf8());
        } else if (loc == QLatin1StringView("~")) {
            loc = homeDir;
        } else if (loc.startsWith(QLatin1StringView("~/"))) {
            loc = homeDir + loc.mid(1);
        }

        if (loc.startsWith(QLatin1Char('/')) && !isVirtualLocation(loc) && QFileInfo(loc).isDir())
            return loc;
        return {};
    }

    QVariantMap CSessionController::loadSession(const QString& homeDir, const QString& pcTitle, const QString& settingsTitle, bool isAdmin) const {
        if (isAdmin || CSettingsStore::get("restoreSession").value_or("") == "false")
            return QVariantMap{{QStringLiteral("valid"), false}};

        const auto raw = CSettingsStore::get("session");
        if (!raw.has_value() || raw->empty())
            return QVariantMap{{QStringLiteral("valid"), false}};

        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(raw->data(), static_cast<qsizetype>(raw->size())));
        if (!doc.isObject())
            return QVariantMap{{QStringLiteral("valid"), false}};

        const QJsonObject obj          = doc.object();
        const int         width        = obj.value(QStringLiteral("width")).toInt(0);
        const int         height       = obj.value(QStringLiteral("height")).toInt(0);
        const bool        hasGeometry  = width > 300 && height > 200;
        const bool        maximized    = obj.value(QStringLiteral("maximized")).toBool(false);
        const bool        sidebar      = obj.value(QStringLiteral("sidebar")).toBool(false);
        const QJsonArray  rawTabs      = obj.value(QStringLiteral("tabs")).toArray();
        const QString     homeFallback = QString::fromUtf8(QJsonDocument(QJsonObject{
                                                                             {QStringLiteral("location"), homeDir},
                                                                             {QStringLiteral("back"), QJsonArray{}},
                                                                             {QStringLiteral("forward"), QJsonArray{}},
                                                                     })
                                                               .toJson(QJsonDocument::Compact));

        QVariantList      validTabs;
        validTabs.reserve(rawTabs.size());
        for (const QJsonValue& val : rawTabs) {
            if (!val.isObject())
                continue;
            const QJsonObject t       = val.toObject();
            const QString     rawView = t.value(QStringLiteral("view")).toString();
            const QString     view    = (rawView == QLatin1StringView("settings") || rawView == QLatin1StringView("pc")) ? rawView : QStringLiteral("files");
            const QJsonArray  states  = t.value(QStringLiteral("states")).toArray();
            QString           st0     = states.size() > 0 ? sanitizeState(states.at(0).toString(), homeDir) : QString{};
            const QString     st1     = states.size() > 1 ? sanitizeState(states.at(1).toString(), homeDir) : QString{};
            if (view == QLatin1StringView("files") && st0.isEmpty())
                st0 = homeFallback;
            const QString title = (view == QLatin1StringView("settings")) ? settingsTitle : (view == QLatin1StringView("pc")) ? pcTitle : titleFromState(st0, homeDir);
            validTabs.append(QVariantMap{
                {QStringLiteral("states"), QVariantList{st0, st1}},
                {QStringLiteral("split"), t.value(QStringLiteral("split")).toBool(false) && view == QLatin1StringView("files")},
                {QStringLiteral("active"), t.value(QStringLiteral("active")).toInt(0) == 1 ? 1 : 0},
                {QStringLiteral("view"), view},
                {QStringLiteral("title"), title},
            });
        }

        const double rawCur     = obj.value(QStringLiteral("current")).toDouble(0.0);
        const int    clampedCur = validTabs.isEmpty() ? 0 : std::clamp(std::isfinite(rawCur) ? static_cast<int>(std::floor(rawCur)) : 0, 0, static_cast<int>(validTabs.size()) - 1);

        return QVariantMap{
            {QStringLiteral("valid"), true},          {QStringLiteral("hasGeometry"), hasGeometry}, {QStringLiteral("width"), width},    {QStringLiteral("height"), height},
            {QStringLiteral("maximized"), maximized}, {QStringLiteral("sidebar"), sidebar},         {QStringLiteral("tabs"), validTabs}, {QStringLiteral("current"), clampedCur},
        };
    }

    QVariantMap CSessionController::parseLocationInput(const QString& rawInput, const QStringList& settingsSlugs) const {
        const QString raw = rawInput.trimmed();
        if (raw.isEmpty())
            return QVariantMap{{QStringLiteral("kind"), QStringLiteral("empty")}};

        if (raw == QLatin1StringView("pc") || raw == QLatin1StringView("pc://") || raw == QLatin1StringView("pc:///") || raw == QLatin1StringView("thispc://") ||
            raw == QLatin1StringView("computer:///"))
            return QVariantMap{{QStringLiteral("kind"), QStringLiteral("pc")}};

        if (raw == QLatin1StringView("settings") || raw.startsWith(QLatin1StringView("settings://"))) {
            QString slug;
            if (raw.startsWith(QLatin1StringView("settings:"))) {
                slug = raw.mid(9);
                while (slug.startsWith(QLatin1Char('/')))
                    slug.remove(0, 1);
            }
            if (slug == QLatin1StringView("interface"))
                slug = QStringLiteral("appearance");
            const qsizetype idx = settingsSlugs.indexOf(slug);
            return QVariantMap{
                {QStringLiteral("kind"), QStringLiteral("settings")},
                {QStringLiteral("tabIndex"), idx >= 0 ? static_cast<int>(idx) : 0},
            };
        }

        return QVariantMap{
            {QStringLiteral("kind"), QStringLiteral("path")},
            {QStringLiteral("path"), raw},
        };
    }

} // namespace loaf
