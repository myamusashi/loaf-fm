#include "ProcessUtil.hpp"

#include "qprocess.h"

#include <csignal>
#include <cstdlib>
#include <format>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace loaf {

    namespace {

        std::mutex                                                            gWhichMutex;
        std::unordered_map<std::string, std::optional<std::filesystem::path>> gWhichCache;

        std::string                                                           envOrEmpty(const char* name) {
            const char* val = std::getenv(name);
            return val ? std::string(val) : std::string();
        }

        void terminateProcess(QProcess& proc, bool newSession) {
            const qint64 pid = proc.processId();
            if (newSession && pid > 0)
                (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
            proc.kill();
            proc.waitForFinished(1000);
        }

    } // namespace

    bool isExecutable(const std::filesystem::path& path) {
        struct stat st{};
        if (::stat(path.c_str(), &st) != 0)
            return false;
        return S_ISREG(st.st_mode) && (st.st_mode & 0111) != 0;
    }

    std::optional<std::filesystem::path> which(std::string_view name) {
        if (name.empty())
            return std::nullopt;

        const std::string key(name);
        {
            std::scoped_lock lock(gWhichMutex);
            if (const auto it = gWhichCache.find(key); it != gWhichCache.end())
                return it->second;
        }

        std::vector<std::filesystem::path> dirs;
        const std::string                  pathEnv = envOrEmpty("PATH");
        std::size_t                        start   = 0;
        while (start <= pathEnv.size()) {
            const std::size_t colon = pathEnv.find(':', start);
            const std::string part  = (colon == std::string::npos) ? pathEnv.substr(start) : pathEnv.substr(start, colon - start);
            if (!part.empty())
                dirs.emplace_back(part);
            if (colon == std::string::npos)
                break;
            start = colon + 1;
        }

        const std::string home = envOrEmpty("HOME");
        const std::string user = envOrEmpty("USER");
        dirs.emplace_back("/run/current-system/sw/bin");
        dirs.emplace_back("/run/wrappers/bin");
        if (!user.empty())
            dirs.emplace_back(std::format("/etc/profiles/per-user/{}/bin", user));
        if (!home.empty())
            dirs.emplace_back(std::format("{}/.nix-profile/bin", home));
        dirs.emplace_back("/usr/local/bin");
        dirs.emplace_back("/usr/bin");
        dirs.emplace_back("/bin");

        std::optional<std::filesystem::path> found;
        for (const auto& dir : dirs) {
            const auto candidate = dir / key;
            if (isExecutable(candidate)) {
                found = candidate;
                break;
            }
        }

        {
            std::scoped_lock lock(gWhichMutex);
            gWhichCache.insert_or_assign(key, found);
        }
        return found;
    }

    std::optional<std::filesystem::path> whichAny(std::span<const std::string_view> names) {
        for (const auto name : names) {
            if (auto found = which(name); found.has_value())
                return found;
        }
        return std::nullopt;
    }

    bool spawnDetached(const QString& program, const QStringList& args, const QString& workingDir) {
        return QProcess::startDetached(program, args, workingDir);
    }

    SProcessOutput runCapture(const QString& program, const QStringList& args, std::optional<QByteArrayView> stdinData, int timeoutMs, bool cLocale) {
        QProcess proc;
        proc.setProgram(program);
        proc.setArguments(args);
        if (cLocale) {
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
            proc.setProcessEnvironment(env);
        }
        proc.start();
        if (!proc.waitForStarted(timeoutMs > 0 ? std::min(timeoutMs, 5000) : 5000))
            return {false, {}, proc.errorString().toStdString()};

        if (stdinData.has_value())
            proc.write(stdinData->data(), stdinData->size());
        proc.closeWriteChannel();

        if (!proc.waitForFinished(timeoutMs)) {
            proc.kill();
            proc.waitForFinished(1000);
            return {false, proc.readAllStandardOutput().toStdString(), "Command timed out"};
        }

        const bool ok = proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
        return {
            ok,
            proc.readAllStandardOutput().toStdString(),
            proc.readAllStandardError().toStdString(),
        };
    }

    SCancellableProcessResult runCaptureCancellable(const SCancellableProcessSpec& spec) {
        SCancellableProcessResult res;
        QProcess                  proc;
        proc.setProgram(spec.program);
        proc.setArguments(spec.args);
        if (!spec.workingDir.isEmpty())
            proc.setWorkingDirectory(spec.workingDir);
        if (spec.cLocale) {
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
            proc.setProcessEnvironment(env);
        }
        if (spec.discardStdout)
            proc.setStandardOutputFile(QProcess::nullDevice());
        if (spec.discardStderr)
            proc.setStandardErrorFile(QProcess::nullDevice());
        if (spec.newSession)
            proc.setChildProcessModifier([]() { ::setsid(); });

        proc.start();
        if (!proc.waitForStarted(spec.startTimeoutMs)) {
            res.stderrText = proc.errorString().toStdString();
            return res;
        }
        res.started = true;

        if (spec.stdinData.has_value())
            proc.write(spec.stdinData->data(), spec.stdinData->size());
        proc.closeWriteChannel();

        auto drain = [&]() {
            if (!spec.discardStdout) {
                const QByteArray outChunk = proc.readAllStandardOutput();
                if (!outChunk.isEmpty()) {
                    const std::string_view sv(outChunk.constData(), static_cast<std::size_t>(outChunk.size()));
                    if (spec.onStdoutChunk)
                        spec.onStdoutChunk(sv);
                    if (spec.maxStdoutBytes > 0 && res.stdoutText.size() + sv.size() > spec.maxStdoutBytes)
                        res.outputOverflow = true;
                    else
                        res.stdoutText.append(sv.data(), sv.size());
                }
            }
            if (!spec.discardStderr) {
                const QByteArray errChunk = proc.readAllStandardError();
                if (!errChunk.isEmpty()) {
                    const std::string_view sv(errChunk.constData(), static_cast<std::size_t>(errChunk.size()));
                    if (spec.onStderrChunk)
                        spec.onStderrChunk(sv);
                    if (spec.maxStderrBytes == 0) {
                        res.stderrText.append(sv.data(), sv.size());
                    } else if (res.stderrText.size() < spec.maxStderrBytes) {
                        const std::size_t take = std::min(sv.size(), spec.maxStderrBytes - res.stderrText.size());
                        res.stderrText.append(sv.data(), take);
                    }
                }
            }
        };

        const int pollMs = spec.pollIntervalMs > 0 ? spec.pollIntervalMs : 50;
        int       waited = 0;
        while (!proc.waitForFinished(pollMs)) {
            drain();
            if (res.outputOverflow) {
                terminateProcess(proc, spec.newSession);
                return res;
            }
            if (spec.isCancelled && spec.isCancelled()) {
                res.cancelled = true;
                terminateProcess(proc, spec.newSession);
                return res;
            }
            if (spec.timeoutMs > 0) {
                waited += pollMs;
                if (waited >= spec.timeoutMs) {
                    res.timedOut = true;
                    terminateProcess(proc, spec.newSession);
                    return res;
                }
            }
        }
        drain();

        if (res.outputOverflow)
            return res;

        res.exitCode = proc.exitCode();
        res.ok       = proc.exitStatus() == QProcess::NormalExit && res.exitCode == 0;
        return res;
    }

} // namespace loaf
