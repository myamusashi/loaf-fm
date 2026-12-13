#include "UdisksClient.hpp"

#include "../core/Message.hpp"
#include "../core/ScopedFd.hpp"

#include "qbytearray.h"
#include "qcoreapplication.h"
#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbuserror.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qdbuspendingcall.h"
#include "qdbusunixfiledescriptor.h"
#include "qlist.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qstring.h"
#include "qthread.h"
#include "qvariant.h"

#include <fcntl.h>

#include <cctype>
#include <filesystem>
#include <format>

namespace loaf {
    namespace {

        constexpr int kListTimeoutMs        = 5000;
        constexpr int kActionTimeoutMs      = 25000;
        constexpr int kOpenDeviceTimeoutMs  = 120000;
        constexpr int kQuickFormatTimeoutMs = 180000;
        constexpr int kZeroEraseTimeoutMs   = 3600000;

        void          scrubString(std::string& secret) noexcept {
            volatile char* ptr = secret.data();
            for (std::size_t i = 0; i < secret.size(); ++i)
                ptr[i] = '\0';
            secret.clear();
        }

        QVariantMap buildFormatOptionMap(SUdisksFormatOptions& options) {
            QVariantMap opts;
            if (!options.label.empty())
                opts.insert(QStringLiteral("label"), QString::fromUtf8(options.label.data(), static_cast<qsizetype>(options.label.size())));
            if (options.eraseZero)
                opts.insert(QStringLiteral("erase"), QStringLiteral("zero"));
            if (options.takeOwnership)
                opts.insert(QStringLiteral("take-ownership"), true);
            if (options.updatePartitionType)
                opts.insert(QStringLiteral("update-partition-type"), true);
            if (!options.encryptPassphrase.empty()) {
                opts.insert(QStringLiteral("encrypt.passphrase"), QString::fromUtf8(options.encryptPassphrase.data(), static_cast<qsizetype>(options.encryptPassphrase.size())));
                if (!options.encryptType.empty())
                    opts.insert(QStringLiteral("encrypt.type"), QString::fromStdString(options.encryptType));
            }
            scrubString(options.encryptPassphrase);
            return opts;
        }

        QString udisksService() {
            return QStringLiteral("org.freedesktop.UDisks2");
        }

        QString udisksRootPath() {
            return QStringLiteral("/org/freedesktop/UDisks2");
        }

        std::string stripNulBytes(QByteArray bytes) {
            while (bytes.endsWith('\0'))
                bytes.chop(1);
            return bytes.toStdString();
        }

        std::string demarshalBytePath(const QVariant& value) {
            if (!value.isValid())
                return {};
            if (value.userType() == qMetaTypeId<QDBusArgument>()) {
                QByteArray bytes;
                value.value<QDBusArgument>() >> bytes;
                return stripNulBytes(std::move(bytes));
            }
            return stripNulBytes(value.toByteArray());
        }

        std::vector<std::string> demarshalBytePathList(const QVariant& value) {
            std::vector<std::string> out;
            if (!value.isValid())
                return out;
            if (value.userType() == qMetaTypeId<QDBusArgument>()) {
                const QDBusArgument arg = value.value<QDBusArgument>();
                arg.beginArray();
                while (!arg.atEnd()) {
                    QByteArray bytes;
                    arg >> bytes;
                    std::string path = stripNulBytes(std::move(bytes));
                    if (!path.empty())
                        out.push_back(std::move(path));
                }
                arg.endArray();
                return out;
            }
            for (const QByteArray& bytes : value.value<QList<QByteArray>>()) {
                std::string path = stripNulBytes(bytes);
                if (!path.empty())
                    out.push_back(std::move(path));
            }
            return out;
        }

