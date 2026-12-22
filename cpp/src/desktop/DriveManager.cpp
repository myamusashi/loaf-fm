#include "DriveManager.hpp"

#include "../core/Message.hpp"
#include "../core/Util.hpp"
#include "../fs/file/OperationRunner.hpp"
#include "../network/adb/Service.hpp"
#include "../network/GvfsMtpService.hpp"
#include "../network/MtpService.hpp"
#include "DiskImageService.hpp"

#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"

#include <sys/statvfs.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace loaf {
    namespace {

        bool sysfsRemovable(std::string_view name) {
            std::error_code ec;
            const auto      block = std::filesystem::path("/sys/class/block") / name;
            const auto      real  = std::filesystem::canonical(block, ec);
            if (!ec && real.string().find("/usb") != std::string::npos)
                return true;

            std::ifstream in(std::filesystem::path("/sys/block") / name / "removable");
            if (!in.is_open())
                return false;
            std::string text;
            std::getline(in, text);
            return trimCopy(text) == "1";
        }

        std::string jsonStr(const QJsonObject& obj, const QString& key) {
            const QJsonValue v = obj.value(key);
            return v.isString() ? v.toString().toStdString() : std::string{};
        }

        std::uint64_t jsonU64(const QJsonObject& obj, const QString& key) {
            const QJsonValue v = obj.value(key);
            if (v.isDouble()) {
                const double d = v.toDouble();
                if (!std::isfinite(d) || d < 0.0)
                    return 0;
                if (d >= 18446744073709551616.0)
                    return std::numeric_limits<std::uint64_t>::max();
                return static_cast<std::uint64_t>(d);
            }
            return 0;
        }

        std::uint8_t mountpointScore(std::string_view m) {
            if (m == "/")
                return 0;
            if (m == "/home")
                return 1;
            if (m.starts_with("/home/"))
                return 2;
            if (m.starts_with("/media/") || m.starts_with("/run/media/"))
                return 3;
            if (m.starts_with("/mnt/"))
                return 4;
            if (!m.starts_with("/var/") && !m.starts_with("/srv") && !m.starts_with("/root") && !m.starts_with("/nix"))
                return 5;
            return 6;
        }

        void disambiguateDriveNames(std::vector<SDrive>& drives) {
            std::unordered_map<std::string, std::size_t> counts;
            for (const SDrive& d : drives)
                ++counts[d.name];

            for (SDrive& d : drives) {
                if (counts[d.name] <= 1)
                    continue;
                std::string suffix = d.mountPoint;
                if (suffix.empty()) {
                    suffix = std::filesystem::path(d.device).filename().string();
                    if (suffix.empty())
                        suffix = d.device;
                }
                std::string         baseName = d.name;
                const QJsonDocument doc      = QJsonDocument::fromJson(QByteArray::fromStdString(d.name));
                if (doc.isObject() && doc.object().value(QStringLiteral("raw")).isString())
                    baseName = doc.object().value(QStringLiteral("raw")).toString().toStdString();
                d.name = SMessage::raw(std::format("{} ({})", baseName, suffix)).toJsonString();
            }
        }

        std::optional<std::string> hexDecodeString(std::string_view hex) {
            if (hex.empty() || hex.size() % 2 != 0)
                return std::nullopt;
            std::string out;
            out.reserve(hex.size() / 2);
            const auto nibble = [](char c) -> int {
                if (c >= '0' && c <= '9')
                    return c - '0';
                if (c >= 'a' && c <= 'f')
                    return 10 + (c - 'a');
                if (c >= 'A' && c <= 'F')
                    return 10 + (c - 'A');
                return -1;
            };
            for (std::size_t i = 0; i < hex.size(); i += 2) {
                const int hi = nibble(hex[i]);
                const int lo = nibble(hex[i + 1]);
                if (hi < 0 || lo < 0)
                    return std::nullopt;
                out.push_back(static_cast<char>((hi << 4) | lo));
            }
            return out;
        }

        // Validates a root MTP URL of the form "mtp://loaf/<hex(udi)>[/]" matching udi.
        std::optional<std::string> parseMtpRootUrl(std::string_view url, std::string_view expectedUdi) {
            static constexpr std::string_view kPrefix = "mtp://loaf/";
            if (!url.starts_with(kPrefix) || expectedUdi.empty())
                return std::nullopt;
            std::string_view rest = url.substr(kPrefix.size());
            if (rest.ends_with('/'))
                rest.remove_suffix(1);
            if (rest.empty() || rest.find('/') != std::string_view::npos)
                return std::nullopt;
            const auto decoded = hexDecodeString(rest);
            if (!decoded || *decoded != expectedUdi)
                return std::nullopt;
            return std::format("mtp://loaf/{}/", rest);
        }

        bool isExternalBus(std::string_view bus) {
            const std::string lower = toLowerCopy(bus);
            return lower == "usb" || lower == "mmc" || lower == "sdio" || lower == "firewire" || lower == "ieee1394" || lower == "1394" || lower == "memstick";
        }

        struct SEjectStepState {
            std::string                                  disk;
            std::vector<std::string>                     unmountTargets;
            std::vector<std::string>                     lockTargets;
            std::size_t                                  unmountIdx = 0;
            std::size_t                                  lockIdx    = 0;
            std::move_only_function<void(TResult<void>)> onFinished;
        };

        void advanceEject(std::shared_ptr<SEjectStepState> state) {
            if (!state)
                return;
            if (state->unmountIdx < state->unmountTargets.size()) {
                std::string dev = state->unmountTargets[state->unmountIdx++];
                CDriveManager::startUnmount(std::move(dev), [state = std::move(state)](TResult<void> res) mutable {
                    if (!res.has_value()) {
                        if (state->onFinished)
                            state->onFinished(std::unexpected(res.error()));
                        return;
                    }
                    advanceEject(std::move(state));
                });
                return;
            }
            if (state->lockIdx < state->lockTargets.size()) {
                std::string dev = state->lockTargets[state->lockIdx++];
                CDriveManager::startLock(std::move(dev), [state = std::move(state)](TResult<void> res) mutable {
                    if (!res.has_value()) {
                        if (state->onFinished)
                            state->onFinished(std::unexpected(res.error()));
                        return;
                    }
                    advanceEject(std::move(state));
                });
                return;
            }
            if (state->disk.starts_with("/dev/loop")) {
                std::string disk = state->disk;
                CUdisksClient::startLoopDelete(std::move(disk), [state = std::move(state)](TResult<void> res) mutable {
                    if (state->onFinished)
                        state->onFinished(std::move(res));
                });
                return;
            }
            runBulk([state = std::move(state)]() mutable {
                CFileOperationRunner::syncFilesystem("/");
                std::string disk = state->disk;
                CUdisksClient::startPowerOff(std::move(disk), [state = std::move(state)](TResult<void> res) mutable {
                    if (state->onFinished)
                        state->onFinished(std::move(res));
                });
            });
        }

        void appendMtpDrives(std::vector<SDrive>& drives, const std::vector<SGvfsMtpDevice>& gvfsMtpDevices, const std::vector<SMtpDevice>& kmtpDevices) {
            if (!gvfsMtpDevices.empty()) {
                for (const SGvfsMtpDevice& dev : gvfsMtpDevices) {
                    std::uint64_t total = 0;
                    std::uint64_t free  = 0;
                    if (dev.isMounted && !dev.mountPoint.empty()) {
                        if (const auto u = CDriveManager::statvfsMount(dev.mountPoint)) {
                            total = u->first;
                            free  = std::min(u->second, total);
                        }
                    }
                    const std::uint64_t used = total > free ? total - free : 0;
                    const double        pct  = total > 0 ? std::round((static_cast<double>(used) / static_cast<double>(total)) * 1000.0) / 10.0 : 0.0;
                    drives.push_back(SDrive{
                        .name        = SMessage::raw(dev.name).toJsonString(),
                        .device      = dev.activationRoot,
                        .disk        = {},
                        .mountPoint  = dev.mountPoint,
                        .isMounted   = dev.isMounted,
                        .isExternal  = true,
                        .isLocked    = false,
                        .isEncrypted = false,
                        .cryptDevice = {},
                        .fsType      = dev.scheme,
                        .totalBytes  = total,
                        .usedBytes   = used,
                        .freeBytes   = free,
                        .totalStr    = formatSize(total),
                        .usedStr     = formatSize(used),
                        .freeStr     = formatSize(free),
                        .percent     = pct,
                        .model       = dev.name,
                        .provider    = "gvfs-mtp",
                        .icon        = "device-mobile",
                    });
                }
                return;
            }

            for (const SMtpDevice& dev : kmtpDevices) {
                const std::uint64_t total = dev.totalBytes;
                const std::uint64_t free  = std::min(dev.freeBytes, total);
                const std::uint64_t used  = total > free ? total - free : 0;
                const double        pct   = total > 0 ? std::round((static_cast<double>(used) / static_cast<double>(total)) * 1000.0) / 10.0 : 0.0;
                drives.push_back(SDrive{
                    .name        = SMessage::raw(dev.name).toJsonString(),
                    .device      = dev.url,
                    .disk        = {},
                    .mountPoint  = {},
                    .isMounted   = false,
                    .isExternal  = true,
                    .isLocked    = false,
                    .isEncrypted = false,
                    .cryptDevice = {},
                    .fsType      = "mtp",
                    .totalBytes  = total,
                    .usedBytes   = used,
                    .freeBytes   = free,
                    .totalStr    = formatSize(total),
                    .usedStr     = formatSize(used),
                    .freeStr     = formatSize(free),
                    .percent     = pct,
                    .model       = dev.name,
                    .provider    = "mtp",
                    .icon        = "device-mobile",
                });
            }
        }

        void appendAdbDrives(std::vector<SDrive>& drives, const std::vector<SAdbDevice>& adbDevices) {
            for (const SAdbDevice& dev : adbDevices) {
                const std::uint64_t total = dev.totalBytes;
                const std::uint64_t free  = std::min(dev.freeBytes, total);
                const std::uint64_t used  = total > free ? total - free : 0;
                const double        pct   = total > 0 ? std::round((static_cast<double>(used) / static_cast<double>(total)) * 1000.0) / 10.0 : 0.0;
                drives.push_back(SDrive{
                    .name        = SMessage::raw(dev.displayName()).toJsonString(),
                    .device      = dev.defaultEntryUrl(),
                    .disk        = {},
                    .mountPoint  = {},
                    .isMounted   = false,
                    .isExternal  = true,
                    .isLocked    = !dev.isReady(),
                    .isEncrypted = false,
                    .cryptDevice = {},
                    .fsType      = "adb",
                    .totalBytes  = total,
                    .usedBytes   = used,
                    .freeBytes   = free,
                    .totalStr    = formatSize(total),
                    .usedStr     = formatSize(used),
                    .freeStr     = formatSize(free),
                    .percent     = pct,
                    .model       = dev.state,
                    .provider    = "adb",
                    .icon        = "android-logo",
                });
            }
        }

        struct SAsyncListDrivesState {
            std::mutex                                         mutex;
            bool                                               blockDone = false;
            bool                                               mtpDone   = false;
            bool                                               adbDone   = false;
            std::optional<SUdisksSnapshot>                     snapshot;
            std::vector<SGvfsMtpDevice>                        gvfsMtpDevices;
            std::vector<SMtpDevice>                            kmtpDevices;
            std::vector<SAdbDevice>                            adbDevices;
            std::move_only_function<void(std::vector<SDrive>)> onFinished;
        };

        void finishAsyncDriveListIfReady(const std::shared_ptr<SAsyncListDrivesState>& state) {
            std::optional<SUdisksSnapshot>                     snapshot;
            std::vector<SGvfsMtpDevice>                        gvfsMtp;
            std::vector<SMtpDevice>                            kmtp;
            std::vector<SAdbDevice>                            adb;
            std::move_only_function<void(std::vector<SDrive>)> cb;
            {
                std::scoped_lock lock(state->mutex);
                if (!state->blockDone || !state->mtpDone || !state->adbDone || !state->onFinished)
                    return;
                snapshot = std::move(state->snapshot);
                gvfsMtp  = std::move(state->gvfsMtpDevices);
                kmtp     = std::move(state->kmtpDevices);
                adb      = std::move(state->adbDevices);
                cb       = std::move(state->onFinished);
            }
            runBulk([snapshot = std::move(snapshot), gvfsMtp = std::move(gvfsMtp), kmtp = std::move(kmtp), adb = std::move(adb), cb = std::move(cb)]() mutable {
                std::vector<SDrive> drives;
                if (snapshot.has_value())
                    drives = CDriveManager::parseUdisksSnapshot(
                        *snapshot, [](std::string_view m) { return CDriveManager::statvfsMount(m); }, [](std::string_view n) { return sysfsRemovable(n); });
                appendMtpDrives(drives, gvfsMtp, kmtp);
                appendAdbDrives(drives, adb);
                cb(std::move(drives));
            });
        }

    } // namespace

    std::optional<std::pair<std::uint64_t, std::uint64_t>> CDriveManager::statvfsMount(std::string_view mount) {
        struct statvfs    st{};
        const std::string path(mount);
        if (::statvfs(path.c_str(), &st) != 0)
            return std::nullopt;
        const std::uint64_t frag  = (st.f_frsize > 0) ? static_cast<std::uint64_t>(st.f_frsize) : static_cast<std::uint64_t>(st.f_bsize);
        const std::uint64_t total = static_cast<std::uint64_t>(st.f_blocks) * frag;
        const std::uint64_t free  = static_cast<std::uint64_t>(st.f_bavail) * frag;
        return std::make_pair(total, free);
    }

    std::string CDriveManager::selectMountpoint(std::span<const std::string> mountpoints) {
        std::vector<std::string> valid;
        for (const std::string& mp : mountpoints) {
            if (!mp.empty())
                valid.push_back(mp);
        }
        std::ranges::sort(valid, [](const std::string& a, const std::string& b) {
            const auto sa = mountpointScore(a);
            const auto sb = mountpointScore(b);
            if (sa != sb)
                return sa < sb;
            if (a.size() != b.size())
                return a.size() < b.size();
            return a < b;
        });
        return valid.empty() ? std::string{} : valid.front();
    }

    std::vector<SDrive> CDriveManager::parseUdisksSnapshot(const SUdisksSnapshot& snapshot, UsageFn usage, RemovableFn removable) {
        std::unordered_map<std::string, const SUdisksBlock*> blockByPath;
        std::unordered_set<std::string>                      parentTables;
        std::unordered_set<std::string>                      unlockedBacking;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (!blk.objectPath.empty())
                blockByPath.emplace(blk.objectPath, &blk);
            if (!blk.partitionTablePath.empty() && blk.partitionTablePath != "/")
                parentTables.insert(blk.partitionTablePath);
            if (!blk.cryptoBackingPath.empty() && blk.cryptoBackingPath != "/")
                unlockedBacking.insert(blk.cryptoBackingPath);
        }

        std::vector<SDrive> out;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (blk.device.empty())
                continue;
            if (blk.hasPartitionTable || parentTables.contains(blk.objectPath))
                continue;

            const bool isLuks = blk.hasEncrypted || blk.idType == "crypto_LUKS";
            if (isLuks && ((!blk.cleartextPath.empty() && blk.cleartextPath != "/") || unlockedBacking.contains(blk.objectPath)))
                continue;

            const std::string fsType = !blk.idType.empty() ? blk.idType : (isLuks ? std::string("crypto_LUKS") : std::string{});
            if ((fsType.empty() && !isLuks) || fsType == "swap" || blk.idUsage == "other")
                continue;

            const std::string mount = selectMountpoint(blk.mountPoints);
            if (mount == "[SWAP]" || mount.starts_with("/boot") || mount == "/nix/store")
                continue;

            const SUdisksBlock* origin = &blk;
            std::string         cryptDevice;
            if (!blk.cryptoBackingPath.empty() && blk.cryptoBackingPath != "/") {
                if (const auto it = blockByPath.find(blk.cryptoBackingPath); it != blockByPath.end()) {
                    origin      = it->second;
                    cryptDevice = origin->device;
                }
            }

            const SUdisksBlock* diskBlock = origin;
            if (!origin->partitionTablePath.empty() && origin->partitionTablePath != "/") {
                if (const auto it = blockByPath.find(origin->partitionTablePath); it != blockByPath.end())
                    diskBlock = it->second;
            }

            const bool isLoopChain = blk.isLoop || blk.device.starts_with("/dev/loop") || diskBlock->isLoop || diskBlock->device.starts_with("/dev/loop");
            const bool isUserLoop  = isLoopChain && CDiskImageService::isUserLoopImage(blk, diskBlock);
            if (isLoopChain && !isUserLoop)
                continue;

            const std::string   disk = !diskBlock->device.empty() ? diskBlock->device : origin->device;

            const SUdisksDrive* drive = nullptr;
            for (const std::string* drivePath : {&origin->drivePath, &diskBlock->drivePath, &blk.drivePath}) {
                if (!drivePath->empty() && *drivePath != "/") {
                    if (const auto it = snapshot.drives.find(*drivePath); it != snapshot.drives.end()) {
                        drive = &it->second;
                        break;
                    }
                }
            }

            const std::string diskName    = std::filesystem::path(disk).filename().string();
            const std::string backingFile = !blk.loopBackingFile.empty() ? blk.loopBackingFile : diskBlock->loopBackingFile;
            const std::string backingName = backingFile.empty() ? std::string{} : std::filesystem::path(backingFile).filename().string();
            const std::string model       = isUserLoop ? backingName : (drive != nullptr ? trimCopy(drive->model) : std::string{});
            const bool    external = isUserLoop || (drive != nullptr && (drive->removable || drive->mediaRemovable || isExternalBus(drive->connectionBus))) || removable(diskName);

            const bool    mounted = !mount.empty();
            std::uint64_t total   = blk.size;
            std::uint64_t free    = blk.size;
            if (mounted) {
                if (const auto u = usage(mount)) {
                    total = u->first;
                    free  = u->second;
                } else {
                    total = blk.size;
                    free  = 0;
                }
            }
            const std::uint64_t used = total > free ? total - free : 0;

            const std::string   devName = std::filesystem::path(blk.device).filename().string();
            std::string         display;
            if (!blk.idLabel.empty()) {
                display = SMessage::raw(blk.idLabel).toJsonString();
            } else if (isUserLoop && !backingName.empty()) {
                display = SMessage::raw(backingName).toJsonString();
            } else if (mount == "/") {
                display = SMessage::key(EMessageKey::DriveRoot).toJsonString();
            } else if (mounted) {
                const std::string fname = std::filesystem::path(mount).filename().string();
                display                 = SMessage::raw(fname.empty() ? devName : fname).toJsonString();
            } else if (!model.empty()) {
                display = SMessage::raw(std::format("{} ({})", model, formatSize(blk.size))).toJsonString();
            } else {
                display = SMessage::key(EMessageKey::DriveVolume).text(formatSize(blk.size)).toJsonString();
            }

            const double pct = (total > 0 && mounted) ? std::round((static_cast<double>(used) / static_cast<double>(total)) * 1000.0) / 10.0 : 0.0;

            out.push_back(SDrive{
                .name        = std::move(display),
                .device      = blk.device,
                .disk        = disk,
                .mountPoint  = mount,
                .isMounted   = mounted,
                .isExternal  = external,
                .isLocked    = isLuks,
                .isEncrypted = !cryptDevice.empty(),
                .cryptDevice = std::move(cryptDevice),
                .fsType      = fsType,
                .totalBytes  = total,
                .usedBytes   = used,
                .freeBytes   = free,
                .totalStr    = formatSize(total),
                .usedStr     = formatSize(used),
                .freeStr     = formatSize(free),
                .percent     = pct,
                .model       = model,
                .provider    = isUserLoop ? "loop" : "block",
                .icon        = isUserLoop ? "disc" : std::string{},
            });
        }

        disambiguateDriveNames(out);
        return out;
    }

    std::vector<SDrive> CDriveManager::parseMtpDevices(std::string_view json) {
        std::vector<SDrive> out;
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(json.data(), static_cast<qsizetype>(json.size())));
        if (!doc.isArray())
            return out;

        for (const QJsonValue& itemVal : doc.array()) {
            if (!itemVal.isObject())
                continue;
            const QJsonObject   item  = itemVal.toObject();
            const std::string   name  = trimCopy(jsonStr(item, QStringLiteral("name")));
            const std::string   url   = jsonStr(item, QStringLiteral("url"));
            const std::string   udi   = jsonStr(item, QStringLiteral("udi"));
            const std::string   model = trimCopy(jsonStr(item, QStringLiteral("model")));
            const std::uint64_t total = jsonU64(item, QStringLiteral("total_bytes"));
            const std::uint64_t free  = jsonU64(item, QStringLiteral("free_bytes"));
            const std::uint64_t used  = total > free ? total - free : 0;
            const double        pct   = total > 0 ? std::round((static_cast<double>(used) / static_cast<double>(total)) * 1000.0) / 10.0 : 0.0;

            const auto          normalizedUrl = parseMtpRootUrl(url, udi);
            if (!normalizedUrl)
                continue;

            out.push_back(SDrive{
                .name        = !name.empty() ? SMessage::raw(name).toJsonString() : SMessage::key(EMessageKey::DriveMtpDevice).toJsonString(),
                .device      = *normalizedUrl,
                .disk        = {},
                .mountPoint  = {},
                .isMounted   = false,
                .isExternal  = true,
                .isLocked    = false,
                .isEncrypted = false,
                .cryptDevice = {},
                .fsType      = "mtp",
                .totalBytes  = total,
                .usedBytes   = used,
                .freeBytes   = free,
                .totalStr    = formatSize(total),
                .usedStr     = formatSize(used),
                .freeStr     = formatSize(free),
                .percent     = pct,
                .model       = model,
                .provider    = "mtp",
                .icon        = "device-mobile",
            });
        }
        return out;
    }

    std::vector<SDrive> CDriveManager::listBlock() {
        const auto snapshot = CUdisksClient::listObjects();
        if (!snapshot.has_value())
            return {};
        return parseUdisksSnapshot(*snapshot, [](std::string_view m) { return statvfsMount(m); }, [](std::string_view n) { return sysfsRemovable(n); });
    }

    std::vector<SDrive> CDriveManager::list() {
        auto                    drives         = listBlock();
        const auto              gvfsMtpDevices = CGvfsMtpService::listDevices();
        std::vector<SMtpDevice> kmtpDevices;
        if (gvfsMtpDevices.empty())
            kmtpDevices = CMtpService::listDevices();
        appendMtpDrives(drives, gvfsMtpDevices, kmtpDevices);
        appendAdbDrives(drives, CAdbService::listDevices());
        return drives;
    }

    void CDriveManager::startList(std::move_only_function<void(std::vector<SDrive>)> onFinished) {
        auto state        = std::make_shared<SAsyncListDrivesState>();
        state->onFinished = std::move(onFinished);

        CUdisksClient::startListObjects([state](TResult<SUdisksSnapshot> res) mutable {
            {
                std::scoped_lock lock(state->mutex);
                if (res.has_value())
                    state->snapshot = std::move(*res);
                state->blockDone = true;
            }
            finishAsyncDriveListIfReady(state);
        });

        CGvfsMtpService::startListDevices([state](std::vector<SGvfsMtpDevice> gvfsMtp) mutable {
            if (!gvfsMtp.empty()) {
                {
                    std::scoped_lock lock(state->mutex);
                    state->gvfsMtpDevices = std::move(gvfsMtp);
                    state->mtpDone        = true;
                }
                finishAsyncDriveListIfReady(state);
                return;
            }
            CMtpService::startListDevices([state](std::vector<SMtpDevice> kmtp) mutable {
                {
                    std::scoped_lock lock(state->mutex);
                    state->kmtpDevices = std::move(kmtp);
                    state->mtpDone     = true;
                }
                finishAsyncDriveListIfReady(state);
            });
        });

        CAdbService::startListDevices([state](std::vector<SAdbDevice> adb) mutable {
            {
                std::scoped_lock lock(state->mutex);
                state->adbDevices = std::move(adb);
                state->adbDone    = true;
            }
            finishAsyncDriveListIfReady(state);
        });
    }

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
        auto state        = std::make_shared<SEjectStepState>();
        state->disk       = std::move(disk);
        state->onFinished = std::move(onFinished);
        for (const SDrive& d : drives) {
            if (d.disk == state->disk && d.isMounted)
                state->unmountTargets.push_back(d.device);
        }
        for (const SDrive& d : drives) {
            if (d.disk == state->disk && d.isEncrypted)
                state->lockTargets.push_back(d.cryptDevice);
        }
        advanceEject(std::move(state));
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
