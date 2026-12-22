#include "Service.hpp"

#include "../../core/AsyncProcess.hpp"
#include "../../core/Message.hpp"
#include "../../core/Util.hpp"
#include "../../fs/file/Classifier.hpp"
#include "../mtp/KmtpClient.hpp"

#include "qstring.h"

#include <charconv>
#include <format>
#include <memory>

namespace loaf {
    namespace {

        constexpr int                kAdbListDevicesTimeoutMs = 3000;
        constexpr int                kAdbDfTimeoutMs          = 2000;
        constexpr int                kAdbLsTimeoutMs          = 10000;
        constexpr int                kAdbPullTempTimeoutMs    = 60000;

        std::optional<std::uint64_t> parseU64(std::string_view sv) {
            if (sv.empty())
                return std::nullopt;
            std::uint64_t val    = 0;
            const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
            if (ec != std::errc{} || ptr != sv.data() + sv.size())
                return std::nullopt;
            return val;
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
                            trimView((nl == std::string::npos) ? std::string_view(res.stdoutText).substr(pos) : std::string_view(res.stdoutText).substr(pos, nl - pos));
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

    bool CAdbService::isAvailable() {
        return which("adb").has_value();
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
