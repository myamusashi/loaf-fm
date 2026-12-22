#include "../Service.hpp"

#include "../../utils/StringUtil.hpp"
#include "../../utils/UriUtil.hpp"
#include "../RcloneService.hpp"

#include <charconv>
#include <format>

namespace loaf {

    namespace {

        std::optional<std::uint16_t> parsePort(std::string_view s) {
            if (s.empty())
                return std::nullopt;
            std::uint16_t value  = 0;
            const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
            if (ec != std::errc{} || ptr != s.data() + s.size())
                return std::nullopt;
            return value;
        }

        std::string percentEncodePath(std::string_view value) {
            std::string out;
            std::size_t start = 0;
            while (start <= value.size()) {
                std::size_t slash = value.find('/', start);
                if (slash == std::string_view::npos)
                    slash = value.size();
                const std::string_view part = value.substr(start, slash - start);
                if (!part.empty()) {
                    if (!out.empty())
                        out.push_back('/');
                    out += percentEncode(part);
                }
                if (slash == value.size())
                    break;
                start = slash + 1;
            }
            return out;
        }

    } // namespace

    std::string SNetworkProfile::label() const {
        const std::string trimmedName = trimCopy(name);
        if (!trimmedName.empty())
            return trimmedName;
        const std::string trimmedServer = trimCopy(server);
        std::string       trimmedShare  = trimCopy(share);
        while (!trimmedShare.empty() && trimmedShare.front() == '/')
            trimmedShare.erase(trimmedShare.begin());
        while (!trimmedShare.empty() && trimmedShare.back() == '/')
            trimmedShare.pop_back();
        if (trimmedShare.empty())
            return trimmedServer;
        return std::format("{}/{}", trimmedServer, trimmedShare);
    }

    std::string_view SNetworkProfile::protocolStr() const {
        switch (protocol) {
            case ENetworkProtocol::Smb: return "smb";
            case ENetworkProtocol::Webdav: return "webdav";
            case ENetworkProtocol::Sftp: return "sftp";
            case ENetworkProtocol::Ftp: return "ftp";
            case ENetworkProtocol::Rclone: return "rclone";
        }
        return "smb";
    }

    std::string_view SNetworkProfile::protocolDisplayName() const {
        switch (protocol) {
            case ENetworkProtocol::Smb: return "SMB / CIFS";
            case ENetworkProtocol::Webdav: return "WebDAV";
            case ENetworkProtocol::Sftp: return "SFTP (SSH)";
            case ENetworkProtocol::Ftp: return "FTP / FTPS";
            case ENetworkProtocol::Rclone: return "Rclone";
        }
        return "SMB / CIFS";
    }

    std::string_view SNetworkProfile::protocolIcon() const {
        switch (protocol) {
            case ENetworkProtocol::Smb: return "network";
            case ENetworkProtocol::Webdav: return "globe";
            case ENetworkProtocol::Sftp: return "folder-simple-lock";
            case ENetworkProtocol::Ftp: return "swap";
            case ENetworkProtocol::Rclone: return "cloud";
        }
        return "network";
    }

    ENetworkProtocol CNetworkService::parseProtocol(std::string_view value) {
        const std::string lower = toLowerCopy(trimView(value));
        if (lower == "webdav")
            return ENetworkProtocol::Webdav;
        if (lower == "sftp")
            return ENetworkProtocol::Sftp;
        if (lower == "ftp" || lower == "ftps")
            return ENetworkProtocol::Ftp;
        if (lower == "rclone")
            return ENetworkProtocol::Rclone;
        return ENetworkProtocol::Smb;
    }

    std::pair<std::string_view, std::optional<std::uint16_t>> CNetworkService::splitServer(std::string_view value) {
        value = trimView(value);
        if (value.starts_with('[')) {
            const std::size_t close = value.find(']');
            if (close != std::string_view::npos) {
                const std::string_view host = value.substr(1, close - 1);
                const std::string_view tail = value.substr(close + 1);
                if (tail.starts_with(':'))
                    return {host, parsePort(tail.substr(1))};
                return {host, std::nullopt};
            }
        }
        if (const std::size_t colon = value.rfind(':'); colon != std::string_view::npos) {
            const std::string_view host = value.substr(0, colon);
            if (host.find(':') == std::string_view::npos) {
                if (const auto port = parsePort(value.substr(colon + 1)))
                    return {host, port};
            }
        }
        return {value, std::nullopt};
    }

