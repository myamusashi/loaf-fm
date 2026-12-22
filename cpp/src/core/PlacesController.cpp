#include "PlacesController.hpp"

#include "../desktop/xdg/CollectionsStore.hpp"
#include "../desktop/xdg/UserDirs.hpp"
#include "CoreHelpers.hpp"
#include "Message.hpp"
#include "SettingsStore.hpp"
#include "Util.hpp"
#include "VisitTracker.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace loaf {

    namespace {

        QJsonObject loadPlacesConfigObj() {
            if (const auto raw = CSettingsStore::get("placesConfig")) {
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*raw));
                if (doc.isObject())
                    return doc.object();
            }
            QJsonObject obj;
            if (const auto rawHidden = CSettingsStore::get("hiddenPlaces")) {
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*rawHidden));
                if (doc.isArray())
                    obj.insert(QStringLiteral("hidden"), doc.array());
            }
            if (const auto rawOrder = CSettingsStore::get("placeOrder")) {
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*rawOrder));
                if (doc.isArray())
                    obj.insert(QStringLiteral("order"), doc.array());
            }
            return obj;
        }

        void savePlacesConfigObj(const QJsonObject& obj) {
            CSettingsStore::set("placesConfig", QJsonDocument(obj).toJson(QJsonDocument::Compact).toStdString());
        }

        std::set<std::string> loadHiddenPlacesSet() {
            std::set<std::string> hiddenIds;
            const QJsonObject     cfg = loadPlacesConfigObj();
            for (const QJsonValue& v : cfg.value(QStringLiteral("hidden")).toArray())
                hiddenIds.insert(v.toString().toStdString());
            return hiddenIds;
        }

        std::vector<std::string> loadPlaceOrderList() {
            std::vector<std::string> order;
            const QJsonObject        cfg = loadPlacesConfigObj();
            for (const QJsonValue& v : cfg.value(QStringLiteral("order")).toArray())
                order.push_back(v.toString().toStdString());
            return order;
        }

        void applyPlaceOrder(std::vector<QJsonObject>& items, const std::vector<std::string>& order) {
            if (order.empty())
                return;
            std::unordered_map<std::string, std::size_t> rank;
            for (std::size_t i = 0; i < order.size(); ++i)
                rank.try_emplace(order[i], i);
            std::ranges::stable_sort(items, [&](const QJsonObject& a, const QJsonObject& b) {
                const auto ia = rank.find(a.value(QStringLiteral("id")).toString().toStdString());
                const auto ib = rank.find(b.value(QStringLiteral("id")).toString().toStdString());
                const auto ra = ia != rank.end() ? ia->second : std::size_t(-1);
                const auto rb = ib != rank.end() ? ib->second : std::size_t(-1);
                return ra < rb;
            });
        }

        std::vector<QJsonObject> buildStandardAndBookmarkPlaces(const QString& pcName, const QString& hostname, const QString& deviceType, const std::set<std::string>& hiddenIds,
                                                                bool includeHidden) {
            std::vector<QJsonObject> items;
            const auto               push = [&](QJsonObject o) {
                const std::string id     = o.value(QStringLiteral("id")).toString().toStdString();
                const bool        hidden = hiddenIds.contains(id);
                if (!includeHidden && hidden)
                    return;
                o.insert(QStringLiteral("hidden"), hidden);
                items.push_back(std::move(o));
            };

            const bool    isLaptop = (deviceType == QLatin1StringView("laptop"));
            const QString pcLabel  = !pcName.isEmpty() ? pcName : (!hostname.isEmpty() ? hostname : SMessage::key(EMessageKey::PlacePc).toQString());
            {
                QJsonObject o;
                o.insert(QStringLiteral("id"), QStringLiteral("pc"));
                o.insert(QStringLiteral("name"), pcLabel);
                o.insert(QStringLiteral("path"), QStringLiteral("pc://"));
                o.insert(QStringLiteral("icon"), isLaptop ? QStringLiteral("laptop") : QStringLiteral("desktop"));
                o.insert(QStringLiteral("system_icon"), isLaptop ? QStringLiteral("computer-laptop-symbolic") : QStringLiteral("computer-symbolic"));
                o.insert(QStringLiteral("kind"), QStringLiteral("pc"));
                o.insert(QStringLiteral("removable"), false);
                push(std::move(o));
            }
            {
                QJsonObject o;
                o.insert(QStringLiteral("id"), QStringLiteral("recent"));
                o.insert(QStringLiteral("name"), SMessage::key(EMessageKey::PlaceRecent).toQString());
                o.insert(QStringLiteral("path"), QStringLiteral("recent:///"));
                o.insert(QStringLiteral("icon"), QStringLiteral("clock-counter-clockwise"));
                o.insert(QStringLiteral("system_icon"), QStringLiteral("document-open-recent-symbolic"));
                o.insert(QStringLiteral("kind"), QStringLiteral("recent"));
                o.insert(QStringLiteral("removable"), false);
                push(std::move(o));
            }
            {
                QJsonObject o;
                o.insert(QStringLiteral("id"), QStringLiteral("starred"));
                o.insert(QStringLiteral("name"), SMessage::key(EMessageKey::PlaceStarred).toQString());
                o.insert(QStringLiteral("path"), QStringLiteral("starred:///"));
                o.insert(QStringLiteral("icon"), QStringLiteral("star"));
                o.insert(QStringLiteral("system_icon"), QStringLiteral("starred-symbolic"));
                o.insert(QStringLiteral("kind"), QStringLiteral("starred"));
                o.insert(QStringLiteral("removable"), false);
                push(std::move(o));
            }

            for (const auto& p : CXdgUserDirs::defaultPlaces()) {
                QJsonObject o;
                o.insert(QStringLiteral("id"), QString::fromStdString(p.id));
                o.insert(QStringLiteral("name"), QString::fromStdString(p.name));
                o.insert(QStringLiteral("path"), QString::fromStdString(p.path));
                o.insert(QStringLiteral("icon"), QString::fromStdString(p.icon));
                o.insert(QStringLiteral("system_icon"), QString::fromStdString(p.systemIcon));
                o.insert(QStringLiteral("kind"), QString::fromStdString(p.kind));
                o.insert(QStringLiteral("removable"), false);
                push(std::move(o));
            }

            for (const auto& bm : CXdgCollectionsStore::bookmarks()) {
                if (const auto localPath = bm.path()) {
                    const std::string id = "bookmark:" + localPath->string();
                    QJsonObject       o;
                    o.insert(QStringLiteral("id"), QString::fromStdString(id));
                    o.insert(QStringLiteral("name"), QString::fromStdString(bm.displayName()));
                    o.insert(QStringLiteral("path"), QString::fromStdString(localPath->string()));
                    o.insert(QStringLiteral("icon"), QStringLiteral("bookmark-simple"));
                    o.insert(QStringLiteral("system_icon"), QStringLiteral("folder-symbolic"));
                    o.insert(QStringLiteral("kind"), QStringLiteral("bookmark"));
                    o.insert(QStringLiteral("removable"), true);
                    std::error_code exEc;
                    const bool      bmExists = std::filesystem::exists(*localPath, exEc) && !exEc;
                    o.insert(QStringLiteral("missing"), !bmExists);
                    push(std::move(o));
                }
            }

            applyPlaceOrder(items, loadPlaceOrderList());
            return items;
        }

    } // namespace

    CPlacesController::CPlacesController(std::function<SPlacesContext()> contextProvider, QObject* parent) :
        QObject(parent), mContextProvider(std::move(contextProvider)), mDispatcher(this) {}

    CPlacesController::~CPlacesController() {
        mDispatcher.invalidate();
    }

    QString CPlacesController::placesJson() const {
        return mPlacesJson;
    }

    QString CPlacesController::frequentDirsJson() const {
        return mFrequentDirsJson;
    }

    void CPlacesController::loadPlaces() {
        const auto hiddenIds = loadHiddenPlacesSet();
        const auto ctx       = mContextProvider ? mContextProvider() : SPlacesContext{};
        const auto token     = mDispatcher.token();

        runBulk([this, token, hiddenIds, ctx]() {
            auto       items = buildStandardAndBookmarkPlaces(ctx.pcName, ctx.hostname, ctx.deviceType, hiddenIds, false);
            QJsonArray arr;
            for (const auto& o : items)
                arr.append(o);

            for (const auto& bm : CXdgCollectionsStore::bookmarks()) {
                if (!bm.path().has_value()) {
                    if (const auto netPlace = networkPlaceFromBookmark(SBookmarkEntry{bm.uri, bm.label}))
                        arr.append(*netPlace);
                }
            }

            for (const auto& prof : ctx.profiles) {
                const auto  mp        = CNetworkService::findMountPoint(prof);
                const bool  connected = mp.has_value();
                const auto  uri       = QString::fromStdString(CNetworkService::buildUri(prof));
                QJsonObject o;
                o.insert(QStringLiteral("id"), QStringLiteral("net:") + QString::fromStdString(prof.id));
                o.insert(QStringLiteral("profile_id"), QString::fromStdString(prof.id));
                o.insert(QStringLiteral("protocol"), QString::fromLatin1(prof.protocolStr()));
                o.insert(QStringLiteral("name"), QString::fromStdString(prof.label()));
                o.insert(QStringLiteral("path"), connected ? QString::fromStdString(mp->string()) : uri);
                o.insert(QStringLiteral("uri"), uri);
                o.insert(QStringLiteral("server"), QString::fromStdString(prof.server));
                o.insert(QStringLiteral("share"), QString::fromStdString(prof.share));
                o.insert(QStringLiteral("username"), QString::fromStdString(prof.username));
                o.insert(QStringLiteral("domain"), QString::fromStdString(prof.domain));
                o.insert(QStringLiteral("port"), prof.port ? static_cast<int>(*prof.port) : 0);
                o.insert(QStringLiteral("ssl"), prof.ssl);
                o.insert(QStringLiteral("vfs_cache_mode"), QString::fromStdString(prof.vfsCacheMode));
                o.insert(QStringLiteral("icon"), QString::fromLatin1(prof.protocolIcon()));
                o.insert(QStringLiteral("system_icon"), QStringLiteral("network-server-symbolic"));
                o.insert(QStringLiteral("kind"), prof.protocol == ENetworkProtocol::Smb ? QStringLiteral("smb") : QStringLiteral("network"));
                o.insert(QStringLiteral("connected"), connected);
                arr.append(o);
            }

            if (!hiddenIds.contains("trash")) {
                QJsonObject trash;
                trash.insert(QStringLiteral("id"), QStringLiteral("trash"));
                trash.insert(QStringLiteral("name"), SMessage::key(EMessageKey::PlaceTrash).toQString());
                trash.insert(QStringLiteral("path"), QStringLiteral("trash:///"));
                trash.insert(QStringLiteral("icon"), QStringLiteral("trash"));
                trash.insert(QStringLiteral("system_icon"), QStringLiteral("user-trash-symbolic"));
                trash.insert(QStringLiteral("kind"), QStringLiteral("trash"));
                trash.insert(QStringLiteral("hidden"), false);
                trash.insert(QStringLiteral("removable"), false);
                arr.append(trash);
            }

            const QString next = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, next]() {
                if (next != mPlacesJson) {
                    mPlacesJson = next;
                    emit placesJsonChanged();
                }
            });
        });
    }

    QString CPlacesController::allPlacesJson() const {
        const auto hiddenIds = loadHiddenPlacesSet();
        const auto ctx       = mContextProvider ? mContextProvider() : SPlacesContext{};
        auto       items     = buildStandardAndBookmarkPlaces(ctx.pcName, ctx.hostname, ctx.deviceType, hiddenIds, true);
        QJsonArray arr;
        for (const auto& o : items)
            arr.append(o);
        return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    }

    void CPlacesController::addBookmark(const QString& path) {
        if (const auto res = CXdgCollectionsStore::addBookmark(std::filesystem::path(path.toStdString())); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
        loadPlaces();
    }

    void CPlacesController::removeBookmark(const QString& path) {
        if (const auto res = CXdgCollectionsStore::removeBookmark(std::filesystem::path(path.toStdString())); !res.has_value())
            emit notify(QStringLiteral("error"), res.error().toQString());
        loadPlaces();
    }

    bool CPlacesController::isBookmarked(const QString& path) const {
        const std::filesystem::path target(path.toStdString());
        for (const auto& bm : CXdgCollectionsStore::bookmarks()) {
            if (bm.path() == target)
                return true;
        }
        return false;
    }

    void CPlacesController::editPlace(const QString& id, const QString& name, const QString& path) {
        if (id.startsWith(QLatin1StringView("bookmark:"))) {
            const std::filesystem::path p = path.isEmpty() ? std::filesystem::path(id.mid(9).toStdString()) : std::filesystem::path(path.toStdString());
            (void)CXdgCollectionsStore::renameBookmark(p, name.toStdString());
        }
        loadPlaces();
    }

    void CPlacesController::movePlace(const QString& id, int targetIdx) {
        const auto               hiddenIds = loadHiddenPlacesSet();
        const auto               ctx       = mContextProvider ? mContextProvider() : SPlacesContext{};
        auto                     items     = buildStandardAndBookmarkPlaces(ctx.pcName, ctx.hostname, ctx.deviceType, hiddenIds, true);
        std::vector<std::string> ids;
        ids.reserve(items.size());
        for (const auto& o : items)
            ids.push_back(o.value(QStringLiteral("id")).toString().toStdString());
        const std::string target = id.toStdString();
        const auto        it     = std::ranges::find(ids, target);
        if (it != ids.end() && !ids.empty()) {
            const std::size_t clamped = static_cast<std::size_t>(std::clamp(targetIdx, 0, static_cast<int>(ids.size()) - 1));
            ids.erase(it);
            ids.insert(ids.begin() + static_cast<std::ptrdiff_t>(clamped), target);
            QJsonArray arr;
            for (const auto& s : ids)
                arr.append(QString::fromStdString(s));
            QJsonObject cfg = loadPlacesConfigObj();
            cfg.insert(QStringLiteral("order"), arr);
            savePlacesConfigObj(cfg);
        }
        loadPlaces();
    }

    void CPlacesController::setPlaceHidden(const QString& id, bool hidden) {
        auto hiddenIds = loadHiddenPlacesSet();
        if (hidden)
            hiddenIds.insert(id.toStdString());
        else
            hiddenIds.erase(id.toStdString());
        QJsonArray arr;
        for (const auto& s : hiddenIds)
            arr.append(QString::fromStdString(s));
        QJsonObject cfg = loadPlacesConfigObj();
        cfg.insert(QStringLiteral("hidden"), arr);
        savePlacesConfigObj(cfg);
        loadPlaces();
    }

    void CPlacesController::resetPlaces() {
        QJsonObject cfg;
        cfg.insert(QStringLiteral("hidden"), QJsonArray{});
        cfg.insert(QStringLiteral("order"), QJsonArray{});
        savePlacesConfigObj(cfg);
        loadPlaces();
    }

    QString CPlacesController::userDir(const QString& key) const {
        if (key == QLatin1StringView("HOME"))
            return QString::fromStdString(homeDir().string());
        if (const auto p = CXdgUserDirs::userDir(key.toStdString()))
            return QString::fromStdString(p->string());
        return QString::fromStdString(homeDir().string());
    }

    void CPlacesController::refreshFrequentDirs() {
        const auto token = mDispatcher.token();
        runBulk([this, token]() {
            QJsonArray arr;
            for (const auto& dir : CVisitTracker::frequent(12)) {
                const std::filesystem::path p(dir);
                std::error_code             ec;
                if (!std::filesystem::is_directory(p, ec) || ec)
                    continue;
                QJsonObject o;
                const auto  fname = p.filename().string();
                o.insert(QStringLiteral("name"), fname.empty() ? QStringLiteral("/") : QString::fromStdString(fname));
                o.insert(QStringLiteral("path"), QString::fromStdString(dir));
                o.insert(QStringLiteral("icon"), QStringLiteral("folder"));
                arr.append(o);
            }
            const QString next = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, next]() {
                if (next != mFrequentDirsJson) {
                    mFrequentDirsJson = next;
                    emit frequentDirsJsonChanged();
                }
            });
        });
    }

} // namespace loaf
