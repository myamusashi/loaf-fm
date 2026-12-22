#include "DriveController.hpp"

#include "../desktop/DiskImageService.hpp"
#include "../desktop/udisks/Client.hpp"
#include "../fs/FolderWatcher.hpp"
#include "Message.hpp"
#include "Util.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <string>

namespace loaf {
    namespace {

        QJsonObject driveToJson(const SDrive& d) {
            QJsonObject o;
            o.insert(QStringLiteral("name"), QString::fromStdString(d.name));
            o.insert(QStringLiteral("device"), QString::fromStdString(d.device));
            o.insert(QStringLiteral("disk"), QString::fromStdString(d.disk));
            o.insert(QStringLiteral("mount_point"), QString::fromStdString(d.mountPoint));
            o.insert(QStringLiteral("is_mounted"), d.isMounted);
            o.insert(QStringLiteral("is_external"), d.isExternal);
            o.insert(QStringLiteral("is_locked"), d.isLocked);
            o.insert(QStringLiteral("is_encrypted"), d.isEncrypted);
            o.insert(QStringLiteral("crypt_device"), QString::fromStdString(d.cryptDevice));
            o.insert(QStringLiteral("fs_type"), QString::fromStdString(d.fsType));
            o.insert(QStringLiteral("total_bytes"), static_cast<qint64>(d.totalBytes));
            o.insert(QStringLiteral("used_bytes"), static_cast<qint64>(d.usedBytes));
            o.insert(QStringLiteral("free_bytes"), static_cast<qint64>(d.freeBytes));
            o.insert(QStringLiteral("total_str"), QString::fromStdString(d.totalStr));
            o.insert(QStringLiteral("used_str"), QString::fromStdString(d.usedStr));
            o.insert(QStringLiteral("free_str"), QString::fromStdString(d.freeStr));
            o.insert(QStringLiteral("percent"), d.percent);
            o.insert(QStringLiteral("model"), QString::fromStdString(d.model));
            o.insert(QStringLiteral("provider"), QString::fromStdString(d.provider));
            o.insert(QStringLiteral("icon"), QString::fromStdString(d.icon));
            return o;
        }

    } // namespace

    CDriveController::CDriveController(QObject* parent) :
        QObject(parent), mDeviceWatcher(new CDeviceWatcher(this)), mLoadGeneration(std::make_shared<std::atomic<std::uint64_t>>(0)), mDispatcher(this) {
        connect(mDeviceWatcher, &CDeviceWatcher::devicesChanged, this, [this]() {
            loadDrives();
            emit mountTableChanged();
        });
        loadDrives();
    }

    CDriveController::~CDriveController() {
        mLoadGeneration->fetch_add(1, std::memory_order_seq_cst);
        mDispatcher.invalidate();
    }

    void CDriveController::loadDrives() {
        const std::uint64_t gen    = mLoadGeneration->fetch_add(1, std::memory_order_seq_cst) + 1;
        auto                genPtr = mLoadGeneration;
        const auto          token  = mDispatcher.token();
        CDriveManager::startList([this, token, gen, genPtr = std::move(genPtr)](std::vector<SDrive> drives) mutable {
            if (genPtr->load(std::memory_order_seq_cst) != gen)
                return;
            QJsonArray arr;
            for (const auto& d : drives)
                arr.append(driveToJson(d));
            const QString json = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            CGuiDispatcher::post(token, [this, gen, genPtr, drives = std::move(drives), json]() mutable {
                if (genPtr->load(std::memory_order_seq_cst) != gen)
                    return;
                mDrives = std::move(drives);
                if (mDrivesJson != json) {
                    mDrivesJson = json;
                    emit drivesJsonChanged();
                }
            });
        });
    }

