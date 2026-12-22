#include "../Service.hpp"

#include "../../utils/FileUtil.hpp"
#include "../../utils/MountUtil.hpp"
#include "../../utils/StringUtil.hpp"
#include "../RcloneService.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>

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
            const auto      gdir = gvfsRootDir();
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
                    if (!wantShare.empty() && !equalsIgnoreCase(parsed->share, wantShare) && !equalsIgnoreCase(CNetworkService::percentDecode(parsed->share), wantShare))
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
                    entry.ssl = equalsIgnoreCase(val, "true");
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
                    entry.ssl = equalsIgnoreCase(val, "true");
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
        const std::string src    = unescapeMountPath(rawSrc);
        const std::string target = unescapeMountPath(rawTarget);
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
        if (equalsIgnoreCase(host, wantHost) && equalsIgnoreCase(share, wantShare))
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
        const std::string gvfs = gvfsRootDir().string();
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

} // namespace loaf
