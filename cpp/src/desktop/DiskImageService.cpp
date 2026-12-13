#include "DiskImageService.hpp"

#include "../core/Message.hpp"
#include "../core/Util.hpp"
#include "../fs/file/Classifier.hpp"
#include "DriveManager.hpp"

#include "qcoreapplication.h"
#include "qpointer.h"
#include "qtimer.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>

namespace loaf {
    namespace {

        constexpr int kLoopProbeMaxAttempts = 10;
        constexpr int kLoopProbeDelayMs     = 150;

        template <std::size_t N>
        consteval std::array<std::string_view, N> sortExts(std::array<std::string_view, N> arr) {
            std::ranges::sort(arr);
            return arr;
        }

        inline constexpr auto kDiskImageExts = sortExts(std::array<std::string_view, 17>{
            "iso",
            "img",
            "raw",
            "udf",
            "squashfs",
            "sfs",
            "erofs",
            "ext2",
            "ext3",
            "ext4",
            "vfat",
            "fat",
            "exfat",
            "ntfs",
            "btrfs",
            "xfs",
            "dmg",
        });

        bool                  isSystemPath(std::string_view path) {
            return path.starts_with("/snap/") || path == "/snap" || path.starts_with("/var/lib/snapd/") || path.starts_with("/nix/store/") || path == "/nix/store" ||
                path.starts_with("/boot/") || path == "/boot";
        }

        bool isLikelyBootOrEspPartition(const SUdisksBlock& blk) {
            const std::string lowerLabel = toLowerCopy(blk.idLabel);
            if (lowerLabel == "efi" || lowerLabel == "esp" || lowerLabel == "boot" || lowerLabel == "bootfs")
                return true;
            return (blk.idType == "vfat" || blk.idType == "fat") && blk.size > 0 && blk.size <= 512ULL * 1024ULL * 1024ULL;
        }

        std::string canonicalizeOrLexical(const std::filesystem::path& path) {
            std::error_code ec;
            const auto      canon = std::filesystem::weakly_canonical(path, ec);
            return ec ? path.lexically_normal().string() : canon.string();
        }

        struct SMountImageState {
            std::string                                         canonicalPath;
            std::string                                         loopObjPath;
            bool                                                createdLoop = false;
            int                                                 probeTries  = 0;
            std::vector<std::string>                            devicesToMount;
            std::size_t                                         mountIndex = 0;
            std::string                                         primaryMountPoint;
            std::move_only_function<void(TResult<std::string>)> onFinished;
        };

        void failAndCleanup(std::shared_ptr<SMountImageState> state, SError err) {
            if (!state)
                return;
            if (state->createdLoop && !state->loopObjPath.empty() && state->primaryMountPoint.empty()) {
                std::string loopObj = state->loopObjPath;
                CUdisksClient::startLoopDelete(std::move(loopObj), [state = std::move(state), err = std::move(err)](TResult<void>) mutable {
                    if (state->onFinished)
                        state->onFinished(std::unexpected(std::move(err)));
                });
                return;
            }
            if (state->onFinished)
                state->onFinished(std::unexpected(std::move(err)));
        }

        void mountNextDevice(std::shared_ptr<SMountImageState> state) {
            if (!state)
                return;
            if (state->mountIndex >= state->devicesToMount.size()) {
                if (!state->primaryMountPoint.empty()) {
                    if (state->onFinished)
                        state->onFinished(state->primaryMountPoint);
                } else {
                    failAndCleanup(std::move(state), SError::io(SMessage::key(EMessageKey::DriveErrorNoMountpoint).toJsonString()));
                }
                return;
            }
            const bool  isPrimary = (state->mountIndex == 0);
            std::string dev       = state->devicesToMount[state->mountIndex++];
            CUdisksClient::startMount(std::move(dev), [state = std::move(state), isPrimary](TResult<std::string> res) mutable {
                if (res.has_value()) {
                    if (state->primaryMountPoint.empty())
                        state->primaryMountPoint = *res;
                    mountNextDevice(std::move(state));
                    return;
                }
                if (isPrimary && state->primaryMountPoint.empty()) {
                    failAndCleanup(std::move(state), res.error());
                    return;
                }
                // Secondary partition mount failure does not block opening the already-mounted primary partition.
                mountNextDevice(std::move(state));
            });
        }