    void CDriveController::emitDriveOutcome(const QString& action, const QString& device, bool ok, const QString& mountPoint, const QString& errorText) {
        QJsonObject out;
        out.insert(QStringLiteral("action"), action);
        if (!device.isEmpty())
            out.insert(QStringLiteral("device"), device);
        out.insert(QStringLiteral("reload_drives"), true);
        if (ok && !mountPoint.isEmpty())
            out.insert(QStringLiteral("mount_point"), mountPoint);
        if (!ok && !errorText.isEmpty())
            emit notify(QStringLiteral("error"), errorText);
        emit operationFinished(QStringLiteral("drive"), ok, QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
    }

    void CDriveController::mountDrive(const QString& device) {
        const auto        token = mDispatcher.token();
        const std::string dev   = device.toStdString();
        CDriveManager::startMount(dev, [this, token, device](TResult<std::string> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res), device]() {
                if (res.has_value())
                    emitDriveOutcome(QStringLiteral("mount"), device, true, QString::fromStdString(*res), {});
                else
                    emitDriveOutcome(QStringLiteral("mount"), device, false, {}, res.error().toQString());
            });
        });
    }

    void CDriveController::mountImage(const QString& imagePath) {
        const auto        token = mDispatcher.token();
        const std::string path  = imagePath.toStdString();
        CDiskImageService::startMountImage(path, [this, token, imagePath](TResult<std::string> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res), imagePath]() {
                if (res.has_value())
                    emitDriveOutcome(QStringLiteral("mount_image"), imagePath, true, QString::fromStdString(*res), {});
                else
                    emitDriveOutcome(QStringLiteral("mount_image"), imagePath, false, {}, res.error().toQString());
            });
        });
    }

    void CDriveController::unmountDrive(const QString& device) {
        const auto        token = mDispatcher.token();
        const std::string dev   = device.toStdString();

        std::string       loopDiskToDetach;
        for (const SDrive& d : mDrives) {
            if (d.device == dev && d.provider == "loop" && d.disk.starts_with("/dev/loop")) {
                bool otherMounted = false;
                for (const SDrive& sibling : mDrives) {
                    if (sibling.disk == d.disk && sibling.device != dev && sibling.isMounted) {
                        otherMounted = true;
                        break;
                    }
                }
                if (!otherMounted)
                    loopDiskToDetach = d.disk;
                break;
            }
        }

        CDriveManager::startUnmount(dev, [this, token, device, loopDiskToDetach = std::move(loopDiskToDetach)](TResult<void> res) mutable {
            if (res.has_value() && !loopDiskToDetach.empty()) {
                CUdisksClient::startLoopDelete(std::move(loopDiskToDetach), [this, token, device](TResult<void> delRes) mutable {
                    CGuiDispatcher::post(token, [this, delRes = std::move(delRes), device]() {
                        if (delRes.has_value())
                            emit notify(QStringLiteral("info"), SMessage::key(EMessageKey::OutcomeImageDetached).toQString());
                        emitDriveOutcome(QStringLiteral("unmount"), device, delRes.has_value(), {}, delRes.has_value() ? QString{} : delRes.error().toQString());
                    });
                });
                return;
            }
            CGuiDispatcher::post(token, [this, res = std::move(res), device]() {
                emitDriveOutcome(QStringLiteral("unmount"), device, res.has_value(), {}, res.has_value() ? QString{} : res.error().toQString());
            });
        });
    }

    void CDriveController::ejectDrive(const QString& disk) {
        const auto        token  = mDispatcher.token();
        const std::string d      = disk.toStdString();
        const bool        isLoop = d.starts_with("/dev/loop");
        const auto        drives = mDrives;
        CDriveManager::startEject(d, drives, [this, token, isLoop](TResult<void> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res), isLoop]() {
                if (res.has_value() && isLoop)
                    emit notify(QStringLiteral("info"), SMessage::key(EMessageKey::OutcomeImageDetached).toQString());
                emitDriveOutcome(QStringLiteral("eject"), {}, res.has_value(), {}, res.has_value() ? QString{} : res.error().toQString());
            });
        });
    }

    void CDriveController::unlockDrive(const QString& device, const QString& password, bool) {
        if (password.isEmpty()) {
            QJsonObject req;
            req.insert(QStringLiteral("kind"), QStringLiteral("luks"));
            req.insert(QStringLiteral("device"), device);
            emit passwordRequired(QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)));
            return;
        }
        const auto        token = mDispatcher.token();
        const std::string dev   = device.toStdString();
        const std::string pw    = password.toStdString();
        CDriveManager::startUnlock(dev, pw, [this, token, device](TResult<std::string> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res), device]() {
                if (res.has_value())
                    emitDriveOutcome(QStringLiteral("unlock"), device, true, QString::fromStdString(*res), {});
                else
                    emitDriveOutcome(QStringLiteral("unlock"), device, false, {}, res.error().toQString());
            });
        });
    }

    void CDriveController::lockDrive(const QString& cryptDevice) {
        const auto        token = mDispatcher.token();
        const std::string dev   = cryptDevice.toStdString();
        CDriveManager::startLock(dev, [this, token](TResult<void> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                emitDriveOutcome(QStringLiteral("lock"), {}, res.has_value(), {}, res.has_value() ? QString{} : res.error().toQString());
            });
        });
    }

    void CDriveController::renameDrive(const QString& device, const QString& label) {
        const auto        token = mDispatcher.token();
        const std::string dev   = device.toStdString();
        const std::string lbl   = label.toStdString();
        CDriveManager::startSetLabel(dev, lbl, [this, token](TResult<void> res) mutable {
            CGuiDispatcher::post(token, [this, res = std::move(res)]() {
                if (!res.has_value())
                    emit notify(QStringLiteral("error"), res.error().toQString());
                loadDrives();
            });
        });
    }

} // namespace loaf
