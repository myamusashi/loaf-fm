#include "Client.hpp"

#include "../../core/Message.hpp"
#include "../../utils/DbusUtil.hpp"
#include "../../utils/ScopedFd.hpp"
#include "Codec.hpp"

#include "qdbusconnection.h"
#include "qdbusunixfiledescriptor.h"

#include <fcntl.h>

#include <cctype>
#include <filesystem>
#include <format>

namespace loaf {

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
            QDBusMessage::createMethodCall(udisks::serviceName(), udisks::rootPath(), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kListTimeoutMs);
        return udisks::parseManagedObjectsReply(reply);
    }

    void CUdisksClient::startListObjects(std::move_only_function<void(TResult<SUdisksSnapshot>)> onFinished) {
        QDBusMessage msg =
            QDBusMessage::createMethodCall(udisks::serviceName(), udisks::rootPath(), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
        udisks::asyncSystemCall(std::move(msg), udisks::kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (onFinished)
                onFinished(udisks::parseManagedObjectsReply(reply));
        });
    }

    TResult<std::string> CUdisksClient::mount(std::string_view device) {
        if (!udisks::isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        if (reply.arguments().isEmpty())
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorNoMountpoint).toJsonString()));
        const std::string mp = reply.arguments().constFirst().toString().toStdString();
        if (mp.empty())
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorNoMountpoint).toJsonString()));
        return mp;
    }

    TResult<void> CUdisksClient::unmount(std::string_view device) {
        if (!udisks::isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        return {};
    }

    TResult<void> CUdisksClient::powerOff(std::string_view disk) {
        if (!udisks::isValidBlockDevice(disk))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        const QDBusMessage propReply =
            bus.call(udisks::makePropGet(blockObjectPath(disk), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Drive")), QDBus::Block, udisks::kListTimeoutMs);
        if (propReply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(propReply, EMessageKey::DriveErrorUdisksFailed));
        const std::string drivePath = demarshalObjectPath(udisks::unwrapReplyVariant(propReply)).toStdString();
        if (drivePath.empty() || drivePath == "/")
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(drivePath, QStringLiteral("org.freedesktop.UDisks2.Drive"), QStringLiteral("PowerOff"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        return {};
    }

    TResult<std::string> CUdisksClient::unlock(std::string_view device, std::string_view passphrase) {
        if (!udisks::isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Unlock"));
        msg << QString::fromUtf8(passphrase.data(), static_cast<qsizetype>(passphrase.size())) << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));

        const std::string clearObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst()).toStdString();
        if (clearObj.empty() || clearObj == "/")
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString()));

        const QDBusMessage devReply =
            bus.call(udisks::makePropGet(clearObj, QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Device")), QDBus::Block, udisks::kListTimeoutMs);
        std::string devPath = demarshalBytePath(udisks::unwrapReplyVariant(devReply));
        if (devPath.empty())
            devPath = udisks::unescapeObjectDevice(clearObj);
        return devPath;
    }

    TResult<void> CUdisksClient::lock(std::string_view device) {
        if (!udisks::isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Lock"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed));
        return {};
    }

    TResult<void> CUdisksClient::setLabel(std::string_view device, std::string_view label) {
        if (!udisks::isValidBlockDevice(device))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorRenameBlockOnly).toJsonString()));
        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("SetLabel"));
        msg << QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())) << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorRenameFailed));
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

        QDBusMessage msg = udisks::makeMethod("/org/freedesktop/UDisks2/Manager", QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("LoopSetup"));
        msg << QVariant::fromValue(dbusFd) << opts;
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorLoopSetupFailed));

        const std::string loopObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst()).toStdString();
        if (loopObj.empty() || loopObj == "/")
            return std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorLoopSetupFailed).toJsonString()));
        return loopObj;
    }

    TResult<void> CUdisksClient::loopDelete(std::string_view loopDevice) {
        const std::string objPath = udisks::resolveBlockObjectPath(loopDevice);
        if (objPath.empty())
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));

        QDBusConnection bus = QDBusConnection::systemBus();
        if (!bus.isConnected())
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorUdisksMissing).toJsonString()));

        QDBusMessage msg = udisks::makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Loop"), QStringLiteral("Delete"));
        msg << QVariantMap{};
        const QDBusMessage reply = bus.call(msg, QDBus::Block, udisks::kActionTimeoutMs);
        if (reply.type() != QDBusMessage::ReplyMessage)
            return std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorLoopDeleteFailed));
        return {};
    }

    void CUdisksClient::startMount(std::string device, std::move_only_function<void(TResult<std::string>)> onFinished) {
        const std::string objPath = udisks::resolveBlockObjectPath(device);
        if (objPath.empty()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = udisks::makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Mount"));
        msg << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage) {
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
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
        if (!udisks::isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"));
        msg << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startPowerOff(std::string disk, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!udisks::isValidBlockDevice(disk)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage propMsg = udisks::makePropGet(blockObjectPath(disk), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Drive"));
        udisks::asyncSystemCall(std::move(propMsg), udisks::kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& propReply) mutable {
            if (propReply.type() != QDBusMessage::ReplyMessage) {
                if (onFinished)
                    onFinished(std::unexpected(udisks::mapDbusError(propReply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string drivePath = demarshalObjectPath(udisks::unwrapReplyVariant(propReply)).toStdString();
            if (drivePath.empty() || drivePath == "/") {
                if (onFinished)
                    onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            QDBusMessage msg = udisks::makeMethod(drivePath, QStringLiteral("org.freedesktop.UDisks2.Drive"), QStringLiteral("PowerOff"));
            msg << QVariantMap{};
            udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
                if (!onFinished)
                    return;
                if (reply.type() != QDBusMessage::ReplyMessage)
                    onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                else
                    onFinished({});
            });
        });
    }

    void CUdisksClient::startUnlock(std::string device, std::string passphrase, std::move_only_function<void(TResult<std::string>)> onFinished) {
        if (!udisks::isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Unlock"));
        msg << QString::fromUtf8(passphrase.data(), static_cast<qsizetype>(passphrase.size())) << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (reply.type() != QDBusMessage::ReplyMessage) {
                if (onFinished)
                    onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string clearObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst()).toStdString();
            if (clearObj.empty() || clearObj == "/") {
                if (onFinished)
                    onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            QDBusMessage devMsg = udisks::makePropGet(clearObj, QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Device"));
            udisks::asyncSystemCall(std::move(devMsg), udisks::kListTimeoutMs, [clearObj, onFinished = std::move(onFinished)](const QDBusMessage& devReply) mutable {
                if (!onFinished)
                    return;
                std::string devPath = demarshalBytePath(udisks::unwrapReplyVariant(devReply));
                if (devPath.empty())
                    devPath = udisks::unescapeObjectDevice(clearObj);
                onFinished(std::move(devPath));
            });
        });
    }

    void CUdisksClient::startLock(std::string device, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!udisks::isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Lock"));
        msg << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startSetLabel(std::string device, std::string label, std::move_only_function<void(TResult<void>)> onFinished) {
        if (!udisks::isValidBlockDevice(device)) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorRenameBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("SetLabel"));
        msg << QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size())) << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorRenameFailed)));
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

        QDBusMessage msg = udisks::makeMethod("/org/freedesktop/UDisks2/Manager", QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("LoopSetup"));
        msg << QVariant::fromValue(dbusFd) << opts;
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage) {
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorLoopSetupFailed)));
                return;
            }
            const std::string loopObj = reply.arguments().isEmpty() ? std::string{} : demarshalObjectPath(reply.arguments().constFirst()).toStdString();
            if (loopObj.empty() || loopObj == "/") {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorLoopSetupFailed).toJsonString())));
                return;
            }
            onFinished(loopObj);
        });
    }

    void CUdisksClient::startLoopDelete(std::string loopDevice, std::move_only_function<void(TResult<void>)> onFinished) {
        const std::string objPath = udisks::resolveBlockObjectPath(loopDevice);
        if (objPath.empty()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QDBusMessage msg = udisks::makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Loop"), QStringLiteral("Delete"));
        msg << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kActionTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorLoopDeleteFailed)));
            else
                onFinished({});
        });
    }

} // namespace loaf
