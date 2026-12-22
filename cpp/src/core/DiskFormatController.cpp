#include "DiskFormatController.hpp"

#include "../desktop/udisks/Client.hpp"
#include "CoreHelpers.hpp"
#include "DriveController.hpp"
#include "Message.hpp"
#include "OperationTracker.hpp"
#include "Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <cmath>

namespace loaf {
    namespace {

        QJsonObject partitionToJson(const SFormatPartitionInfo& p) {
            QJsonObject o;
            o.insert(QStringLiteral("device"), QString::fromStdString(p.device));
            o.insert(QStringLiteral("disk_device"), QString::fromStdString(p.diskDevice));
            o.insert(QStringLiteral("label"), QString::fromStdString(p.label));
            o.insert(QStringLiteral("fs_type"), QString::fromStdString(p.fsType));
            o.insert(QStringLiteral("partition_number"), static_cast<int>(p.partitionNumber));
            o.insert(QStringLiteral("size_bytes"), static_cast<qint64>(p.sizeBytes));
            o.insert(QStringLiteral("size_str"), QString::fromStdString(p.sizeStr));
            o.insert(QStringLiteral("is_encrypted"), p.isEncrypted);
            o.insert(QStringLiteral("is_locked"), p.isLocked);
            o.insert(QStringLiteral("cleartext_device"), QString::fromStdString(p.cleartextDevice));
            QJsonArray mounts;
            for (const std::string& mp : p.mountPoints)
                mounts.append(QString::fromStdString(mp));
            o.insert(QStringLiteral("mount_points"), mounts);
            return o;
        }

        QJsonObject targetToJson(const SFormatTarget& t) {
            QJsonObject o;
            o.insert(QStringLiteral("device"), QString::fromStdString(t.device));
            o.insert(QStringLiteral("vendor"), QString::fromStdString(t.vendor));
            o.insert(QStringLiteral("model"), QString::fromStdString(t.model));
            o.insert(QStringLiteral("serial"), QString::fromStdString(t.serial));
            o.insert(QStringLiteral("display_name"), QString::fromStdString(t.displayName));
            o.insert(QStringLiteral("connection_bus"), QString::fromStdString(t.connectionBus));
            o.insert(QStringLiteral("partition_table_type"), QString::fromStdString(t.partitionTableType));
            o.insert(QStringLiteral("label"), QString::fromStdString(t.label));
            o.insert(QStringLiteral("fs_type"), QString::fromStdString(t.fsType));
            o.insert(QStringLiteral("size_bytes"), static_cast<qint64>(t.sizeBytes));
            o.insert(QStringLiteral("size_str"), QString::fromStdString(t.sizeStr));
            QJsonArray parts;
            for (const SFormatPartitionInfo& p : t.partitions)
                parts.append(partitionToJson(p));
            o.insert(QStringLiteral("partitions"), parts);
            QJsonArray mounted;
            for (const std::string& summary : t.mountedSummary)
                mounted.append(QString::fromStdString(summary));
            o.insert(QStringLiteral("mounted_summary"), mounted);
            return o;
        }