        std::string demarshalObjectPath(const QVariant& value) {
            if (!value.isValid())
                return {};
            if (value.userType() == qMetaTypeId<QDBusArgument>()) {
                QDBusObjectPath path;
                value.value<QDBusArgument>() >> path;
                return path.path().toStdString();
            }
            if (value.canConvert<QDBusObjectPath>())
                return value.value<QDBusObjectPath>().path().toStdString();
            return value.toString().toStdString();
        }

        std::string unescapeObjectDevice(std::string_view objPath) {
            static constexpr std::string_view kPrefix = "/org/freedesktop/UDisks2/block_devices/";
            if (!objPath.starts_with(kPrefix))
                return {};
            const std::string_view encoded = objPath.substr(kPrefix.size());
            std::string            name;
            name.reserve(encoded.size());
            const auto hexVal = [](char c) -> int {
                if (c >= '0' && c <= '9')
                    return c - '0';
                if (c >= 'a' && c <= 'f')
                    return 10 + (c - 'a');
                if (c >= 'A' && c <= 'F')
                    return 10 + (c - 'A');
                return -1;
            };
            for (std::size_t i = 0; i < encoded.size(); ++i) {
                if (encoded[i] == '_' && i + 2 < encoded.size()) {
                    const int hi = hexVal(encoded[i + 1]);
                    const int lo = hexVal(encoded[i + 2]);
                    if (hi >= 0 && lo >= 0) {
                        name.push_back(static_cast<char>((hi << 4) | lo));
                        i += 2;
                        continue;
                    }
                }
                name.push_back(encoded[i]);
            }
            return name.empty() ? std::string{} : ("/dev/" + name);
        }

        SError mapDbusError(const QDBusMessage& reply, EMessageKey fallbackKey) {
            const QString errName = reply.errorName();
            if (errName == QLatin1StringView("org.freedesktop.DBus.Error.ServiceUnknown") || errName == QLatin1StringView("org.freedesktop.DBus.Error.NameHasNoOwner") ||
                errName == QLatin1StringView("org.freedesktop.DBus.Error.Disconnected")) {
                return SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString());
            }
            if (errName == QLatin1StringView("org.freedesktop.UDisks2.Error.NotAuthorizedDismissed"))
                return {EErrorCode::Cancelled, SMessage::key(EMessageKey::DriveErrorAuthCancelled).toJsonString()};
            if (errName == QLatin1StringView("org.freedesktop.UDisks2.Error.Cancelled"))
                return {EErrorCode::Cancelled, SMessage::key(EMessageKey::OutcomeDriveFormatCancelled).toJsonString()};
            if (errName == QLatin1StringView("org.freedesktop.UDisks2.Error.DeviceBusy"))
                return SError::io(SMessage::key(EMessageKey::DriveErrorDeviceBusy).toJsonString());
            const QString errMsg = reply.errorMessage().trimmed();
            if (!errMsg.isEmpty())
                return SError::io(SMessage::raw(errMsg.toStdString()).toJsonString());
            return SError::io(SMessage::key(fallbackKey).toJsonString());
        }

        bool isValidBlockDevice(std::string_view device) {
            return device.starts_with("/dev/");
        }

        std::string resolveBlockObjectPath(std::string_view deviceOrObj) {
            if (deviceOrObj.starts_with("/org/freedesktop/UDisks2/block_devices/"))
                return std::string(deviceOrObj);
            if (isValidBlockDevice(deviceOrObj))
                return CUdisksClient::blockObjectPath(deviceOrObj);
            return {};
        }

