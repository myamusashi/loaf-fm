#include "DiskFormatService.hpp"

#include "../core/Message.hpp"
#include "../core/Util.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace loaf {
    namespace {

        constexpr std::string_view kFatForbiddenChars = "\"*/:<>?\\|";

        bool                       isRemovableBus(std::string_view bus) {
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

        std::string buildDisplayName(const SUdisksDrive& drive, std::string_view device) {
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

        std::size_t utf8CodePointCount(std::string_view text) {
            std::size_t count = 0;
            for (const char raw : text) {
                if ((static_cast<unsigned char>(raw) & 0xC0U) != 0x80U)
                    ++count;
            }
            return count;
        }

        void appendUnique(std::vector<std::string>& out, std::string_view value) {
            if (value.empty())
                return;
            if (std::ranges::find(out, value) == out.end())
                out.emplace_back(value);
        }

        std::string formatMountedSummaryEntry(std::string_view label, std::string_view device) {
            if (!label.empty())
                return std::format("{} ({})", label, device);
            return std::string(device);
        }

        SFormatPartitionInfo buildPartitionInfo(const SUdisksBlock& part, const std::string& diskDevice, const std::unordered_map<std::string, const SUdisksBlock*>& byObject) {
            SFormatPartitionInfo info;
            info.device          = part.device;
            info.objectPath      = part.objectPath;
            info.diskDevice      = diskDevice;
            info.label           = part.idLabel;
            info.fsType          = part.idType;
            info.partitionNumber = part.partitionNumber;
            info.sizeBytes       = part.size;
            info.sizeStr         = formatSize(part.size);
            info.isEncrypted     = part.hasEncrypted;

            if (part.hasEncrypted) {
                const bool unlocked = !part.cleartextPath.empty() && part.cleartextPath != "/";
                info.isLocked       = !unlocked;
                if (unlocked) {
                    appendUnique(info.lockDevices, part.device);
                    if (const auto clearIt = byObject.find(part.cleartextPath); clearIt != byObject.end()) {
                        const SUdisksBlock* clearBlk = clearIt->second;
                        info.cleartextDevice         = clearBlk->device;
                        if (!clearBlk->idLabel.empty())
                            info.label = clearBlk->idLabel;
                        if (!clearBlk->idType.empty())
                            info.fsType = clearBlk->idType;
                        info.mountPoints = clearBlk->mountPoints;
                        if (!clearBlk->mountPoints.empty())
                            appendUnique(info.unmountDevices, clearBlk->device);
                    }
                }
            } else {
                info.mountPoints = part.mountPoints;
                if (!part.mountPoints.empty())
                    appendUnique(info.unmountDevices, part.device);
            }
            return info;
        }

    } // namespace

    std::vector<SFormatFilesystemSpec> CDiskFormatService::supportedFilesystems() {
        return {
            {.id                 = "ext4",
             .displayName        = "ext4",
             .description        = "Linux native (permissions, journaling)",
             .supportsEncryption = true,
             .takeOwnership      = true,
             .maxLabelLength     = 16,
             .asciiOnlyLabel     = false,
             .available          = true,
             .missingUtility     = {}},
            {.id                 = "exfat",
             .displayName        = "exFAT",
             .description        = "Cross-platform, files over 4 GB",
             .supportsEncryption = false,
             .takeOwnership      = false,
             .maxLabelLength     = 15,
             .asciiOnlyLabel     = false,
             .available          = true,
             .missingUtility     = {}},
            {.id                 = "vfat",
             .displayName        = "FAT32",
             .description        = "Universal compatibility (4 GB max file)",
             .supportsEncryption = false,
             .takeOwnership      = false,
             .maxLabelLength     = 11,
             .asciiOnlyLabel     = true,
             .available          = true,
             .missingUtility     = {}},
            {.id                 = "ntfs",
             .displayName        = "NTFS",
             .description        = "Windows & Linux compatible",
             .supportsEncryption = false,
             .takeOwnership      = false,
             .maxLabelLength     = 32,
             .asciiOnlyLabel     = false,
             .available          = true,
             .missingUtility     = {}},
            {.id                 = "btrfs",
             .displayName        = "Btrfs",
             .description        = "Linux copy-on-write & compression",
             .supportsEncryption = true,
             .takeOwnership      = true,
             .maxLabelLength     = 255,
             .asciiOnlyLabel     = false,
             .available          = true,
             .missingUtility     = {}},
        };
    }

    const SFormatFilesystemSpec* CDiskFormatService::findFilesystemSpec(std::string_view fsType) {
        static const std::vector<SFormatFilesystemSpec> kSpecs = supportedFilesystems();
        for (const SFormatFilesystemSpec& spec : kSpecs) {
            if (spec.id == fsType)
                return &spec;
        }
        return nullptr;
    }

    std::string_view CDiskFormatService::phaseName(EFormatPhase phase) {
        switch (phase) {
            case EFormatPhase::Idle: return "idle";
            case EFormatPhase::Preparing: return "preparing";
            case EFormatPhase::Unmounting: return "unmounting";
            case EFormatPhase::Authorizing: return "authorizing";
            case EFormatPhase::Partitioning: return "partitioning";
            case EFormatPhase::Formatting: return "formatting";
            case EFormatPhase::Remounting: return "remounting";
            case EFormatPhase::Succeeded: return "succeeded";
            case EFormatPhase::Failed: return "failed";
            case EFormatPhase::Cancelled: return "cancelled";
        }
        return "idle";
    }

    std::string_view CDiskFormatService::tableSchemeName(EPartitionTableScheme scheme) {
        return scheme == EPartitionTableScheme::Dos ? "dos" : "gpt";
    }

    TResult<std::string> CDiskFormatService::validateLabel(std::string_view fsType, std::string_view label) {
        const SFormatFilesystemSpec* spec = findFilesystemSpec(fsType);
        if (spec == nullptr)
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorUnsupportedFs).text(std::string(fsType)).toJsonString()));

        const std::string trimmed = trimCopy(label);
        if (trimmed.empty())
            return trimmed;

        for (const char raw : trimmed) {
            const auto ch = static_cast<unsigned char>(raw);
            if (ch < 0x20U || ch == 0x7FU)
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorLabelInvalidChars).toJsonString()));
            if (spec->asciiOnlyLabel && ch >= 0x80U)
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorLabelInvalidChars).toJsonString()));
            if ((spec->id == "vfat" || spec->id == "exfat") && kFatForbiddenChars.find(raw) != std::string_view::npos)
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorLabelInvalidChars).toJsonString()));
        }

        const std::size_t measured = (spec->id == "exfat" || spec->id == "ntfs") ? utf8CodePointCount(trimmed) : trimmed.size();
        if (measured > spec->maxLabelLength)
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorLabelTooLong).count(spec->maxLabelLength).toJsonString()));
        return trimmed;
    }

    TResult<void> CDiskFormatService::validateRequest(const SFormatRequest& request) {
        if (request.targetDevice.empty() || !request.targetDevice.starts_with("/dev/"))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));

        const SFormatFilesystemSpec* spec = findFilesystemSpec(request.fsType);
        if (spec == nullptr)
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorUnsupportedFs).text(request.fsType).toJsonString()));

        if (const auto labelRes = validateLabel(request.fsType, request.label); !labelRes.has_value())
            return std::unexpected(labelRes.error());

        if (request.encryptLuks2) {
            if (!spec->supportsEncryption)
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorEncryptionUnsupported).toJsonString()));
            if (request.passphrase.empty())
                return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::FormatErrorPassphraseRequired).toJsonString()));
        }
        return {};
    }

    std::vector<SFormatTarget> CDiskFormatService::listFormatTargets(const SUdisksSnapshot& snapshot) {
        std::unordered_map<std::string, const SUdisksBlock*> byObject;
        byObject.reserve(snapshot.blocks.size());
        for (const SUdisksBlock& blk : snapshot.blocks)
            byObject.emplace(blk.objectPath, &blk);

        std::unordered_set<std::string> protectedDrives;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (std::ranges::any_of(blk.mountPoints, isProtectedMountPoint)) {
                if (!blk.drivePath.empty() && blk.drivePath != "/")
                    protectedDrives.insert(blk.drivePath);
                if (!blk.cryptoBackingPath.empty() && blk.cryptoBackingPath != "/") {
                    if (const auto it = byObject.find(blk.cryptoBackingPath); it != byObject.end() && !it->second->drivePath.empty())
                        protectedDrives.insert(it->second->drivePath);
                }
            }
        }

        std::vector<SFormatTarget> targets;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (isExcludedWholeDevice(blk) || blk.drivePath.empty() || blk.drivePath == "/")
                continue;
            if (protectedDrives.contains(blk.drivePath))
                continue;
            const auto driveIt = snapshot.drives.find(blk.drivePath);
            if (driveIt == snapshot.drives.end())
                continue;
            const SUdisksDrive& drive = driveIt->second;
            if (drive.optical || (!drive.removable && !drive.mediaRemovable && !isRemovableBus(drive.connectionBus)))
                continue;

            SFormatTarget target;
            target.device             = blk.device;
            target.objectPath         = blk.objectPath;
            target.drivePath          = blk.drivePath;
            target.vendor             = trimCopy(drive.vendor);
            target.model              = trimCopy(drive.model);
            target.serial             = trimCopy(drive.serial);
            target.displayName        = buildDisplayName(drive, blk.device);
            target.connectionBus      = drive.connectionBus;
            target.partitionTableType = blk.partitionTableType;
            target.label              = blk.idLabel;
            target.fsType             = blk.idType;
            target.sizeBytes          = blk.size;
            target.sizeStr            = formatSize(blk.size);

            if (!blk.mountPoints.empty()) {
                appendUnique(target.unmountDevices, blk.device);
                appendUnique(target.mountedSummary, formatMountedSummaryEntry(blk.idLabel, blk.device));
            }
            if (blk.hasEncrypted && !blk.cleartextPath.empty() && blk.cleartextPath != "/") {
                appendUnique(target.lockDevices, blk.device);
                if (const auto clearIt = byObject.find(blk.cleartextPath); clearIt != byObject.end() && !clearIt->second->mountPoints.empty()) {
                    appendUnique(target.unmountDevices, clearIt->second->device);
                    appendUnique(target.mountedSummary, formatMountedSummaryEntry(clearIt->second->idLabel, clearIt->second->device));
                }
            }

            for (const SUdisksBlock& child : snapshot.blocks) {
                if (child.partitionTablePath != blk.objectPath || child.device.empty() || child.size == 0 || child.readOnly || child.hintSystem)
                    continue;
                SFormatPartitionInfo part = buildPartitionInfo(child, blk.device, byObject);
                for (const std::string& dev : part.unmountDevices)
                    appendUnique(target.unmountDevices, dev);
                for (const std::string& dev : part.lockDevices)
                    appendUnique(target.lockDevices, dev);
                if (!part.mountPoints.empty())
                    appendUnique(target.mountedSummary, formatMountedSummaryEntry(part.label, part.device));
                target.partitions.push_back(std::move(part));
            }

            std::ranges::sort(target.partitions, [](const SFormatPartitionInfo& a, const SFormatPartitionInfo& b) {
                if (a.partitionNumber != b.partitionNumber)
                    return a.partitionNumber < b.partitionNumber;
                return a.device < b.device;
            });
            targets.push_back(std::move(target));
        }

        std::ranges::sort(targets, [](const SFormatTarget& a, const SFormatTarget& b) {
            if (a.displayName != b.displayName)
                return a.displayName < b.displayName;
            return a.device < b.device;
        });
        return targets;
    }

    TResult<SResolvedFormatTarget> CDiskFormatService::resolveFormatTarget(const SUdisksSnapshot& snapshot, EFormatScope scope, std::string_view requestedDevice) {
        if (requestedDevice.empty() || !requestedDevice.starts_with("/dev/"))
            return std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::DriveErrorBlockOnly).toJsonString()));

        const std::vector<SFormatTarget> targets = listFormatTargets(snapshot);
        for (const SFormatTarget& target : targets) {
            const bool matchesDisk = (target.device == requestedDevice);
            for (const SFormatPartitionInfo& part : target.partitions) {
                const bool matchesPart = (part.device == requestedDevice) || (!part.cleartextDevice.empty() && part.cleartextDevice == requestedDevice);
                if (!matchesPart)
                    continue;
                if (scope == EFormatScope::WholeDisk) {
                    return SResolvedFormatTarget{
                        .device         = target.device,
                        .objectPath     = target.objectPath,
                        .diskDevice     = target.device,
                        .diskObjectPath = target.objectPath,
                        .displayName    = target.displayName,
                        .isPartition    = false,
                        .unmountDevices = target.unmountDevices,
                        .lockDevices    = target.lockDevices,
                    };
                }
                return SResolvedFormatTarget{
                    .device         = part.device,
                    .objectPath     = part.objectPath,
                    .diskDevice     = target.device,
                    .diskObjectPath = target.objectPath,
                    .displayName    = part.label.empty() ? std::format("{} ({})", target.displayName, part.device) : std::format("{} ({})", part.label, part.device),
                    .isPartition    = true,
                    .unmountDevices = part.unmountDevices,
                    .lockDevices    = part.lockDevices,
                };
            }
            if (matchesDisk) {
                return SResolvedFormatTarget{
                    .device         = target.device,
                    .objectPath     = target.objectPath,
                    .diskDevice     = target.device,
                    .diskObjectPath = target.objectPath,
                    .displayName    = target.displayName,
                    .isPartition    = false,
                    .unmountDevices = target.unmountDevices,
                    .lockDevices    = target.lockDevices,
                };
            }
        }

        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (blk.device == requestedDevice && blk.readOnly)
                return std::unexpected(SError{EErrorCode::PermissionDenied, SMessage::key(EMessageKey::FormatErrorReadOnly).toJsonString()});
        }
        return std::unexpected(SError{EErrorCode::PermissionDenied, SMessage::key(EMessageKey::FormatErrorNotRemovable).toJsonString()});
    }

} // namespace loaf
