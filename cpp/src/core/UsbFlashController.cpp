#include "UsbFlashController.hpp"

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
#include <filesystem>

namespace loaf {
    namespace {

        QJsonObject targetToJson(const SFlashTarget& t) {
            QJsonObject o;
            o.insert(QStringLiteral("device"), QString::fromStdString(t.device));
            o.insert(QStringLiteral("vendor"), QString::fromStdString(t.vendor));
            o.insert(QStringLiteral("model"), QString::fromStdString(t.model));
            o.insert(QStringLiteral("serial"), QString::fromStdString(t.serial));
            o.insert(QStringLiteral("display_name"), QString::fromStdString(t.displayName));
            o.insert(QStringLiteral("connection_bus"), QString::fromStdString(t.connectionBus));
            o.insert(QStringLiteral("size_bytes"), static_cast<qint64>(t.sizeBytes));
            o.insert(QStringLiteral("size_str"), QString::fromStdString(t.sizeStr));
            o.insert(QStringLiteral("can_eject"), t.canEject);
            QJsonArray mounted;
            for (const SFlashTargetPartition& part : t.mountedPartitions) {
                QJsonObject p;
                p.insert(QStringLiteral("device"), QString::fromStdString(part.device));
                p.insert(QStringLiteral("label"), QString::fromStdString(part.label));
                p.insert(QStringLiteral("mount_point"), QString::fromStdString(part.mountPoint));
                mounted.append(p);
            }
            o.insert(QStringLiteral("mounted_partitions"), mounted);
            return o;
        }

        QJsonObject imageInfoToJson(const SFlashImageInfo& info) {
            QJsonObject o;
            o.insert(QStringLiteral("path"), QString::fromStdString(info.path));
            o.insert(QStringLiteral("file_name"), QString::fromStdString(info.fileName));
            o.insert(QStringLiteral("compression"), QString::fromUtf8(CUsbFlashService::compressionLabel(info.compression)));
            o.insert(QStringLiteral("is_compressed"), info.compression != EImageCompression::None);
            o.insert(QStringLiteral("compressed_size"), static_cast<qint64>(info.compressedSize));
            o.insert(QStringLiteral("compressed_size_str"), QString::fromStdString(formatSize(info.compressedSize)));
            o.insert(QStringLiteral("has_uncompressed_size"), info.uncompressedSize.has_value());
            o.insert(QStringLiteral("uncompressed_size"), static_cast<qint64>(info.uncompressedSize.value_or(0)));
            o.insert(QStringLiteral("uncompressed_size_str"), info.uncompressedSize.has_value() ? QString::fromStdString(formatSize(*info.uncompressedSize)) : QString{});
            o.insert(QStringLiteral("tool_name"), QString::fromStdString(info.toolName));
            o.insert(QStringLiteral("tool_available"), info.toolAvailable);
            o.insert(QStringLiteral("valid"), info.valid);
            o.insert(QStringLiteral("error"), QString::fromStdString(info.errorJson));
            return o;
        }

        QString formatEtaOpt(double etaSeconds) {
            if (!std::isfinite(etaSeconds) || etaSeconds < 1.0)
                return {};
            return QString::fromStdString(formatEta(static_cast<std::uint64_t>(std::llround(etaSeconds))));
        }

    } // namespace

    CUsbFlashController::CUsbFlashController(COperationTracker* operationTracker, CDriveController* driveController, QObject* parent) :
        QObject(parent), mOperationTracker(operationTracker), mDriveController(driveController), mDispatcher(this) {
        publishState();
        if (mDriveController != nullptr) {
            connect(mDriveController, &CDriveController::mountTableChanged, this, [this]() {
                if (mTargetsActivated)
                    refreshTargets();
            });
        }
    }

    CUsbFlashController::~CUsbFlashController() {
        cancelFlash();
        mDispatcher.invalidate();
    }

