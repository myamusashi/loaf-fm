#include "Codec.hpp"

#include "../../utils/DbusUtil.hpp"
#include "../../utils/UriUtil.hpp"

#include "qdbusargument.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qmap.h"

namespace loaf::udisks {

    QString serviceName() {
        return QStringLiteral("org.freedesktop.UDisks2");
    }

    QString rootPath() {
        return QStringLiteral("/org/freedesktop/UDisks2");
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

    std::string unescapeObjectDevice(std::string_view objPath) {
        static constexpr std::string_view kPrefix = "/org/freedesktop/UDisks2/block_devices/";
        if (!objPath.starts_with(kPrefix))
            return {};
        const std::string_view encoded = objPath.substr(kPrefix.size());
        std::string            name;
        name.reserve(encoded.size());
        for (std::size_t i = 0; i < encoded.size(); ++i) {
            if (encoded[i] == '_' && i + 2 < encoded.size()) {
                const int hi = hexNibble(encoded[i + 1]);
                const int lo = hexNibble(encoded[i + 2]);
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
                blk.drivePath         = demarshalObjectPath(p.value(QStringLiteral("Drive"))).toStdString();
                blk.cryptoBackingPath = demarshalObjectPath(p.value(QStringLiteral("CryptoBackingDevice"))).toStdString();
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
                    blk.partitionTablePath = demarshalObjectPath(partIt.value().value(QStringLiteral("Table"))).toStdString();
                    blk.partitionNumber    = partIt.value().value(QStringLiteral("Number")).toUInt();
                }
                if (const auto fsIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Filesystem")); fsIt != ifaces.constEnd()) {
                    blk.hasFilesystem = true;
                    blk.mountPoints   = demarshalBytePathList(fsIt.value().value(QStringLiteral("MountPoints")));
                }
                if (const auto encIt = ifaces.constFind(QStringLiteral("org.freedesktop.UDisks2.Encrypted")); encIt != ifaces.constEnd()) {
                    blk.hasEncrypted  = true;
                    blk.cleartextPath = demarshalObjectPath(encIt.value().value(QStringLiteral("CleartextDevice"))).toStdString();
                }
                snapshot.blocks.push_back(std::move(blk));
            }
        }
        rootArg.endMap();
        return snapshot;
    }

    QDBusMessage makeMethod(const std::string& objPath, const QString& iface, const QString& method) {
        return QDBusMessage::createMethodCall(serviceName(), QString::fromStdString(objPath), iface, method);
    }

    QDBusMessage makePropGet(const std::string& objPath, const QString& iface, const QString& prop) {
        QDBusMessage msg = makeMethod(objPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
        msg << iface << prop;
        return msg;
    }

    QVariant unwrapReplyVariant(const QDBusMessage& reply) {
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return {};
        return unwrapDbusVariant(reply.arguments().constFirst());
    }

    void asyncSystemCall(QDBusMessage msg, int timeoutMs, std::move_only_function<void(const QDBusMessage&)> onReply) {
        asyncDbusCall(QDBusConnection::systemBus(), std::move(msg), timeoutMs, std::move(onReply));
    }

} // namespace loaf::udisks
