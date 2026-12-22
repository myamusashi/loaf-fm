#include "Manager.hpp"

#include "../../core/Util.hpp"
#include "../../fs/file/OperationRunner.hpp"
#include "../../network/mtp/GvfsService.hpp"
#include "../udisks/PrepareChain.hpp"

namespace loaf {

    std::string CDriveManager::udisksObjectPath(std::string_view device) {
        return CUdisksClient::blockObjectPath(device);
    }

    TResult<std::string> CDriveManager::mount(std::string_view device) {
        if (CGvfsMtpService::isGvfsMtpUri(device))
            return CGvfsMtpService::mount(device);
        return CUdisksClient::mount(device);
    }

    TResult<void> CDriveManager::unmount(std::string_view device) {
        if (CGvfsMtpService::isGvfsMtpUri(device))
            return CGvfsMtpService::unmount(device);
        return CUdisksClient::unmount(device);
    }

    TResult<void> CDriveManager::eject(std::string_view disk, const std::vector<SDrive>& drives) {
        for (const SDrive& d : drives) {
            if (d.disk == disk && d.isMounted) {
                if (auto res = unmount(d.device); !res)
                    return std::unexpected(res.error());
            }
        }
        for (const SDrive& d : drives) {
            if (d.disk == disk && d.isEncrypted) {
                if (auto res = lock(d.cryptDevice); !res)
                    return std::unexpected(res.error());
            }
        }
        if (disk.starts_with("/dev/loop"))
            return CUdisksClient::loopDelete(disk);
        CFileOperationRunner::syncFilesystem("/");
        return CUdisksClient::powerOff(disk);
    }

    TResult<std::string> CDriveManager::unlock(std::string_view device, std::string_view passphrase) {
        return CUdisksClient::unlock(device, passphrase);
    }

    TResult<void> CDriveManager::lock(std::string_view device) {
        return CUdisksClient::lock(device);
    }

    TResult<void> CDriveManager::setLabel(std::string_view device, std::string_view label) {
        return CUdisksClient::setLabel(device, label);
    }

    void CDriveManager::startMount(std::string device, std::move_only_function<void(TResult<std::string>)> onFinished) {
        if (CGvfsMtpService::isGvfsMtpUri(device)) {
            CGvfsMtpService::startMount(std::move(device), std::move(onFinished));
            return;
        }
        CUdisksClient::startMount(std::move(device), std::move(onFinished));
    }

    void CDriveManager::startUnmount(std::string device, std::move_only_function<void(TResult<void>)> onFinished) {
        if (CGvfsMtpService::isGvfsMtpUri(device)) {
            CGvfsMtpService::startUnmount(std::move(device), std::move(onFinished));
            return;
        }
        CUdisksClient::startUnmount(std::move(device), std::move(onFinished));
    }

    void CDriveManager::startEject(std::string disk, std::vector<SDrive> drives, std::move_only_function<void(TResult<void>)> onFinished) {
        udisks::SPrepareChainSpec spec;
        for (const SDrive& d : drives) {
            if (d.disk == disk && d.isMounted)
                spec.unmountDevices.push_back(d.device);
        }
        for (const SDrive& d : drives) {
            if (d.disk == disk && d.isEncrypted)
                spec.lockDevices.push_back(d.cryptDevice);
        }
        spec.onFinished = [disk = std::move(disk), onFinished = std::move(onFinished)](TResult<void> res) mutable {
            if (!res.has_value()) {
                if (onFinished)
                    onFinished(std::unexpected(res.error()));
                return;
            }
            if (disk.starts_with("/dev/loop")) {
                CUdisksClient::startLoopDelete(std::move(disk), std::move(onFinished));
                return;
            }
            runBulk([disk = std::move(disk), onFinished = std::move(onFinished)]() mutable {
                CFileOperationRunner::syncFilesystem("/");
                CUdisksClient::startPowerOff(std::move(disk), std::move(onFinished));
            });
        };
        udisks::startUnmountAndLockChain(std::move(spec));
    }

    void CDriveManager::startUnlock(std::string device, std::string passphrase, std::move_only_function<void(TResult<std::string>)> onFinished) {
        CUdisksClient::startUnlock(std::move(device), std::move(passphrase), std::move(onFinished));
    }

    void CDriveManager::startLock(std::string device, std::move_only_function<void(TResult<void>)> onFinished) {
        CUdisksClient::startLock(std::move(device), std::move(onFinished));
    }

    void CDriveManager::startSetLabel(std::string device, std::string label, std::move_only_function<void(TResult<void>)> onFinished) {
        CUdisksClient::startSetLabel(std::move(device), std::move(label), std::move(onFinished));
    }

} // namespace loaf
