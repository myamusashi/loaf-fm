#pragma once

#include "../../core/Error.hpp"
#include "../udisks/Client.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    struct SDrive {
        std::string   name;
        std::string   device;
        std::string   disk;
        std::string   mountPoint;
        bool          isMounted   = false;
        bool          isExternal  = false;
        bool          isLocked    = false;
        bool          isEncrypted = false;
        std::string   cryptDevice;
        std::string   fsType;
        std::uint64_t totalBytes = 0;
        std::uint64_t usedBytes  = 0;
        std::uint64_t freeBytes  = 0;
        std::string   totalStr;
        std::string   usedStr;
        std::string   freeStr;
        double        percent = 0.0;
        std::string   model;
        std::string   provider = "block";
        std::string   icon;

        bool          operator==(const SDrive&) const = default;
    };

    class CDriveManager {
      public:
        using UsageFn     = std::function_ref<std::optional<std::pair<std::uint64_t, std::uint64_t>>(std::string_view)>;
        using RemovableFn = std::function_ref<bool(std::string_view)>;

        [[nodiscard]] static std::optional<std::pair<std::uint64_t, std::uint64_t>> statvfsMount(std::string_view mount);
        [[nodiscard]] static std::string                                            selectMountpoint(std::span<const std::string> mountpoints);
        [[nodiscard]] static std::vector<SDrive>                                    parseUdisksSnapshot(const SUdisksSnapshot& snapshot, UsageFn usage, RemovableFn removable);
        [[nodiscard]] static std::vector<SDrive>                                    parseMtpDevices(std::string_view json);
        [[nodiscard]] static std::vector<SDrive>                                    listBlock();
        [[nodiscard]] static std::vector<SDrive>                                    list();
        static void                                                                 startList(std::move_only_function<void(std::vector<SDrive>)> onFinished);
        [[nodiscard]] static std::string                                            udisksObjectPath(std::string_view device);

        [[nodiscard]] static TResult<std::string>                                   mount(std::string_view device);
        [[nodiscard]] static TResult<void>                                          unmount(std::string_view device);
        [[nodiscard]] static TResult<void>                                          eject(std::string_view disk, const std::vector<SDrive>& drives);
        [[nodiscard]] static TResult<std::string>                                   unlock(std::string_view device, std::string_view passphrase);
        [[nodiscard]] static TResult<void>                                          lock(std::string_view device);
        [[nodiscard]] static TResult<void>                                          setLabel(std::string_view device, std::string_view label);

        static void                                                                 startMount(std::string device, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void                                                                 startUnmount(std::string device, std::move_only_function<void(TResult<void>)> onFinished);
        static void startEject(std::string disk, std::vector<SDrive> drives, std::move_only_function<void(TResult<void>)> onFinished);
        static void startUnlock(std::string device, std::string passphrase, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void startLock(std::string device, std::move_only_function<void(TResult<void>)> onFinished);
        static void startSetLabel(std::string device, std::string label, std::move_only_function<void(TResult<void>)> onFinished);
    };

} // namespace loaf
