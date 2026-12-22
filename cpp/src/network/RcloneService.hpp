#pragma once

#include "../core/Error.hpp"
#include "NetworkService.hpp"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace loaf {

    struct SRcloneRemote {
        std::string name;
        std::string type;

        bool        operator==(const SRcloneRemote&) const = default;
    };

    // Discovers configured rclone remotes and mounts/unmounts them via FUSE (`rclone mount` + `fusermount3 -u`).
    class CRcloneService {
      public:
        [[nodiscard]] static bool                                 isAvailable();
        [[nodiscard]] static bool                                 isFusermountAvailable();
        [[nodiscard]] static std::string                          normalizeRemoteName(std::string_view raw);
        [[nodiscard]] static std::string                          sanitizeVfsCacheMode(std::string_view mode);
        [[nodiscard]] static std::string                          buildRemoteSpec(const SNetworkProfile& profile);
        [[nodiscard]] static std::vector<SRcloneRemote>           parseListRemotesOutput(std::string_view output);
        [[nodiscard]] static std::filesystem::path                mountBaseDir();
        [[nodiscard]] static std::filesystem::path                mountPointForProfile(const SNetworkProfile& profile);
        [[nodiscard]] static std::optional<std::filesystem::path> parseRcloneMountLine(std::string_view line, std::string_view wantSpec);
        [[nodiscard]] static std::optional<std::filesystem::path> findMountPoint(const SNetworkProfile& profile, std::string_view mountsContent);
        [[nodiscard]] static std::optional<std::filesystem::path> findMountPoint(const SNetworkProfile& profile);

        [[nodiscard]] static std::vector<SRcloneRemote>           listRemotes();
        static void                                               startListRemotes(std::move_only_function<void(std::vector<SRcloneRemote>)> onFinished);

        [[nodiscard]] static SMountResult                         mount(const SNetworkProfile& profile);
        static void                                               startMount(SNetworkProfile profile, std::move_only_function<void(SMountResult)> onFinished);
        [[nodiscard]] static TResult<void>                        unmount(const SNetworkProfile& profile);
        static void                                               startUnmount(SNetworkProfile profile, std::move_only_function<void(TResult<void>)> onFinished);
    };

} // namespace loaf
