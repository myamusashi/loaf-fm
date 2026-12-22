#pragma once

#include "../../core/Error.hpp"
#include "../udisks/Client.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    enum class EImageCompression {
        None,
        Gzip,
        Xz,
        Zstd,
        Bzip2,
    };

    enum class EFlashPhase {
        Idle,
        Preparing,
        Unmounting,
        Authorizing,
        Writing,
        Syncing,
        Verifying,
        Ejecting,
        Succeeded,
        Failed,
        Cancelled,
    };

    struct SFlashTargetPartition {
        std::string device;
        std::string label;
        std::string mountPoint;

        bool        operator==(const SFlashTargetPartition&) const = default;
    };

    struct SFlashTarget {
        std::string                        device;
        std::string                        objectPath;
        std::string                        drivePath;
        std::string                        vendor;
        std::string                        model;
        std::string                        serial;
        std::string                        displayName;
        std::string                        connectionBus;
        std::uint64_t                      sizeBytes = 0;
        std::string                        sizeStr;
        bool                               canEject = false;
        std::vector<SFlashTargetPartition> mountedPartitions;
        std::vector<std::string>           unmountDevices;
        std::vector<std::string>           lockDevices;

        bool                               operator==(const SFlashTarget&) const = default;
    };

    struct SFlashImageInfo {
        std::string                  path;
        std::string                  fileName;
        EImageCompression            compression    = EImageCompression::None;
        std::uint64_t                compressedSize = 0;
        std::optional<std::uint64_t> uncompressedSize;
        std::string                  toolName;
        std::string                  toolPath;
        bool                         toolAvailable = true;
        bool                         valid         = false;
        std::string                  errorJson;
    };

    struct SFlashRequest {
        std::string imagePath;
        std::string targetDevice;
        bool        verify     = true;
        bool        ejectAfter = false;
    };

    struct SFlashProgress {
        EFlashPhase   phase            = EFlashPhase::Idle;
        double        progress         = -1.0;
        std::uint64_t bytesDone        = 0;
        std::uint64_t bytesTotal       = 0;
        double        speedBytesPerSec = 0.0;
        double        etaSeconds       = -1.0;
    };

    struct SFlashOutcome {
        std::uint64_t bytesWritten = 0;
        std::string   sha256Hex;
        bool          verified = false;
        bool          ejected  = false;
        std::string   warningJson;
    };

    // Classifies flashable images, filters safe removable USB whole-disk targets, and streams images to block devices.
    class CUsbFlashService {
      public:
        using TProgressFn = std::function<void(const SFlashProgress&)>;
        using TFinishedFn = std::move_only_function<void(TResult<SFlashOutcome>)>;

        [[nodiscard]] static bool                      isFlashableImagePath(std::string_view path);
        [[nodiscard]] static EImageCompression         compressionForPath(std::string_view path);
        [[nodiscard]] static std::string_view          compressionLabel(EImageCompression compression);
        [[nodiscard]] static std::string_view          phaseName(EFlashPhase phase);
        [[nodiscard]] static SFlashImageInfo           probeImage(std::string_view path);
        [[nodiscard]] static std::vector<SFlashTarget> listFlashTargets(const SUdisksSnapshot& snapshot);

        [[nodiscard]] static TResult<SFlashOutcome>    flashToFd(const SFlashRequest& request, int destFd, std::uint64_t targetSizeBytes,
                                                                 const std::shared_ptr<std::atomic<bool>>& cancelFlag, const TProgressFn& onProgress);

        static void startFlash(SFlashRequest request, std::shared_ptr<std::atomic<bool>> cancelFlag, TProgressFn onProgress, TFinishedFn onFinished);
    };

} // namespace loaf
