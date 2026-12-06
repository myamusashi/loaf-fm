#include "network_service.hpp"

#include "../core/async_process.hpp"
#include "../core/mount_uri_util.hpp"
#include "../core/util.hpp"
#include "network_keyring.hpp"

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
        return protocol == ENetworkProtocol::Smb ? "smb" : "webdav";
    }

    std::string_view SNetworkProfile::protocolDisplayName() const {
        return protocol == ENetworkProtocol::Smb ? "SMB / CIFS" : "WebDAV";
    }

    std::string_view SNetworkProfile::protocolIcon() const {
        return protocol == ENetworkProtocol::Smb ? "network" : "globe";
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
        const auto [host, unusedPort] = splitServer(server);
        (void)unusedPort;
        std::string out = trimCopy(host);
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

        const std::string_view scheme = profile.ssl ? "davs" : "dav";
        std::string            userinfo;
        const std::string      username = trimCopy(profile.username);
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
        return std::nullopt;
    }

    std::optional<std::filesystem::path> CNetworkService::findMountPoint(const SNetworkProfile& profile) {
        const auto [rawHost, hostPort]               = splitServer(profile.server);
        const std::string                  host      = normalizedServer(rawHost);
        const std::optional<std::uint16_t> port      = profile.port ? profile.port : hostPort;
        std::string                        wantShare = trimCopy(profile.share);
        while (!wantShare.empty() && wantShare.front() == '/')
            wantShare.erase(wantShare.begin());
        while (!wantShare.empty() && wantShare.back() == '/')
            wantShare.pop_back();

        std::error_code ec;
        const auto      gdir = gvfsDir();
        if (std::filesystem::is_directory(gdir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(gdir, ec)) {
                const std::string fname = entry.path().filename().string();
                if (profile.protocol == ENetworkProtocol::Smb) {
                    const auto parsed = parseSmbMountEntry(fname);
                    if (!parsed)
                        continue;
                    if (normalizedServer(parsed->server) != host)
                        continue;
                    if (!wantShare.empty() && !eqIgnoreCase(parsed->share, wantShare))
                        continue;
                    if (port && parsed->port && *port != *parsed->port)
                        continue;
                    return entry.path();
                }
                const auto parsed = parseDavMountEntry(fname);
                if (!parsed)
                    continue;
                if (normalizedServer(parsed->host) != host)
                    continue;
                if (port && parsed->port && *port != *parsed->port)
                    continue;
                return entry.path();
            }
        }

        if (profile.protocol == ENetworkProtocol::Smb && !wantShare.empty()) {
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
        return std::nullopt;
    }

    SMountResult CNetworkService::mountProfile(const SNetworkProfile& profile, std::optional<std::string_view> password, bool remember) {
        if (const auto existing = findMountPoint(profile))
            return {true, false, existing->string(), {}};

        const auto gio = which("gio");
        if (!gio)
            return {false, false, {}, "gio is not installed"};

        std::string resolvedPw;
        bool        hasExplicitPw = password.has_value() && !password->empty();
        if (hasExplicitPw) {
            resolvedPw = std::string(*password);
        } else if (const auto cached = CNetworkKeyring::lookupPassword(profile)) {
            resolvedPw = *cached;
        }

        const QString uri = QString::fromStdString(buildUri(profile));
        QStringList   args{QStringLiteral("mount")};
        if (resolvedPw.empty() && trimCopy(profile.username).empty())
            args.append(QStringLiteral("--anonymous"));
        args.append(uri);

        std::optional<QByteArray> stdinBuf;
        if (!resolvedPw.empty()) {
            // gio mount prompts sequentially (User/Domain/Password as needed);
            // when URI already embeds user/domain, stdin supplies the password line.
            QByteArray buf = QByteArray::fromStdString(resolvedPw);
            buf.append('\n');
            stdinBuf = std::move(buf);
        }

        const auto res = runCapture(QString::fromStdString(gio->string()), args, stdinBuf ? std::optional<QByteArrayView>(*stdinBuf) : std::nullopt, 15000, true);
        if (res.ok) {
            if (remember && hasExplicitPw)
                (void)CNetworkKeyring::storePassword(profile, resolvedPw);
            const auto mp = findMountPoint(profile);
            return {true, false, mp ? mp->string() : std::string{}, {}};
        }

        const std::string errLower = toLowerCopy(res.stderrText + " " + res.stdoutText);
        const bool        authFail = errLower.find("permission denied") != std::string::npos || errLower.find("authentication") != std::string::npos ||
            errLower.find("logon failure") != std::string::npos || errLower.find("unauthorized") != std::string::npos || errLower.find("password") != std::string::npos ||
            errLower.find("401") != std::string::npos || errLower.find("mount failed: invalid argument") != std::string::npos;
        if (authFail)
            return {false, true, {}, trimCopy(res.stderrText)};

        // Might already be mounted despite non-zero exit ("Location is already mounted").
        if (const auto mp = findMountPoint(profile))
            return {true, false, mp->string(), {}};

        const std::string errMsg = trimCopy(res.stderrText);
        return {false, false, {}, errMsg.empty() ? "Could not mount network share" : errMsg};
    }

    TResult<void> CNetworkService::unmountProfile(const SNetworkProfile& profile) {
        const auto gio = which("gio");
        if (!gio)
            return std::unexpected(SError::notFound("gio is not installed"));
        const QString uri = QString::fromStdString(buildUri(profile));
        const auto    res = runCapture(QString::fromStdString(gio->string()), {QStringLiteral("mount"), QStringLiteral("-u"), uri}, std::nullopt, 8000, true);
        if (!res.ok) {
            const std::string err = trimCopy(res.stderrText);
            return std::unexpected(SError::io(err.empty() ? "Could not unmount network share" : err));
        }
        return {};
    }

    namespace {

        void finishAsyncMount(const SNetworkProfile& profile, const std::string& resolvedPw, bool hasExplicitPw, bool remember, const QString& gioProgram,
                              std::move_only_function<void(SMountResult)> onFinished) {
            const QString uri = QString::fromStdString(CNetworkService::buildUri(profile));
            QStringList   args{QStringLiteral("mount")};
            if (resolvedPw.empty() && trimCopy(profile.username).empty())
                args.append(QStringLiteral("--anonymous"));
            args.append(uri);

            SAsyncProcessSpec spec;
            spec.program   = gioProgram;
            spec.args      = std::move(args);
            spec.timeoutMs = 15000;
            spec.cLocale   = true;
            if (!resolvedPw.empty()) {
                QByteArray buf = QByteArray::fromStdString(resolvedPw);
                buf.append('\n');
                spec.stdinData = std::move(buf);
            }

            CAsyncProcess::start(std::move(spec), [profile, resolvedPw, hasExplicitPw, remember, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
                if (res.ok) {
                    auto completeMount = [profile, onFinished = std::move(onFinished)]() mutable {
                        const auto mp = CNetworkService::findMountPoint(profile);
                        if (onFinished)
                            onFinished(SMountResult{true, false, mp ? mp->string() : std::string{}, {}});
                    };
                    if (remember && hasExplicitPw && !resolvedPw.empty()) {
                        CNetworkKeyring::startStorePassword(profile, resolvedPw, [completeMount = std::move(completeMount)](bool) mutable { completeMount(); });
                        return;
                    }
                    completeMount();
                    return;
                }

                const std::string errLower = toLowerCopy(res.stderrText + " " + res.stdoutText);
                const bool        authFail = errLower.find("permission denied") != std::string::npos || errLower.find("authentication") != std::string::npos ||
                    errLower.find("logon failure") != std::string::npos || errLower.find("unauthorized") != std::string::npos || errLower.find("password") != std::string::npos ||
                    errLower.find("401") != std::string::npos || errLower.find("mount failed: invalid argument") != std::string::npos;
                if (authFail) {
                    if (onFinished)
                        onFinished(SMountResult{false, true, {}, trimCopy(res.stderrText)});
                    return;
                }

                if (const auto mp = CNetworkService::findMountPoint(profile)) {
                    if (onFinished)
                        onFinished(SMountResult{true, false, mp->string(), {}});
                    return;
                }

                const std::string errMsg = trimCopy(res.stderrText);
                if (onFinished)
                    onFinished(SMountResult{false, false, {}, errMsg.empty() ? "Could not mount network share" : errMsg});
            });
        }

    } // namespace

    void CNetworkService::startMountProfile(SNetworkProfile profile, std::optional<std::string> password, bool remember, std::move_only_function<void(SMountResult)> onFinished) {
        if (const auto existing = findMountPoint(profile)) {
            if (onFinished)
                onFinished(SMountResult{true, false, existing->string(), {}});
            return;
        }
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, "gio is not installed"});
            return;
        }
        const QString gioProgram    = QString::fromStdString(gio->string());
        const bool    hasExplicitPw = password.has_value() && !password->empty();
        if (hasExplicitPw) {
            finishAsyncMount(profile, *password, true, remember, gioProgram, std::move(onFinished));
            return;
        }
        CNetworkKeyring::startLookupPassword(profile, [profile, remember, gioProgram, onFinished = std::move(onFinished)](std::optional<std::string> cachedPw) mutable {
            finishAsyncMount(profile, cachedPw.value_or(std::string{}), false, remember, gioProgram, std::move(onFinished));
        });
    }

    void CNetworkService::startUnmountProfile(SNetworkProfile profile, std::move_only_function<void(TResult<void>)> onFinished) {
        const auto gio = which("gio");
        if (!gio) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound("gio is not installed")));
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(gio->string());
        spec.args      = {QStringLiteral("mount"), QStringLiteral("-u"), QString::fromStdString(buildUri(profile))};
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
