#include "KmtpClient.hpp"

#include "../../core/Message.hpp"
#include "../../core/Util.hpp"
#include "../../fs/file/Classifier.hpp"
#include "../../utils/DbusUtil.hpp"
#include "../../utils/UriUtil.hpp"

#include "qcoreapplication.h"
#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qdbusmetatype.h"
#include "qdbuspendingcall.h"
#include "qdbusunixfiledescriptor.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qstring.h"
#include "qthread.h"

#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <unordered_set>

namespace loaf {
    namespace {

        struct SKmtpServiceInfo {
            QString              service;
            QString              daemonPath;
            std::vector<QString> devicePaths;
        };

        std::vector<QString> extractObjectPaths(const QDBusMessage& reply) {
            std::vector<QString> out;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return out;
            for (const QDBusObjectPath& objPath : demarshalObjectPathList(reply.arguments().constFirst())) {
                if (!objPath.path().isEmpty())
                    out.push_back(objPath.path());
            }
            return out;
        }

        std::optional<SKmtpServiceInfo> findKmtpService(QDBusConnection& bus) {
            static const std::array<std::pair<QString, QString>, 3> kCandidates = {{
                {QStringLiteral("org.kde.kmtpd5"), QStringLiteral("/modules/kmtpd")},
                {QStringLiteral("org.kde.kiod6"), QStringLiteral("/modules/kmtpd")},
                {QStringLiteral("org.kde.kiod5"), QStringLiteral("/modules/kmtpd")},
            }};
            for (const auto& [service, daemonPath] : kCandidates) {
                QDBusMessage msg   = QDBusMessage::createMethodCall(service, daemonPath, QStringLiteral("org.kde.kmtp.Daemon"), QStringLiteral("listDevices"));
                const auto   reply = bus.call(msg, QDBus::Block, 1500);
                if (reply.type() == QDBusMessage::ReplyMessage)
                    return SKmtpServiceInfo{service, daemonPath, extractObjectPaths(reply)};
            }
            return std::nullopt;
        }

        QVariant dbusProperty(QDBusConnection& bus, const QString& service, const QString& path, const QString& iface, const QString& prop) {
            return readDbusProperty(bus, service, path, iface, prop, 2000);
        }

        std::optional<QString> findDevicePath(QDBusConnection& bus, const SKmtpServiceInfo& svc, std::string_view targetUdi) {
            for (const QString& devPath : svc.devicePaths) {
                const std::string udi = dbusProperty(bus, svc.service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("udi")).toString().toStdString();
                if (udi == targetUdi)
                    return devPath;
            }
            return std::nullopt;
        }

        std::optional<QString> findStoragePath(QDBusConnection& bus, const SKmtpServiceInfo& svc, const QString& devPath, std::string_view storageName) {
            QDBusMessage msg   = QDBusMessage::createMethodCall(svc.service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("listStorages"));
            const auto   reply = bus.call(msg, QDBus::Block, 2000);
            for (const QString& stPath : extractObjectPaths(reply)) {
                const std::string desc = dbusProperty(bus, svc.service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("description")).toString().toStdString();
                if (desc == storageName)
                    return stPath;
            }
            return std::nullopt;
        }

        std::string storageRelativePath(const SMtpLocation& loc) {
            std::string rel = "/";
            for (std::size_t i = 0; i < loc.dirs.size(); ++i) {
                if (i > 0)
                    rel.push_back('/');
                rel += loc.dirs[i];
            }
            return rel;
        }

    } // namespace

    std::vector<SMtpDevice> CMtpService::listDevices() {
        std::vector<SMtpDevice> out;
        QDBusConnection         bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return out;
        const auto svc = findKmtpService(bus);
        if (!svc)
            return out;

        for (const QString& devPath : svc->devicePaths) {
            const std::string udi  = dbusProperty(bus, svc->service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("udi")).toString().toStdString();
            const std::string name = dbusProperty(bus, svc->service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("friendlyName")).toString().toStdString();
            if (udi.empty())
                continue;
            std::uint64_t totalBytes = 0;
            std::uint64_t freeBytes  = 0;
            QDBusMessage  stMsg      = QDBusMessage::createMethodCall(svc->service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("listStorages"));
            const auto    stReply    = bus.call(stMsg, QDBus::Block, 2000);
            for (const QString& stPath : extractObjectPaths(stReply)) {
                totalBytes += dbusProperty(bus, svc->service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("maxCapacity")).toULongLong();
                freeBytes += dbusProperty(bus, svc->service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("freeSpaceInBytes")).toULongLong();
            }
            SMtpLocation root{udi, std::nullopt, {}};
            out.push_back(SMtpDevice{
                .udi        = udi,
                .name       = name.empty() ? "MTP Device" : name,
                .url        = root.url(),
                .totalBytes = totalBytes,
                .freeBytes  = freeBytes,
            });
        }
        return out;
    }

