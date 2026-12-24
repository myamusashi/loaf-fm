#include "FileOps.hpp"

#include "../../core/AsyncProcess.hpp"
#include "../../core/CoreHelpers.hpp"
#include "../../core/Message.hpp"
#include "../../core/Util.hpp"
#include "../../fs/file/OperationRunner.hpp"
#include "../../utils/ScopedFd.hpp"
#include "../mtp/KmtpClient.hpp"

#include "qprocess.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <fcntl.h>
#include <filesystem>
#include <format>
#include <poll.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace loaf {
    namespace {

        constexpr int         kAdbShellOpTimeoutMs = 15000;
        constexpr std::size_t kProgressTailBytes   = 16;
        constexpr std::size_t kMaxPtyCaptureBytes  = 64 * 1024;

        struct SAdbRunResult {
            bool        ok        = false;
            bool        cancelled = false;
            std::string stdoutText;
            std::string stderrText;
        };

        std::string stripAnsiEscapes(std::string_view input) {
            std::string out;
            out.reserve(input.size());
            std::size_t i = 0;
            while (i < input.size()) {
                if (input[i] == '\x1b' && i + 1 < input.size() && input[i + 1] == '[') {
                    i += 2;
                    while (i < input.size() && (input[i] < '@' || input[i] > '~'))
                        ++i;
                    if (i < input.size())
                        ++i;
                    continue;
                }
                out.push_back(input[i]);
                ++i;
            }
            return out;
        }

        std::string extractPtyErrorText(std::string_view raw) {
            const std::string clean = stripAnsiEscapes(raw);
            std::string       result;
            std::size_t       pos = 0;
            while (pos < clean.size()) {
                std::size_t end = clean.find_first_of("\r\n", pos);
                if (end == std::string::npos)
                    end = clean.size();
                const std::string_view line = trimView(std::string_view(clean).substr(pos, end - pos));
                pos                         = (end == clean.size()) ? clean.size() : end + 1;
                if (line.empty())
                    continue;
                if (line.front() == '[' && CAdbService::parseTransferProgress(line).has_value())
                    continue;
                if (!result.empty())
                    result.push_back('\n');
                result.append(line.data(), line.size());
            }
            return result;
        }

        void feedProgressWindow(std::string& tail, std::string_view chunk, const std::function<void(double)>& onProgress) {
            if (!onProgress || chunk.empty())
                return;
            std::string window;
            window.reserve(tail.size() + chunk.size());
            window.append(tail);
            window.append(chunk);
            if (const auto pct = CAdbService::parseTransferProgress(window))
                onProgress(*pct);
            if (window.size() > kProgressTailBytes)
                tail.assign(window.data() + (window.size() - kProgressTailBytes), kProgressTailBytes);
            else
                tail = std::move(window);
        }

        class CScopedTempDir {
          public:
            explicit CScopedTempDir(std::filesystem::path dir) : mDir(std::move(dir)) {}
            ~CScopedTempDir() {
                if (!mDir.empty()) {
                    std::error_code ec;
                    std::filesystem::remove_all(mDir, ec);
                }
            }
            CScopedTempDir(const CScopedTempDir&)                                       = delete;
            CScopedTempDir&                            operator=(const CScopedTempDir&) = delete;

            [[nodiscard]] const std::filesystem::path& path() const {
                return mDir;
            }

          private:
            std::filesystem::path mDir;
        };

        SAdbRunResult runAdbPipeWithCancel(const QString& adbProgram, const QStringList& args, const std::shared_ptr<std::atomic<bool>>& cancelFlag,
                                           const std::function<void(double)>& onProgress = {}) {
            QProcess proc;
            proc.setProgram(adbProgram);
            proc.setArguments(args);
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
            proc.setProcessEnvironment(env);
            proc.setChildProcessModifier([]() { ::setsid(); });
            proc.start();

            if (!proc.waitForStarted(5000))
                return {false, false, {}, proc.errorString().toStdString()};

            std::string stdoutAll;
            std::string stderrAll;
            std::string outTail;
            std::string errTail;
            auto        drain = [&]() {
                const QByteArray outChunk = proc.readAllStandardOutput();
                if (!outChunk.isEmpty()) {
                    const std::string_view sv(outChunk.constData(), static_cast<std::size_t>(outChunk.size()));
                    stdoutAll.append(sv.data(), sv.size());
                    feedProgressWindow(outTail, sv, onProgress);
                }
                const QByteArray errChunk = proc.readAllStandardError();
                if (!errChunk.isEmpty()) {
                    const std::string_view sv(errChunk.constData(), static_cast<std::size_t>(errChunk.size()));
                    stderrAll.append(sv.data(), sv.size());
                    feedProgressWindow(errTail, sv, onProgress);
                }
            };

            while (proc.state() != QProcess::NotRunning) {
                if ((cancelFlag && cancelFlag->load(std::memory_order_relaxed)) || workerStopRequested()) {
                    const qint64 pid = proc.processId();
                    if (pid > 0)
                        (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
                    proc.kill();
                    proc.waitForFinished(1000);
                    drain();
                    return {false, true, stdoutAll, "Cancelled"};
                }
                (void)proc.waitForReadyRead(100);
                drain();
            }
            drain();

            const bool ok = proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
            return {ok, false, stdoutAll, stderrAll};
        }

        // adb's LinePrinter suppresses live `[NN%]` progress updates unless attached to a smart TTY.
        SAdbRunResult runAdbPtyWithCancel(const QString& adbProgram, const QStringList& args, const std::shared_ptr<std::atomic<bool>>& cancelFlag,
                                          const std::function<void(double)>& onProgress) {
            struct winsize ws{};
            ws.ws_col     = 240;
            ws.ws_row     = 24;
            int masterRaw = -1;
            int slaveRaw  = -1;
            if (::openpty(&masterRaw, &slaveRaw, nullptr, nullptr, &ws) != 0)
                return runAdbPipeWithCancel(adbProgram, args, cancelFlag, onProgress);

            CScopedFd masterFd(masterRaw);
            CScopedFd slaveFd(slaveRaw);
            (void)::fcntl(masterFd.get(), F_SETFD, FD_CLOEXEC);
            (void)::fcntl(slaveFd.get(), F_SETFD, FD_CLOEXEC);
            if (const int flags = ::fcntl(masterFd.get(), F_GETFL, 0); flags >= 0)
                (void)::fcntl(masterFd.get(), F_SETFL, flags | O_NONBLOCK);

            struct termios tio{};
            if (::tcgetattr(slaveFd.get(), &tio) == 0) {
                tio.c_lflag &= ~static_cast<tcflag_t>(ECHO);
                tio.c_oflag &= ~static_cast<tcflag_t>(ONLCR);
                (void)::tcsetattr(slaveFd.get(), TCSANOW, &tio);
            }

            QProcess proc;
            proc.setProgram(adbProgram);
            proc.setArguments(args);
            proc.setStandardInputFile(QProcess::nullDevice());
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
            env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
            proc.setProcessEnvironment(env);
            const int slaveNum = slaveFd.get();
            proc.setChildProcessModifier([slaveNum]() {
                ::setsid();
                (void)::ioctl(slaveNum, TIOCSCTTY, 0);
                (void)::dup2(slaveNum, STDOUT_FILENO);
                (void)::dup2(slaveNum, STDERR_FILENO);
            });
            proc.start();

            if (!proc.waitForStarted(5000))
                return {false, false, {}, proc.errorString().toStdString()};

            slaveFd.reset();

            std::string outputAll;
            std::string tail;
            bool        ptyEof = false;
            auto        drain  = [&]() {
                std::array<char, 4096> buf{};
                for (;;) {
                    const ssize_t n = ::read(masterFd.get(), buf.data(), buf.size());
                    if (n > 0) {
                        const std::string_view sv(buf.data(), static_cast<std::size_t>(n));
                        if (outputAll.size() + sv.size() > kMaxPtyCaptureBytes) {
                            const std::size_t drop = std::min(outputAll.size(), outputAll.size() + sv.size() - kMaxPtyCaptureBytes);
                            outputAll.erase(0, drop);
                        }
                        outputAll.append(sv.data(), sv.size());
                        feedProgressWindow(tail, sv, onProgress);
                        continue;
                    }
                    if (n == 0) {
                        ptyEof = true;
                        break;
                    }
                    if (errno == EINTR)
                        continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;
                    ptyEof = true;
                    break;
                }
            };

            while (!ptyEof && proc.state() != QProcess::NotRunning) {
                if ((cancelFlag && cancelFlag->load(std::memory_order_relaxed)) || workerStopRequested()) {
                    const qint64 pid = proc.processId();
                    if (pid > 0)
                        (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
                    proc.kill();
                    proc.waitForFinished(1000);
                    drain();
                    return {false, true, {}, "Cancelled"};
                }
                struct pollfd pfd{};
                pfd.fd     = masterFd.get();
                pfd.events = POLLIN;
                (void)::poll(&pfd, 1, 100);
                drain();
                (void)proc.waitForFinished(0);
            }
            if (proc.state() != QProcess::NotRunning)
                (void)proc.waitForFinished(2000);
            drain();

            const bool ok = proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
            return {ok, false, {}, ok ? std::string{} : extractPtyErrorText(outputAll)};
        }

        SAdbRunResult runAdbWithCancel(const QString& adbProgram, const QStringList& args, const std::shared_ptr<std::atomic<bool>>& cancelFlag,
                                       const std::function<void(double)>& onProgress = {}) {
            if (onProgress)
                return runAdbPtyWithCancel(adbProgram, args, cancelFlag, onProgress);
            return runAdbPipeWithCancel(adbProgram, args, cancelFlag, {});
        }

        bool remotePathExists(const QString& adbProgram, const SAdbLocation& loc) {
            const auto quoted = CAdbService::shellQuote(loc.path);
            if (!quoted)
                return false;
            const auto res = runCapture(
                adbProgram, {QStringLiteral("-s"), QString::fromStdString(loc.serial), QStringLiteral("shell"), QString::fromStdString(std::format("test -e {}", *quoted))},
                std::nullopt, 4000, true);
            return res.ok;
        }

        SAdbLocation uniqueRemoteChild(const QString& adbProgram, const SAdbLocation& destDir, std::string_view originalName) {
            auto candidate = destDir.child(originalName);
            if (!candidate || !remotePathExists(adbProgram, *candidate))
                return candidate ? *candidate : destDir;
            const auto [stem, ext] = CMtpService::splitName(originalName);
            for (std::uint64_t n = 1; n < 10000; ++n) {
                const std::string nextName = ext.empty() ? std::format("{} ({})", stem, n) : std::format("{} ({}).{}", stem, n, ext);
                const auto        nextLoc  = destDir.child(nextName);
                if (nextLoc && !remotePathExists(adbProgram, *nextLoc))
                    return *nextLoc;
            }
            return *candidate;
        }

        bool removeRemotePath(const QString& adbProgram, const SAdbLocation& loc, const std::shared_ptr<std::atomic<bool>>& cancelFlag) {
            if (loc.isRoot())
                return false;
            const auto quoted = CAdbService::shellQuote(loc.path);
            if (!quoted)
                return false;
            const auto res = runAdbWithCancel(
                adbProgram, {QStringLiteral("-s"), QString::fromStdString(loc.serial), QStringLiteral("shell"), QString::fromStdString(std::format("rm -rf -- {}", *quoted))},
                cancelFlag);
            return res.ok;
        }

    } // namespace

    void CAdbFileOps::startTransfer(std::vector<std::string> sources, std::string destDir, std::string mode, std::string resolution, std::shared_ptr<std::atomic<bool>> cancelFlag,
                                    std::function<void(double, QString)> onProgress, std::move_only_function<void(SAdbTransferOutcome)> onFinished) {
        runBulk([sources = std::move(sources), destDir = std::move(destDir), mode = std::move(mode), resolution = std::move(resolution), cancelFlag = std::move(cancelFlag),
                 onProgress = std::move(onProgress), onFinished = std::move(onFinished)]() mutable {
            SAdbTransferOutcome outcome;
            const auto          bin = which("adb");
            if (!bin) {
                outcome.error = SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString();
                if (onFinished)
                    onFinished(std::move(outcome));
                return;
            }
            if (mode == "link") {
                outcome.error = SMessage::key(EMessageKey::MtpErrorNoLinks).toJsonString();
                if (onFinished)
                    onFinished(std::move(outcome));
                return;
            }

            const QString     adbProgram          = QString::fromStdString(bin->string());
            const bool        isMove              = (mode == "move");
            const auto        destAdb             = SAdbLocation::parse(destDir);
            const std::size_t totalCount          = sources.size();
            int               lastReportedPercent = -1;

            for (std::size_t idx = 0; idx < totalCount; ++idx) {
                if ((cancelFlag && cancelFlag->load(std::memory_order_relaxed)) || workerStopRequested()) {
                    outcome.cancelled = true;
                    break;
                }
                const std::string& src    = sources[idx];
                const auto         srcAdb = SAdbLocation::parse(src);
                const auto         report = [&](double itemPct) {
                    if (!onProgress || totalCount == 0)
                        return;
                    const double clampedItem = std::clamp(itemPct, 0.0, 1.0);
                    const double overall     = std::clamp((static_cast<double>(idx) + clampedItem) / static_cast<double>(totalCount), 0.0, 1.0);
                    const int    pctInt      = static_cast<int>(std::lround(overall * 100.0));
                    if (pctInt == lastReportedPercent)
                        return;
                    lastReportedPercent = pctInt;
                    onProgress(overall, {});
                };

                if (destAdb && !srcAdb) {
                    // Local -> ADB push
                    const std::filesystem::path localSrc(src);
                    const std::string           baseName = localSrc.filename().string();
                    auto                        target   = destAdb->child(baseName);
                    if (!target) {
                        outcome.error = SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString();
                        break;
                    }
                    if (remotePathExists(adbProgram, *target)) {
                        if (resolution == "skip") {
                            ++outcome.skipped;
                            continue;
                        }
                        if (resolution == "rename") {
                            target = uniqueRemoteChild(adbProgram, *destAdb, baseName);
                        } else if (resolution == "replace") {
                            (void)removeRemotePath(adbProgram, *target, cancelFlag);
                        }
                    }
                    const auto res = runAdbWithCancel(
                        adbProgram,
                        {QStringLiteral("-s"), QString::fromStdString(target->serial), QStringLiteral("push"), QString::fromStdString(src), QString::fromStdString(target->path)},
                        cancelFlag, report);
                    if (res.cancelled) {
                        outcome.cancelled = true;
                        break;
                    }
                    if (!res.ok) {
                        const std::string err = trimCopy(res.stderrText);
                        outcome.error         = err.empty() ? SMessage::key(EMessageKey::AdbErrorTransferFailed).toJsonString() : err;
                        break;
                    }
                    if (isMove)
                        (void)CFileOperationRunner::removeTree(localSrc);
                    outcome.created.push_back(target->url());
                } else if (!destAdb && srcAdb) {
                    // ADB -> Local pull
                    if (srcAdb->isRoot()) {
                        outcome.error = SMessage::key(EMessageKey::AdbErrorRootOperation).toJsonString();
                        break;
                    }
                    const std::filesystem::path localDestDir(destDir);
                    const std::string           baseName = srcAdb->title();
                    std::filesystem::path       target   = localDestDir / baseName;
                    std::error_code             ec;
                    const bool                  exists = std::filesystem::exists(target, ec) || std::filesystem::is_symlink(target, ec);
                    if (exists) {
                        if (resolution == "skip") {
                            ++outcome.skipped;
                            continue;
                        }
                        if (resolution == "rename")
                            target = CFileOperationRunner::uniqueName(localDestDir, baseName);
                        else if (resolution == "replace")
                            (void)CFileOperationRunner::removeTree(target);
                    }
                    const auto res = runAdbWithCancel(adbProgram,
                                                      {QStringLiteral("-s"), QString::fromStdString(srcAdb->serial), QStringLiteral("pull"), QStringLiteral("-a"),
                                                       QString::fromStdString(srcAdb->path), QString::fromStdString(target.string())},
                                                      cancelFlag, report);
                    if (res.cancelled) {
                        outcome.cancelled = true;
                        break;
                    }
                    if (!res.ok) {
                        const std::string err = trimCopy(res.stderrText);
                        outcome.error         = err.empty() ? SMessage::key(EMessageKey::AdbErrorTransferFailed).toJsonString() : err;
                        break;
                    }
                    if (isMove)
                        (void)removeRemotePath(adbProgram, *srcAdb, cancelFlag);
                    outcome.created.push_back(target.string());
                } else if (destAdb && srcAdb) {
                    // ADB -> ADB
                    if (srcAdb->isRoot()) {
                        outcome.error = SMessage::key(EMessageKey::AdbErrorRootOperation).toJsonString();
                        break;
                    }
                    const std::string baseName = srcAdb->title();
                    auto              target   = destAdb->child(baseName);
                    if (!target) {
                        outcome.error = SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString();
                        break;
                    }
                    if (remotePathExists(adbProgram, *target)) {
                        if (resolution == "skip") {
                            ++outcome.skipped;
                            continue;
                        }
                        if (resolution == "rename" || *target == *srcAdb)
                            target = uniqueRemoteChild(adbProgram, *destAdb, baseName);
                        else if (resolution == "replace")
                            (void)removeRemotePath(adbProgram, *target, cancelFlag);
                    }
                    if (srcAdb->serial == destAdb->serial) {
                        const auto qSrc = CAdbService::shellQuote(srcAdb->path);
                        const auto qDst = CAdbService::shellQuote(target->path);
                        if (!qSrc || !qDst) {
                            outcome.error = SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString();
                            break;
                        }
                        const std::string cmd = isMove ? std::format("mv -- {} {}", *qSrc, *qDst) : std::format("cp -r -- {} {}", *qSrc, *qDst);
                        const auto        res = runAdbWithCancel(
                            adbProgram, {QStringLiteral("-s"), QString::fromStdString(srcAdb->serial), QStringLiteral("shell"), QString::fromStdString(cmd)}, cancelFlag);
                        if (res.cancelled) {
                            outcome.cancelled = true;
                            break;
                        }
                        if (!res.ok) {
                            const std::string err = trimCopy(res.stderrText);
                            outcome.error         = err.empty() ? SMessage::key(EMessageKey::AdbErrorTransferFailed).toJsonString() : err;
                            break;
                        }
                        outcome.created.push_back(target->url());
                    } else {
                        // Cross-device ADB transfer via scoped staging directory.
                        const auto      stageBase = cacheHome() / "loaf" / std::format("adb-stage-{}-{}", ::getpid(), idx);
                        std::error_code ec;
                        std::filesystem::create_directories(stageBase, ec);
                        CScopedTempDir stageGuard(stageBase);
                        const auto     staged = stageGuard.path() / CMtpService::sanitizeFilename(baseName);
                        const auto     pull   = runAdbWithCancel(adbProgram,
                                                                 {QStringLiteral("-s"), QString::fromStdString(srcAdb->serial), QStringLiteral("pull"), QStringLiteral("-a"),
                                                                  QString::fromStdString(srcAdb->path), QString::fromStdString(staged.string())},
                                                                 cancelFlag, [&](double p) { report(p * 0.5); });
                        if (pull.cancelled) {
                            outcome.cancelled = true;
                            break;
                        }
                        if (!pull.ok) {
                            outcome.error = SMessage::key(EMessageKey::AdbErrorTransferFailed).toJsonString();
                            break;
                        }
                        const auto push = runAdbWithCancel(adbProgram,
                                                           {QStringLiteral("-s"), QString::fromStdString(target->serial), QStringLiteral("push"),
                                                            QString::fromStdString(staged.string()), QString::fromStdString(target->path)},
                                                           cancelFlag, [&](double p) { report(0.5 + p * 0.5); });
                        if (push.cancelled) {
                            outcome.cancelled = true;
                            break;
                        }
                        if (!push.ok) {
                            outcome.error = SMessage::key(EMessageKey::AdbErrorTransferFailed).toJsonString();
                            break;
                        }
                        if (isMove)
                            (void)removeRemotePath(adbProgram, *srcAdb, cancelFlag);
                        outcome.created.push_back(target->url());
                    }
                }
                report(1.0);
            }

            outcome.ok = outcome.error.empty() && !outcome.cancelled;
            if (onFinished)
                onFinished(std::move(outcome));
        });
    }

    void CAdbFileOps::startDelete(std::vector<std::string> paths, std::shared_ptr<std::atomic<bool>> cancelFlag, std::move_only_function<void(TResult<void>)> onFinished) {
        runBulk([paths = std::move(paths), cancelFlag = std::move(cancelFlag), onFinished = std::move(onFinished)]() mutable {
            const auto bin = which("adb");
            if (!bin) {
                if (onFinished)
                    onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString())));
                return;
            }
            const QString adbProgram = QString::fromStdString(bin->string());
            for (const std::string& raw : paths) {
                if ((cancelFlag && cancelFlag->load(std::memory_order_relaxed)) || workerStopRequested())
                    break;
                const auto loc = SAdbLocation::parse(raw);
                if (!loc || loc->isRoot()) {
                    if (onFinished)
                        onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorRootOperation).toJsonString())));
                    return;
                }
                if (!removeRemotePath(adbProgram, *loc, cancelFlag)) {
                    if (onFinished)
                        onFinished(std::unexpected(SError::io(SMessage::key(EMessageKey::AdbErrorDeleteFailed).text(loc->title()).toJsonString())));
                    return;
                }
            }
            if (onFinished)
                onFinished({});
        });
    }

    void CAdbFileOps::startCreateFolder(SAdbLocation parentLoc, std::string name, std::move_only_function<void(TResult<std::string>)> onFinished) {
        const auto valid = validateName(name);
        if (!valid.has_value()) {
            if (onFinished)
                onFinished(std::unexpected(valid.error()));
            return;
        }
        const auto target = parentLoc.child(*valid);
        if (!target) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString())));
            return;
        }
        const auto bin    = which("adb");
        const auto quoted = CAdbService::shellQuote(target->path);
        if (!bin || !quoted) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString())));
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(bin->string());
        spec.args      = {QStringLiteral("-s"), QString::fromStdString(target->serial), QStringLiteral("shell"),
                          QString::fromStdString(std::format("test ! -e {} && mkdir -- {}", *quoted, *quoted))};
        spec.timeoutMs = kAdbShellOpTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [url = target->url(), onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::AdbErrorMkdirFailed).toJsonString() : err)));
                return;
            }
            onFinished(std::move(url));
        });
    }

    void CAdbFileOps::startCreateFile(SAdbLocation parentLoc, std::string name, std::move_only_function<void(TResult<std::string>)> onFinished) {
        const auto valid = validateName(name);
        if (!valid.has_value()) {
            if (onFinished)
                onFinished(std::unexpected(valid.error()));
            return;
        }
        const auto target = parentLoc.child(*valid);
        if (!target) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString())));
            return;
        }
        const auto bin    = which("adb");
        const auto quoted = CAdbService::shellQuote(target->path);
        if (!bin || !quoted) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString())));
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(bin->string());
        spec.args      = {QStringLiteral("-s"), QString::fromStdString(target->serial), QStringLiteral("shell"),
                          QString::fromStdString(std::format("test ! -e {} && : > {}", *quoted, *quoted))};
        spec.timeoutMs = kAdbShellOpTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [url = target->url(), onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::AdbErrorMkdirFailed).toJsonString() : err)));
                return;
            }
            onFinished(std::move(url));
        });
    }

    void CAdbFileOps::startRename(SAdbLocation fromLoc, std::string newName, std::move_only_function<void(TResult<std::string>)> onFinished) {
        if (fromLoc.isRoot()) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorRootOperation).toJsonString())));
            return;
        }
        const auto valid = validateName(newName);
        if (!valid.has_value()) {
            if (onFinished)
                onFinished(std::unexpected(valid.error()));
            return;
        }
        const auto parent = fromLoc.parent();
        const auto toLoc  = parent ? parent->child(*valid) : std::nullopt;
        if (!toLoc) {
            if (onFinished)
                onFinished(std::unexpected(SError::invalidArgument(SMessage::key(EMessageKey::AdbErrorInvalidUrl).toJsonString())));
            return;
        }
        if (*toLoc == fromLoc) {
            if (onFinished)
                onFinished(toLoc->url());
            return;
        }
        const auto bin   = which("adb");
        const auto qFrom = CAdbService::shellQuote(fromLoc.path);
        const auto qTo   = CAdbService::shellQuote(toLoc->path);
        if (!bin || !qFrom || !qTo) {
            if (onFinished)
                onFinished(std::unexpected(SError::notFound(SMessage::key(EMessageKey::AdbErrorMissingTool).toJsonString())));
            return;
        }
        SAsyncProcessSpec spec;
        spec.program   = QString::fromStdString(bin->string());
        spec.args      = {QStringLiteral("-s"), QString::fromStdString(fromLoc.serial), QStringLiteral("shell"),
                          QString::fromStdString(std::format("test ! -e {} && mv -- {} {}", *qTo, *qFrom, *qTo))};
        spec.timeoutMs = kAdbShellOpTimeoutMs;
        spec.cLocale   = true;
        CAsyncProcess::start(std::move(spec), [url = toLoc->url(), onFinished = std::move(onFinished)](SAsyncProcessResult res) mutable {
            if (!onFinished)
                return;
            if (!res.ok) {
                const std::string err = trimCopy(res.stderrText);
                onFinished(std::unexpected(SError::io(err.empty() ? SMessage::key(EMessageKey::AdbErrorRenameFailed).toJsonString() : err)));
                return;
            }
            onFinished(std::move(url));
        });
    }

} // namespace loaf
