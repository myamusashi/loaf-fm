#include "NetworkController.hpp"

#include "../desktop/DriveManager.hpp"
#include "../network/SmbDiscovery.hpp"
#include "Message.hpp"
#include "SettingsStore.hpp"
#include "Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <set>
#include <string>

namespace loaf {
    namespace {

        QJsonObject profileConfigToJson(const SNetworkProfile& p) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), QString::fromStdString(p.id));
            o.insert(QStringLiteral("protocol"), QString::fromLatin1(p.protocolStr()));
            o.insert(QStringLiteral("protocol_name"), QString::fromLatin1(p.protocolDisplayName()));
            o.insert(QStringLiteral("icon"), QString::fromLatin1(p.protocolIcon()));
            o.insert(QStringLiteral("name"), QString::fromStdString(p.name));
            o.insert(QStringLiteral("label"), QString::fromStdString(p.label()));
            o.insert(QStringLiteral("server"), QString::fromStdString(p.server));
            o.insert(QStringLiteral("share"), QString::fromStdString(p.share));
            o.insert(QStringLiteral("username"), QString::fromStdString(p.username));
            o.insert(QStringLiteral("domain"), QString::fromStdString(p.domain));
            o.insert(QStringLiteral("port"), p.port ? static_cast<int>(*p.port) : 0);
            o.insert(QStringLiteral("ssl"), p.ssl);
            o.insert(QStringLiteral("uri"), QString::fromStdString(CNetworkService::buildUri(p)));
            o.insert(QStringLiteral("connected"), false);
            o.insert(QStringLiteral("mount_point"), QString{});
            return o;
        }

        QJsonObject profileWithStatusToJson(const SNetworkProfile& p) {
            QJsonObject o         = profileConfigToJson(p);
            const auto  mp        = CNetworkService::findMountPoint(p);
            const bool  connected = mp.has_value();
            o.insert(QStringLiteral("connected"), connected);
            o.insert(QStringLiteral("mount_point"), connected ? QString::fromStdString(mp->string()) : QString{});
            if (connected) {
                if (const auto usage = CDriveManager::statvfsMount(mp->string())) {
                    const auto [total, used, free, pct] = CNetworkService::computeUsage(usage->first, usage->second);
                    o.insert(QStringLiteral("total_bytes"), static_cast<double>(total));
                    o.insert(QStringLiteral("used_bytes"), static_cast<double>(used));
                    o.insert(QStringLiteral("free_bytes"), static_cast<double>(free));
                    o.insert(QStringLiteral("percent"), pct);
                }
            }
            return o;
        }

        std::set<std::string> loadIgnoredSmbServers() {
            std::set<std::string> ignored;
            if (const auto raw = CSettingsStore::get("ignoredSmbServers")) {
                const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*raw));
                if (doc.isArray()) {
                    for (const QJsonValue& v : doc.array()) {
                        if (v.isString())
                            ignored.insert(CNetworkService::normalizedServer(v.toString().toStdString()));
                    }
                }
            }
            return ignored;
        }

        void saveIgnoredSmbServers(const std::set<std::string>& ignored) {
            QJsonArray arr;
            for (const auto& s : ignored)
                arr.append(QString::fromStdString(s));
            CSettingsStore::set("ignoredSmbServers", QJsonDocument(arr).toJson(QJsonDocument::Compact).toStdString());
        }

    } // namespace

    CNetworkController::CNetworkController(QObject* parent) : QObject(parent), mProbeGeneration(std::make_shared<std::atomic<std::uint64_t>>(0)), mDispatcher(this) {
        loadProfiles();
    }

    CNetworkController::~CNetworkController() {
        mProbeGeneration->fetch_add(1, std::memory_order_seq_cst);
        mDispatcher.invalidate();
    }

    void CNetworkController::loadProfiles() {
        mProfiles.clear();
        auto raw             = CSettingsStore::get("networkProfiles");
        bool migratedFromSmb = false;
        if (!raw.has_value()) {
            if (const auto legacy = CSettingsStore::get("smbProfiles"); legacy.has_value() && !legacy->empty() && *legacy != "[]") {
                raw             = legacy;
                migratedFromSmb = true;
            }
        }
        if (raw.has_value()) {
            const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromStdString(*raw));
            if (doc.isArray()) {
                for (const QJsonValue& v : doc.array()) {
                    const QJsonObject o = v.toObject();
                    SNetworkProfile   p;
                    p.id         = o.value(QStringLiteral("id")).toString().toStdString();
                    p.protocol   = o.value(QStringLiteral("protocol")).toString() == QLatin1StringView("webdav") ? ENetworkProtocol::Webdav : ENetworkProtocol::Smb;
                    p.name       = o.value(QStringLiteral("name")).toString().toStdString();
                    p.server     = o.value(QStringLiteral("server")).toString().toStdString();
                    p.share      = o.value(QStringLiteral("share")).toString().toStdString();
                    p.username   = o.value(QStringLiteral("username")).toString().toStdString();
                    p.domain     = o.value(QStringLiteral("domain")).toString().toStdString();
                    const int pt = o.value(QStringLiteral("port")).toInt();
                    if (pt > 0 && pt <= 65535)
                        p.port = static_cast<std::uint16_t>(pt);
                    p.ssl = o.value(QStringLiteral("ssl")).toBool(true);
                    if (!p.id.empty() && !p.server.empty())
                        mProfiles.push_back(std::move(p));
                }
            }
        }
        if (migratedFromSmb)
            saveProfiles();
        QJsonArray allArr;
        QJsonArray smbArr;
        for (const auto& p : mProfiles) {
            const QJsonObject o = profileConfigToJson(p);
            allArr.append(o);
            if (p.protocol == ENetworkProtocol::Smb)
                smbArr.append(o);
        }
        mNetworkProfilesJson = QString::fromUtf8(QJsonDocument(allArr).toJson(QJsonDocument::Compact));
        mSmbProfilesJson     = QString::fromUtf8(QJsonDocument(smbArr).toJson(QJsonDocument::Compact));
        emit networkProfilesJsonChanged();
        emit smbProfilesJsonChanged();
        probeMountStatusAsync();
    }

    void CNetworkController::probeMountStatusAsync() {
        const std::uint64_t gen = mProbeGeneration->fetch_add(1, std::memory_order_seq_cst) + 1;
        if (mProfiles.empty())
            return;
        auto profiles = mProfiles;
        auto genPtr   = mProbeGeneration;
        auto token    = mDispatcher.token();
        runBulk([this, token = std::move(token), gen, genPtr = std::move(genPtr), profiles = std::move(profiles)]() {
            if (genPtr->load(std::memory_order_seq_cst) != gen)
                return;
            QJsonArray allArr;
            QJsonArray smbArr;
            for (const auto& p : profiles) {
                if (genPtr->load(std::memory_order_seq_cst) != gen || workerStopRequested())
                    return;
                const QJsonObject o = profileWithStatusToJson(p);
                allArr.append(o);
                if (p.protocol == ENetworkProtocol::Smb)
                    smbArr.append(o);
            }
            const QString nextAll = QString::fromUtf8(QJsonDocument(allArr).toJson(QJsonDocument::Compact));
            const QString nextSmb = QString::fromUtf8(QJsonDocument(smbArr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, gen, genPtr, nextAll, nextSmb]() {
                if (genPtr->load(std::memory_order_seq_cst) != gen)
                    return;
                if (mNetworkProfilesJson != nextAll) {
                    mNetworkProfilesJson = nextAll;
                    emit networkProfilesJsonChanged();
                    emit placesRefreshNeeded();
                }
                if (mSmbProfilesJson != nextSmb) {
                    mSmbProfilesJson = nextSmb;
                    emit smbProfilesJsonChanged();
                }
            });
        });
    }

    void CNetworkController::refreshMountStatus() {
        probeMountStatusAsync();
    }

    void CNetworkController::saveProfiles() const {
        QJsonArray arr;
        for (const auto& p : mProfiles)
            arr.append(profileConfigToJson(p));
        CSettingsStore::set("networkProfiles", QJsonDocument(arr).toJson(QJsonDocument::Compact).toStdString());
        if (const auto legacy = CSettingsStore::get("smbProfiles"); legacy.has_value() && !legacy->empty() && *legacy != "[]")
            CSettingsStore::set("smbProfiles", "[]");
    }

    QString CNetworkController::saveProfile(const QString& id, const QString& protocol, const QString& name, const QString& server, const QString& share, const QString& username,
                                            const QString& domain, int port, bool ssl) {
        const std::string srv = server.trimmed().toStdString();
        if (srv.empty())
            return {};
        SNetworkProfile prof;
        prof.id       = id.isEmpty() ? std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) : id.toStdString();
        prof.protocol = (protocol == QLatin1StringView("webdav")) ? ENetworkProtocol::Webdav : ENetworkProtocol::Smb;
        prof.name     = name.trimmed().toStdString();
        prof.server   = srv;
        prof.share    = share.trimmed().toStdString();
        prof.username = username.trimmed().toStdString();
        prof.domain   = domain.trimmed().toStdString();
        if (port > 0 && port <= 65535)
            prof.port = static_cast<std::uint16_t>(port);
        prof.ssl = ssl;

        bool replaced = false;
        for (auto& existing : mProfiles) {
            if (existing.id == prof.id) {
                existing = prof;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            mProfiles.push_back(prof);

        saveProfiles();
        loadProfiles();
        emit placesRefreshNeeded();
        return QString::fromStdString(prof.id);
    }

    void CNetworkController::removeProfile(const QString& id) {
        const std::string target = id.toStdString();
        std::erase_if(mProfiles, [&](const SNetworkProfile& p) { return p.id == target; });
        saveProfiles();
        loadProfiles();
        emit placesRefreshNeeded();
    }

    void CNetworkController::connectProfile(const QString& id, const QString& password, bool remember) {
        const std::string pw = password.toStdString();
        connectProfileImpl(id, pw.empty() ? std::nullopt : std::optional<std::string>(pw), remember, EMountAuthMode::Auto, !pw.empty());
    }

    void CNetworkController::connectProfileWithAuth(const QString& id, const QString& password, bool remember, bool asGuest) {
        if (asGuest) {
            connectProfileImpl(id, std::nullopt, false, EMountAuthMode::Guest, true);
            return;
        }
        connectProfileImpl(id, std::optional<std::string>(password.toStdString()), remember, EMountAuthMode::ExplicitPassword, true);
    }

    void CNetworkController::connectProfileImpl(const QString& id, std::optional<std::string> password, bool remember, EMountAuthMode mode, bool isExplicitSubmit) {
        const std::string target = id.toStdString();
        for (const auto& p : mProfiles) {
            if (p.id != target)
                continue;
            const SNetworkProfile prof  = p;
            const auto            token = mDispatcher.token();
            emit                  notify(QStringLiteral("info"), SMessage::key(EMessageKey::OpSmbConnecting).text(prof.label()).toQString());
            CNetworkService::startMountProfile(
                prof, std::move(password), remember,
                [this, token, prof, isExplicitSubmit](SMountResult res) mutable {
                    CGuiDispatcher::post(token, [this, prof, isExplicitSubmit, res = std::move(res)]() {
                        if (res.ok) {
                            probeMountStatusAsync();
                            emit placesRefreshNeeded();
                            if (!res.mountPoint.empty()) {
                                if (res.passwordSaveFailed)
                                    emit notify(QStringLiteral("error"), SMessage::key(EMessageKey::NotifyKeyringError).toQString());
                                else
                                    emit notify(QStringLiteral("success"), SMessage::key(EMessageKey::OutcomeSmbConnected).text(prof.label()).toQString());
                                emit smbMounted(QString::fromStdString(prof.id), QString::fromStdString(res.mountPoint));
                            } else {
                                const auto key =
                                    prof.protocol == ENetworkProtocol::Smb ? EMessageKey::NetworkErrorSmbLocalMountUnavailable : EMessageKey::NetworkErrorFolderNotFound;
                                emit notify(QStringLiteral("error"), SMessage::key(key).text(prof.label()).toQString());
                            }
                            return;
                        }
                        if (res.authRequired) {
                            QJsonObject req;
                            req.insert(QStringLiteral("kind"), prof.protocol == ENetworkProtocol::Smb ? QStringLiteral("smb") : QStringLiteral("network"));
                            req.insert(QStringLiteral("id"), QString::fromStdString(prof.id));
                            req.insert(QStringLiteral("server"), QString::fromStdString(prof.server));
                            req.insert(QStringLiteral("username"), QString::fromStdString(prof.username));
                            req.insert(QStringLiteral("error"), isExplicitSubmit);
                            emit passwordRequired(QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)));
                            return;
                        }
                        emit notify(QStringLiteral("error"), QString::fromStdString(res.error));
                    });
                },
                mode);
            return;
        }
    }

    void CNetworkController::disconnectProfile(const QString& id) {
        const std::string target = id.toStdString();
        for (const auto& p : mProfiles) {
            if (p.id != target)
                continue;
            const SNetworkProfile prof  = p;
            const auto            token = mDispatcher.token();
            CNetworkService::startUnmountProfile(prof, [this, token](TResult<void> res) mutable {
                CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                    probeMountStatusAsync();
                    emit placesRefreshNeeded();
                    if (!res.has_value())
                        emit notify(QStringLiteral("error"), res.error().toQString());
                });
            });
            return;
        }
    }

    void CNetworkController::refreshSmbDiscovery() {
        if (!mSmbDiscoveryEnabled || mSmbDiscoveryScanning)
            return;
        mSmbDiscoveryScanning = true;
        emit       smbDiscoveryScanningChanged();
        const auto token = mDispatcher.token();
        CSmbDiscovery::startDiscoverSmbServers([this, token](std::vector<SDiscoveredServer> discovered) mutable {
            runInteractive([this, token, discovered = std::move(discovered)]() {
                const auto ignored = loadIgnoredSmbServers();
                QJsonArray arr;
                for (const auto& srv : discovered) {
                    if (ignored.contains(CNetworkService::normalizedServer(srv.server)))
                        continue;
                    QJsonObject o;
                    o.insert(QStringLiteral("server"), QString::fromStdString(srv.server));
                    o.insert(QStringLiteral("name"), QString::fromStdString(srv.name));
                    o.insert(QStringLiteral("address"), QString::fromStdString(srv.address));
                    o.insert(QStringLiteral("source"), QString::fromStdString(srv.source));
                    QJsonArray shares;
                    for (const auto& sh : srv.shares)
                        shares.append(QString::fromStdString(sh));
                    o.insert(QStringLiteral("shares"), shares);
                    arr.append(o);
                }
                const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
                CGuiDispatcher::post(token, [this, json]() {
                    mSmbDiscoveryScanning = false;
                    emit smbDiscoveryScanningChanged();
                    if (mSmbDiscoveredJson != json) {
                        mSmbDiscoveredJson = json;
                        emit smbDiscoveredJsonChanged();
                    }
                });
            });
        });
    }

    void CNetworkController::setSmbDiscoveryEnabled(bool enabled) {
        mSmbDiscoveryEnabled = enabled;
    }

    void CNetworkController::addSmbDiscovered(const QString& server, const QString& share) {
        (void)saveProfile({}, QStringLiteral("smb"), share.isEmpty() ? server : share, server, share, {}, {}, 0, false);
    }

    void CNetworkController::ignoreSmbServer(const QString& server) {
        const std::string norm = CNetworkService::normalizedServer(server.toStdString());
        if (norm.empty())
            return;
        auto ignored = loadIgnoredSmbServers();
        ignored.insert(norm);
        saveIgnoredSmbServers(ignored);
        refreshSmbDiscovery();
    }

    void CNetworkController::unignoreSmbServer(const QString& server) {
        const std::string norm = CNetworkService::normalizedServer(server.toStdString());
        if (norm.empty())
            return;
        auto ignored = loadIgnoredSmbServers();
        ignored.erase(norm);
        saveIgnoredSmbServers(ignored);
        refreshSmbDiscovery();
    }

} // namespace loaf
