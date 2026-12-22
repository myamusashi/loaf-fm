#include "RcloneService.hpp"

#include "../core/AsyncProcess.hpp"
#include "../core/Message.hpp"
#include "../core/MountUriUtil.hpp"
#include "../core/ScopedFd.hpp"
#include "../core/Util.hpp"

#include <array>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <format>
#include <sys/stat.h>
#include <unistd.h>

namespace loaf {
    namespace {

        constexpr int    kRcloneListTimeoutMs    = 4000;
        constexpr int    kRcloneMountTimeoutMs   = 15000;
        constexpr int    kRcloneUnmountTimeoutMs = 8000;

        std::string_view trimSv(std::string_view input) {
            while (!input.empty() && std::isspace(static_cast<unsigned char>(input.front())) != 0)
                input.remove_prefix(1);
            while (!input.empty() && std::isspace(static_cast<unsigned char>(input.back())) != 0)
                input.remove_suffix(1);
            return input;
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
            std::array<char, 4096> buf{};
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

        std::string sanitizeMountComponent(std::string_view raw) {
            std::string out;
            out.reserve(raw.size());
            for (const char ch : raw) {
                const auto b = static_cast<unsigned char>(ch);
                if (std::isalnum(b) != 0 || ch == '-' || ch == '_' || ch == '.')
                    out.push_back(ch);
                else
                    out.push_back('_');
            }
            while (!out.empty() && out.front() == '.')
                out.erase(out.begin());
            if (out.empty())
                return "remote";
            if (out.size() > 80)
                out.resize(80);
            return out;
        }

        std::string normalizeSpecForCompare(std::string_view spec) {
            std::string out(trimSv(spec));
            while (out.size() > 1 && out.back() == '/' && out[out.size() - 2] != ':')
                out.pop_back();
            return out;
        }

        std::optional<std::filesystem::path> findFusermount() {
            if (const auto fm3 = which("fusermount3"))
                return fm3;
            return which("fusermount");
        }

        void removeEmptyOwnedMountDir(const std::filesystem::path& mountDir) {
            const auto base = CRcloneService::mountBaseDir();
            if (mountDir.parent_path() != base)
                return;
            std::error_code ec;
            (void)std::filesystem::remove(mountDir, ec);
        }

        QStringList buildMountArgs(const SNetworkProfile& profile, const std::filesystem::path& mountDir) {
            const std::string spec = CRcloneService::buildRemoteSpec(profile);
            const std::string mode = CRcloneService::sanitizeVfsCacheMode(profile.vfsCacheMode);
            return {
                QStringLiteral("mount"),      QString::fromStdString(spec), QString::fromStdString(mountDir.string()), QStringLiteral("--vfs-cache-mode"),
                QString::fromStdString(mode), QStringLiteral("--daemon"),   QStringLiteral("--daemon-wait"),           QStringLiteral("10s"),
            };
        }

    } // namespace

    bool CRcloneService::isAvailable() {
        return which("rclone").has_value();
    }

    bool CRcloneService::isFusermountAvailable() {
        return findFusermount().has_value();
    }

    std::string CRcloneService::normalizeRemoteName(std::string_view raw) {
        std::string_view s = trimSv(raw);
        if (const std::size_t colon = s.find(':'); colon != std::string_view::npos)
            s = trimSv(s.substr(0, colon));
        std::string out;
        out.reserve(s.size());
        for (const char ch : s) {
            const auto b = static_cast<unsigned char>(ch);
            if (b <= 0x1FU || b == 0x7FU || ch == '/' || ch == '\\')
                continue;
            out.push_back(ch);
        }
        return trimCopy(out);
    }

    std::string CRcloneService::sanitizeVfsCacheMode(std::string_view mode) {
        const std::string lower = toLowerCopy(trimSv(mode));
        if (lower == "off" || lower == "minimal" || lower == "writes" || lower == "full")
            return lower;
        return "writes";
    }

    std::string CRcloneService::buildRemoteSpec(const SNetworkProfile& profile) {
        const std::string remote = normalizeRemoteName(profile.server);
        if (remote.empty())
            return {};
        std::string_view sub = trimSv(profile.share);
        while (!sub.empty() && sub.front() == '/')
            sub.remove_prefix(1);
        while (!sub.empty() && sub.back() == '/')
            sub.remove_suffix(1);
        return std::format("{}:{}", remote, sub);
    }

