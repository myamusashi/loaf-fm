#include "Client.hpp"

#include "../../core/Message.hpp"
#include "../../utils/DbusUtil.hpp"
#include "../../utils/StringUtil.hpp"
#include "Codec.hpp"

#include "qdbusargument.h"
#include "qdbusunixfiledescriptor.h"

#include <fcntl.h>

namespace loaf {

    namespace {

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

    } // namespace

    void CUdisksClient::startOpenDevice(std::string device, std::string mode, int flags, std::move_only_function<void(TResult<CScopedFd>)> onFinished) {
        if (!udisks::isValidBlockDevice(device) || (mode != "r" && mode != "w" && mode != "rw")) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        QVariantMap opts;
        if (flags != 0)
            opts.insert(QStringLiteral("flags"), static_cast<qint32>(flags));

        QDBusMessage msg = udisks::makeMethod(blockObjectPath(device), QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("OpenDevice"));
        msg << QString::fromStdString(mode) << opts;
        udisks::asyncSystemCall(std::move(msg), udisks::kOpenDeviceTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const QDBusUnixFileDescriptor dbusFd = reply.arguments().constFirst().value<QDBusUnixFileDescriptor>();
            if (!dbusFd.isValid()) {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            CScopedFd dupFd(::fcntl(dbusFd.fileDescriptor(), F_DUPFD_CLOEXEC, 0));
            if (!dupFd.isValid()) {
                onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::DriveErrorUdisksFailed).toJsonString())));
                return;
            }
            onFinished(std::move(dupFd));
        });
    }

    void CUdisksClient::startCanFormat(std::string fsType, std::move_only_function<void(TResult<SUdisksCanFormatResult>)> onFinished) {
        QDBusMessage msg = udisks::makeMethod("/org/freedesktop/UDisks2/Manager", QStringLiteral("org.freedesktop.UDisks2.Manager"), QStringLiteral("CanFormat"));
        msg << QString::fromStdString(fsType);
        udisks::asyncSystemCall(std::move(msg), udisks::kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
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
        const std::string objPath = udisks::resolveBlockObjectPath(deviceOrObjPath);
        if (objPath.empty() || formatType.empty()) {
            scrubString(options.encryptPassphrase);
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        const int    timeoutMs = options.eraseZero ? udisks::kZeroEraseTimeoutMs : udisks::kQuickFormatTimeoutMs;
        QDBusMessage msg       = udisks::makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.Block"), QStringLiteral("Format"));
        msg << QString::fromStdString(formatType) << buildFormatOptionMap(options);
        udisks::asyncSystemCall(std::move(msg), timeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

    void CUdisksClient::startCreatePartitionAndFormat(std::string diskDeviceOrObjPath, std::string formatType, SUdisksFormatOptions options,
                                                      std::move_only_function<void(TResult<std::string>)> onFinished) {
        const std::string objPath = udisks::resolveBlockObjectPath(diskDeviceOrObjPath);
        if (objPath.empty() || formatType.empty()) {
            scrubString(options.encryptPassphrase);
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString())));
            return;
        }
        const int    timeoutMs = options.eraseZero ? udisks::kZeroEraseTimeoutMs : udisks::kQuickFormatTimeoutMs;
        QDBusMessage msg       = udisks::makeMethod(objPath, QStringLiteral("org.freedesktop.UDisks2.PartitionTable"), QStringLiteral("CreatePartitionAndFormat"));
        msg << static_cast<quint64>(0) << static_cast<quint64>(0) << QString{} << QString{} << QVariantMap{} << QString::fromStdString(formatType) << buildFormatOptionMap(options);
        udisks::asyncSystemCall(std::move(msg), timeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
                return;
            }
            const std::string createdObj = demarshalObjectPath(reply.arguments().constFirst()).toStdString();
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
        QDBusMessage msg = udisks::makeMethod(jobObjectPath, QStringLiteral("org.freedesktop.UDisks2.Job"), QStringLiteral("Cancel"));
        msg << QVariantMap{};
        udisks::asyncSystemCall(std::move(msg), udisks::kListTimeoutMs, [onFinished = std::move(onFinished)](const QDBusMessage& reply) mutable {
            if (!onFinished)
                return;
            if (reply.type() != QDBusMessage::ReplyMessage)
                onFinished(std::unexpected(udisks::mapDbusError(reply, EMessageKey::DriveErrorUdisksFailed)));
            else
                onFinished({});
        });
    }

} // namespace loaf
