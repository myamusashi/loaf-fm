#include "Service.hpp"

#include "../../core/AsyncProcess.hpp"
#include "../../core/Message.hpp"
#include "../../core/Util.hpp"
#include "../../fs/file/Classifier.hpp"
#include "../MtpService.hpp"

#include "qdatetime.h"
#include "qstring.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>
#include <memory>
#include <unordered_set>

namespace loaf {
    namespace {

        constexpr int    kAdbListDevicesTimeoutMs = 3000;
        constexpr int    kAdbDfTimeoutMs          = 2000;
        constexpr int    kAdbLsTimeoutMs          = 10000;
        constexpr int    kAdbPullTempTimeoutMs    = 60000;

        std::string_view trimSv(std::string_view s) {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
                s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0)
                s.remove_suffix(1);
            return s;
        }

        bool isValidComponent(std::string_view name) {
            return !name.empty() && name != "." && name != ".." && name.find('/') == std::string_view::npos && name.find('\0') == std::string_view::npos;
        }

        std::string_view nextToken(std::string_view& rest) {
            while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t'))
                rest.remove_prefix(1);
            std::size_t end = 0;
            while (end < rest.size() && rest[end] != ' ' && rest[end] != '\t')
                ++end;
            const std::string_view tok = rest.substr(0, end);
            rest.remove_prefix(end);
            return tok;
        }

        std::optional<std::uint64_t> parseU64(std::string_view sv) {
            if (sv.empty())
                return std::nullopt;
            std::uint64_t val    = 0;
            const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
            if (ec != std::errc{} || ptr != sv.data() + sv.size())
                return std::nullopt;
            return val;
        }

        bool looksLikeIsoDate(std::string_view sv) {
            return sv.size() == 10 && sv[4] == '-' && sv[7] == '-' && std::isdigit(static_cast<unsigned char>(sv[0])) != 0;
        }

        bool looksLikeTime(std::string_view sv) {
            return sv.size() >= 5 && sv[2] == ':' && std::isdigit(static_cast<unsigned char>(sv[0])) != 0;
        }

        bool looksLikeTzOffset(std::string_view sv) {
            return sv.size() == 5 && (sv[0] == '+' || sv[0] == '-') && std::isdigit(static_cast<unsigned char>(sv[1])) != 0;
        }

        std::int64_t parseIsoDateTime(std::string_view dateTok, std::string_view timeTok, std::string_view tzTok) {
            // Strip fractional nanoseconds if present (e.g. "09:30:12.123456789" -> "09:30:12").
            if (const std::size_t dot = timeTok.find('.'); dot != std::string_view::npos)
                timeTok = timeTok.substr(0, dot);
            std::string timeStr(timeTok);
            if (timeStr.size() == 5)
                timeStr += ":00";
            std::string iso = std::format("{}T{}", dateTok, timeStr);
            if (tzTok.size() == 5 && (tzTok[0] == '+' || tzTok[0] == '-'))
                iso += std::format("{}:{}", tzTok.substr(0, 3), tzTok.substr(3, 2));
            const QDateTime dt = QDateTime::fromString(QString::fromStdString(iso), Qt::ISODate);
            return dt.isValid() ? static_cast<std::int64_t>(dt.toSecsSinceEpoch()) : 0LL;
        }

        std::string encodeRemotePath(std::string_view path) {
            if (path.empty() || path == "/")
                return "/";
            std::string out;
            std::size_t pos = 0;
            while (pos < path.size()) {
                if (path[pos] == '/') {
                    ++pos;
                    continue;
                }
                std::size_t slash = path.find('/', pos);
                if (slash == std::string_view::npos)
                    slash = path.size();
                out.push_back('/');
                out += CMtpService::percentEncode(path.substr(pos, slash - pos));
                pos = slash;
            }
            return out.empty() ? std::string("/") : out;
        }