    std::vector<SRcloneRemote> CRcloneService::parseListRemotesOutput(std::string_view output) {
        std::vector<SRcloneRemote> out;
        std::size_t                pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            line                   = trimSv(line);
            if (line.empty())
                continue;
            const std::size_t colon = line.find(':');
            if (colon == std::string_view::npos || colon == 0)
                continue;
            const std::string name = normalizeRemoteName(line.substr(0, colon));
            if (name.empty())
                continue;
            const std::string type(trimSv(line.substr(colon + 1)));
            out.push_back(SRcloneRemote{name, type});
        }
        return out;
    }

    std::filesystem::path CRcloneService::mountBaseDir() {
        if (const char* rt = std::getenv("XDG_RUNTIME_DIR"); rt != nullptr && rt[0] != '\0')
            return std::filesystem::path(rt) / "loaf" / "rclone";
        return std::filesystem::path(std::format("/tmp/loaf-{}", ::getuid())) / "rclone";
    }

    std::filesystem::path CRcloneService::mountPointForProfile(const SNetworkProfile& profile) {
        const std::string remote = normalizeRemoteName(profile.server);
        const std::string key    = !profile.id.empty() ? std::format("{}-{}", remote, profile.id) : remote;
        return mountBaseDir() / sanitizeMountComponent(key);
    }

    std::optional<std::filesystem::path> CRcloneService::parseRcloneMountLine(std::string_view line, std::string_view wantSpec) {
        std::string_view       rest      = line;
        const std::string_view rawSrc    = nextSpaceToken(rest);
        const std::string_view rawTarget = nextSpaceToken(rest);
        const std::string_view fstype    = nextSpaceToken(rest);
        if (rawSrc.empty() || rawTarget.empty() || fstype != "fuse.rclone")
            return std::nullopt;
        const std::string src  = normalizeSpecForCompare(unescapeMountPath(rawSrc));
        const std::string want = normalizeSpecForCompare(wantSpec);
        if (want.empty() || src != want)
            return std::nullopt;
        return std::filesystem::path(unescapeMountPath(rawTarget));
    }

    std::optional<std::filesystem::path> CRcloneService::findMountPoint(const SNetworkProfile& profile, std::string_view mountsContent) {
        const std::string wantSpec = buildRemoteSpec(profile);
        if (wantSpec.empty())
            return std::nullopt;
        const std::filesystem::path          preferred = mountPointForProfile(profile);
        std::optional<std::filesystem::path> fallback;

        std::size_t                          pos = 0;
        while (pos < mountsContent.size()) {
            const std::size_t      nl   = mountsContent.find('\n', pos);
            const std::string_view line = (nl == std::string_view::npos) ? mountsContent.substr(pos) : mountsContent.substr(pos, nl - pos);
            pos                         = (nl == std::string_view::npos) ? mountsContent.size() : nl + 1;
            if (const auto mp = parseRcloneMountLine(line, wantSpec)) {
                if (*mp == preferred)
                    return mp;
                if (!fallback)
                    fallback = mp;
            }
        }
        return fallback;
    }

    std::optional<std::filesystem::path> CRcloneService::findMountPoint(const SNetworkProfile& profile) {
        const std::string mounts = readProcMounts();
        if (mounts.empty())
            return std::nullopt;
        return findMountPoint(profile, mounts);
    }

    std::vector<SRcloneRemote> CRcloneService::listRemotes() {
        const auto bin = which("rclone");
        if (!bin)
            return {};
        const auto res = runCapture(QString::fromStdString(bin->string()), {QStringLiteral("listremotes"), QStringLiteral("--long")}, std::nullopt, kRcloneListTimeoutMs, true);
        if (!res.ok)
            return {};
        return parseListRemotesOutput(res.stdoutText);
    }