        QJsonObject filesystemToJson(const SFormatFilesystemSpec& fs) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), QString::fromStdString(fs.id));
            o.insert(QStringLiteral("display_name"), QString::fromStdString(fs.displayName));
            o.insert(QStringLiteral("description"), QString::fromStdString(fs.description));
            o.insert(QStringLiteral("supports_encryption"), fs.supportsEncryption);
            o.insert(QStringLiteral("max_label_length"), static_cast<int>(fs.maxLabelLength));
            o.insert(QStringLiteral("ascii_only_label"), fs.asciiOnlyLabel);
            o.insert(QStringLiteral("available"), fs.available);
            o.insert(QStringLiteral("missing_utility"), QString::fromStdString(fs.missingUtility));
            return o;
        }

        QString formatEtaOpt(double etaSeconds) {
            if (!std::isfinite(etaSeconds) || etaSeconds < 1.0)
                return {};
            return QString::fromStdString(formatEta(static_cast<std::uint64_t>(std::llround(etaSeconds))));
        }

    } // namespace

    CDiskFormatController::CDiskFormatController(COperationTracker* operationTracker, CDriveController* driveController, QObject* parent) :
        QObject(parent), mOperationTracker(operationTracker), mDriveController(driveController), mFilesystems(CDiskFormatService::supportedFilesystems()), mDispatcher(this) {
        publishFilesystems();
        publishState();
        if (mDriveController != nullptr) {
            connect(mDriveController, &CDriveController::mountTableChanged, this, [this]() {
                if (mTargetsActivated)
                    refreshTargets();
            });
        }
    }

    CDiskFormatController::~CDiskFormatController() {
        cancelFormat();
        mDispatcher.invalidate();
    }

    void CDiskFormatController::refreshTargets() {
        mTargetsActivated = true;
        const auto token  = mDispatcher.token();
        CUdisksClient::startListObjects([this, token](TResult<SUdisksSnapshot> snapRes) mutable {
            std::vector<SFormatTarget> targets;
            if (snapRes.has_value())
                targets = CDiskFormatService::listFormatTargets(*snapRes);
            QJsonArray arr;
            for (const SFormatTarget& t : targets)
                arr.append(targetToJson(t));
            const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, targets = std::move(targets), json]() mutable {
                mTargets = std::move(targets);
                if (mFormatTargetsJson != json) {
                    mFormatTargetsJson = json;
                    emit formatTargetsJsonChanged();
                }
            });
        });

        if (!mFsProbed) {
            mFsProbed = true;
            CDiskFormatService::probeFilesystems([this, token](std::vector<SFormatFilesystemSpec> specs) mutable {
                CGuiDispatcher::post(token, [this, specs = std::move(specs)]() mutable {
                    mFilesystems = std::move(specs);
                    publishFilesystems();
                });
            });
        }
    }

    QString CDiskFormatController::validateLabel(const QString& fsType, const QString& label) const {
        const auto  res = CDiskFormatService::validateLabel(fsType.toStdString(), label.toStdString());
        QJsonObject obj;
        obj.insert(QStringLiteral("valid"), res.has_value());
        obj.insert(QStringLiteral("error"), res.has_value() ? QString{} : QString::fromStdString(res.error().message));
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }

    QString CDiskFormatController::targetDisplayName(const QString& device) const {
        const std::string dev = device.toStdString();
        for (const SFormatTarget& t : mTargets) {
            if (t.device == dev)
                return QString::fromStdString(t.displayName);
            for (const SFormatPartitionInfo& p : t.partitions) {
                if (p.device == dev || (!p.cleartextDevice.empty() && p.cleartextDevice == dev)) {
                    if (!p.label.empty())
                        return QString::fromStdString(p.label + " (" + p.device + ")");
                    return QString::fromStdString(t.displayName + " (" + p.device + ")");
                }
            }
        }
        return device;
    }

    void CDiskFormatController::startFormat(const QString& scope, const QString& targetDevice, const QString& partitionTable, const QString& fsType, const QString& label,
                                            bool eraseZero, bool encryptLuks2, const QString& passphrase, bool remountAfter) {
        if (mState.active) {
            emit notify(QStringLiteral("error"), SMessage::key(EMessageKey::FormatErrorAlreadyRunning).toQString());
            return;
        }
        mTargetsActivated = true;

        const QString               trimmedDev = targetDevice.trimmed();
        const EFormatScope          fmtScope   = (scope == QLatin1StringView("whole_disk")) ? EFormatScope::WholeDisk : EFormatScope::Partition;
        const EPartitionTableScheme table      = (partitionTable == QLatin1StringView("dos")) ? EPartitionTableScheme::Dos : EPartitionTableScheme::Gpt;
        const QString               tgtName    = targetDisplayName(trimmedDev);

        mState              = SFormatUiState{};
        mState.active       = true;
        mState.phase        = EFormatPhase::Preparing;
        mState.eraseZero    = eraseZero;
        mState.encrypted    = encryptLuks2;
        mState.scope        = fmtScope == EFormatScope::WholeDisk ? QStringLiteral("whole_disk") : QStringLiteral("partition");
        mState.tableType    = table == EPartitionTableScheme::Dos ? QStringLiteral("dos") : QStringLiteral("gpt");
        mState.fsType       = fsType;
        mState.label        = label.trimmed();
        mState.targetDevice = trimmedDev;
        mState.targetName   = tgtName;
        mCancelFlag         = std::make_shared<std::atomic<bool>>(false);
        publishState();

        const QString opTitle = SMessage::key(EMessageKey::OpFormattingDrive).text(tgtName.toStdString()).toQString();
        mActiveOpId           = mOperationTracker != nullptr ? mOperationTracker->begin(opTitle, mCancelFlag) : 0;

        SFormatRequest req{
            .scope          = fmtScope,
            .targetDevice   = trimmedDev.toStdString(),
            .partitionTable = table,
            .fsType         = fsType.toStdString(),
            .label          = label.trimmed().toStdString(),
            .eraseZero      = eraseZero,
            .encryptLuks2   = encryptLuks2,
            .passphrase     = passphrase.toStdString(),
            .remountAfter   = remountAfter,
        };

        const auto         token = mDispatcher.token();
        const std::int64_t opId  = mActiveOpId;
        auto               flag  = mCancelFlag;

        CDiskFormatService::startFormat(
            std::move(req),
            [this, token, opId, flag](const SFormatProgress& prog) {
                CGuiDispatcher::post(token, [this, opId, flag, prog]() {
                    if (!mState.active)
                        return;
                    mState.phase      = prog.phase;
                    mState.progress   = prog.progress;
                    mState.rateBytes  = prog.rateBytesPerSec;
                    mState.etaSeconds = prog.etaSeconds;
                    mState.cancelable = prog.cancelable;
                    if (!prog.jobObjectPath.empty()) {
                        mState.activeJobPath = prog.jobObjectPath;
                        if (flag && flag->load(std::memory_order_relaxed))
                            CDiskFormatService::cancelJob(mState.activeJobPath);
                    }
                    publishState();
                    if (mOperationTracker != nullptr && opId != 0) {
                        const double  norm  = prog.progress >= 0.0 ? prog.progress : 0.0;
                        const QString speed = prog.rateBytesPerSec > 0.0 ? QString::fromStdString(formatSize(static_cast<std::uint64_t>(prog.rateBytesPerSec)) + "/s") : QString{};
                        mOperationTracker->update(opId, norm, speed);
                    }
                });
            },
            [this, token, opId, tgtName](TResult<SFormatOutcome> res) mutable {
                CGuiDispatcher::post(token, [this, opId, tgtName, res = std::move(res)]() mutable {
                    if (mOperationTracker != nullptr && opId != 0)
                        mOperationTracker->end(opId);
                    mActiveOpId = 0;
                    mCancelFlag.reset();
                    mState.active = false;
                    mState.activeJobPath.clear();
                    mState.cancelable = false;

                    if (res.has_value()) {
                        mState.phase           = EFormatPhase::Succeeded;
                        mState.progress        = 1.0;
                        mState.formattedDevice = QString::fromStdString(res->formattedDevice);
                        mState.mountPoint      = QString::fromStdString(res->mountPoint);
                        mState.warning         = QString::fromStdString(res->warningJson);
                        publishState();
                        const QString msg = !res->mountPoint.empty() ? SMessage::key(EMessageKey::OutcomeDriveFormattedMounted).text(tgtName.toStdString()).toQString() :
                                                                       SMessage::key(EMessageKey::OutcomeDriveFormatted).text(tgtName.toStdString()).toQString();
                        emit          notify(res->warningJson.empty() ? QStringLiteral("success") : QStringLiteral("warning"), msg);
                    } else if (res.error().code == EErrorCode::Cancelled) {
                        mState.phase = EFormatPhase::Cancelled;
                        mState.error = QString::fromStdString(res.error().message);
                        publishState();
                        emit notify(QStringLiteral("info"), SMessage::key(EMessageKey::OutcomeDriveFormatCancelled).toQString());
                    } else {
                        mState.phase = EFormatPhase::Failed;
                        mState.error = QString::fromStdString(res.error().message);
                        publishState();
                        emit notify(QStringLiteral("error"), mState.error);
                    }
                    if (mDriveController != nullptr)
                        mDriveController->loadDrives();
                    refreshTargets();
                });
            });
    }

    void CDiskFormatController::cancelFormat() {
        if (mCancelFlag)
            mCancelFlag->store(true, std::memory_order_relaxed);
        if (!mState.activeJobPath.empty())
            CDiskFormatService::cancelJob(mState.activeJobPath);
    }

    void CDiskFormatController::resetState() {
        if (mState.active)
            return;
        mState = SFormatUiState{};
        publishState();
    }

    void CDiskFormatController::publishFilesystems() {
        QJsonArray arr;
        for (const SFormatFilesystemSpec& fs : mFilesystems)
            arr.append(filesystemToJson(fs));
        const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        if (mFormatFilesystemsJson != json) {
            mFormatFilesystemsJson = json;
            emit formatFilesystemsJsonChanged();
        }
    }

    void CDiskFormatController::publishState() {
        QJsonObject obj;
        obj.insert(QStringLiteral("active"), mState.active);
        obj.insert(QStringLiteral("phase"), QString::fromUtf8(CDiskFormatService::phaseName(mState.phase)));
        obj.insert(QStringLiteral("progress"), mState.progress);
        obj.insert(QStringLiteral("rate_str"), mState.rateBytes > 0.0 ? QString::fromStdString(formatSize(static_cast<std::uint64_t>(mState.rateBytes)) + "/s") : QString{});
        obj.insert(QStringLiteral("eta_str"), formatEtaOpt(mState.etaSeconds));
        obj.insert(QStringLiteral("cancelable"), mState.cancelable && !mState.activeJobPath.empty());
        obj.insert(QStringLiteral("erase_zero"), mState.eraseZero);
        obj.insert(QStringLiteral("encrypted"), mState.encrypted);
        obj.insert(QStringLiteral("scope"), mState.scope);
        obj.insert(QStringLiteral("table_type"), mState.tableType);
        obj.insert(QStringLiteral("fs_type"), mState.fsType);
        obj.insert(QStringLiteral("label"), mState.label);
        obj.insert(QStringLiteral("target_device"), mState.targetDevice);
        obj.insert(QStringLiteral("target_name"), mState.targetName);
        obj.insert(QStringLiteral("formatted_device"), mState.formattedDevice);
        obj.insert(QStringLiteral("mount_point"), mState.mountPoint);
        obj.insert(QStringLiteral("error"), mState.error);
        obj.insert(QStringLiteral("warning"), mState.warning);

        const QString json = QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        if (mFormatStateJson != json) {
            mFormatStateJson = json;
            emit formatStateJsonChanged();
        }
    }

} // namespace loaf