        void resolveSymlinkDirsAsync(const QString& adbProgram, const SAdbLocation& location, std::vector<SFileEntry> entries,
                                     std::move_only_function<void(TResult<std::vector<SFileEntry>>)> onFinished) {
            std::vector<std::size_t> symlinkIndices;
            std::string              script;
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (!entries[i].isSymlink)
                    continue;
                const auto childLoc = location.child(entries[i].name);
                if (!childLoc)
                    continue;
                const auto quoted = CAdbService::shellQuote(childLoc->path);
                if (!quoted)
                    continue;
                symlinkIndices.push_back(i);
                script += std::format("[ -d {} ] && printf '%s\\n' {}; ", *quoted, i);
            }
            if (symlinkIndices.empty()) {
                if (onFinished)
                    onFinished(std::move(entries));
                return;
            }

            SAsyncProcessSpec spec;
            spec.program   = adbProgram;
            spec.args      = {QStringLiteral("-s"), QString::fromStdString(location.serial), QStringLiteral("shell"), QString::fromStdString(script)};
            spec.timeoutMs = 3000;
            spec.cLocale   = true;
            CAsyncProcess::start(std::move(spec), [entries = std::move(entries), onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
                if (res.ok && !res.stdoutText.empty()) {
                    std::size_t pos = 0;
                    while (pos < res.stdoutText.size()) {
                        const std::size_t      nl = res.stdoutText.find('\n', pos);
                        const std::string_view line =
                            trimSv((nl == std::string::npos) ? std::string_view(res.stdoutText).substr(pos) : std::string_view(res.stdoutText).substr(pos, nl - pos));
                        pos = (nl == std::string::npos) ? res.stdoutText.size() : nl + 1;
                        if (const auto idx = parseU64(line); idx && *idx < entries.size()) {
                            auto& e      = entries[static_cast<std::size_t>(*idx)];
                            e.isDir      = true;
                            const auto c = CFileClassifier::classify(e.name, true);
                            e.icon       = c.icon;
                            e.systemIcon = c.systemIcon;
                            e.category   = c.category;
                        }
                    }
                }
                if (onFinished)
                    onFinished(std::move(entries));
            });
        }

        struct SAsyncDeviceStatsState {
            QString                                                adbProgram;
            std::vector<SAdbDevice>                                devices;
            std::size_t                                            idx = 0;
            std::move_only_function<void(std::vector<SAdbDevice>)> onFinished;
        };

        void probeNextDeviceDf(std::shared_ptr<SAsyncDeviceStatsState> state) {
            if (!state)
                return;
            while (state->idx < state->devices.size() && !state->devices[state->idx].isReady())
                ++state->idx;
            if (state->idx >= state->devices.size()) {
                if (state->onFinished)
                    state->onFinished(std::move(state->devices));
                return;
            }
            const std::size_t curIdx = state->idx++;
            SAsyncProcessSpec spec;
            spec.program   = state->adbProgram;
            spec.args      = {QStringLiteral("-s"), QString::fromStdString(state->devices[curIdx].serial), QStringLiteral("shell"), QStringLiteral("df -k /sdcard")};
            spec.timeoutMs = kAdbDfTimeoutMs;
            spec.cLocale   = true;
            CAsyncProcess::start(std::move(spec), [state, curIdx](SAsyncProcessResult res) mutable {
                if (res.ok) {
                    if (const auto usage = CAdbService::parseDfOutput(res.stdoutText)) {
                        state->devices[curIdx].totalBytes = usage->first;
                        state->devices[curIdx].freeBytes  = usage->second;
                    }
                }
                probeNextDeviceDf(std::move(state));
            });
        }

    } // namespace

    std::optional<SAdbLocation> SAdbLocation::parse(std::string_view input) {
        if (!input.starts_with("adb://"))
            return std::nullopt;
        std::string_view rest = input.substr(6);
        if (rest.empty() || rest.find('?') != std::string_view::npos || rest.find('#') != std::string_view::npos || rest.find('\0') != std::string_view::npos)
            return std::nullopt;

        const std::size_t      slash     = rest.find('/');
        const std::string_view rawSerial = (slash == std::string_view::npos) ? rest : rest.substr(0, slash);
        const auto             serial    = CMtpService::percentDecode(rawSerial);
        if (!serial || !CAdbService::isValidSerial(*serial))
            return std::nullopt;

        if (slash == std::string_view::npos)
            return SAdbLocation{*serial, "/"};

        const std::string_view   rawPath = rest.substr(slash + 1);
        std::vector<std::string> segments;
        std::size_t              start = 0;
        while (start < rawPath.size()) {
            std::size_t next = rawPath.find('/', start);
            if (next == std::string_view::npos)
                next = rawPath.size();
            const std::string_view part = rawPath.substr(start, next - start);
            if (!part.empty()) {
                const auto decoded = CMtpService::percentDecode(part);
                if (!decoded || !isValidComponent(*decoded))
                    return std::nullopt;
                segments.push_back(*decoded);
            }
            start = (next == rawPath.size()) ? rawPath.size() : next + 1;
        }

        std::string normPath;
        if (segments.empty()) {
            normPath = "/";
        } else {
            for (const std::string& seg : segments) {
                normPath.push_back('/');
                normPath += seg;
            }
        }
        return SAdbLocation{*serial, std::move(normPath)};
    }

    std::string SAdbLocation::url() const {
        return std::format("adb://{}{}", CMtpService::percentEncode(serial), encodeRemotePath(path));
    }

    std::string SAdbLocation::rootUrl() const {
        return std::format("adb://{}/", CMtpService::percentEncode(serial));
    }

    bool SAdbLocation::isRoot() const {
        return path.empty() || path == "/";
    }

    std::optional<SAdbLocation> SAdbLocation::parent() const {
        if (isRoot())
            return std::nullopt;
        const std::size_t slash = path.rfind('/');
        if (slash == std::string::npos || slash == 0)
            return SAdbLocation{serial, "/"};
        return SAdbLocation{serial, path.substr(0, slash)};
    }

    std::optional<SAdbLocation> SAdbLocation::child(std::string_view name) const {
        if (!isValidComponent(name))
            return std::nullopt;
        if (isRoot())
            return SAdbLocation{serial, std::format("/{}", name)};
        return SAdbLocation{serial, std::format("{}/{}", path, name)};
    }

    std::string SAdbLocation::title() const {
        if (isRoot())
            return serial;
        const std::size_t slash = path.rfind('/');
        return (slash == std::string::npos) ? path : path.substr(slash + 1);
    }

    std::vector<std::pair<std::string, std::string>> SAdbLocation::breadcrumbs() const {
        std::vector<std::pair<std::string, std::string>> crumbs;
        crumbs.emplace_back(serial, rootUrl());
        if (isRoot())
            return crumbs;
        SAdbLocation acc{serial, "/"};
        std::size_t  pos = 1;
        while (pos < path.size()) {
            std::size_t slash = path.find('/', pos);
            if (slash == std::string::npos)
                slash = path.size();
            const std::string part = path.substr(pos, slash - pos);
            if (!part.empty()) {
                if (const auto next = acc.child(part)) {
                    acc = *next;
                    crumbs.emplace_back(part, acc.url());
                }
            }
            pos = (slash == path.size()) ? path.size() : slash + 1;
        }
        return crumbs;
    }

    std::string SAdbDevice::displayName() const {
        std::string base = model.empty() ? serial : model;
        std::ranges::replace(base, '_', ' ');
        base = trimCopy(base);
        if (base.empty())
            base = serial;
        if (!isReady() && !state.empty())
            return std::format("{} (ADB · {})", base, state);
        return std::format("{} (ADB)", base);
    }

    std::string SAdbDevice::defaultEntryUrl() const {
        const SAdbLocation loc{serial, "/sdcard"};
        return loc.url();
    }

    bool CAdbService::isAvailable() {
        return which("adb").has_value();
    }

    bool CAdbService::isAdbUri(std::string_view input) {
        return input.starts_with("adb://");
    }

    bool CAdbService::isValidSerial(std::string_view serial) {
        if (serial.empty() || serial.size() > 128)
            return false;
        for (const char ch : serial) {
            const auto b = static_cast<unsigned char>(ch);
            if (std::isalnum(b) == 0 && ch != '.' && ch != '-' && ch != '_' && ch != ':' && ch != '+')
                return false;
        }
        return true;
    }

    std::optional<std::string> CAdbService::shellQuote(std::string_view arg) {
        if (arg.find('\0') != std::string_view::npos)
            return std::nullopt;
        std::string out;
        out.reserve(arg.size() + 2);
        out.push_back('\'');
        for (const char ch : arg) {
            if (ch == '\'')
                out += "'\\''";
            else
                out.push_back(ch);
        }
        out.push_back('\'');
        return out;
    }

    std::vector<SAdbDevice> CAdbService::parseDevicesOutput(std::string_view output) {
        std::vector<SAdbDevice> out;
        std::size_t             pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = trimSv((nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos));
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            if (line.empty() || line.starts_with("List of devices") || line.starts_with("* daemon"))
                continue;
            std::string_view       rest   = line;
            const std::string_view serial = nextToken(rest);
            const std::string_view state  = nextToken(rest);
            if (!isValidSerial(serial) || state.empty())
                continue;
            SAdbDevice dev;
            dev.serial = std::string(serial);
            dev.state  = std::string(state);
            while (!rest.empty()) {
                const std::string_view tok = nextToken(rest);
                if (tok.empty())
                    break;
                if (tok.starts_with("model:"))
                    dev.model = std::string(tok.substr(6));
                else if (tok.starts_with("product:"))
                    dev.product = std::string(tok.substr(8));
                else if (tok.starts_with("transport_id:"))
                    dev.transportId = std::string(tok.substr(13));
            }
            out.push_back(std::move(dev));
        }
        return out;
    }

    std::optional<std::pair<std::uint64_t, std::uint64_t>> CAdbService::parseDfOutput(std::string_view output) {
        std::size_t pos       = 0;
        bool        sawHeader = false;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = trimSv((nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos));
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            if (line.empty())
                continue;
            if (!sawHeader) {
                sawHeader = true;
                if (line.starts_with("Filesystem"))
                    continue;
            }
            std::string_view       rest  = line;
            const std::string_view fs    = nextToken(rest);
            const std::string_view kTot  = nextToken(rest);
            const std::string_view kUsed = nextToken(rest);
            const std::string_view kFree = nextToken(rest);
            (void)fs;
            (void)kUsed;
            const auto totalK = parseU64(kTot);
            const auto freeK  = parseU64(kFree);
            if (totalK && freeK && *totalK > 0)
                return std::make_pair(*totalK * 1024ULL, *freeK * 1024ULL);
        }
        return std::nullopt;
    }

    std::vector<SFileEntry> CAdbService::parseLsOutput(const SAdbLocation& dir, std::string_view output) {
        std::vector<SFileEntry>         out;
        std::unordered_set<std::string> seen;
        std::size_t                     pos = 0;
        while (pos < output.size()) {
            const std::size_t nl   = output.find('\n', pos);
            std::string_view  line = (nl == std::string_view::npos) ? output.substr(pos) : output.substr(pos, nl - pos);
            pos                    = (nl == std::string_view::npos) ? output.size() : nl + 1;
            while (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (line.size() < 12 || line.starts_with("total ") || line.starts_with("ls:"))
                continue;

            const char kind = line.front();
            if (kind != 'd' && kind != '-' && kind != 'l' && kind != 'c' && kind != 'b' && kind != 'p' && kind != 's')
                continue;

            std::string_view       rest  = line;
            const std::string_view mode  = nextToken(rest);
            const std::string_view links = nextToken(rest);
            const std::string_view owner = nextToken(rest);
            const std::string_view group = nextToken(rest);
            if (mode.size() < 10 || links.empty() || owner.empty() || group.empty())
                continue;

            std::string_view sizeTok = nextToken(rest);
            if (sizeTok.empty())
                continue;
            // Device nodes have "major, minor" before timestamp.
            if (sizeTok.ends_with(','))
                (void)nextToken(rest);

            const std::uint64_t    size    = parseU64(sizeTok).value_or(0ULL);
            const std::string_view dateTok = nextToken(rest);
            const std::string_view timeTok = nextToken(rest);
            if (dateTok.empty() || timeTok.empty())
                continue;

            std::int64_t modified = 0;
            if (looksLikeIsoDate(dateTok) && looksLikeTime(timeTok)) {
                std::string_view peek = rest;
                const auto       tz   = nextToken(peek);
                if (looksLikeTzOffset(tz)) {
                    rest     = peek;
                    modified = parseIsoDateTime(dateTok, timeTok, tz);
                } else {
                    modified = parseIsoDateTime(dateTok, timeTok, {});
                }
            } else {
                // Classic BSD/POSIX format: "Mar 14 09:30" or "Mar 14  2025" (3 date tokens).
                (void)nextToken(rest);
            }

            if (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t'))
                rest.remove_prefix(1);
            if (rest.empty())
                continue;

            const bool  isSymlink = (kind == 'l');
            const bool  isDir     = (kind == 'd');
            std::string name(rest);
            if (isSymlink) {
                if (const std::size_t arrow = name.find(" -> "); arrow != std::string::npos)
                    name.resize(arrow);
            }
            if (!isValidComponent(name) || !seen.insert(name).second)
                continue;
            const auto childLoc = dir.child(name);
            if (!childLoc)
                continue;
            const auto classified = CFileClassifier::classify(name, isDir);
            out.push_back(SFileEntry{
                .name        = name,
                .nameLower   = toLowerCopy(name),
                .path        = childLoc->url(),
                .isDir       = isDir,
                .isSymlink   = isSymlink,
                .isHidden    = name.starts_with('.'),
                .size        = isDir ? 0ULL : size,
                .modified    = modified,
                .icon        = classified.icon,
                .systemIcon  = classified.systemIcon,
                .category    = classified.category,
                .thumbable   = false,
                .detail      = "ADB",
                .displayName = name,
            });
        }
        return out;
    }

    std::optional<double> CAdbService::parseTransferProgress(std::string_view chunk) {
        std::optional<double> lastPct;
        std::size_t           pos = 0;
        while ((pos = chunk.find('[', pos)) != std::string_view::npos) {
            const std::size_t pctPos = chunk.find("%]", pos + 1);
            if (pctPos == std::string_view::npos || pctPos - pos > 6) {
                ++pos;
                continue;
            }
            const std::string_view num = trimSv(chunk.substr(pos + 1, pctPos - pos - 1));
            if (const auto val = parseU64(num); val && *val <= 100)
                lastPct = static_cast<double>(*val) / 100.0;
            pos = pctPos + 2;
        }
        return lastPct;
    }

    std::vector<SAdbDevice> CAdbService::listDevices() {
        const auto bin = which("adb");
        if (!bin)
            return {};
        const QString adbProgram = QString::fromStdString(bin->string());
        const auto    res        = runCapture(adbProgram, {QStringLiteral("devices"), QStringLiteral("-l")}, std::nullopt, kAdbListDevicesTimeoutMs, true);
        if (!res.ok)
            return {};
        auto devices = parseDevicesOutput(res.stdoutText);
        for (SAdbDevice& dev : devices) {
            if (!dev.isReady())
                continue;
            const auto dfRes = runCapture(adbProgram, {QStringLiteral("-s"), QString::fromStdString(dev.serial), QStringLiteral("shell"), QStringLiteral("df -k /sdcard")},
                                          std::nullopt, kAdbDfTimeoutMs, true);
            if (dfRes.ok) {
                if (const auto usage = parseDfOutput(dfRes.stdoutText)) {
                    dev.totalBytes = usage->first;
                    dev.freeBytes  = usage->second;
                }
            }
        }
        return devices;
    }

    void CAdbService::startListDevices(std::move_only_function<void(std::vector<SAdbDevice>)> onFinished) {
        const auto bin = which("adb");
        if (!bin) {
            if (onFinished)
                onFinished({});
            return;
        }
        const QString     adbProgram = QString::fromStdString(bin->string());
        SAsyncProcessSpec spec;
        spec.program   = adbProgram;
        spec.args      = {QStringLiteral("devices"), QStringLiteral("-l")};
        spec.timeoutMs = kAdbListDevicesTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [adbProgram, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!res.ok) {
                if (onFinished)
                    onFinished({});
                return;
            }
            auto devices = parseDevicesOutput(res.stdoutText);
            if (devices.empty()) {
                if (onFinished)
                    onFinished({});
                return;
            }
            auto state        = std::make_shared<SAsyncDeviceStatsState>();
            state->adbProgram = adbProgram;
            state->devices    = std::move(devices);
            state->onFinished = std::move(onFinished);
            probeNextDeviceDf(std::move(state));
        });
    }

    void CAdbService::startListLocation(SAdbLocation location, std::move_only_function<void(TResult<std::vector<SFileEntry>>)> onFinished) {
        const auto bin = which("adb");
        if (!bin) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString())));
            return;
        }
        const std::string targetPath = location.isRoot() ? std::string("/") : (location.path + "/");
        const auto        quoted     = shellQuote(targetPath);
        if (!quoted) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString())));
            return;
        }
        const QString     adbProgram = QString::fromStdString(bin->string());
        SAsyncProcessSpec spec;
        spec.program = adbProgram;
        spec.args = {QStringLiteral("-s"), QString::fromStdString(location.serial), QStringLiteral("shell"), QString::fromStdString(std::format("ls -la --full-time {}", *quoted))};
        spec.timeoutMs = kAdbLsTimeoutMs;
        spec.cLocale   = true;

        CAsyncProcess::start(std::move(spec), [adbProgram, location = std::move(location), quoted = *quoted, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            const std::string errLower = toLowerCopy(res.stderrText + " " + res.stdoutText);
            if (!res.ok && (errLower.find("unrecognized option") != std::string::npos || errLower.find("unknown option") != std::string::npos)) {
                SAsyncProcessSpec fallback;
                fallback.program = adbProgram;
                fallback.args = {QStringLiteral("-s"), QString::fromStdString(location.serial), QStringLiteral("shell"), QString::fromStdString(std::format("ls -la {}", quoted))};
                fallback.timeoutMs = kAdbLsTimeoutMs;
                fallback.cLocale   = true;
                CAsyncProcess::start(std::move(fallback), [adbProgram, location = std::move(location), onFinished = std::move(onFinished)](SAsyncProcessResult fbRes) mutable {
                    if (!fbRes.ok && fbRes.stdoutText.empty()) {
                        const std::string err = trimCopy(fbRes.stderrText);
                        if (onFinished)
                            onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::AdbErrorListFailed).toJsonString() : err)));
                        return;
                    }
                    auto entries = parseLsOutput(location, fbRes.stdoutText);
                    resolveSymlinkDirsAsync(adbProgram, location, std::move(entries), std::move(onFinished));
                });
                return;
            }
            if (!res.ok && res.stdoutText.empty()) {
                if (errLower.find("unauthorized") != std::string::npos) {
                    if (onFinished)
                        onFinished(std::unexpected(SError{EErrorCode::PermissionDenied, SMessage::key(EMessageKey::AdbErrorUnauthorized).toJsonString()}));
                    return;
                }
                if (errLower.find("not found") != std::string::npos || errLower.find("offline") != std::string::npos) {
                    if (onFinished)
                        onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorDeviceOffline).toJsonString())));
                    return;
                }
                const std::string err = trimCopy(res.stderrText);
                if (onFinished)
                    onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::AdbErrorListFailed).toJsonString() : err)));
                return;
            }
            auto entries = parseLsOutput(location, res.stdoutText);
            resolveSymlinkDirsAsync(adbProgram, location, std::move(entries), std::move(onFinished));
        });
    }

    void CAdbService::startPullToTemp(SAdbLocation location, std::move_only_function<void(TResult<std::filesystem::path>)> onFinished) {
        if (location.isRoot()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorRootOperation).toJsonString())));
            return;
        }
        const auto bin = which("adb");
        if (!bin) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString())));
            return;
        }

        const auto      cacheDir = cacheHome() / "loaf" / "adb-preview";
        std::error_code ec;
        std::filesystem::create_directories(cacheDir, ec);
        const std::string safeName = CMtpService::sanitizeFilename(location.title());
        const auto        dest     = cacheDir / CMtpService::findUniqueLocalName(cacheDir, safeName);

        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(bin->string());
        spec.args      = {QStringLiteral("-s"), QString::fromStdString(location.serial), QStringLiteral("pull"), QString::fromStdString(location.path),
                          QString::fromStdString(dest.string())};
        spec.timeoutMs = kAdbPullTempTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [dest, onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                std::error_code rmEc;
                std::filesystem::remove(dest, rmEc);
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::AdbErrorDownloadFailed).toJsonString() : err)));
                return;
            }
            onFinished(dest);
        });
    }

} // namespace loaf
