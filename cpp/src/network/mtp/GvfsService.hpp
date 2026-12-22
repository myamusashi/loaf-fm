#pragma once

#include "../../core/Error.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loaf {

    struct SGvfsMtpDevice {
        std::string name;
        std::string activationRoot;
        std::string unixDevice;
        std::string mountPoint;
        std::string scheme    = "mtp";
        bool        isMounted = false;

        bool        operator==(const SGvfsMtpDevice&) const = default;
    };

    // Discovers, mounts, and unmounts Android MTP/PTP devices via GVfs (`gio mount` + $XDG_RUNTIME_DIR/gvfs).
    class CGvfsMtpService {
      public:
        [[nodiscard]] static bool                                               isGvfsMtpUri(std::string_view uri);
        [[nodiscard]] static std::optional<std::pair<std::string, std::string>> extractSchemeAndHost(std::string_view uri);
        [[nodiscard]] static std::vector<SGvfsMtpDevice>                        parseGioMountList(std::string_view output);
        [[nodiscard]] static bool                                               matchGvfsMountDir(std::string_view dirName, std::string_view uri);
        [[nodiscard]] static std::optional<std::filesystem::path>               findMountPoint(std::string_view uri, const std::filesystem::path& gvfsRoot);
        [[nodiscard]] static std::optional<std::filesystem::path>               findMountPoint(std::string_view uri);
        [[nodiscard]] static std::filesystem::path                              gvfsRootDir();

        [[nodiscard]] static std::vector<SGvfsMtpDevice>                        listDevices();
        static void                                                             startListDevices(std::move_only_function<void(std::vector<SGvfsMtpDevice>)> onFinished);
        [[nodiscard]] static TResult<std::string>                               mount(std::string_view uri);
        [[nodiscard]] static TResult<void>                                      unmount(std::string_view target);

        static void                                                             startMount(std::string uri, std::move_only_function<void(TResult<std::string>)> onFinished);
        static void                                                             startUnmount(std::string target, std::move_only_function<void(TResult<void>)> onFinished);
    };

} // namespace loaf