    TResult<std::vector<SFileEntry>> CMtpService::listLocation(const SMtpLocation& location) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return std::unexpected(SError::io("Session D-Bus unavailable for MTP"));
        const auto svc = findKmtpService(bus);
        if (!svc)
            return std::unexpected(SError::notFound("KDE MTP daemon (kmtpd) is not running"));
        const auto devPath = findDevicePath(bus, *svc, location.udi);
        if (!devPath)
            return std::unexpected(SError::notFound("MTP device is no longer connected"));

        std::vector<SFileEntry> out;
        if (location.isRoot()) {
            QDBusMessage stMsg   = QDBusMessage::createMethodCall(svc->service, *devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("listStorages"));
            const auto   stReply = bus.call(stMsg, QDBus::Block, 3000);
            for (const QString& stPath : extractObjectPaths(stReply)) {
                const std::string desc = dbusProperty(bus, svc->service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("description")).toString().toStdString();
                if (desc.empty())
                    continue;
                const auto childLoc = location.child(desc);
                if (!childLoc)
                    continue;
                const std::uint64_t total = dbusProperty(bus, svc->service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("maxCapacity")).toULongLong();
                out.push_back(SFileEntry{
                    .name        = desc,
                    .nameLower   = toLowerCopy(desc),
                    .path        = childLoc->url(),
                    .isDir       = true,
                    .isSymlink   = false,
                    .isHidden    = false,
                    .size        = total,
                    .modified    = 0,
                    .icon        = "hard-drive",
                    .systemIcon  = "drive-harddisk",
                    .category    = "folder",
                    .thumbable   = false,
                    .detail      = "MTP Storage",
                    .displayName = desc,
                });
            }
            return out;
        }

        const auto stPath = findStoragePath(bus, *svc, *devPath, *location.storage);
        if (!stPath)
            return std::unexpected(SError::notFound("MTP storage not found"));

        QDBusMessage listMsg = QDBusMessage::createMethodCall(svc->service, *stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("getFilesAndFolders"));
        listMsg << QString::fromStdString(storageRelativePath(location));
        const auto reply = bus.call(listMsg, QDBus::Block, 10000);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return std::unexpected(SError::io(reply.errorMessage().isEmpty() ? "Failed to list MTP directory" : reply.errorMessage().toStdString()));
        if (reply.arguments().size() >= 2 && reply.arguments().at(1).toInt() != 0)
            return std::unexpected(SError::io("Failed to list MTP directory"));