        void probeLoopFilesystems(std::shared_ptr<SMountImageState> state);

        void scheduleNextProbe(std::shared_ptr<SMountImageState> state) {
            if (!state)
                return;
            QCoreApplication* app = QCoreApplication::instance();
            if (app == nullptr) {
                failAndCleanup(std::move(state), SError::io(SMessage::key(EMessageKey::DriveErrorImageNoFilesystem).toJsonString()));
                return;
            }
            QPointer<QCoreApplication> guard(app);
            QTimer::singleShot(kLoopProbeDelayMs, app, [guard, state = std::move(state)]() mutable {
                if (!guard)
                    return;
                probeLoopFilesystems(std::move(state));
            });
        }

        void probeLoopFilesystems(std::shared_ptr<SMountImageState> state) {
            if (!state)
                return;
            CUdisksClient::startListObjects([state = std::move(state)](TResult<SUdisksSnapshot> snapRes) mutable {
                if (!snapRes.has_value()) {
                    failAndCleanup(std::move(state), snapRes.error());
                    return;
                }
                const auto blocks = CDiskImageService::selectMountableBlocksForLoop(*snapRes, state->loopObjPath);
                if (!blocks.empty()) {
                    for (const SUdisksBlock& blk : blocks) {
                        const std::string existingMp = CDriveManager::selectMountpoint(blk.mountPoints);
                        if (!existingMp.empty()) {
                            if (state->primaryMountPoint.empty())
                                state->primaryMountPoint = existingMp;
                        } else if (!blk.device.empty()) {
                            state->devicesToMount.push_back(blk.device);
                        }
                    }
                    if (!state->primaryMountPoint.empty() && state->devicesToMount.empty()) {
                        if (state->onFinished)
                            state->onFinished(state->primaryMountPoint);
                        return;
                    }
                    if (!state->devicesToMount.empty()) {
                        mountNextDevice(std::move(state));
                        return;
                    }
                }
                if (++state->probeTries < kLoopProbeMaxAttempts) {
                    scheduleNextProbe(std::move(state));
                    return;
                }
                failAndCleanup(std::move(state), SError::io(SMessage::key(EMessageKey::DriveErrorImageNoFilesystem).toJsonString()));
            });
        }

    } // namespace

    bool CDiskImageService::isDiskImagePath(std::string_view path) {
        if (path.empty())
            return false;
        const std::string ext = CFileClassifier::extension(std::filesystem::path(path).filename().string());
        if (ext.empty())
            return false;
        return std::ranges::binary_search(kDiskImageExts, ext);
    }

    bool CDiskImageService::isDirectMountImagePath(std::string_view path) {
        if (!isDiskImagePath(path))
            return false;
        const std::string ext = CFileClassifier::extension(std::filesystem::path(path).filename().string());
        return ext != "iso";
    }

    bool CDiskImageService::isUserLoopImage(const SUdisksBlock& block, const SUdisksBlock* parentLoop) {
        const bool isLoopChain =
            block.isLoop || block.device.starts_with("/dev/loop") || (parentLoop != nullptr && (parentLoop->isLoop || parentLoop->device.starts_with("/dev/loop")));
        if (!isLoopChain)
            return false;

        const std::string& backing = !block.loopBackingFile.empty() ? block.loopBackingFile : (parentLoop != nullptr ? parentLoop->loopBackingFile : block.loopBackingFile);
        if (backing.empty() || isSystemPath(backing))
            return false;
        for (const std::string& mp : block.mountPoints) {
            if (isSystemPath(mp))
                return false;
        }
        return true;
    }

