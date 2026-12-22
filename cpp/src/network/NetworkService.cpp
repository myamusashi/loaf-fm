#include "NetworkService.hpp"

#include "../core/AsyncProcess.hpp"
#include "../core/Message.hpp"
#include "../core/MountUriUtil.hpp"
#include "../core/Util.hpp"
#include "NetworkKeyring.hpp"
#include "RcloneService.hpp"

#include "qcoreapplication.h"
#include "qelapsedtimer.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qprocess.h"
#include "qthread.h"
#include "qtimer.h"

#include <csignal>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <format>

namespace loaf {
    namespace {

        std::string_view trimView(std::string_view input) {
            while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())) != 0)
                input.remove_prefix(1);
            while (!input.empty() && std::isspace(static_cast<unsigned char>(input.back())) != 0)
                input.remove_suffix(1);
            return input;
        }

        bool eqIgnoreCase(std::string_view a, std::string_view b) {
            if (a.size() != b.size())
                return false;
            for (std::size_t i = 0; i < a.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
                    return false;
            }
            return true;
        }

        std::optional<std::uint16_t> parsePort(std::string_view s) {
            if (s.empty())
                return std::nullopt;
            std::uint16_t value  = 0;
            const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
            if (ec != std::errc{} || ptr != s.data() + s.size())
                return std::nullopt;
            return value;
        }

        std::string percentEncodeComponent(std::string_view value) {
            std::string out;
            out.reserve(value.size());
            for (const char raw : value) {
                const auto b = static_cast<unsigned char>(raw);
                if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') || b == '-' || b == '.' || b == '_' || b == '~') {
                    out.push_back(static_cast<char>(b));
                } else {
                    out += std::format("%{:02X}", b);
                }
            }
            return out;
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
                    out += percentEncodeComponent(part);
                }
                if (slash == value.size())
                    break;
                start = slash + 1;
            }
            return out;
        }

        std::string unescapeMountField(std::string_view s) {
            std::string out(s);
            const auto  replaceStr = [&](std::string_view from, std::string_view to) {
                std::size_t pos = 0;
                while ((pos = out.find(from, pos)) != std::string::npos) {
                    out.replace(pos, from.size(), to);
                    pos += to.size();
                }
            };
            replaceStr("\\040", " ");
            replaceStr("\\011", "\t");
            replaceStr("\\012", "\n");
            replaceStr("\\134", "\\");
            return out;
        }

        std::string_view nextSpaceToken(std::string_view& rest) {
            while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0)
                rest.remove_prefix(1);
            std::size_t end = 0;
            while (end < rest.size() && std::isspace(static_cast<unsigned char>(rest[end])) == 0)
                ++end;
            const std::string_view tok = rest.substr(0, end);
            rest.remove_prefix(end);
            return tok;
        }

        std::string readProcMounts() {
            CScopedFd fd(::open("/proc/self/mounts", O_RDONLY | O_CLOEXEC));
            if (!fd.isValid())
                return {};
            std::string            out;
            std::array<char, 4096> buf;
            for (;;) {
                const ssize_t n = ::read(fd.get(), buf.data(), buf.size());
                if (n > 0) {
                    out.append(buf.data(), static_cast<std::size_t>(n));
                    continue;
                }
                if (n < 0 && errno == EINTR)
                    continue;
                break;
            }
            return out;
        }

        std::filesystem::path gvfsDir() {
            if (const char* rt = std::getenv("XDG_RUNTIME_DIR"); rt != nullptr && rt[0] != '\0')
                return std::filesystem::path(rt) / "gvfs";
            return std::filesystem::path(std::format("/run/user/{}", ::getuid())) / "gvfs";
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
                return std::format("rclone://{}/", percentEncodeComponent(remote));
            return std::format("rclone://{}/{}", percentEncodeComponent(remote), path);
        }

        if (profile.protocol == ENetworkProtocol::Smb) {
            std::string       userinfo;
            const std::string domain   = trimCopy(profile.domain);
            const std::string username = trimCopy(profile.username);
            if (!username.empty()) {
                if (!domain.empty()) {
                    userinfo += percentEncodeComponent(domain);
                    userinfo.push_back(';');
                }
                userinfo += percentEncodeComponent(username);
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
            userinfo = percentEncodeComponent(username) + "@";
        std::string path = trimCopy(profile.share);
        if (!path.empty() && !path.starts_with('/'))
            path = "/" + path;
        const std::string encodedPath = percentEncodePath(path);
        if (encodedPath.empty())
            return std::format("{}://{}{}/", scheme, userinfo, hostPortStr);
        return std::format("{}://{}{}/{}", scheme, userinfo, hostPortStr, encodedPath);
    }

    std::string CNetworkService::percentDecode(std::string_view value) {
        auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'A' && c <= 'F')
                return 10 + (c - 'A');
            if (c >= 'a' && c <= 'f')
                return 10 + (c - 'a');
            return -1;
        };
        std::string out;
        out.reserve(value.size());
        for (std::size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '%' && i + 2 < value.size()) {
                const int hi = hexVal(value[i + 1]);
                const int lo = hexVal(value[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 2;
                    continue;
                }
            }
            out.push_back(value[i]);
        }
        return out;
    }

    EGioPrompt CNetworkService::matchGioPrompt(std::string_view tail) {
        const std::string fullLower = toLowerCopy(tail);
        if (const std::size_t nl = tail.find_last_of("\r\n"); nl != std::string_view::npos)
            tail = tail.substr(nl + 1);
        const std::string_view trimmed = trimView(tail);
        if (trimmed.empty())
            return EGioPrompt::None;
        const std::string lower           = toLowerCopy(trimmed);
        const bool        mentionsHostKey = fullLower.find("identity of the remote computer") != std::string::npos || fullLower.find("authenticity of host") != std::string::npos ||
            fullLower.find("host key") != std::string::npos || fullLower.find("log in anyway") != std::string::npos;
        if (mentionsHostKey && (lower.starts_with("choice") || lower.find("(yes/no") != std::string::npos || lower.ends_with("?")))
            return EGioPrompt::HostKeyConfirm;
        if (!trimmed.ends_with(':'))
            return EGioPrompt::None;
        if (lower.find("passphrase") != std::string::npos)
            return EGioPrompt::Passphrase;
        if (lower == "user:" || lower.starts_with("user [") || lower.starts_with("user("))
            return EGioPrompt::Username;
        if (lower == "domain:" || lower.starts_with("domain [") || lower.starts_with("domain("))
            return EGioPrompt::Domain;
        if (lower == "password:" || lower.starts_with("password ") || lower.starts_with("password["))
            return EGioPrompt::Password;
        return EGioPrompt::None;
    }

    bool CNetworkService::isMountAuthError(std::string_view combinedOutput) {
        const std::string errLower = toLowerCopy(combinedOutput);
        return errLower.find("permission denied") != std::string::npos || errLower.find("access denied") != std::string::npos ||
            errLower.find("authentication") != std::string::npos || errLower.find("logon failure") != std::string::npos || errLower.find("login failed") != std::string::npos ||
            errLower.find("login incorrect") != std::string::npos || errLower.find("530") != std::string::npos || errLower.find("unauthorized") != std::string::npos ||
            errLower.find("password") != std::string::npos || errLower.find("passphrase") != std::string::npos || errLower.find("401") != std::string::npos ||
            errLower.find("mount failed: invalid argument") != std::string::npos || errLower.find("failed to mount windows share: invalid argument") != std::string::npos;
    }

    SNetworkProfile CNetworkService::buildGuestProfile(const SNetworkProfile& profile) {
        SNetworkProfile guest = profile;
        guest.username        = "guest";
        if (trimCopy(guest.domain).empty())
            guest.domain = "WORKGROUP";
        return guest;
    }

    namespace {

        std::optional<std::filesystem::path> resolveSafeSubpath(const std::filesystem::path& base, std::string_view subpath) {
            std::string_view clean = trimView(subpath);
            while (!clean.empty() && clean.front() == '/')
                clean.remove_prefix(1);
            while (!clean.empty() && clean.back() == '/')
                clean.remove_suffix(1);
            if (clean.empty())
                return base;
            std::filesystem::path out   = base;
            std::size_t           start = 0;
            while (start <= clean.size()) {
                std::size_t slash = clean.find('/', start);
                if (slash == std::string_view::npos)
                    slash = clean.size();
                const std::string_view part = clean.substr(start, slash - start);
                if (part == "..")
                    return std::nullopt;
                if (!part.empty() && part != ".")
                    out /= part;
                if (slash == clean.size())
                    break;
                start = slash + 1;
            }
            return out;
        }

        std::optional<std::filesystem::path> findGvfsMountRoot(const SNetworkProfile& profile) {
            const auto [rawHost, hostPort]               = CNetworkService::splitServer(profile.server);
            const std::string                  host      = CNetworkService::normalizedServer(rawHost);
            const std::optional<std::uint16_t> port      = profile.port ? profile.port : hostPort;
            const std::string                  user      = trimCopy(profile.username);
            std::string                        wantShare = trimCopy(profile.share);
            while (!wantShare.empty() && wantShare.front() == '/')
                wantShare.erase(wantShare.begin());
            while (!wantShare.empty() && wantShare.back() == '/')
                wantShare.pop_back();

            std::error_code ec;
            const auto      gdir = gvfsDir();
            if (!std::filesystem::is_directory(gdir, ec))
                return std::nullopt;

            for (const auto& entry : std::filesystem::directory_iterator(gdir, ec)) {
                const std::string fname = entry.path().filename().string();
                if (profile.protocol == ENetworkProtocol::Smb) {
                    const auto parsed = CNetworkService::parseSmbMountEntry(fname);
                    if (!parsed)
                        continue;
                    if (CNetworkService::normalizedServer(parsed->server) != host)
                        continue;
                    if (!wantShare.empty() && !eqIgnoreCase(parsed->share, wantShare) && !eqIgnoreCase(CNetworkService::percentDecode(parsed->share), wantShare))
                        continue;
                    if (port && parsed->port && *port != *parsed->port)
                        continue;
                    return entry.path();
                }
                if (profile.protocol == ENetworkProtocol::Webdav) {
                    const auto parsed = CNetworkService::parseDavMountEntry(fname);
                    if (!parsed)
                        continue;
                    if (CNetworkService::normalizedServer(parsed->host) != host)
                        continue;
                    if (port && parsed->port && *port != *parsed->port)
                        continue;
                    return entry.path();
                }
                if (profile.protocol == ENetworkProtocol::Sftp) {
                    const auto parsed = CNetworkService::parseSftpMountEntry(fname);
                    if (!parsed)
                        continue;
                    if (CNetworkService::normalizedServer(parsed->host) != host)
                        continue;
                    if (port && parsed->port && *port != *parsed->port)
                        continue;
                    if (!user.empty() && !parsed->user.empty() && parsed->user != user)
                        continue;
                    return entry.path();
                }
                if (profile.protocol == ENetworkProtocol::Ftp) {
                    const auto parsed = CNetworkService::parseFtpMountEntry(fname);
                    if (!parsed)
                        continue;
                    if (CNetworkService::normalizedServer(parsed->host) != host)
                        continue;
                    if (port && parsed->port && *port != *parsed->port)
                        continue;
                    if (!user.empty() && !parsed->user.empty() && parsed->user != user)
                        continue;
                    return entry.path();
                }
            }
            return std::nullopt;
        }

    } // namespace

    std::string CNetworkService::unmountTarget(const SNetworkProfile& profile) {
        if (profile.protocol == ENetworkProtocol::Rclone) {
            if (const auto mp = CRcloneService::findMountPoint(profile))
                return mp->string();
            return CRcloneService::buildRemoteSpec(profile);
        }
        if (const auto root = findGvfsMountRoot(profile))
            return root->string();
        return buildUri(profile);
    }

    std::optional<SSmbMountEntry> CNetworkService::parseSmbMountEntry(std::string_view name) {
        if (!name.starts_with("smb-share:"))
            return std::nullopt;
        const std::string_view rest = name.substr(10);
        SSmbMountEntry         entry;
        std::size_t            start = 0;
        while (start <= rest.size()) {
            std::size_t comma = rest.find(',', start);
            if (comma == std::string_view::npos)
                comma = rest.size();
            const std::string_view part = rest.substr(start, comma - start);
            if (const std::size_t eq = part.find('='); eq != std::string_view::npos) {
                const std::string_view key = part.substr(0, eq);
                const std::string_view val = part.substr(eq + 1);
                if (key == "server")
                    entry.server = std::string(val);
                else if (key == "share")
                    entry.share = std::string(val);
                else if (key == "user")
                    entry.user = std::string(val);
                else if (key == "domain")
                    entry.domain = std::string(val);
                else if (key == "port")
                    entry.port = parsePort(val);
            }
            if (comma == rest.size())
                break;
            start = comma + 1;
        }
        if (entry.server.empty())
            return std::nullopt;
        return entry;
    }

    std::optional<SDavMountEntry> CNetworkService::parseDavMountEntry(std::string_view name) {
        if (!name.starts_with("dav:"))
            return std::nullopt;
        const std::string_view rest = name.substr(4);
        SDavMountEntry         entry;
        std::size_t            start = 0;
        while (start <= rest.size()) {
            std::size_t comma = rest.find(',', start);
            if (comma == std::string_view::npos)
                comma = rest.size();
            const std::string_view part = rest.substr(start, comma - start);
            if (const std::size_t eq = part.find('='); eq != std::string_view::npos) {
                const std::string_view key = part.substr(0, eq);
                const std::string_view val = part.substr(eq + 1);
                if (key == "host")
                    entry.host = std::string(val);
                else if (key == "ssl")
                    entry.ssl = eqIgnoreCase(val, "true");
                else if (key == "prefix")
                    entry.prefix = std::string(val);
                else if (key == "user")
                    entry.user = std::string(val);
                else if (key == "port")
                    entry.port = parsePort(val);
            }
            if (comma == rest.size())
                break;
            start = comma + 1;
        }
        if (entry.host.empty())
            return std::nullopt;
        return entry;
    }

    std::optional<SSftpMountEntry> CNetworkService::parseSftpMountEntry(std::string_view name) {
        if (!name.starts_with("sftp:"))
            return std::nullopt;
        const std::string_view rest = name.substr(5);
        SSftpMountEntry        entry;
        std::size_t            start = 0;
        while (start <= rest.size()) {
            std::size_t comma = rest.find(',', start);
            if (comma == std::string_view::npos)
                comma = rest.size();
            const std::string_view part = rest.substr(start, comma - start);
            if (const std::size_t eq = part.find('='); eq != std::string_view::npos) {
                const std::string_view key = part.substr(0, eq);
                const std::string_view val = part.substr(eq + 1);
                if (key == "host")
                    entry.host = std::string(val);
                else if (key == "user")
                    entry.user = std::string(val);
                else if (key == "port")
                    entry.port = parsePort(val);
            }
            if (comma == rest.size())
                break;
            start = comma + 1;
        }
        if (entry.host.empty())
            return std::nullopt;
        return entry;
    }

    std::optional<SFtpMountEntry> CNetworkService::parseFtpMountEntry(std::string_view name) {
        std::string_view rest;
        SFtpMountEntry   entry;
        if (name.starts_with("ftps:")) {
            entry.ssl = true;
            rest      = name.substr(5);
        } else if (name.starts_with("ftp:")) {
            rest = name.substr(4);
        } else {
            return std::nullopt;
        }
        std::size_t start = 0;
        while (start <= rest.size()) {
            std::size_t comma = rest.find(',', start);
            if (comma == std::string_view::npos)
                comma = rest.size();
            const std::string_view part = rest.substr(start, comma - start);
            if (const std::size_t eq = part.find('='); eq != std::string_view::npos) {
                const std::string_view key = part.substr(0, eq);
                const std::string_view val = part.substr(eq + 1);
                if (key == "host")
                    entry.host = std::string(val);
                else if (key == "user")
                    entry.user = std::string(val);
                else if (key == "ssl")
                    entry.ssl = eqIgnoreCase(val, "true");
                else if (key == "port")
                    entry.port = parsePort(val);
            }
            if (comma == rest.size())
                break;
            start = comma + 1;
        }
        if (entry.host.empty())
            return std::nullopt;
        return entry;
    }

    std::optional<std::filesystem::path> CNetworkService::parseCifsMountLine(std::string_view line, std::string_view wantHost, std::string_view wantShare) {
        std::string_view       rest      = line;
        const std::string_view rawSrc    = nextSpaceToken(rest);
        const std::string_view rawTarget = nextSpaceToken(rest);
        const std::string_view fstype    = nextSpaceToken(rest);
        if (rawSrc.empty() || rawTarget.empty() || fstype.empty())
            return std::nullopt;
        if (fstype != "cifs" && fstype != "smb3")
            return std::nullopt;
        const std::string src    = unescapeMountField(rawSrc);
        const std::string target = unescapeMountField(rawTarget);
        if (!src.starts_with("//"))
            return std::nullopt;
        const std::string_view srcRest = std::string_view(src).substr(2);
        const std::size_t      slash   = srcRest.find('/');
        if (slash == std::string_view::npos)
            return std::nullopt;
        const std::string_view host  = srcRest.substr(0, slash);
        std::string_view       share = srcRest.substr(slash + 1);
        while (!share.empty() && share.front() == '/')
            share.remove_prefix(1);
        while (!share.empty() && share.back() == '/')
            share.remove_suffix(1);
        if (eqIgnoreCase(host, wantHost) && eqIgnoreCase(share, wantShare))
            return std::filesystem::path(target);
        return std::nullopt;
    }

    bool CNetworkService::remoteMountForPath(const std::filesystem::path& path, std::string_view mountsContent) {
        std::optional<std::pair<std::size_t, bool>> matched;
        const std::string                           pathStr = path.string();
        std::size_t                                 pos     = 0;
        while (pos < mountsContent.size()) {
            const std::size_t nl          = mountsContent.find('\n', pos);
            std::string_view  line        = (nl == std::string_view::npos) ? mountsContent.substr(pos) : mountsContent.substr(pos, nl - pos);
            pos                           = (nl == std::string_view::npos) ? mountsContent.size() : nl + 1;
            const std::string_view source = nextSpaceToken(line);
            const std::string_view rawMp  = nextSpaceToken(line);
            const std::string_view fstype = nextSpaceToken(line);
            if (source.empty() || rawMp.empty() || fstype.empty())
                continue;
            const std::string mp = unescapeMountPath(rawMp);
            const bool isPrefix  = pathStr == mp || (mp == "/" && pathStr.starts_with('/')) || (pathStr.starts_with(mp) && pathStr.size() > mp.size() && pathStr[mp.size()] == '/');
            if (isPrefix && (!matched || mp.size() >= matched->first))
                matched = std::make_pair(mp.size(), isRemoteFilesystem(fstype));
        }
        return matched && matched->second;
    }

    bool CNetworkService::isRemotePath(const std::filesystem::path& path) {
        const std::string gvfs = gvfsDir().string();
        const std::string p    = path.string();
        if (p == gvfs || (p.starts_with(gvfs) && p.size() > gvfs.size() && p[gvfs.size()] == '/'))
            return true;
        const std::string mounts = readProcMounts();
        if (mounts.empty())
            return false;
        return remoteMountForPath(path, mounts);
    }

    std::pair<std::uint64_t, std::uint64_t> CNetworkService::spaceMetrics(std::uint64_t totalBytes, std::uint64_t availableBytes) {
        const std::uint64_t freeBytes = std::min(availableBytes, totalBytes);
        return {totalBytes - freeBytes, freeBytes};
    }

    std::tuple<std::uint64_t, std::uint64_t, std::uint64_t, double> CNetworkService::computeUsage(std::uint64_t totalBytes, std::uint64_t freeBytes) {
        const auto [used, free] = spaceMetrics(totalBytes, freeBytes);
        const double pct        = totalBytes > 0 ? std::round((static_cast<double>(used) / static_cast<double>(totalBytes)) * 1000.0) / 10.0 : 0.0;
        return {totalBytes, used, free, pct};
    }

    std::optional<std::string> CNetworkService::friendlyGvfsMountName(std::string_view mountDir) {
        if (const auto smb = parseSmbMountEntry(mountDir)) {
            if (!trimCopy(smb->share).empty())
                return smb->share;
            if (!trimCopy(smb->server).empty())
                return smb->server;
        }
        if (const auto dav = parseDavMountEntry(mountDir)) {
            if (!trimCopy(dav->host).empty())
                return dav->host;
        }
        if (const auto sftp = parseSftpMountEntry(mountDir)) {
            if (!trimCopy(sftp->host).empty())
                return sftp->host;
        }
        if (const auto ftp = parseFtpMountEntry(mountDir)) {
            if (!trimCopy(ftp->host).empty())
                return ftp->host;
        }
        return std::nullopt;
    }

    std::optional<std::filesystem::path> CNetworkService::findMountPoint(const SNetworkProfile& profile) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return CRcloneService::findMountPoint(profile);

        if (const auto root = findGvfsMountRoot(profile)) {
            if ((profile.protocol == ENetworkProtocol::Sftp || profile.protocol == ENetworkProtocol::Ftp) && !trimCopy(profile.share).empty()) {
                if (const auto sub = resolveSafeSubpath(*root, profile.share)) {
                    std::error_code ec;
                    if (std::filesystem::is_directory(*sub, ec) && !ec)
                        return sub;
                }
            }
            return root;
        }

        if (profile.protocol == ENetworkProtocol::Smb) {
            const auto [rawHost, _]     = splitServer(profile.server);
            const std::string host      = normalizedServer(rawHost);
            std::string       wantShare = trimCopy(profile.share);
            while (!wantShare.empty() && wantShare.front() == '/')
                wantShare.erase(wantShare.begin());
            while (!wantShare.empty() && wantShare.back() == '/')
                wantShare.pop_back();
            if (!wantShare.empty()) {
                const std::string mounts = readProcMounts();
                std::size_t       pos    = 0;
                while (pos < mounts.size()) {
                    const std::size_t      nl   = mounts.find('\n', pos);
                    const std::string_view line = (nl == std::string::npos) ? std::string_view(mounts).substr(pos) : std::string_view(mounts).substr(pos, nl - pos);
                    pos                         = (nl == std::string::npos) ? mounts.size() : nl + 1;
                    if (const auto mp = parseCifsMountLine(line, host, wantShare))
                        return mp;
                }
            }
        }
        return std::nullopt;
    }

    namespace {

        struct SGioMountAttempt {
            QString     gioProgram;
            QString     uri;
            bool        anonymous = false;
            std::string username;
            std::string domain;
            std::string password;
            int         timeoutMs    = 15000;
            bool        trustHostKey = false;
        };

        struct SGioAttemptResult {
            bool        ok              = false;
            bool        authFail        = false;
            std::string stdoutText      = {};
            std::string stderrText      = {};
            bool        hostKeyPrompted = false;
            std::string hostKeyMessage  = {};
        };

        struct SGioPromptState {
            std::string promptBuf;
            int         passwordSent          = 0;
            int         hostKeySent           = 0;
            int         promptCount           = 0;
            bool        rejectedAfterPassword = false;
            bool        hostKeyPrompted       = false;
            std::string hostKeyMessage;
        };

        SNetworkProfile buildAnonymousProfile(const SNetworkProfile& profile) {
            SNetworkProfile anon = profile;
            anon.username.clear();
            anon.domain.clear();
            return anon;
        }

        void handleInteractivePromptChunk(QProcess* proc, SGioPromptState& st, const SGioMountAttempt& attempt, std::string_view chunk) {
            if (proc == nullptr || chunk.empty())
                return;
            st.promptBuf.append(chunk.data(), chunk.size());
            if (st.promptBuf.size() > 4096)
                st.promptBuf.erase(0, st.promptBuf.size() - 1024);

            const EGioPrompt prompt = CNetworkService::matchGioPrompt(st.promptBuf);
            if (prompt == EGioPrompt::None)
                return;

            if (prompt == EGioPrompt::HostKeyConfirm) {
                const std::string captured = trimCopy(st.promptBuf);
                st.promptBuf.clear();
                if (attempt.trustHostKey && st.hostKeySent == 0) {
                    ++st.hostKeySent;
                    const std::string lower = toLowerCopy(captured);
                    const QByteArray  reply = (lower.find("choice") != std::string::npos) ? QByteArray("1\n") : QByteArray("yes\n");
                    proc->write(reply);
                    return;
                }
                st.hostKeyPrompted = true;
                st.hostKeyMessage  = captured;
                proc->closeWriteChannel();
                const qint64 pid = proc->processId();
                if (pid > 0)
                    (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
                proc->kill();
                return;
            }

            if (attempt.anonymous)
                return;

            st.promptBuf.clear();
            if (++st.promptCount > 8) {
                st.rejectedAfterPassword = true;
                proc->closeWriteChannel();
                return;
            }

            if (prompt == EGioPrompt::Username) {
                QByteArray line = QByteArray::fromStdString(attempt.username);
                line.append('\n');
                proc->write(line);
            } else if (prompt == EGioPrompt::Domain) {
                QByteArray line = QByteArray::fromStdString(attempt.domain);
                line.append('\n');
                proc->write(line);
            } else if (prompt == EGioPrompt::Password || prompt == EGioPrompt::Passphrase) {
                if (st.passwordSent == 0) {
                    ++st.passwordSent;
                    QByteArray line = QByteArray::fromStdString(attempt.password);
                    line.append('\n');
                    proc->write(line);
                } else {
                    st.rejectedAfterPassword = true;
                    proc->closeWriteChannel();
                }
            }
        }

        SGioAttemptResult runGioMountSync(const SGioMountAttempt& attempt) {
            QProcess    proc;
            QStringList args{QStringLiteral("mount")};
            if (attempt.anonymous)
                args.append(QStringLiteral("--anonymous"));
            args.append(attempt.uri);

            proc.setProgram(attempt.gioProgram);
            proc.setArguments(args);
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
            proc.setProcessEnvironment(env);
            proc.setChildProcessModifier([]() { ::setsid(); });
            proc.start();

            if (!proc.waitForStarted(std::min(attempt.timeoutMs, 5000)))
                return {false, false, {}, proc.errorString().toStdString()};

            if (attempt.anonymous)
                proc.closeWriteChannel();

            std::string     stdoutAll;
            std::string     stderrAll;
            SGioPromptState promptState;
            QElapsedTimer   timer;
            timer.start();

            auto drain = [&]() {
                const QByteArray outChunk = proc.readAllStandardOutput();
                if (!outChunk.isEmpty()) {
                    const std::string_view sv(outChunk.constData(), static_cast<std::size_t>(outChunk.size()));
                    stdoutAll.append(sv.data(), sv.size());
                    handleInteractivePromptChunk(&proc, promptState, attempt, sv);
                }
                const QByteArray errChunk = proc.readAllStandardError();
                if (!errChunk.isEmpty()) {
                    const std::string_view sv(errChunk.constData(), static_cast<std::size_t>(errChunk.size()));
                    stderrAll.append(sv.data(), sv.size());
                    handleInteractivePromptChunk(&proc, promptState, attempt, sv);
                }
            };

            while (proc.state() != QProcess::NotRunning) {
                const qint64 remaining = static_cast<qint64>(attempt.timeoutMs) - timer.elapsed();
                if (remaining <= 0) {
                    const qint64 pid = proc.processId();
                    if (pid > 0)
                        (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
                    proc.kill();
                    proc.waitForFinished(1000);
                    drain();
                    return {false, promptState.rejectedAfterPassword, stdoutAll, "Command timed out", promptState.hostKeyPrompted, promptState.hostKeyMessage};
                }
                (void)proc.waitForReadyRead(static_cast<int>(std::min<qint64>(remaining, 150)));
                drain();
            }
            drain();

            const bool ok       = !promptState.hostKeyPrompted && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
            const bool authFail = !ok && !promptState.hostKeyPrompted && (promptState.rejectedAfterPassword || CNetworkService::isMountAuthError(stderrAll + " " + stdoutAll));
            return {ok, authFail, stdoutAll, stderrAll, promptState.hostKeyPrompted, promptState.hostKeyMessage};
        }

        class CGioMountRunner : public QObject {
          public:
            static void start(SGioMountAttempt attempt, std::move_only_function<void(SGioAttemptResult)> onFinished) {
                QObject* owner = QCoreApplication::instance();
                if (owner == nullptr) {
                    if (onFinished)
                        onFinished(SGioAttemptResult{false, false, {}, "Qt application event loop unavailable"});
                    return;
                }
                if (QThread::currentThread() != owner->thread()) {
                    QPointer<QObject> guard(owner);
                    QMetaObject::invokeMethod(
                        owner,
                        [guard, attempt = std::move(attempt), onFinished = std::move(onFinished)]() mutable {
                            if (!guard) {
                                if (onFinished)
                                    onFinished(SGioAttemptResult{false, false, {}, "Cancelled"});
                                return;
                            }
                            auto* runner = new CGioMountRunner(std::move(attempt), std::move(onFinished), guard.data());
                            runner->launch();
                        },
                        Qt::QueuedConnection);
                    return;
                }
                auto* runner = new CGioMountRunner(std::move(attempt), std::move(onFinished), owner);
                runner->launch();
            }

          private:
            CGioMountRunner(SGioMountAttempt attempt, std::move_only_function<void(SGioAttemptResult)> onFinished, QObject* parent) :
                QObject(parent), mAttempt(std::move(attempt)), mCallback(std::move(onFinished)) {}

            void launch() {
                mProcess = new QProcess(this);
                QStringList args{QStringLiteral("mount")};
                if (mAttempt.anonymous)
                    args.append(QStringLiteral("--anonymous"));
                args.append(mAttempt.uri);

                mProcess->setProgram(mAttempt.gioProgram);
                mProcess->setArguments(args);
                QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
                env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
                env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
                mProcess->setProcessEnvironment(env);
                mProcess->setChildProcessModifier([]() { ::setsid(); });

                connect(mProcess, &QProcess::readyReadStandardOutput, this, [this]() { drainPipes(); });
                connect(mProcess, &QProcess::readyReadStandardError, this, [this]() { drainPipes(); });
                connect(mProcess, &QProcess::started, this, [this]() {
                    if (mProcess != nullptr && mAttempt.anonymous)
                        mProcess->closeWriteChannel();
                });
                connect(mProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
                    if (err == QProcess::FailedToStart) {
                        const std::string msg = mProcess != nullptr ? mProcess->errorString().toStdString() : std::string("Failed to start gio");
                        finish(false, msg);
                    }
                });
                connect(mProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int exitCode, QProcess::ExitStatus status) {
                    drainPipes();
                    const bool ok = !mTimedOut && status == QProcess::NormalExit && exitCode == 0;
                    finish(ok, {});
                });

                if (mAttempt.timeoutMs > 0) {
                    mTimer = new QTimer(this);
                    mTimer->setSingleShot(true);
                    connect(mTimer, &QTimer::timeout, this, [this]() {
                        if (mFinished)
                            return;
                        mTimedOut = true;
                        if (mProcess != nullptr && mProcess->state() != QProcess::NotRunning) {
                            const qint64 pid = mProcess->processId();
                            if (pid > 0)
                                (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
                            mProcess->kill();
                        } else {
                            finish(false, "Command timed out");
                        }
                    });
                    mTimer->start(mAttempt.timeoutMs);
                }

                mProcess->start();
            }

            void drainPipes() {
                if (mProcess == nullptr)
                    return;
                const QByteArray outChunk = mProcess->readAllStandardOutput();
                if (!outChunk.isEmpty()) {
                    const std::string_view sv(outChunk.constData(), static_cast<std::size_t>(outChunk.size()));
                    mStdout.append(sv.data(), sv.size());
                    handleInteractivePromptChunk(mProcess, mPromptState, mAttempt, sv);
                }
                const QByteArray errChunk = mProcess->readAllStandardError();
                if (!errChunk.isEmpty()) {
                    const std::string_view sv(errChunk.constData(), static_cast<std::size_t>(errChunk.size()));
                    mStderr.append(sv.data(), sv.size());
                    handleInteractivePromptChunk(mProcess, mPromptState, mAttempt, sv);
                }
            }

            void finish(bool ok, const std::string& fallbackErr) {
                if (mFinished)
                    return;
                mFinished = true;
                if (mTimer != nullptr)
                    mTimer->stop();
                std::string errText = mStderr;
                if (errText.empty() && !fallbackErr.empty())
                    errText = fallbackErr;
                else if (mTimedOut && errText.empty())
                    errText = "Command timed out";
                const bool hostKeyPrompted = mPromptState.hostKeyPrompted;
                const bool finalOk         = ok && !hostKeyPrompted;
                const bool authFail        = !finalOk && !hostKeyPrompted && (mPromptState.rejectedAfterPassword || CNetworkService::isMountAuthError(errText + " " + mStdout));
                auto       cb              = std::move(mCallback);
                if (cb)
                    cb(SGioAttemptResult{finalOk, authFail, std::move(mStdout), std::move(errText), hostKeyPrompted, std::move(mPromptState.hostKeyMessage)});
                deleteLater();
            }

            SGioMountAttempt                                 mAttempt;
            std::move_only_function<void(SGioAttemptResult)> mCallback;
            QProcess*                                        mProcess = nullptr;
            QTimer*                                          mTimer   = nullptr;
            std::string                                      mStdout;
            std::string                                      mStderr;
            SGioPromptState                                  mPromptState;
            bool                                             mTimedOut = false;
            bool                                             mFinished = false;
        };

        std::vector<SGioMountAttempt> buildMountAttempts(const SNetworkProfile& profile, const std::string& resolvedPw, bool hasExplicitPw, EMountAuthMode mode,
                                                         const QString& gioProgram, bool trustHostKey) {
            std::vector<SGioMountAttempt> attempts;
            const std::string             user   = trimCopy(profile.username);
            const std::string             domain = trimCopy(profile.domain);
            const bool                    isSftp = (profile.protocol == ENetworkProtocol::Sftp);

            if (mode == EMountAuthMode::Guest && !isSftp) {
                const SNetworkProfile anon = buildAnonymousProfile(profile);
                attempts.push_back(SGioMountAttempt{gioProgram, QString::fromStdString(CNetworkService::buildUri(anon)), true, {}, {}, {}, 15000, trustHostKey});
                if (profile.protocol == ENetworkProtocol::Smb) {
                    const SNetworkProfile guest = CNetworkService::buildGuestProfile(profile);
                    attempts.push_back(
                        SGioMountAttempt{gioProgram, QString::fromStdString(CNetworkService::buildUri(guest)), false, guest.username, guest.domain, {}, 15000, trustHostKey});
                }
                return attempts;
            }

            if (mode == EMountAuthMode::ExplicitPassword || hasExplicitPw || !resolvedPw.empty()) {
                attempts.push_back(SGioMountAttempt{gioProgram, QString::fromStdString(CNetworkService::buildUri(profile)), false, user, domain, resolvedPw, 15000, trustHostKey});
                return attempts;
            }

            if (user.empty() && !isSftp) {
                attempts.push_back(SGioMountAttempt{gioProgram, QString::fromStdString(CNetworkService::buildUri(profile)), true, {}, {}, {}, 15000, trustHostKey});
                if (profile.protocol == ENetworkProtocol::Smb) {
                    const SNetworkProfile guest = CNetworkService::buildGuestProfile(profile);
                    attempts.push_back(
                        SGioMountAttempt{gioProgram, QString::fromStdString(CNetworkService::buildUri(guest)), false, guest.username, guest.domain, {}, 15000, trustHostKey});
                }
                return attempts;
            }

            // SFTP (with or without explicit username) tries SSH keys/agent first; other protocols with a username try empty password first before prompting.
            attempts.push_back(SGioMountAttempt{gioProgram, QString::fromStdString(CNetworkService::buildUri(profile)), false, user, domain, {}, 15000, trustHostKey});
            return attempts;
        }

        std::string mountFailureMessage(ENetworkProtocol protocol, std::string_view stderrText) {
            const auto error = trimView(stderrText);
            if (protocol == ENetworkProtocol::Smb && (error.contains("volume doesn’t implement mount") || error.contains("volume doesn't implement mount")))
                return SMessage::key(EMessageKey::NetworkErrorSmbBackendUnavailable).toJsonString();
            return error.empty() ? "Could not mount network share" : std::string(error);
        }

        void runMountAttemptsAsync(SNetworkProfile profile, std::vector<SGioMountAttempt> attempts, std::size_t idx, std::string resolvedPw, bool hasExplicitPw, bool remember,
                                   std::move_only_function<void(SMountResult)> onFinished) {
            if (idx >= attempts.size()) {
                if (onFinished)
                    onFinished(SMountResult{false, true, {}, "Authentication required"});
                return;
            }
            const SGioMountAttempt current = attempts[idx];
            CGioMountRunner::start(
                current,
                [profile = std::move(profile), attempts = std::move(attempts), idx, resolvedPw = std::move(resolvedPw), hasExplicitPw, remember,
                 onFinished = std::move(onFinished)](SGioAttemptResult res) mutable {
                    if (res.hostKeyPrompted) {
                        if (onFinished) {
                            onFinished(SMountResult{
                                false, false, {}, SMessage::key(EMessageKey::NetworkErrorSftpHostKeyRejected).toJsonString(), false, true, std::move(res.hostKeyMessage)});
                        }
                        return;
                    }

                    if (res.ok) {
                        auto completeMount = [profile, onFinished = std::move(onFinished)](bool passwordSaveFailed) mutable {
                            const auto mp = CNetworkService::findMountPoint(profile);
                            if (onFinished)
                                onFinished(SMountResult{true, false, mp ? mp->string() : std::string{}, {}, passwordSaveFailed});
                        };
                        if (remember && hasExplicitPw && !resolvedPw.empty()) {
                            CNetworkKeyring::startStorePassword(profile, resolvedPw, [completeMount = std::move(completeMount)](bool stored) mutable { completeMount(!stored); });
                            return;
                        }
                        completeMount(false);
                        return;
                    }

                    if (const auto mp = CNetworkService::findMountPoint(profile)) {
                        if (onFinished)
                            onFinished(SMountResult{true, false, mp->string(), {}});
                        return;
                    }

                    if (res.authFail && idx + 1 < attempts.size()) {
                        runMountAttemptsAsync(std::move(profile), std::move(attempts), idx + 1, std::move(resolvedPw), hasExplicitPw, remember, std::move(onFinished));
                        return;
                    }

                    if (res.authFail) {
                        if (onFinished)
                            onFinished(SMountResult{false, true, {}, trimCopy(res.stderrText)});
                        return;
                    }

                    if (onFinished)
                        onFinished(SMountResult{false, false, {}, mountFailureMessage(profile.protocol, res.stderrText)});
                });
        }

    } // namespace

    SMountResult CNetworkService::mountProfile(const SNetworkProfile& profile, std::optional<std::string_view> password, bool remember, EMountAuthMode mode, bool trustHostKey) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return CRcloneService::mount(profile);

        if (const auto existing = findMountPoint(profile))
            return {true, false, existing->string(), {}};

        const auto gio = which("gio");
        if (!gio)
            return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()};

        std::string resolvedPw;
        const bool  hasExplicitPw = mode != EMountAuthMode::Guest && password.has_value() && (mode == EMountAuthMode::ExplicitPassword || !password->empty());
        if (hasExplicitPw) {
            resolvedPw = std::string(*password);
        } else if (mode == EMountAuthMode::Auto) {
            if (const auto cached = CNetworkKeyring::lookupPassword(profile))
                resolvedPw = *cached;
        }

        const QString     gioProgram = QString::fromStdString(gio->string());
        const auto        attempts   = buildMountAttempts(profile, resolvedPw, hasExplicitPw, mode, gioProgram, trustHostKey);
        SGioAttemptResult lastRes;

        for (std::size_t i = 0; i < attempts.size(); ++i) {
            lastRes = runGioMountSync(attempts[i]);
            if (lastRes.hostKeyPrompted)
                return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorSftpHostKeyRejected).toJsonString(), false, true, std::move(lastRes.hostKeyMessage)};
            if (lastRes.ok) {
                const bool passwordSaveFailed = remember && hasExplicitPw && !resolvedPw.empty() && !CNetworkKeyring::storePassword(profile, resolvedPw);
                const auto mp                 = findMountPoint(profile);
                return {true, false, mp ? mp->string() : std::string{}, {}, passwordSaveFailed};
            }
            if (const auto mp = findMountPoint(profile))
                return {true, false, mp->string(), {}};
            if (!lastRes.authFail)
                break;
        }

        if (lastRes.authFail)
            return {false, true, {}, trimCopy(lastRes.stderrText)};

        return {false, false, {}, mountFailureMessage(profile.protocol, lastRes.stderrText)};
    }

    TResult<void> CNetworkService::unmountProfile(const SNetworkProfile& profile) {
        if (profile.protocol == ENetworkProtocol::Rclone)
            return CRcloneService::unmount(profile);

        const auto gio = which("gio");
        if (!gio)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()));
        const QString target = QString::fromStdString(unmountTarget(profile));
        const auto    res    = runCapture(QString::fromStdString(gio->string()), {QStringLiteral("mount"), QStringLiteral("-u"), target}, std::nullopt, 8000, true);
        if (!res.ok) {
            const std::string err = trimCopy(res.stderrText);
            return std::unexpected(SError::io(err.empty() ? "Could not unmount network share" : err));
        }
        return {};
    }

    void CNetworkService::startMountProfile(SNetworkProfile profile, std::optional<std::string> password, bool remember, std::move_only_function<void(SMountResult)> onFinished,
                                            EMountAuthMode mode, bool trustHostKey) {
        if (profile.protocol == ENetworkProtocol::Rclone) {
            CRcloneService::startMount(std::move(profile), std::move(onFinished));
            return;
        }
        if (const auto existing = findMountPoint(profile)) {
            if (onFinished)
                onFinished(SMountResult{true, false, existing->string(), {}});
            return;
        }
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString()});
            return;
        }
        const QString gioProgram    = QString::fromStdString(gio->string());
        const bool    hasExplicitPw = mode != EMountAuthMode::Guest && password.has_value() && (mode == EMountAuthMode::ExplicitPassword || !password->empty());
        if (hasExplicitPw || mode != EMountAuthMode::Auto) {
            const std::string pw       = password.value_or(std::string{});
            auto              attempts = buildMountAttempts(profile, pw, hasExplicitPw, mode, gioProgram, trustHostKey);
            runMountAttemptsAsync(std::move(profile), std::move(attempts), 0, pw, hasExplicitPw, remember, std::move(onFinished));
            return;
        }
        CNetworkKeyring::startLookupPassword(profile,
                                             [profile, remember, gioProgram, mode, trustHostKey, onFinished = std::move(onFinished)](std::optional<std::string> cachedPw) mutable {
                                                 const std::string pw       = cachedPw.value_or(std::string{});
                                                 auto              attempts = buildMountAttempts(profile, pw, false, mode, gioProgram, trustHostKey);
                                                 runMountAttemptsAsync(std::move(profile), std::move(attempts), 0, pw, false, remember, std::move(onFinished));
                                             });
    }

    void CNetworkService::startUnmountProfile(SNetworkProfile profile, std::move_only_function<void(TResult<void>)> onFinished) {
        if (profile.protocol == ENetworkProtocol::Rclone) {
            CRcloneService::startUnmount(std::move(profile), std::move(onFinished));
            return;
        }
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorGioMissing).toJsonString())));
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(gio->string());
        spec.args      = {QStringLiteral("mount"), QStringLiteral("-u"), QString::fromStdString(unmountTarget(profile))};
        spec.timeoutMs = 8000;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? "Could not unmount network share" : err)));
                return;
            }
            onFinished({});
        });
    }

} // namespace loaf
