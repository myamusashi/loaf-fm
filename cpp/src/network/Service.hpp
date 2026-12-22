#pragma once

#include "../core/Error.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace loaf {

    enum class ENetworkProtocol {
        Smb,
        Webdav,
        Sftp,
        Ftp,
        Rclone,
    };

    enum class EGioPrompt {
        None,
        Username,
        Domain,
        Password,
        Passphrase,
        HostKeyConfirm,
    };

    enum class EMountAuthMode {
        Auto,
        ExplicitPassword,
        Guest,
    };

    struct SNetworkProfile {
        std::string                    id;
        ENetworkProtocol               protocol = ENetworkProtocol::Smb;
        std::string                    name;
        std::string                    server;
        std::string                    share;
        std::string                    username;
        std::string                    domain;
        std::optional<std::uint16_t>   port;
        bool                           ssl          = true;
        bool                           remember     = false;
        std::string                    vfsCacheMode = "writes";

        [[nodiscard]] std::string      label() const;
        [[nodiscard]] std::string_view protocolStr() const;
        [[nodiscard]] std::string_view protocolDisplayName() const;
        [[nodiscard]] std::string_view protocolIcon() const;
    };

    struct SSmbMountEntry {
        std::string                  server;
        std::string                  share;
        std::string                  user;
        std::string                  domain;
        std::optional<std::uint16_t> port;
    };

    struct SDavMountEntry {
        std::string                  host;
        bool                         ssl = false;
        std::string                  prefix;
        std::string                  user;
        std::optional<std::uint16_t> port;
    };

    struct SSftpMountEntry {
        std::string                  host;
        std::string                  user;
        std::optional<std::uint16_t> port;
    };

    struct SFtpMountEntry {
        std::string                  host;
        std::string                  user;
        bool                         ssl = false;
        std::optional<std::uint16_t> port;
    };

    struct SMountResult {
        bool        ok                     = false;
        bool        authRequired           = false;
        std::string mountPoint             = {};
        std::string error                  = {};
        bool        passwordSaveFailed     = false;
        bool        hostKeyConfirmRequired = false;
        std::string hostKeyMessage         = {};
    };

    class CNetworkService {
      public:
        [[nodiscard]] static ENetworkProtocol                                          parseProtocol(std::string_view value);
        [[nodiscard]] static std::pair<std::string_view, std::optional<std::uint16_t>> splitServer(std::string_view value);
        [[nodiscard]] static std::string                                               normalizedServer(std::string_view server);
        [[nodiscard]] static std::string                                               buildUri(const SNetworkProfile& profile);
        [[nodiscard]] static std::string                                               percentDecode(std::string_view value);
        [[nodiscard]] static EGioPrompt                                                matchGioPrompt(std::string_view tail);
        [[nodiscard]] static bool                                                      isMountAuthError(std::string_view combinedOutput);
        [[nodiscard]] static SNetworkProfile                                           buildGuestProfile(const SNetworkProfile& profile);
        [[nodiscard]] static std::string                                               unmountTarget(const SNetworkProfile& profile);

        [[nodiscard]] static std::optional<SSmbMountEntry>                             parseSmbMountEntry(std::string_view name);
        [[nodiscard]] static std::optional<SDavMountEntry>                             parseDavMountEntry(std::string_view name);
        [[nodiscard]] static std::optional<SSftpMountEntry>                            parseSftpMountEntry(std::string_view name);
        [[nodiscard]] static std::optional<SFtpMountEntry>                             parseFtpMountEntry(std::string_view name);
        [[nodiscard]] static std::optional<std::filesystem::path>    parseCifsMountLine(std::string_view line, std::string_view wantHost, std::string_view wantShare);
        [[nodiscard]] static bool                                    remoteMountForPath(const std::filesystem::path& path, std::string_view mountsContent);
        [[nodiscard]] static bool                                    isRemotePath(const std::filesystem::path& path);
        [[nodiscard]] static std::pair<std::uint64_t, std::uint64_t> spaceMetrics(std::uint64_t totalBytes, std::uint64_t availableBytes);
        [[nodiscard]] static std::tuple<std::uint64_t, std::uint64_t, std::uint64_t, double> computeUsage(std::uint64_t totalBytes, std::uint64_t freeBytes);
        [[nodiscard]] static std::optional<std::string>                                      friendlyGvfsMountName(std::string_view mountDir);

        // Live SMB/WebDAV/SFTP/FTP/Rclone mount/unmount
        [[nodiscard]] static std::optional<std::filesystem::path> findMountPoint(const SNetworkProfile& profile);
        [[nodiscard]] static SMountResult                         mountProfile(const SNetworkProfile& profile, std::optional<std::string_view> password, bool remember,
                                                                               EMountAuthMode mode = EMountAuthMode::Auto, bool trustHostKey = false);
        [[nodiscard]] static TResult<void>                        unmountProfile(const SNetworkProfile& profile);

        static void startMountProfile(SNetworkProfile profile, std::optional<std::string> password, bool remember, std::move_only_function<void(SMountResult)> onFinished,
                                      EMountAuthMode mode = EMountAuthMode::Auto, bool trustHostKey = false);
        static void startUnmountProfile(SNetworkProfile profile, std::move_only_function<void(TResult<void>)> onFinished);
    };

} // namespace loaf