    std::string CNetworkService::normalizedServer(std::string_view server) {
        const auto [host, _] = splitServer(server);
        std::string out      = trimCopy(host);
        while (!out.empty() && out.back() == '.')
            out.pop_back();
        return toLowerCopy(out);
    }

    std::string CNetworkService::buildUri(const SNetworkProfile& profile) {
        const auto [rawHost, hostPort]          = splitServer(profile.server);
        const std::optional<std::uint16_t> port = profile.port ? profile.port : hostPort;

        // Sanitize host against URI authority/path/query/fragment injection.
        std::string host;
        host.reserve(rawHost.size());
        for (const char ch : rawHost) {
            const auto b = static_cast<unsigned char>(ch);
            if (b <= 0x20U || b >= 0x7FU || ch == '@' || ch == '/' || ch == '?' || ch == '#' || ch == '\\')
                continue;
            host.push_back(ch);
        }

        std::string hostPortStr;
        if (port) {
            if (host.starts_with('[') && host.ends_with(']'))
                hostPortStr = std::format("{}:{}", host, *port);
            else if (host.find(':') != std::string::npos)
                hostPortStr = std::format("[{}]:{}", host, *port);
            else
                hostPortStr = std::format("{}:{}", host, *port);
        } else if (!host.starts_with('[') && host.find(':') != std::string::npos) {
            hostPortStr = std::format("[{}]", host);
        } else {
            hostPortStr = host;
        }

        if (profile.protocol == ENetworkProtocol::Rclone) {
            const std::string remote = CRcloneService::normalizeRemoteName(profile.server);
            const std::string path   = percentEncodePath(trimCopy(profile.share));
            if (path.empty())
                return std::format("rclone://{}/", percentEncode(remote));
            return std::format("rclone://{}/{}", percentEncode(remote), path);
        }

        if (profile.protocol == ENetworkProtocol::Smb) {
            std::string       userinfo;
            const std::string domain   = trimCopy(profile.domain);
            const std::string username = trimCopy(profile.username);
            if (!username.empty()) {
                if (!domain.empty()) {
                    userinfo += percentEncode(domain);
                    userinfo.push_back(';');
                }
                userinfo += percentEncode(username);
                userinfo.push_back('@');
            }
            const std::string share = percentEncodePath(trimCopy(profile.share));
            if (share.empty())
                return std::format("smb://{}{}/", userinfo, hostPortStr);
            return std::format("smb://{}{}/{}", userinfo, hostPortStr, share);
        }

        std::string_view scheme = "dav";
        if (profile.protocol == ENetworkProtocol::Webdav)
            scheme = profile.ssl ? "davs" : "dav";
        else if (profile.protocol == ENetworkProtocol::Sftp)
            scheme = "sftp";
        else if (profile.protocol == ENetworkProtocol::Ftp)
            scheme = profile.ssl ? "ftps" : "ftp";

        std::string       userinfo;
        const std::string username = trimCopy(profile.username);
        if (!username.empty())
            userinfo = percentEncode(username) + "@";
        std::string path = trimCopy(profile.share);
        if (!path.empty() && !path.starts_with('/'))
            path = "/" + path;
        const std::string encodedPath = percentEncodePath(path);
        if (encodedPath.empty())
            return std::format("{}://{}{}/", scheme, userinfo, hostPortStr);
        return std::format("{}://{}{}/{}", scheme, userinfo, hostPortStr, encodedPath);
    }

    std::string CNetworkService::percentDecode(std::string_view value) {
        return percentDecodeLoose(value);
    }

    SNetworkProfile CNetworkService::buildGuestProfile(const SNetworkProfile& profile) {
        SNetworkProfile guest = profile;
        guest.username        = "guest";
        if (trimCopy(guest.domain).empty())
            guest.domain = "WORKGROUP";
        return guest;
    }

} // namespace loaf