        const QVariant first = reply.arguments().constFirst();
        if (first.canConvert<QDBusArgument>()) {
            const QDBusArgument arg = first.value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd()) {
                // KMTPFile DBus struct: (u itemId, u parentId, u storageId, s filename, t filesize, x modificationdate, s filetype)
                quint32 itemId    = 0;
                quint32 parentId  = 0;
                quint32 storageId = 0;
                QString filename;
                quint64 filesize = 0;
                qint64  modDate  = 0;
                QString filetype;
                arg.beginStructure();
                arg >> itemId >> parentId >> storageId >> filename >> filesize >> modDate >> filetype;
                arg.endStructure();
                const std::string name = filename.toStdString();
                if (!isValidPathComponent(name))
                    continue;
                const auto childLoc = location.child(name);
                if (!childLoc)
                    continue;
                const bool isDir      = (filetype == QLatin1StringView("inode/directory"));
                const auto classified = CFileClassifier::classify(name, isDir);
                out.push_back(SFileEntry{
                    .name        = name,
                    .nameLower   = toLowerCopy(name),
                    .path        = childLoc->url(),
                    .isDir       = isDir,
                    .isSymlink   = false,
                    .isHidden    = name.starts_with('.'),
                    .size        = filesize,
                    .modified    = modDate,
                    .icon        = classified.icon,
                    .systemIcon  = classified.systemIcon,
                    .category    = classified.category,
                    .thumbable   = false,
                    .detail      = "MTP",
                    .displayName = name,
                });
            }
            arg.endArray();
        }
        return out;
    }

    TResult<std::filesystem::path> CMtpService::downloadToTemp(const SMtpLocation& location) {
        if (!location.storage || location.dirs.empty())
            return std::unexpected(SError::invalidArgument("Not an MTP file path"));
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected())
            return std::unexpected(SError::io("Session D-Bus unavailable for MTP"));
        const auto svc = findKmtpService(bus);
        if (!svc)
            return std::unexpected(SError::notFound("KDE MTP daemon (kmtpd) is not running"));
        const auto devPath = findDevicePath(bus, *svc, location.udi);
        if (!devPath)
            return std::unexpected(SError::notFound("MTP device disconnected"));
        const auto stPath = findStoragePath(bus, *svc, *devPath, *location.storage);
        if (!stPath)
            return std::unexpected(SError::notFound("MTP storage not found"));

        const auto      cacheDir = cacheHome() / "loaf" / "mtp-preview";
        std::error_code ec;
        std::filesystem::create_directories(cacheDir, ec);
        const std::string safeName = sanitizeFilename(location.dirs.back());
        const auto        dest     = cacheDir / findUniqueLocalName(cacheDir, safeName);

        const int         rawFd = ::open(dest.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (rawFd < 0)
            return std::unexpected(SError::io("Could not create temporary MTP preview file"));
        CScopedFd               scopedFd(rawFd);
        QDBusUnixFileDescriptor dbusFd(scopedFd.get());
        QDBusMessage            msg = QDBusMessage::createMethodCall(svc->service, *stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("getFileToFileDescriptor"));
        msg << QVariant::fromValue(dbusFd) << QString::fromStdString(storageRelativePath(location));
        const auto reply = bus.call(msg, QDBus::Block, 30000);
        if (reply.type() != QDBusMessage::ReplyMessage) {
            std::filesystem::remove(dest, ec);
            return std::unexpected(SError::io(reply.errorMessage().isEmpty() ? "MTP download failed" : reply.errorMessage().toStdString()));
        }
        return dest;
    }

    namespace {

        void asyncSessionMtpCall(const QDBusMessage& msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply) {
            asyncDbusCall(QDBusConnection::sessionBus(), msg, timeoutMs, std::move(onReply));
        }

        void asyncDbusProperty(const QString& service, const QString& path, const QString& iface, const QString& prop, std::move_only_function<void(QVariant)> onValue) {
            QDBusMessage msg = QDBusMessage::createMethodCall(service, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
            msg << iface << prop;
            asyncSessionMtpCall(msg, 2000, [onValue = std::move(onValue)](const QDBusMessage& reply) mutable {
                if (!onValue)
                    return;
                if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                    onValue({});
                    return;
                }
                onValue(unwrapDbusVariant(reply.arguments().constFirst()));
            });
        }

        void asyncFindKmtpService(std::size_t idx, std::move_only_function<void(std::optional<SKmtpServiceInfo>, std::vector<QString>)> onFound) {
            static const std::array<std::pair<QString, QString>, 3> kCandidates = {{
                {QStringLiteral("org.kde.kmtpd5"), QStringLiteral("/modules/kmtpd")},
                {QStringLiteral("org.kde.kiod6"), QStringLiteral("/modules/kmtpd")},
                {QStringLiteral("org.kde.kiod5"), QStringLiteral("/modules/kmtpd")},
            }};
            if (idx >= kCandidates.size()) {
                if (onFound)
                    onFound(std::nullopt, {});
                return;
            }
            const SKmtpServiceInfo cand{kCandidates[idx].first, kCandidates[idx].second, {}};
            QDBusMessage           msg = QDBusMessage::createMethodCall(cand.service, cand.daemonPath, QStringLiteral("org.kde.kmtp.Daemon"), QStringLiteral("listDevices"));
            asyncSessionMtpCall(msg, 1500, [cand, idx, onFound = std::move(onFound)](const QDBusMessage& reply) mutable {
                if (reply.type() == QDBusMessage::ReplyMessage) {
                    if (onFound)
                        onFound(cand, extractObjectPaths(reply));
                    return;
                }
                asyncFindKmtpService(idx + 1, std::move(onFound));
            });
        }

        void asyncMatchDeviceUdi(const SKmtpServiceInfo& svc, std::vector<QString> devPaths, std::size_t idx, std::string targetUdi,
                                 std::move_only_function<void(std::optional<QString>)> onFound) {
            if (idx >= devPaths.size()) {
                if (onFound)
                    onFound(std::nullopt);
                return;
            }
            const QString devPath = devPaths[idx];
            asyncDbusProperty(svc.service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("udi"),
                              [svc, devPaths = std::move(devPaths), idx, targetUdi = std::move(targetUdi), devPath, onFound = std::move(onFound)](QVariant val) mutable {
                                  if (val.toString().toStdString() == targetUdi) {
                                      if (onFound)
                                          onFound(devPath);
                                      return;
                                  }
                                  asyncMatchDeviceUdi(svc, std::move(devPaths), idx + 1, std::move(targetUdi), std::move(onFound));
                              });
        }

        void asyncMatchStorageDesc(const SKmtpServiceInfo& svc, std::vector<QString> stPaths, std::size_t idx, std::string storageName,
                                   std::move_only_function<void(std::optional<QString>)> onFound) {
            if (idx >= stPaths.size()) {
                if (onFound)
                    onFound(std::nullopt);
                return;
            }
            const QString stPath = stPaths[idx];
            asyncDbusProperty(svc.service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("description"),
                              [svc, stPaths = std::move(stPaths), idx, storageName = std::move(storageName), stPath, onFound = std::move(onFound)](QVariant val) mutable {
                                  if (val.toString().toStdString() == storageName) {
                                      if (onFound)
                                          onFound(stPath);
                                      return;
                                  }
                                  asyncMatchStorageDesc(svc, std::move(stPaths), idx + 1, std::move(storageName), std::move(onFound));
                              });
        }

        struct SAsyncRootStorageState {
            SKmtpServiceInfo                                                svc;
            SMtpLocation                                                    location;
            std::vector<QString>                                            stPaths;
            std::size_t                                                     idx = 0;
            std::vector<SFileEntry>                                         out;
            std::move_only_function<void(TResult<std::vector<SFileEntry>>)> onFinished;
        };

        void collectNextRootStorage(std::shared_ptr<SAsyncRootStorageState> state) {
            if (!state)
                return;
            if (state->idx >= state->stPaths.size()) {
                if (state->onFinished)
                    state->onFinished(std::move(state->out));
                return;
            }
            const QString stPath = state->stPaths[state->idx++];
            asyncDbusProperty(state->svc.service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("description"), [state, stPath](QVariant descVal) mutable {
                const std::string desc = descVal.toString().toStdString();
                if (desc.empty()) {
                    collectNextRootStorage(std::move(state));
                    return;
                }
                const auto childLoc = state->location.child(desc);
                if (!childLoc) {
                    collectNextRootStorage(std::move(state));
                    return;
                }
                asyncDbusProperty(state->svc.service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("maxCapacity"),
                                  [state, desc, childUrl = childLoc->url()](QVariant capVal) mutable {
                                      state->out.push_back(SFileEntry{
                                          .name        = desc,
                                          .nameLower   = toLowerCopy(desc),
                                          .path        = childUrl,
                                          .isDir       = true,
                                          .isSymlink   = false,
                                          .isHidden    = false,
                                          .size        = capVal.toULongLong(),
                                          .modified    = 0,
                                          .icon        = "hard-drive",
                                          .systemIcon  = "drive-harddisk",
                                          .category    = "folder",
                                          .thumbable   = false,
                                          .detail      = "MTP Storage",
                                          .displayName = desc,
                                      });
                                      collectNextRootStorage(std::move(state));
                                  });
            });
        }

        struct SAsyncListDevicesState {
            SKmtpServiceInfo                                       svc;
            std::vector<QString>                                   devPaths;
            std::size_t                                            devIdx = 0;
            std::vector<SMtpDevice>                                out;
            std::move_only_function<void(std::vector<SMtpDevice>)> onFinished;
        };

        void collectNextMtpDevice(std::shared_ptr<SAsyncListDevicesState> state);

        void collectNextStorageStats(std::shared_ptr<SAsyncListDevicesState> state, std::string udi, std::string name, std::vector<QString> stPaths, std::size_t stIdx,
                                     std::uint64_t totalBytes, std::uint64_t freeBytes) {
            if (!state)
                return;
            if (stIdx >= stPaths.size()) {
                SMtpLocation root{udi, std::nullopt, {}};
                state->out.push_back(SMtpDevice{
                    .udi        = std::move(udi),
                    .name       = name.empty() ? "MTP Device" : std::move(name),
                    .url        = root.url(),
                    .totalBytes = totalBytes,
                    .freeBytes  = freeBytes,
                });
                collectNextMtpDevice(std::move(state));
                return;
            }
            const QString stPath = stPaths[stIdx];
            asyncDbusProperty(state->svc.service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("maxCapacity"),
                              [state, udi = std::move(udi), name = std::move(name), stPaths = std::move(stPaths), stIdx, stPath, totalBytes, freeBytes](QVariant capVal) mutable {
                                  const std::uint64_t nextTotal = totalBytes + capVal.toULongLong();
                                  asyncDbusProperty(
                                      state->svc.service, stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("freeSpaceInBytes"),
                                      [state, udi = std::move(udi), name = std::move(name), stPaths = std::move(stPaths), stIdx, nextTotal, freeBytes](QVariant freeVal) mutable {
                                          collectNextStorageStats(std::move(state), std::move(udi), std::move(name), std::move(stPaths), stIdx + 1, nextTotal,
                                                                  freeBytes + freeVal.toULongLong());
                                      });
                              });
        }

        void collectNextMtpDevice(std::shared_ptr<SAsyncListDevicesState> state) {
            if (!state)
                return;
            if (state->devIdx >= state->devPaths.size()) {
                if (state->onFinished)
                    state->onFinished(std::move(state->out));
                return;
            }
            const QString devPath = state->devPaths[state->devIdx++];
            asyncDbusProperty(state->svc.service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("udi"), [state, devPath](QVariant udiVal) mutable {
                const std::string udi = udiVal.toString().toStdString();
                if (udi.empty()) {
                    collectNextMtpDevice(std::move(state));
                    return;
                }
                asyncDbusProperty(
                    state->svc.service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("friendlyName"), [state, devPath, udi](QVariant nameVal) mutable {
                        std::string  name  = nameVal.toString().toStdString();
                        QDBusMessage stMsg = QDBusMessage::createMethodCall(state->svc.service, devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("listStorages"));
                        asyncSessionMtpCall(stMsg, 2000, [state, udi, name = std::move(name)](const QDBusMessage& stReply) mutable {
                            collectNextStorageStats(std::move(state), udi, std::move(name), extractObjectPaths(stReply), 0, 0, 0);
                        });
                    });
            });
        }

    } // namespace

    void CMtpService::startListDevices(std::move_only_function<void(std::vector<SMtpDevice>)> onFinished) {
        QCoreApplication* app = QCoreApplication::instance();
        if (app == nullptr) {
            if (onFinished)
                onFinished({});
            return;
        }
        if (QThread::currentThread() != app->thread()) {
            QPointer<QCoreApplication> guard(app);
            QMetaObject::invokeMethod(
                app,
                [guard, onFinished = std::move(onFinished)]() mutable {
                    if (!guard) {
                        if (onFinished)
                            onFinished({});
                        return;
                    }
                    startListDevices(std::move(onFinished));
                },
                Qt::QueuedConnection);
            return;
        }
        if (!QDBusConnection::sessionBus().isConnected()) {
            if (onFinished)
                onFinished({});
            return;
        }
        asyncFindKmtpService(0, [onFinished = std::move(onFinished)](std::optional<SKmtpServiceInfo> svc, std::vector<QString> devPaths) mutable {
            if (!svc || devPaths.empty()) {
                if (onFinished)
                    onFinished({});
                return;
            }
            auto state        = std::make_shared<SAsyncListDevicesState>();
            state->svc        = std::move(*svc);
            state->devPaths   = std::move(devPaths);
            state->onFinished = std::move(onFinished);
            collectNextMtpDevice(std::move(state));
        });
    }

    void CMtpService::startListLocation(SMtpLocation location, std::move_only_function<void(TResult<std::vector<SFileEntry>>)> onFinished) {
        if (!QDBusConnection::sessionBus().isConnected()) {
            if (onFinished)
                onFinished(std::unexpected(SError::io("Session D-Bus unavailable for MTP")));
            return;
        }
        asyncFindKmtpService(0, [location = std::move(location), onFinished = std::move(onFinished)](std::optional<SKmtpServiceInfo> svc, std::vector<QString> devPaths) mutable {
            if (!svc) {
                if (onFinished)
                    onFinished(std::unexpected(SError::notFound("KDE MTP daemon (kmtpd) is not running")));
                return;
            }
            asyncMatchDeviceUdi(
                *svc, std::move(devPaths), 0, location.udi,
                [svc = *svc, location = std::move(location), onFinished = std::move(onFinished)](std::optional<QString> devPath) mutable {
                    if (!devPath) {
                        if (onFinished)
                            onFinished(std::unexpected(SError::notFound("MTP device is no longer connected")));
                        return;
                    }
                    QDBusMessage stMsg = QDBusMessage::createMethodCall(svc.service, *devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("listStorages"));
                    asyncSessionMtpCall(stMsg, 3000, [svc, location = std::move(location), onFinished = std::move(onFinished)](const QDBusMessage& stReply) mutable {
                        std::vector<QString> stPaths = extractObjectPaths(stReply);
                        if (location.isRoot()) {
                            auto state        = std::make_shared<SAsyncRootStorageState>();
                            state->svc        = svc;
                            state->location   = std::move(location);
                            state->stPaths    = std::move(stPaths);
                            state->onFinished = std::move(onFinished);
                            collectNextRootStorage(std::move(state));
                            return;
                        }
                        asyncMatchStorageDesc(
                            svc, std::move(stPaths), 0, *location.storage,
                            [svc, location = std::move(location), onFinished = std::move(onFinished)](std::optional<QString> stPath) mutable {
                                if (!stPath) {
                                    if (onFinished)
                                        onFinished(std::unexpected(SError::notFound("MTP storage not found")));
                                    return;
                                }
                                QDBusMessage listMsg =
                                    QDBusMessage::createMethodCall(svc.service, *stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("getFilesAndFolders"));
                                listMsg << QString::fromStdString(storageRelativePath(location));
                                asyncSessionMtpCall(listMsg, 10000, [location = std::move(location), onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
                                    if (!onFinished)
                                        return;
                                    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                                        onFinished(
                                            std::unexpected(SError::io(reply.errorMessage().isEmpty() ? "Failed to list MTP directory" : reply.errorMessage().toStdString())));
                                        return;
                                    }
                                    if (reply.arguments().size() >= 2 && reply.arguments().at(1).toInt() != 0) {
                                        onFinished(std::unexpected(SError::io("Failed to list MTP directory")));
                                        return;
                                    }
                                    std::vector<SFileEntry> out;
                                    const QVariant          first = reply.arguments().constFirst();
                                    if (first.canConvert<QDBusArgument>()) {
                                        const QDBusArgument arg = first.value<QDBusArgument>();
                                        arg.beginArray();
                                        while (!arg.atEnd()) {
                                            quint32 itemId    = 0;
                                            quint32 parentId  = 0;
                                            quint32 storageId = 0;
                                            QString filename;
                                            quint64 filesize = 0;
                                            qint64  modDate  = 0;
                                            QString filetype;
                                            arg.beginStructure();
                                            arg >> itemId >> parentId >> storageId >> filename >> filesize >> modDate >> filetype;
                                            arg.endStructure();
                                            const std::string name = filename.toStdString();
                                            if (!isValidPathComponent(name))
                                                continue;
                                            const auto childLoc = location.child(name);
                                            if (!childLoc)
                                                continue;
                                            const bool isDir      = (filetype == QLatin1StringView("inode/directory"));
                                            const auto classified = CFileClassifier::classify(name, isDir);
                                            out.push_back(SFileEntry{
                                                .name        = name,
                                                .nameLower   = toLowerCopy(name),
                                                .path        = childLoc->url(),
                                                .isDir       = isDir,
                                                .isSymlink   = false,
                                                .isHidden    = name.starts_with('.'),
                                                .size        = filesize,
                                                .modified    = modDate,
                                                .icon        = classified.icon,
                                                .systemIcon  = classified.systemIcon,
                                                .category    = classified.category,
                                                .thumbable   = false,
                                                .detail      = "MTP",
                                                .displayName = name,
                                            });
                                        }
                                        arg.endArray();
                                    }
                                    onFinished(std::move(out));
                                });
                            });
                    });
                });
        });
    }

    void CMtpService::startDownloadToTemp(SMtpLocation location, std::move_only_function<void(TResult<std::filesystem::path>)> onFinished) {
        if (!location.storage || location.dirs.empty()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument("Not an MTP file path")));
            return;
        }
        if (!QDBusConnection::sessionBus().isConnected()) {
            if (onFinished)
                onFinished(std::unexpected(SError::io("Session D-Bus unavailable for MTP")));
            return;
        }
        asyncFindKmtpService(0, [location = std::move(location), onFinished = std::move(onFinished)](std::optional<SKmtpServiceInfo> svc, std::vector<QString> devPaths) mutable {
            if (!svc) {
                if (onFinished)
                    onFinished(std::unexpected(SError::notFound("KDE MTP daemon (kmtpd) is not running")));
                return;
            }
            asyncMatchDeviceUdi(
                *svc, std::move(devPaths), 0, location.udi,
                [svc = *svc, location = std::move(location), onFinished = std::move(onFinished)](std::optional<QString> devPath) mutable {
                    if (!devPath) {
                        if (onFinished)
                            onFinished(std::unexpected(SError::notFound("MTP device disconnected")));
                        return;
                    }
                    QDBusMessage stMsg = QDBusMessage::createMethodCall(svc.service, *devPath, QStringLiteral("org.kde.kmtp.Device"), QStringLiteral("listStorages"));
                    asyncSessionMtpCall(stMsg, 2000, [svc, location = std::move(location), onFinished = std::move(onFinished)](const QDBusMessage& stReply) mutable {
                        asyncMatchStorageDesc(
                            svc, extractObjectPaths(stReply), 0, *location.storage,
                            [svc, location = std::move(location), onFinished = std::move(onFinished)](std::optional<QString> stPath) mutable {
                                if (!stPath) {
                                    if (onFinished)
                                        onFinished(std::unexpected(SError::notFound("MTP storage not found")));
                                    return;
                                }
                                const auto      cacheDir = cacheHome() / "loaf" / "mtp-preview";
                                std::error_code ec;
                                std::filesystem::create_directories(cacheDir, ec);
                                const std::string safeName = sanitizeFilename(location.dirs.back());
                                const auto        dest     = cacheDir / findUniqueLocalName(cacheDir, safeName);

                                const int         rawFd = ::open(dest.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
                                if (rawFd < 0) {
                                    if (onFinished)
                                        onFinished(std::unexpected(SError::io("Could not create temporary MTP preview file")));
                                    return;
                                }
                                auto                    scopedFd = std::make_shared<CScopedFd>(rawFd);
                                QDBusUnixFileDescriptor dbusFd(scopedFd->get());
                                QDBusMessage            msg =
                                    QDBusMessage::createMethodCall(svc.service, *stPath, QStringLiteral("org.kde.kmtp.Storage"), QStringLiteral("getFileToFileDescriptor"));
                                msg << QVariant::fromValue(dbusFd) << QString::fromStdString(storageRelativePath(location));
                                asyncSessionMtpCall(msg, 30000, [dest, scopedFd = std::move(scopedFd), onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
                                    scopedFd.reset();
                                    if (!onFinished)
                                        return;
                                    if (reply.type() != QDBusMessage::ReplyMessage) {
                                        std::error_code rmEc;
                                        std::filesystem::remove(dest, rmEc);
                                        onFinished(std::unexpected(SError::io(reply.errorMessage().isEmpty() ? "MTP download failed" : reply.errorMessage().toStdString())));
                                        return;
                                    }
                                    onFinished(dest);
                                });
                            });
                    });
                });
        });
    }

} // namespace loaf