    std::optional<std::string> CDiskImageService::findExistingLoopForImage(const SUdisksSnapshot& snapshot, std::string_view canonicalImagePath) {
        if (canonicalImagePath.empty())
            return std::nullopt;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            if (!blk.isLoop || blk.loopBackingFile.empty())
                continue;
            if (blk.loopBackingFile == canonicalImagePath || canonicalizeOrLexical(blk.loopBackingFile) == canonicalImagePath)
                return blk.objectPath;
        }
        return std::nullopt;
    }

    std::vector<SUdisksBlock> CDiskImageService::selectMountableBlocksForLoop(const SUdisksSnapshot& snapshot, std::string_view loopObjectPath) {
        std::vector<SUdisksBlock> out;
        if (loopObjectPath.empty())
            return out;
        for (const SUdisksBlock& blk : snapshot.blocks) {
            const bool isDirectLoop = (blk.objectPath == loopObjectPath && !blk.hasPartitionTable);
            const bool isLoopPart   = (!blk.partitionTablePath.empty() && blk.partitionTablePath == loopObjectPath);
            if (!isDirectLoop && !isLoopPart)
                continue;
            if (!blk.hasFilesystem)
                continue;
            if (blk.idType == "swap" || blk.idUsage == "other")
                continue;
            out.push_back(blk);
        }
        std::ranges::sort(out, [](const SUdisksBlock& a, const SUdisksBlock& b) {
            const bool aBoot = isLikelyBootOrEspPartition(a);
            const bool bBoot = isLikelyBootOrEspPartition(b);
            if (aBoot != bBoot)
                return !aBoot && bBoot;
            if (a.size != b.size)
                return a.size > b.size;
            return a.device < b.device;
        });
        return out;
    }

    void CDiskImageService::startMountImage(std::string imagePath, std::move_only_function<void(TResult<std::string>)> onFinished) {
        auto state        = std::make_shared<SMountImageState>();
        state->onFinished = std::move(onFinished);

        runInteractive([state = std::move(state), imagePath = std::move(imagePath)]() mutable {
            std::error_code ec;
            const auto      fsPath = std::filesystem::path(imagePath);
            if (!std::filesystem::is_regular_file(fsPath, ec) || ec) {
                if (state->onFinished)
                    state->onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::DriveErrorImageNotFound).toJsonString())));
                return;
            }
            state->canonicalPath = canonicalizeOrLexical(fsPath);

            CUdisksClient::startListObjects([state = std::move(state)](TResult<SUdisksSnapshot> snapRes) mutable {
                if (!snapRes.has_value()) {
                    failAndCleanup(std::move(state), snapRes.error());
                    return;
                }
                if (const auto existingLoop = findExistingLoopForImage(*snapRes, state->canonicalPath)) {
                    state->loopObjPath = *existingLoop;
                    state->createdLoop = false;
                    const auto blocks  = selectMountableBlocksForLoop(*snapRes, state->loopObjPath);
                    for (const SUdisksBlock& blk : blocks) {
                        const std::string existingMp = CDriveManager::selectMountpoint(blk.mountPoints);
                        if (!existingMp.empty()) {
                            if (state->primaryMountPoint.empty())
                                state->primaryMountPoint = existingMp;
                        } else if (!blk.device.empty()) {
                            state->devicesToMount.push_back(blk.device);
                        }
                    }
                    if (!state->primaryMountPoint.empty()) {
                        if (state->onFinished)
                            state->onFinished(state->primaryMountPoint);
                        return;
                    }
                    if (!state->devicesToMount.empty()) {
                        mountNextDevice(std::move(state));
                        return;
                    }
                    failAndCleanup(std::move(state), SError::io(SMessage::key(EMessageKey::DriveErrorImageNoFilesystem).toJsonString()));
                    return;
                }

                std::string pathCopy = state->canonicalPath;
                CUdisksClient::startLoopSetup(std::move(pathCopy), true, [state = std::move(state)](TResult<std::string> setupRes) mutable {
                    if (!setupRes.has_value()) {
                        failAndCleanup(std::move(state), setupRes.error());
                        return;
                    }
                    state->loopObjPath = std::move(*setupRes);
                    state->createdLoop = true;
                    probeLoopFilesystems(std::move(state));
                });
            });
        });
    }

} // namespace loaf