    void CUsbFlashController::refreshTargets() {
        mTargetsActivated = true;
        const auto token  = mDispatcher.token();
        CUdisksClient::startListObjects([this, token](TResult<SUdisksSnapshot> snapRes) mutable {
            std::vector<SFlashTarget> targets;
            if (snapRes.has_value())
                targets = CUsbFlashService::listFlashTargets(*snapRes);
            QJsonArray arr;
            for (const SFlashTarget& t : targets)
                arr.append(targetToJson(t));
            const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, targets = std::move(targets), json]() mutable {
                mTargets = std::move(targets);
                if (mFlashTargetsJson != json) {
                    mFlashTargetsJson = json;
                    emit flashTargetsJsonChanged();
                }
            });
        });
    }

    void CUsbFlashController::probeImage(const QString& path) {
        const std::uint64_t gen   = ++mProbeGeneration;
        const auto          token = mDispatcher.token();
        if (path.trimmed().isEmpty()) {
            const QString emptyJson = QStringLiteral("{}");
            if (mFlashImageJson != emptyJson) {
                mFlashImageJson = emptyJson;
                emit flashImageJsonChanged();
            }
            return;
        }
        const std::string pathStr = path.trimmed().toStdString();
        runInteractive([this, token, gen, pathStr]() {
            const SFlashImageInfo info = CUsbFlashService::probeImage(pathStr);
            const QString         json = QString::fromUtf8(QJsonDocument(imageInfoToJson(info)).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, gen, json]() {
                if (gen != mProbeGeneration)
                    return;
                if (mFlashImageJson != json) {
                    mFlashImageJson = json;
                    emit flashImageJsonChanged();
                }
            });
        });
    }

    QString CUsbFlashController::targetDisplayName(const QString& device) const {
        const std::string dev = device.toStdString();
        for (const SFlashTarget& t : mTargets) {
            if (t.device == dev)
                return QString::fromStdString(t.displayName);
        }
        return device;
    }

    void CUsbFlashController::startFlash(const QString& imagePath, const QString& targetDevice, bool verify, bool ejectAfter) {
        if (mState.active) {
            emit notify(QStringLiteral("error"), SMessage::key(EMessageKey::FlashErrorAlreadyRunning).toQString());
            return;
        }
        mTargetsActivated = true;

        const std::string imgPathStr = imagePath.trimmed().toStdString();
        const std::string devStr     = targetDevice.trimmed().toStdString();
        const std::string imgName    = std::filesystem::path(imgPathStr).filename().string();
        const QString     tgtName    = targetDisplayName(targetDevice.trimmed());

        mState              = SFlashUiState{};
        mState.active       = true;
        mState.phase        = EFlashPhase::Preparing;
        mState.verify       = verify;
        mState.ejectAfter   = ejectAfter;
        mState.imagePath    = QString::fromStdString(imgPathStr);
        mState.imageName    = QString::fromStdString(imgName);
        mState.targetDevice = QString::fromStdString(devStr);
        mState.targetName   = tgtName;

        std::shared_ptr<std::atomic<bool>> cancelFlag;
        if (mOperationTracker != nullptr) {
            const QString opTitle = SMessage::key(EMessageKey::OpFlashingUsb).text(imgName).toQString();
            mActiveOpId           = mOperationTracker->begin(opTitle, cancelFlag);
        } else {
            cancelFlag  = std::make_shared<std::atomic<bool>>(false);
            mActiveOpId = 0;
        }
        mCancelFlag = cancelFlag;
        publishState();

        const auto         token = mDispatcher.token();
        const std::int64_t opId  = mActiveOpId;

        SFlashRequest      req{
                 .imagePath    = imgPathStr,
                 .targetDevice = devStr,
                 .verify       = verify,
                 .ejectAfter   = ejectAfter,
        };

        CUsbFlashService::startFlash(
            std::move(req), cancelFlag,
            [this, token, opId](const SFlashProgress& prog) {
                CGuiDispatcher::post(token, [this, opId, prog]() {
                    if (!mState.active)
                        return;
                    mState.phase      = prog.phase;
                    mState.progress   = prog.progress;
                    mState.bytesDone  = prog.bytesDone;
                    mState.bytesTotal = prog.bytesTotal;
                    mState.speedBytes = prog.speedBytesPerSec;
                    mState.etaSeconds = prog.etaSeconds;
                    publishState();
                    if (mOperationTracker != nullptr && opId > 0) {
                        const QString speed = prog.speedBytesPerSec > 0.0 ? QString::fromStdString(formatSpeed(prog.speedBytesPerSec)) : QString{};
                        mOperationTracker->update(opId, prog.progress, speed);
                    }
                });
            },
            [this, token, opId, imgName, tgtName](TResult<SFlashOutcome> res) mutable {
                CGuiDispatcher::post(token, [this, opId, imgName, tgtName, res = std::move(res)]() {
                    if (mOperationTracker != nullptr && opId > 0)
                        mOperationTracker->end(opId);
                    mActiveOpId = 0;
                    mCancelFlag.reset();
                    mState.active     = false;
                    mState.speedBytes = 0.0;
                    mState.etaSeconds = -1.0;

                    if (res.has_value()) {
                        mState.phase      = EFlashPhase::Succeeded;
                        mState.progress   = 1.0;
                        mState.bytesDone  = res->bytesWritten;
                        mState.bytesTotal = res->bytesWritten;
                        mState.verified   = res->verified;
                        mState.ejected    = res->ejected;
                        mState.sha256     = QString::fromStdString(res->sha256Hex);
                        mState.warning    = QString::fromStdString(res->warningJson);
                        const auto key    = res->verified ? EMessageKey::OutcomeUsbFlashedVerified : EMessageKey::OutcomeUsbFlashed;
                        emit       notify(QStringLiteral("info"), SMessage::key(key).text(imgName).text(tgtName.toStdString()).toQString());
                    } else if (res.error().code == EErrorCode::Cancelled) {
                        mState.phase = EFlashPhase::Cancelled;
                        mState.error = res.error().toQString();
                        emit notify(QStringLiteral("info"), mState.error);
                    } else {
                        mState.phase = EFlashPhase::Failed;
                        mState.error = res.error().toQString();
                        emit notify(QStringLiteral("error"), mState.error);
                    }
                    publishState();
                    refreshTargets();
                    if (mDriveController != nullptr)
                        mDriveController->loadDrives();
                });
            });
    }

    void CUsbFlashController::cancelFlash() {
        if (mCancelFlag)
            mCancelFlag->store(true, std::memory_order_relaxed);
        if (mOperationTracker != nullptr && mActiveOpId > 0)
            mOperationTracker->cancel(mActiveOpId);
    }

    void CUsbFlashController::resetState() {
        if (mState.active)
            return;
        mState = SFlashUiState{};
        publishState();
    }

    void CUsbFlashController::publishState() {
        QJsonObject o;
        o.insert(QStringLiteral("active"), mState.active);
        o.insert(QStringLiteral("phase"), QString::fromUtf8(CUsbFlashService::phaseName(mState.phase)));
        o.insert(QStringLiteral("progress"), mState.progress);
        o.insert(QStringLiteral("bytes_done"), static_cast<qint64>(mState.bytesDone));
        o.insert(QStringLiteral("bytes_done_str"), QString::fromStdString(formatSize(mState.bytesDone)));
        o.insert(QStringLiteral("bytes_total"), static_cast<qint64>(mState.bytesTotal));
        o.insert(QStringLiteral("bytes_total_str"), mState.bytesTotal > 0 ? QString::fromStdString(formatSize(mState.bytesTotal)) : QString{});
        o.insert(QStringLiteral("speed_str"), mState.speedBytes > 0.0 ? QString::fromStdString(formatSpeed(mState.speedBytes)) : QString{});
        o.insert(QStringLiteral("eta_str"), formatEtaOpt(mState.etaSeconds));
        o.insert(QStringLiteral("verify"), mState.verify);
        o.insert(QStringLiteral("eject_after"), mState.ejectAfter);
        o.insert(QStringLiteral("verified"), mState.verified);
        o.insert(QStringLiteral("ejected"), mState.ejected);
        o.insert(QStringLiteral("image_path"), mState.imagePath);
        o.insert(QStringLiteral("image_name"), mState.imageName);
        o.insert(QStringLiteral("target_device"), mState.targetDevice);
        o.insert(QStringLiteral("target_name"), mState.targetName);
        o.insert(QStringLiteral("sha256"), mState.sha256);
        o.insert(QStringLiteral("error"), mState.error);
        o.insert(QStringLiteral("warning"), mState.warning);

        const QString json = QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
        if (mFlashStateJson != json) {
            mFlashStateJson = json;
            emit flashStateJsonChanged();
        }
    }

} // namespace loaf
