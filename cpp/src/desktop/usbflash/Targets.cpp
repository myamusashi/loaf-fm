#include "Service.hpp"

#include "../../core/Message.hpp"
#include "../../core/Util.hpp"
#include "../DriveManager.hpp"

#include "qstandardpaths.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <unordered_map>
#include <unordered_set>

namespace loaf {
    namespace {

        constexpr std::array<std::string_view, 6> kRawImageExts = {
            "bin", "hddimg", "img", "iso", "raw", "wic",
        };

        constexpr std::array<std::string_view, 5> kCompoundBaseExts = {
            "hddimg", "img", "iso", "raw", "wic",
        };

        bool isRawImageExt(std::string_view ext) {
            return std::ranges::find(kRawImageExts, ext) != kRawImageExts.end();
        }

        bool isCompoundBaseExt(std::string_view ext) {
            return std::ranges::find(kCompoundBaseExts, ext) != kCompoundBaseExts.end();
        }

        std::string lowerExtension(std::string_view name) {
            const std::size_t dot = name.rfind('.');
            if (dot == std::string_view::npos || dot == 0 || dot + 1 >= name.size())
                return {};
            return toLowerCopy(name.substr(dot + 1));
        }

        EImageCompression compressionForExt(std::string_view ext) {
            if (ext == "gz")
                return EImageCompression::Gzip;
            if (ext == "xz")
                return EImageCompression::Xz;
            if (ext == "zst" || ext == "zstd")
                return EImageCompression::Zstd;
            if (ext == "bz2")
                return EImageCompression::Bzip2;
            return EImageCompression::None;
        }

        struct SToolResolution {
            std::string displayName;
            std::string executablePath;
        };

        SToolResolution resolveDecompressor(EImageCompression compression) {
            const auto findAny = [](std::span<const std::string_view> candidates) -> std::string {
                if (const auto found = whichAny(candidates); found.has_value())
                    return found->string();
                return {};
            };
            static constexpr std::array<std::string_view, 2> kGzip  = {"pigz", "gzip"};
            static constexpr std::array<std::string_view, 1> kXz    = {"xz"};
            static constexpr std::array<std::string_view, 1> kZstd  = {"zstd"};
            static constexpr std::array<std::string_view, 3> kBzip2 = {"pbzip2", "lbzip2", "bzip2"};
            switch (compression) {
                case EImageCompression::None: return {};
                case EImageCompression::Gzip: return {"gzip", findAny(kGzip)};
                case EImageCompression::Xz: return {"xz", findAny(kXz)};
                case EImageCompression::Zstd: return {"zstd", findAny(kZstd)};
                case EImageCompression::Bzip2: return {"bzip2", findAny(kBzip2)};
            }
            return {};
        }

        bool isFlashableBus(std::string_view bus) {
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

    } // namespace

    EImageCompression CUsbFlashService::compressionForPath(std::string_view path) {
        if (path.empty())
            return EImageCompression::None;
        const std::string fileName = std::filesystem::path(path).filename().string();
        return compressionForExt(lowerExtension(fileName));
    }

    bool CUsbFlashService::isFlashableImagePath(std::string_view path) {
        if (path.empty())
            return false;
        const std::string fileName = std::filesystem::path(path).filename().string();
        const std::string ext      = lowerExtension(fileName);
        if (ext.empty())
            return false;
        if (isRawImageExt(ext))
            return true;
        if (compressionForExt(ext) == EImageCompression::None)
            return false;
        const std::size_t      dot = fileName.rfind('.');
        const std::string_view stem(fileName.data(), dot);
        return isCompoundBaseExt(lowerExtension(stem));
    }

    std::string_view CUsbFlashService::compressionLabel(EImageCompression compression) {
        switch (compression) {
            case EImageCompression::None: return "raw";
            case EImageCompression::Gzip: return "gzip";
            case EImageCompression::Xz: return "xz";
            case EImageCompression::Zstd: return "zstd";
            case EImageCompression::Bzip2: return "bzip2";
        }
        return "raw";
    }

    std::string_view CUsbFlashService::phaseName(EFlashPhase phase) {
        switch (phase) {
            case EFlashPhase::Idle: return "idle";
            case EFlashPhase::Preparing: return "preparing";
            case EFlashPhase::Unmounting: return "unmounting";
            case EFlashPhase::Authorizing: return "authorizing";
            case EFlashPhase::Writing: return "writing";
            case EFlashPhase::Syncing: return "syncing";
            case EFlashPhase::Verifying: return "verifying";
            case EFlashPhase::Ejecting: return "ejecting";
            case EFlashPhase::Succeeded: return "succeeded";
            case EFlashPhase::Failed: return "failed";
            case EFlashPhase::Cancelled: return "cancelled";
        }
        return "idle";
    }

