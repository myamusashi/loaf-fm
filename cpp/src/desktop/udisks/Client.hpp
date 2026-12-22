#pragma once

#include "../../core/Error.hpp"
#include "../../utils/ScopedFd.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace loaf {

    struct SUdisksDrive {
        std::string objectPath;
        std::string vendor;
        std::string model;
        std::string serial;
        std::string connectionBus;
        bool        removable      = false;
        bool        mediaRemovable = false;
        bool        ejectable      = false;
        bool        optical        = false;
    };

    struct SUdisksBlock {
        std::string              objectPath;
        std::string              device;
        std::string              drivePath;
        std::string              partitionTablePath;
        std::string              partitionTableType;
        std::string              cryptoBackingPath;
        std::string              cleartextPath;
        std::string              idLabel;
        std::string              idType;
        std::string              idUsage;
        std::string              loopBackingFile;
        std::uint64_t            size              = 0;
        std::uint32_t            partitionNumber   = 0;
        bool                     isLoop            = false;
        bool                     hasPartitionTable = false;
        bool                     hasFilesystem     = false;
        bool                     hasEncrypted      = false;
        bool                     readOnly          = false;
        bool                     hintSystem        = false;
        bool                     hintIgnore        = false;
        std::vector<std::string> mountPoints;
    };

    struct SUdisksSnapshot {
        std::vector<SUdisksBlock>                     blocks;
        std::unordered_map<std::string, SUdisksDrive> drives;
    };

    struct SUdisksCanFormatResult {
        bool        available = false;
        std::string missingUtility;
    };

    struct SUdisksFormatOptions {
        std::string label;
        bool        eraseZero           = false;
        bool        takeOwnership       = false;
        bool        updatePartitionType = false;
        std::string encryptType;
        std::string encryptPassphrase;
    };

    // Thin Qt6::DBus client for org.freedesktop.UDisks2 block listing and actions.
    class CUdisksClient {
      public:
        [[nodiscard]] static std::string              blockObjectPath(std::string_view device);
        [[nodiscard]] static TResult<SUdisksSnapshot> listObjects();
        static void                                   startListObjects(std::move_only_function<void(TResult<SUdisksSnapshot>)> onFinished);

        [[nodiscard]] static TResult<std::string>     mount(std::string_view device);
        [[nodiscard]] static TResult<void>            unmount(std::string_view device);
        [[nodiscard]] static TResult<void>            powerOff(std::string_view disk);
        [[nodiscard]] static TResult<std::string>     unlock(std::string_view device, std::string_view passphrase);
        [[nodiscard]] static TResult<void>            lock(std::string_view device);
        [[nodiscard]] static TResult<void>            setLabel(std::string_view device, std::string_view label);
        [[nodiscard]] static TResult<std::string>     loopSetup(std::string_view imagePath, bool readOnly = true);
        [[nodiscard]] static TResult<void>            loopDelete(std::string_view loopDevice);

        static void                                   startMount(std::string device, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void                                   startUnmount(std::string device, std::move_only_function<void(TResult<void>)> onFinished);
        static void                                   startPowerOff(std::string disk, std::move_only_function<void(TResult<void>)> onFinished);
        static void                                   startUnlock(std::string device, std::string passphrase, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void                                   startLock(std::string device, std::move_only_function<void(TResult<void>)> onFinished);
        static void                                   startSetLabel(std::string device, std::string label, std::move_only_function<void(TResult<void>)> onFinished);
        static void                                   startLoopSetup(std::string imagePath, bool readOnly, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void                                   startLoopDelete(std::string loopDevice, std::move_only_function<void(TResult<void>)> onFinished);
        static void startOpenDevice(std::string device, std::string mode, int flags, std::move_only_function<void(TResult<CScopedFd>)> onFinished);
        static void startCanFormat(std::string fsType, std::move_only_function<void(TResult<SUdisksCanFormatResult>)> onFinished);
        static void startFormat(std::string deviceOrObjPath, std::string formatType, SUdisksFormatOptions options, std::move_only_function<void(TResult<void>)> onFinished);
        static void startCreatePartitionAndFormat(std::string diskDeviceOrObjPath, std::string formatType, SUdisksFormatOptions options,
                                                  std::move_only_function<void(TResult<std::string>)> onFinished);
        static void startCancelJob(std::string jobObjectPath, std::move_only_function<void(TResult<void>)> onFinished);
    };

} // namespace loaf