        TResult<SUdisksSnapshot> parseManagedObjectsReply(const QDBusMessage& reply) {
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));

            const QVariant first = reply.arguments().constFirst();
            if (first.userType() != qMetaTypeId<QDBusArgument>())
                return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString()));

            SUdisksSnapshot     snapshot;
            const QDBusArgument rootArg = first.value<QDBusArgument>();
            rootArg.beginMap();
            while (!rootArg.atEnd()) {
                rootArg.beginMapEntry();
                QDBusObjectPath objPath;
                rootArg >> objPath;

                QMap<QString, QVariantMap> ifaces;
                rootArg.beginMap();
                while (!rootArg.atEnd()) {
                    rootArg.beginMapEntry();
                    QString     ifaceName;
                    QVariantMap props;
                    rootArg >> ifaceName >> props;
                    ifaces.insert(ifaceName, std::move(props));
                    rootArg.endMapEntry();
                }
                rootArg.endMap();
                rootArg.endMapEntry();

                const std::string pathStr = objPath.path().toStdString();
                if (const auto driveIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Drive")); driveIt != ifaces.constEnd()) {
                    const QVariantMap& p = driveIt.value();
                    SUdisksDrive       drv;
                    drv.objectPath     = pathStr;
                    drv.vendor         = p.value(QStringLiteral("Vendor")).toString().toStdString();
                    drv.model          = p.value(QStringLiteral("Model")).toString().toStdString();
                    drv.serial         = p.value(QStringLiteral("Serial")).toString().toStdString();
                    drv.connectionBus  = p.value(QStringLiteral("ConnectionBus")).toString().toStdString();
                    drv.removable      = p.value(QStringLiteral("Removable")).toBool();
                    drv.mediaRemovable = p.value(QStringLiteral("MediaRemovable")).toBool();
                    drv.ejectable      = p.value(QStringLiteral("Ejectable")).toBool();
                    drv.optical        = p.value(QStringLiteral("Optical")).toBool();
                    snapshot.drives.emplace(pathStr, std::move(drv));
                }

                if (const auto blockIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Block")); blockIt != ifaces.constEnd()) {
                    const QVariantMap& p = blockIt.value();
                    SUdisksBlock       blk;
                    blk.objectPath        = pathStr;
                    blk.device            = demarshalBytePath(p.value(QStringLiteral("Device")));
                    blk.drivePath         = demarshalObjectPath(p.value(QStringLiteral("Drive")));
                    blk.cryptoBackingPath = demarshalObjectPath(p.value(QStringLiteral("CryptoBackingDevice")));
                    blk.idLabel           = p.value(QStringLiteral("IdLabel")).toString().toStdString();
                    blk.idType            = p.value(QStringLiteral("IdType")).toString().toStdString();
                    blk.idUsage           = p.value(QStringLiteral("IdUsage")).toString().toStdString();
                    blk.size              = p.value(QStringLiteral("Size")).toULongLong();
                    blk.readOnly          = p.value(QStringLiteral("ReadOnly")).toBool();
                    blk.hintSystem        = p.value(QStringLiteral("HintSystem")).toBool();
                    blk.hintIgnore        = p.value(QStringLiteral("HintIgnore")).toBool();
                    if (const auto ptIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.PartitionTable")); ptIt != ifaces.constEnd()) {
                        blk.hasPartitionTable  = true;
                        blk.partitionTableType = ptIt.value().value(QStringLiteral("Type")).toString().toStdString();
                    }

                    if (const auto loopIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Loop")); loopIt != ifaces.constEnd()) {
                        blk.isLoop          = true;
                        blk.loopBackingFile = demarshalBytePath(loopIt.value().value(QStringLiteral("BackingFile")));
                    }
                    if (const auto partIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Partition")); partIt != ifaces.constEnd()) {
                        blk.partitionTablePath = demarshalObjectPath(partIt.value().value(QStringLiteral("Table")));
                        blk.partitionNumber    = partIt.value().value(QStringLiteral("Number")).toUInt();
                    }
                    if (const auto fsIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Filesystem")); fsIt != ifaces.constEnd()) {
                        blk.hasFilesystem = true;
                        blk.mountPoints   = demarshalBytePathList(fsIt.value().value(QStringLiteral("MountPoints")));
                    }
                    if (const auto encIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Encrypted")); encIt != ifaces.constEnd()) {
                        blk.hasEncrypted  = true;
                        blk.cleartextPath = demarshalObjectPath(encIt.value().value(QStringLiteral("CleartextDevice")));
                    }
                    snapshot.blocks.push_back(std::move(blk));
                }
            }
            rootArg.endMap();
            return snapshot;
        }

        void asyncSystemCall(QDBusMessage msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply) {
            QCoreApplication* app = QCoreApplication::instance();
            if (app == nullptr) {
                if (onReply)
                    onReply(QDBusMessage::createError(QStringLiteral("org.freedesktop.DBus.Error.Disconnected"), QString{}));
                return;
            }
            if (QThread::currentThread() != app->thread()) {
                QPointer<QCoreApplication> guard(app);
                QMetaObject::invokeMethod(
                    app,
                    [guard, msg = std::move(msg), timeoutMs, onReply = std::move(onReply)]() mutable {
                        if (!guard) {
                            if (onReply)
                                onReply(QDBusMessage::createError(QStringLiteral("org.freedesktop.DBus.Error.Disconnected"), QString{}));
                            return;
                        }
                        asyncSystemCall(std::move(msg), timeoutMs, std::move(onReply));
                    },
                    Qt::QueuedConnection);
                return;
            }
            QDBusConnection bus = QDBusConnection::systemBus();
            if (!bus.isConnected()) {
                if (onReply)
                    onReply(QDBusMessage::createError(QStringLiteral("org.freedesktop.DBus.Error.Disconnected"), QString{}));
                return;
            }
            const QDBusPendingCall pending = bus.asyncCall(msg, timeoutMs);
            auto*                  watcher = new QDBusPendingCallWatcher(pending, app);
            QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [onReply = std::move(onReply)](QDBusPendingCallWatcher* self) mutable {
                const QDBusMessage reply = self->reply();
                self->deleteLater();
                if (onReply)
                    onReply(reply);
            });
        }

        QDBusMessage makeMethod(const std::string& objPath, const QString& iface, const QString& method) {
            return QDBusMessage::createMethodCall(udisksService(), QString::fromStdString(objPath), iface, method);
        }

        QDBusMessage makePropGet(const std::string& objPath, const QString& iface, const QString& prop) {
            QDBusMessage msg = makeMethod(objPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
            msg << iface << prop;
            return msg;
        }

        QVariant unwrapReplyVariant(const QDBusMessage& reply) {
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return {};
            QVariant val = reply.arguments().constFirst();
            if (val.canConvert<QDBusVariant>())
                val = val.value<QDBusVariant>().variant();
            return val;
        }

    } // namespace

    std::string CUdisksClient::blockObjectPath(std::string_view device) {
        const std::string base = std::filesystem::path(device).filename().string();
        std::string       escaped;
        for (const char raw : base) {
            const auto c = static_cast<unsigned char>(raw);
            if (std::isalnum(c) != 0)
                escaped.push_back(static_cast<char>(c));
            else
                escaped += std::format("_{:02x}", c);
        }
        return "/org/freedesktop/UDisks2/block_devices/" + escaped;
    }

    TResult<SUdisksSnapshot> CUdisksClient::listObjects() {
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        const QDBusMessage msg =
            QDBusMessage::createMethodCall(udisksService(), udisksRootPath(), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kListTimeoutMs);
        return parseManagedObjectsReply(reply);
    }

    void CUdisksClient::startListObjects(std::move_only_function<void(TResult<SUdisksSnapshot>)> onFinished) {
        QDBusMessage msg =
            QDBusMessage::createMethodCall(udisksService(), udisksRootPath(), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
        asyncSystemCall(std::move(msg), kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            onFinished(parseManagedObjectsReply(reply));
        });
    }

    TResult<std::string> CUdisksClient::mount(std::string_view device) {
        if (!isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        if (reply.arguments().isEmpty())
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorNoMountpoint).toJsonString()));
        const std::string mp = reply.arguments().constFirst().toString().toStdString();
        if (mp.empty())
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorNoMountpoint).toJsonString()));
        return mp;
    }

    TResult<void> CUdisksClient::unmount(std::string_view device) {
        if (!isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        return {};
    }

    TResult<void> CUdisksClient::powerOff(std::string_view disk) {
        if (!isValidBlockDevice(disk))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        const QDBusMessage propReply =
            bus.call(makePropGet(blockObjectPath(disk), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Drive")), QDBus::Block, kListTimeoutMs);
        if (propReply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(propReply, EMessageKey::DriveErrorUdisksFailed));
        const std::string drivePath = demarshalObjectPath(unwrapReplyVariant(propReply));
        if (drivePath.empty() || drivePath == "/")
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString()));

        QDBusMessage msg = makeMethod(drivePath, QStringLiteral("org.freedesktop.UDisks2.Drive"), QStringLiteral("PowerOff"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        return {};
    }

    TResult<std::string> CUdisksClient::unlock(std::string_view device, std::string_view passphrase) {
        if (!isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Unlock"));
        msg << QString::fromUtf8(passphrase.data(), static_cast<qsizetype>(passphrase.size())) << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));

        const std::string clearObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst());
        if (clearObj.empty() || clearObj == "/")
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString()));

        const QDBusMessage devReply = bus.call(makePropGet(clearObj, QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Device")), QDBus::Block, kListTimeoutMs);
        std::string        devPath  = demarshalBytePath(unwrapReplyVariant(devReply));
        if (devPath.empty())
            devPath = unescapeObjectDevice(clearObj);
        return devPath;
    }

    TResult<void> CUdisksClient::lock(std::string_view device) {
        if (!isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Lock"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        return {};
    }

    TResult<void> CUdisksClient::setLabel(std::string_view device, std::string_view label) {
        if (!isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorRenameBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("SetLabel"));
        msg << QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())) << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorRenameFailed));
        return {};
    }

    TResult<std::string> CUdisksClient::loopSetup(std::string_view imagePath, bool readOnly) {
        const std::string pathStr(imagePath);
        CScopedFd         fd(::open(pathStr.c_str(), (readOnly ? O_RDONLY : O_RDWR) | O_CLOEXEC));
        if (!fd.isValid())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorImageNotFound).toJsonString()));

        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusUnixFileDescriptor dbusFd(fd.get());
        QVariantMap             opts;
        opts.insert(QStringLiteral("read-only"), readOnly);
        opts.insert(QStringLiteral("no-part-scan"), false);

        QDBusMessage msg = makeMethod("/org/freedesktop/UDisks2/Manager", QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("LoopSetup"));
        msg << QVariant::fromValue(dbusFd) << opts;
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorLoopSetupFailed));

        const std::string loopObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst());
        if (loopObj.empty() || loopObj == "/")
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorLoopSetupFailed).toJsonString()));
        return loopObj;
    }

    TResult<void> CUdisksClient::loopDelete(std::string_view loopDevice) {
        const std::string objPath = resolveBlockObjectPath(loopDevice);
        if (objPath.empty())
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));

        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Loop"), QStringLiteral("Delete"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorLoopDeleteFailed));
        return {};
    }

    void CUdisksClient::startMount(std::string device, std::move_only_function<void(TResult<std::string>)> onFinished) {
        const std::string objPath = resolveBlockObjectPath(device);
        if (objPath.empty()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
        msg << QVariantMap{};
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage) {
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string mp = reply.arguments().isEmpty() ? std::string{} : reply.arguments().constFirst().toString().toStdString();
            if (mp.empty()) {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorNoMountpoint).toJsonString())));
                return;
            }
            onFinished(mp);
        });
    }

    void CUdisksClient::startUnmount(std::string device, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"));
        msg << QVariantMap{};
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startPowerOff(std::string disk, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!isValidBlockDevice(disk)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage propMsg = makePropGet(blockObjectPath(disk), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Drive"));
        asyncSystemCall(std::move(propMsg), kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& propReply) mutable {
            if (propReply.type() != QDBusMessage::ReplyMessage) {
                if (onFinished)
                    onFinished(std::unexpected(mapDbusError(propReply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string drivePath = demarshalObjectPath(unwrapReplyVariant(propReply));
            if (drivePath.empty() || drivePath == "/") {
                if (onFinished)
                    onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            QDBusMessage msg = makeMethod(drivePath, QStringLiteral("org.freedesktop.UDisks2.Drive"), QStringLiteral("PowerOff"));
            msg << QVariantMap{};
            asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
                if (!onFinished)
                    return;
                if (reply.type() != QDBusMessage::ReplyMessage)
                    onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                else
                    onFinished({});
            });
        });
    }

    void CUdisksClient::startUnlock(std::string device, std::string passphrase, std::move_only_function<void(TResult<std::string>)> onFinished) {
        if (!isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Unlock"));
        msg << QString::fromUtf8(passphrase.data(), static_cast<qsizetype>(passphrase.size())) << QVariantMap{};
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (reply.type() != QDBusMessage::ReplyMessage) {
                if (onFinished)
                    onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string clearObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst());
            if (clearObj.empty() || clearObj == "/") {
                if (onFinished)
                    onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            QDBusMessage devMsg = makePropGet(clearObj, QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Device"));
            asyncSystemCall(std::move(devMsg), kListTimeoutMs, [clearObj, onFinished = std::move(onFinished)](const QDBusMessage& devReply) mutable {
                if (!onFinished)
                    return;
                std::string devPath = demarshalBytePath(unwrapReplyVariant(devReply));
                if (devPath.empty())
                    devPath = unescapeObjectDevice(clearObj);
                onFinished(std::move(devPath));
            });
        });
    }

    void CUdisksClient::startLock(std::string device, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Lock"));
        msg << QVariantMap{};
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startSetLabel(std::string device, std::string label, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorRenameBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("SetLabel"));
        msg << QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())) << QVariantMap{};
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorRenameFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startLoopSetup(std::string imagePath, bool readOnly, std::move_only_function<void(TResult<std::string>)> onFinished) {
        CScopedFd fd(::open(imagePath.c_str(), (readOnly ? O_RDONLY : O_RDWR) | O_CLOEXEC));
        if (!fd.isValid()) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorImageNotFound).toJsonString())));
            return;
        }
        QDBusUnixFileDescriptor dbusFd(fd.get());
        QVariantMap             opts;
        opts.insert(QStringLiteral("read-only"), readOnly);
        opts.insert(QStringLiteral("no-part-scan"), false);

        QDBusMessage msg = makeMethod("/org/freedesktop/UDisks2/Manager", QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("LoopSetup"));
        msg << QVariant::fromValue(dbusFd) << opts;
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage) {
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorLoopSetupFailed)));
                return;
            }
            const std::string loopObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst());
            if (loopObj.empty() || loopObj == "/") {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorLoopSetupFailed).toJsonString())));
                return;
            }
            onFinished(loopObj);
        });
    }

    void CUdisksClient::startLoopDelete(std::string loopDevice, std::move_only_function<void(TResult<void>)> onFinished) {
        const std::string objPath = resolveBlockObjectPath(loopDevice);
        if (objPath.empty()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Loop"), QStringLiteral("Delete"));
        msg << QVariantMap{};
        asyncSystemCall(std::move(msg), kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorLoopDeleteFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startOpenDevice(std::string device, std::string mode, int flags, std::move_only_function<void(TResult<CScopedFd>)> onFinished) {
        if (!isValidBlockDevice(device) || (mode != "r" && mode != "w" && mode != "rw")) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QVariantMap opts;
        if (flags != 0)
            opts.insert(QStringLiteral("flags"), static_cast<qint32>(flags));

        QDBusMessage msg = makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("OpenDevice"));
        msg << QString::fromStdString(mode) << opts;
        asyncSystemCall(std::move(msg), kOpenDeviceTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const QDBusUnixFileDescriptor dbusFd = reply.arguments().constFirst().value<QDBusUnixFileDescriptor>();
            if (!dbusFd.isValid()) {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            // Duplicate the descriptor so ownership outlives QDBusUnixFileDescriptor cleanly.
            CScopedFd dupFd(::fcntl(dbusFd.fileDescriptor(), F_DUPFD_CLOEXEC, 0));
            if (!dupFd.isValid()) {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            onFinished(std::move(dupFd));
        });
    }

    void CUdisksClient::startCanFormat(std::string fsType, std::move_only_function<void(TResult<SUdisksCanFormatResult>)> onFinished) {
        QDBusMessage msg = makeMethod("/org/freedesktop/UDisks2/Manager", QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("CanFormat"));
        msg << QString::fromStdString(fsType);
        asyncSystemCall(std::move(msg), kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const QVariant first = reply.arguments().constFirst();
            if (first.userType() != qMetaTypeId<QDBusArgument>()) {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            bool                available = false;
            QString             missingTool;
            const QDBusArgument arg = first.value<QDBusArgument>();
            arg.beginStructure();
            arg >> available >> missingTool;
            arg.endStructure();
            onFinished(SUdisksCanFormatResult{.available = available, .missingUtility = missingTool.toStdString()});
        });
    }

    void CUdisksClient::startFormat(std::string deviceOrObjPath, std::string formatType, SUdisksFormatOptions options, std::move_only_function<void(TResult<void>)> onFinished) {
        const std::string objPath = resolveBlockObjectPath(deviceOrObjPath);
        if (objPath.empty() || formatType.empty()) {
            scrubString(options.encryptPassphrase);
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        const int    timeoutMs = options.eraseZero ? kZeroEraseTimeoutMs : kQuickFormatTimeoutMs;
        QDBusMessage msg       = makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Format"));
        msg << QString::fromStdString(formatType) << buildFormatOptionMap(options);
        asyncSystemCall(std::move(msg), timeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startCreatePartitionAndFormat(std::string diskDeviceOrObjPath, std::string formatType, SUdisksFormatOptions options,
                                                      std::move_only_function<void(TResult<std::string>)> onFinished) {
        const std::string objPath = resolveBlockObjectPath(diskDeviceOrObjPath);
        if (objPath.empty() || formatType.empty()) {
            scrubString(options.encryptPassphrase);
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        const int    timeoutMs = options.eraseZero ? kZeroEraseTimeoutMs : kQuickFormatTimeoutMs;
        QDBusMessage msg       = makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.PartitionTable"), QStringLiteral("CreatePartitionAndFormat"));
        // offset=0, size=0 allocates the largest aligned partition; empty type lets UDisks2 pick the standard GUID/ID.
        msg << static_cast<quint64>(0) << static_cast<quint64>(0) << QString{} << QString{} << QVariantMap{} << QString::fromStdString(formatType) << buildFormatOptionMap(options);
        asyncSystemCall(std::move(msg), timeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string createdObj = demarshalObjectPath(reply.arguments().constFirst());
            if (createdObj.empty() || createdObj == "/") {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            onFinished(createdObj);
        });
    }

    void CUdisksClient::startCancelJob(std::string jobObjectPath, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!jobObjectPath.starts_with("/org/freedesktop/UDisks2/jobs/")) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
            return;
        }
        QDBusMessage msg = makeMethod(jobObjectPath, QStringLiteral("org.freedesktop.UDisks2.Job"), QStringLiteral("Cancel"));
        msg << QVariantMap{};
        asyncSystemCall(std::move(msg), kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

} // namespace loaf