    SFlashImageInfo CUsbFlashService::probeImage(std::string_view path) {
        SFlashImageInfo info;
        info.path     = std::string(path);
        info.fileName = std::filesystem::path(path).filename().string();

        std::error_code ec;
        const auto      fsPath = std::filesystem::path(path);
        if (path.empty() || !std::filesystem::is_regular_file(fsPath, ec) || ec) {
            info.errorJson = SMessage::key(EMessageKey::FlashErrorImageNotFound).toJsonString();
            return info;
        }
        const std::uint64_t fileSize = std::filesystem::file_size(fsPath, ec);
        if (ec || fileSize == 0) {
            info.errorJson = SMessage::key(EMessageKey::FlashErrorEmptyImage).toJsonString();
            return info;
        }

        info.compressedSize = fileSize;
        info.compression    = compressionForPath(path);
        if (info.compression == EImageCompression::None) {
            info.uncompressedSize = fileSize;
            info.toolAvailable    = true;
            info.valid            = true;
            return info;
        }

        const SToolResolution tool = resolveDecompressor(info.compression);
        info.toolName              = tool.displayName;
        info.toolPath              = tool.executablePath;
        info.toolAvailable         = !tool.executablePath.empty();
        if (!info.toolAvailable) {
            info.errorJson = SMessage::key(EMessageKey::FlashErrorMissingTool).text(tool.displayName).toJsonString();
            return info;
        }
        info.valid = true;
        return info;
    }

    std::vector<SFlashTarget> CUsbFlashService::listFlashTargets(const SUdisksSnapshot& snapshot) {
        std::unordered_map<std::string, std::vector<const SUdisksBlock*>> childrenByTable;
        std::unordered_map<std::string, std::vector<const SUdisksBlock*>> cleartextByBacking;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (!blk.partitionTablePath.empty() && blk.partitionTablePath != "/")
                childrenByTable[blk.partitionTablePath].push_back(&blk);
            if (!blk.cryptoBackingPath.empty() && blk.cryptoBackingPath != "/")
                cleartextByBacking[blk.cryptoBackingPath].push_back(&blk);
        }

        std::vector<SFlashTarget> out;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (isExcludedWholeDevice(blk))
                continue;
            if (blk.drivePath.empty() || blk.drivePath == "/")
                continue;
            const auto driveIt = snapshot.drives.find(blk.drivePath);
            if (driveIt == snapshot.drives.end())
                continue;
            const SUdisksDrive& drive = driveIt->second;
            if (drive.optical)
                continue;
            if (!drive.removable && !drive.mediaRemovable && !isFlashableBus(drive.connectionBus))
                continue;

            std::vector<const SUdisksBlock*> related;
            related.push_back(&blk);
            if (const auto partIt = childrenByTable.find(blk.objectPath); partIt != childrenByTable.end())
                related.insert(related.end(), partIt->second.begin(), partIt->second.end());

            std::vector<const SUdisksBlock*> cleartexts;
            for (const SUdisksBlock* node : related) {
                if (const auto cIt = cleartextByBacking.find(node->objectPath); cIt != cleartextByBacking.end())
                    cleartexts.insert(cleartexts.end(), cIt->second.begin(), cIt->second.end());
            }

            bool                               hasProtectedMount = false;
            std::vector<SFlashTargetPartition> mountedParts;
            std::vector<std::string>           unmountDevs;
            std::vector<std::string>           lockDevs;
            std::unordered_set<std::string>    seenUnmount;
            std::unordered_set<std::string>    seenLock;

            const auto                         inspectBlock = [&](const SUdisksBlock* b) {
                if (b->idType == "swap" && !b->mountPoints.empty()) {
                    hasProtectedMount = true;
                    return;
                }
                for (const std::string& mp : b->mountPoints) {
                    if (isProtectedMountPoint(mp)) {
                        hasProtectedMount = true;
                        return;
                    }
                }
                const std::string primaryMp = CDriveManager::selectMountpoint(b->mountPoints);
                if (!primaryMp.empty() && !b->device.empty()) {
                    if (seenUnmount.insert(b->device).second) {
                        unmountDevs.push_back(b->device);
                        mountedParts.push_back(SFlashTargetPartition{
                                                    .device     = b->device,
                                                    .label      = b->idLabel,
                                                    .mountPoint = primaryMp,
                        });
                    }
                }
            };

            // Unmount unlocked cleartext filesystems before locking their backing LUKS devices.
            for (const SUdisksBlock* clearBlk : cleartexts) {
                inspectBlock(clearBlk);
                if (hasProtectedMount)
                    break;
            }
            if (!hasProtectedMount) {
                for (const SUdisksBlock* node : related) {
                    inspectBlock(node);
                    if (hasProtectedMount)
                        break;
                    if (node->hasEncrypted && !node->cleartextPath.empty() && node->cleartextPath != "/" && !node->device.empty()) {
                        if (seenLock.insert(node->device).second)
                            lockDevs.push_back(node->device);
                    }
                }
            }
            if (hasProtectedMount)
                continue;

            const std::string bus = trimCopy(drive.connectionBus);
            out.push_back(SFlashTarget{
                .device            = blk.device,
                .objectPath        = blk.objectPath,
                .drivePath         = blk.drivePath,
                .vendor            = trimCopy(drive.vendor),
                .model             = trimCopy(drive.model),
                .serial            = trimCopy(drive.serial),
                .displayName       = buildDisplayName(drive, blk.device),
                .connectionBus     = bus.empty() ? std::string("usb") : bus,
                .sizeBytes         = blk.size,
                .sizeStr           = formatSize(blk.size),
                .canEject          = drive.ejectable || drive.removable || toLowerCopy(bus) == "usb",
                .mountedPartitions = std::move(mountedParts),
                .unmountDevices    = std::move(unmountDevs),
                .lockDevices       = std::move(lockDevs),
            });
        }

        std::ranges::sort(out, [](const SFlashTarget& a, const SFlashTarget& b) { return a.device < b.device; });
        return out;
    }

} // namespace loaf