    void CRcloneService::startListRemotes(std::move_only_function<void(std::vector<SRcloneRemote>)> onFinished) {
        const auto bin = which("rclone");
        if (!bin) {
            if (onFinished)
                onFinished({});
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(bin->string());
        spec.args      = {QStringLiteral("listremotes"), QStringLiteral("--long")};
        spec.timeoutMs = kRcloneListTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            onFinished(res.ok ? parseListRemotesOutput(res.stdoutText) : std::vector<SRcloneRemote>{});
        });
    }

    SMountResult CRcloneService::mount(const SNetworkProfile& profile) {
        if (const auto existing = findMountPoint(profile))
            return {true, false, existing->string(), {}};

        const auto bin = which("rclone");
        if (!bin)
            return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorRcloneMissing).toJsonString()};
        if (!findFusermount())
            return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorFuseMissing).toJsonString()};

        const std::string remoteSpec = buildRemoteSpec(profile);
        if (remoteSpec.empty())
            return {false, false, {}, SMessage::key(EMessageKey::NetworkErrorRcloneMountFailed).toJsonString()};

        const auto      mountDir = mountPointForProfile(profile);
        std::error_code ec;
        std::filesystem::create_directories(mountDir, ec);
        if (ec)
            return {false, false, {}, ec.message()};
        (void)::chmod(mountDir.c_str(), 0700);

        const auto res = runCapture(QString::fromStdString(bin->string()), buildMountArgs(profile, mountDir), std::nullopt, kRcloneMountTimeoutMs, true);
        if (const auto mp = findMountPoint(profile))
            return {true, false, mp->string(), {}};

        removeEmptyOwnedMountDir(mountDir);
        const std::string err = trimCopy(res.stderrText);
        return {false, false, {}, err.empty() ? SMessage::key(EMessageKey::NetworkErrorRcloneMountFailed).toJsonString() : err};
    }

    void CRcloneService::startMount(SNetworkProfile profile, std::move_only_function<void(SMountResult)> onFinished) {
        if (const auto existing = findMountPoint(profile)) {
            if (onFinished)
                onFinished(SMountResult{true, false, existing->string(), {}});
            return;
        }
        const auto bin = which("rclone");
        if (!bin) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, SMessage::key(EMessageKey::NetworkErrorRcloneMissing).toJsonString()});
            return;
        }
        if (!findFusermount()) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, SMessage::key(EMessageKey::NetworkErrorFuseMissing).toJsonString()});
            return;
        }
        if (buildRemoteSpec(profile).empty()) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, SMessage::key(EMessageKey::NetworkErrorRcloneMountFailed).toJsonString()});
            return;
        }

        const auto      mountDir = mountPointForProfile(profile);
        std::error_code ec;
        std::filesystem::create_directories(mountDir, ec);
        if (ec) {
            if (onFinished)
                onFinished(SMountResult{false, false, {}, ec.message()});
            return;
        }
        (void)::chmod(mountDir.c_str(), 0700);

        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(bin->string());
        spec.args      = buildMountArgs(profile, mountDir);
        spec.timeoutMs = kRcloneMountTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [profile = std::move(profile), mountDir, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (const auto mp = findMountPoint(profile)) {
                onFinished(SMountResult{true, false, mp->string(), {}});
                return;
            }
            removeEmptyOwnedMountDir(mountDir);
            const std::string err = trimCopy(res.stderrText);
            onFinished(SMountResult{false, false, {}, err.empty() ? SMessage::key(EMessageKey::NetworkErrorRcloneMountFailed).toJsonString() : err});
        });
    }

    TResult<void> CRcloneService::unmount(const SNetworkProfile& profile) {
        const auto mp = findMountPoint(profile);
        if (!mp)
            return {};
        const auto fm = findFusermount();
        if (!fm)
            return std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorFuseMissing).toJsonString()));

        const auto res =
            runCapture(QString::fromStdString(fm->string()), {QStringLiteral("-u"), QString::fromStdString(mp->string())}, std::nullopt, kRcloneUnmountTimeoutMs, true);
        if (!res.ok) {
            const std::string err = trimCopy(res.stderrText);
            return std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::NetworkErrorRcloneUnmountFailed).toJsonString() : err));
        }
        removeEmptyOwnedMountDir(*mp);
        return {};
    }

    void CRcloneService::startUnmount(SNetworkProfile profile, std::move_only_function<void(TResult<void>)> onFinished) {
        const auto mp = findMountPoint(profile);
        if (!mp) {
            if (onFinished)
                onFinished({});
            return;
        }
        const auto fm = findFusermount();
        if (!fm) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::NetworkErrorFuseMissing).toJsonString())));
            return;
        }

        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(fm->string());
        spec.args      = {QStringLiteral("-u"), QString::fromStdString(mp->string())};
        spec.timeoutMs = kRcloneUnmountTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [mp = *mp, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::NetworkErrorRcloneUnmountFailed).toJsonString() : err)));
                return;
            }
            removeEmptyOwnedMountDir(mp);
            onFinished({});
        });
    }

} // namespace loaf
