#include "TargetUtil.hpp"

#include "../../utils/StringUtil.hpp"

#include <filesystem>
#include <format>

namespace loaf::udisks {

    bool isRemovableBus(std::string_view bus) {
        const std::string lower = toLowerCopy(bus);
        return lower == "usb" || lower == "mmc" || lower == "sdio" || lower == "memstick" || lower == "firewire" || lower == "ieee1394" || lower == "1394";
    }

    bool isProtectedMountPoint(std::string_view mp) {
        if (mp.empty())
            return false;
        return mp == "/" || mp == "/home" || mp == "/boot" || mp.starts_with("/boot/") || mp == "/nix" || mp.starts_with("/nix/") || mp == "/var" || mp.starts_with("/var/") ||
            mp == "/usr" || mp.starts_with("/usr/") || mp == "/etc" || mp.starts_with("/etc/") || mp == "[SWAP]";
    }

    bool isExcludedWholeDevice(const SUdisksBlock& blk) {
        if (blk.device.empty() || !blk.device.starts_with("/dev/"))
            return true;
        if (blk.size == 0 || blk.readOnly || blk.hintSystem || blk.isLoop)
            return true;
        if (!blk.partitionTablePath.empty() && blk.partitionTablePath != "/")
            return true;
        if (!blk.cryptoBackingPath.empty() && blk.cryptoBackingPath != "/")
            return true;
        return blk.device.starts_with("/dev/loop") || blk.device.starts_with("/dev/dm-") || blk.device.starts_with("/dev/mapper/") || blk.device.starts_with("/dev/zram") ||
            blk.device.starts_with("/dev/ram") || blk.device.starts_with("/dev/sr");
    }

    std::string buildDriveDisplayName(const SUdisksDrive& drive, std::string_view device) {
        const std::string vendor = trimCopy(drive.vendor);
        const std::string model  = trimCopy(drive.model);
        if (!vendor.empty() && !model.empty()) {
            if (toLowerCopy(model).starts_with(toLowerCopy(vendor)))
                return model;
            return std::format("{} {}", vendor, model);
        }
        if (!model.empty())
            return model;
        if (!vendor.empty())
            return vendor;
        const std::string base = std::filesystem::path(device).filename().string();
        return base.empty() ? std::string(device) : base;
    }

} // namespace loaf::udisks
