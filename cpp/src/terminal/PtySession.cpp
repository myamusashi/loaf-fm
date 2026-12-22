#include "PtySession.hpp"

#include "qcoreapplication.h"
#include "qdir.h"
#include "qfileinfo.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <pty.h>
#include <pwd.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace loaf::terminal {

    namespace {

        constexpr size_t kMaxWriteQueueBytes = 4u * 1024u * 1024u;
        constexpr size_t kReadChunkBytes     = 16u * 1024u;

        enum class EShellKind {
            Other = 0,
            Bash,
            Zsh,
            Fish,
            Nu,
        };

        [[nodiscard]] EShellKind detectShellKind(const QString& shellPath) {
            const QString base = QFileInfo(shellPath).fileName().toLower();
            if (base == QLatin1StringView("bash"))
                return EShellKind::Bash;
            if (base == QLatin1StringView("zsh"))
                return EShellKind::Zsh;
            if (base == QLatin1StringView("fish"))
                return EShellKind::Fish;
            if (base == QLatin1StringView("nu") || base == QLatin1StringView("nushell"))
                return EShellKind::Nu;
            return EShellKind::Other;
        }

        [[nodiscard]] bool isNixStdenvBashOverride(const QString& shellPath) {
            return shellPath.startsWith(QLatin1StringView("/nix/store/")) &&
                (shellPath.endsWith(QLatin1StringView("/bin/bash")) || shellPath.endsWith(QLatin1StringView("/bin/sh")));
        }

        void setEnvEntry(std::vector<std::string>& env, std::string_view key, std::string_view value) {
            const std::string prefix = std::string(key) + "=";
            for (auto& entry : env) {
                if (entry.rfind(prefix, 0) == 0) {
                    entry = prefix + std::string(value);
                    return;
                }
            }
            env.push_back(prefix + std::string(value));
        }

        [[nodiscard]] std::string getEnvEntry(const std::vector<std::string>& env, std::string_view key) {
            const std::string prefix = std::string(key) + "=";
            for (const auto& entry : env) {
                if (entry.rfind(prefix, 0) == 0)
                    return entry.substr(prefix.size());
            }
            return {};
        }

        void buildChildLaunchConfig(const QString& shellPath, bool enableIntegration, std::vector<std::string>& argv, std::vector<std::string>& env) {
            if (environ) {
                for (char** p = environ; *p; ++p)
                    env.emplace_back(*p);
            }

            setEnvEntry(env, "TERM", "xterm-256color");
            setEnvEntry(env, "COLORTERM", "truecolor");
            setEnvEntry(env, "TERM_PROGRAM", "loaf");
            setEnvEntry(env, "TERM_PROGRAM_VERSION", LOAF_VERSION);
            setEnvEntry(env, "LOAF_TERMINAL", "1");

            const std::string shellStd = shellPath.toStdString();
            argv.push_back(shellStd);

            if (!enableIntegration)
                return;

            const EShellKind kind = detectShellKind(shellPath);
            if (kind == EShellKind::Nu) {
                // Nushell has built-in OSC 7 and OSC 133 support; force-enable after user config without editing dotfiles.
                argv.push_back("-e");
                argv.push_back("$env.config.shell_integration.osc7 = true; $env.config.shell_integration.osc133 = true");
                return;
            }

            const QString integRoot = CPtySession::shellIntegrationDir();
            if (integRoot.isEmpty())
                return;

            switch (kind) {
                case EShellKind::Bash: {
                    const QString script = integRoot + QStringLiteral("/bash/loaf.bash");
                    if (QFileInfo::exists(script)) {
                        const std::string origEnv = getEnvEntry(env, "ENV");
                        if (!origEnv.empty())
                            setEnvEntry(env, "LOAF_ORIG_ENV", origEnv);
                        setEnvEntry(env, "ENV", script.toStdString());
                        argv.push_back("--posix");
                    }
                    break;
                }
                case EShellKind::Zsh: {
                    const QString zshDir = integRoot + QStringLiteral("/zsh");
                    if (QFileInfo::exists(zshDir + QStringLiteral("/.zshrc"))) {
                        const std::string origZdot = getEnvEntry(env, "ZDOTDIR");
                        if (!origZdot.empty())
                            setEnvEntry(env, "LOAF_ORIG_ZDOTDIR", origZdot);
                        setEnvEntry(env, "ZDOTDIR", zshDir.toStdString());
                    }
                    break;
                }
                case EShellKind::Fish: {
                    const QString fishDir = integRoot + QStringLiteral("/fish");
                    if (QFileInfo::exists(fishDir + QStringLiteral("/vendor_conf.d/loaf.fish"))) {
                        const std::string curXdg = getEnvEntry(env, "XDG_DATA_DIRS");
                        const std::string base   = curXdg.empty() ? "/usr/local/share:/usr/share" : curXdg;
                        setEnvEntry(env, "LOAF_FISH_INJECT_DIR", fishDir.toStdString());
                        setEnvEntry(env, "XDG_DATA_DIRS", fishDir.toStdString() + ":" + base);
                    }
                    break;
                }
                case EShellKind::Nu:
                case EShellKind::Other: break;
            }
        }

        void resetChildSignals() noexcept {
            const std::array<int, 7> sigs = {SIGPIPE, SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGCHLD};
            for (int sig : sigs)
                ::signal(sig, SIG_DFL);
        }

    } // namespace

    CPtySession::CPtySession(QObject* parent) : QObject(parent) {}

    CPtySession::~CPtySession() {
        stop();
    }

    EShellSyntax CPtySession::shellSyntax() const noexcept {
        return detectShellKind(mShellProgram) == EShellKind::Nu ? EShellSyntax::Nushell : EShellSyntax::Posix;
    }

    QString CPtySession::resolveDefaultShell(const QString& envShell, const QString& passwdShell) {
        const bool envExec    = !envShell.isEmpty() && QFileInfo(envShell).isExecutable();
        const bool passwdExec = !passwdShell.isEmpty() && QFileInfo(passwdShell).isExecutable();

        // nix develop / direnv shells overwrite $SHELL with a bare /nix/store/...-bash; prefer the user's real login shell in that case.
        if (envExec && (!isNixStdenvBashOverride(envShell) || envShell == passwdShell || !passwdExec))
            return envShell;
        if (passwdExec)
            return passwdShell;
        if (envExec)
            return envShell;
        return QStringLiteral("/bin/sh");
    }

    QString CPtySession::resolveDefaultShell() {
        QString envShell;
        if (const char* raw = std::getenv("SHELL"); raw && raw[0] != '\0')
            envShell = QString::fromLocal8Bit(raw);

        QString passwdShell;
        if (const passwd* pw = ::getpwuid(::getuid()); pw && pw->pw_shell && pw->pw_shell[0] != '\0')
            passwdShell = QString::fromLocal8Bit(pw->pw_shell);

        return resolveDefaultShell(envShell, passwdShell);
    }

    QString CPtySession::shellIntegrationDir() {
        const std::array<QString, 3> candidates = {
            QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../share/loaf/shell-integration")),
            QStringLiteral(LOAF_SHELL_INTEGRATION_INSTALL_DIR),
            QStringLiteral(LOAF_SOURCE_DIR "/assets/shell-integration"),
        };
        for (const auto& dir : candidates) {
            if (!dir.isEmpty() && QFileInfo(dir).isDir())
                return dir;
        }
        return {};
    }

    bool CPtySession::start(const QString& initialDir, uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx, const QString& shellOverride,
                            bool enableShellIntegration) {
        stop();

        QString shell = shellOverride.trimmed();
        if (shell.isEmpty() || !QFileInfo(shell).isExecutable())
            shell = resolveDefaultShell();
        mShellProgram = shell;

        QString cwd = initialDir;
        if (cwd.isEmpty() || !QFileInfo(cwd).isDir())
            cwd = QDir::homePath();
        if (cwd.isEmpty() || !QFileInfo(cwd).isDir())
            cwd = QStringLiteral("/");

        struct winsize ws{};
        ws.ws_col    = std::max<uint16_t>(cols, 1);
        ws.ws_row    = std::max<uint16_t>(rows, 1);
        ws.ws_xpixel = static_cast<unsigned short>(std::min<uint32_t>(widthPx, 65535u));
        ws.ws_ypixel = static_cast<unsigned short>(std::min<uint32_t>(heightPx, 65535u));

        int masterRaw = -1;
        int slaveRaw  = -1;
        if (::openpty(&masterRaw, &slaveRaw, nullptr, nullptr, &ws) != 0)
            return false;

        CScopedFd masterFd(masterRaw);
        CScopedFd slaveFd(slaveRaw);

        const int masterFlags = ::fcntl(masterFd.get(), F_GETFL, 0);
        if (masterFlags >= 0)
            ::fcntl(masterFd.get(), F_SETFL, masterFlags | O_NONBLOCK);
        ::fcntl(masterFd.get(), F_SETFD, FD_CLOEXEC);
        ::fcntl(slaveFd.get(), F_SETFD, FD_CLOEXEC);

        std::vector<std::string> argvStorage;
        std::vector<std::string> envStorage;
        buildChildLaunchConfig(shell, enableShellIntegration, argvStorage, envStorage);

        std::vector<char*> argvPtrs;
        argvPtrs.reserve(argvStorage.size() + 1);
        for (auto& arg : argvStorage)
            argvPtrs.push_back(arg.data());
        argvPtrs.push_back(nullptr);

        std::vector<char*> envPtrs;
        envPtrs.reserve(envStorage.size() + 1);
        for (auto& e : envStorage)
            envPtrs.push_back(e.data());
        envPtrs.push_back(nullptr);

        const std::string cwdStd   = cwd.toStdString();
        const std::string shellStd = shell.toStdString();

        const pid_t       pid = ::fork();
        if (pid < 0)
            return false;

        if (pid == 0) {
            masterFd.reset();
            ::setsid();
            ::ioctl(slaveFd.get(), TIOCSCTTY, 0);
            ::dup2(slaveFd.get(), STDIN_FILENO);
            ::dup2(slaveFd.get(), STDOUT_FILENO);
            ::dup2(slaveFd.get(), STDERR_FILENO);
            if (slaveFd.get() > STDERR_FILENO)
                slaveFd.reset();
            resetChildSignals();
            if (::chdir(cwdStd.c_str()) != 0) {
                if (::chdir("/") != 0)
                    ::_exit(126);
            }
            ::execve(shellStd.c_str(), argvPtrs.data(), envPtrs.data());
            ::_exit(127);
        }

        slaveFd.reset();
        mMasterFd = std::move(masterFd);
        mChildPid = pid;

        mReadNotifier  = new QSocketNotifier(mMasterFd.get(), QSocketNotifier::Read, this);
        mWriteNotifier = new QSocketNotifier(mMasterFd.get(), QSocketNotifier::Write, this);
        mWriteNotifier->setEnabled(false);

        connect(mReadNotifier, &QSocketNotifier::activated, this, &CPtySession::onReadReady);
        connect(mWriteNotifier, &QSocketNotifier::activated, this, &CPtySession::onWriteReady);
        return true;
    }

    void CPtySession::stop() {
        if (mReadNotifier) {
            mReadNotifier->setEnabled(false);
            mReadNotifier->deleteLater();
            mReadNotifier = nullptr;
        }
        if (mWriteNotifier) {
            mWriteNotifier->setEnabled(false);
            mWriteNotifier->deleteLater();
            mWriteNotifier = nullptr;
        }
        mWriteQueue.clear();
        mQueuedBytes = 0;

        mMasterFd.reset();

        if (mChildPid > 0) {
            const pid_t pid = mChildPid;
            mChildPid       = -1;

            int status = 0;
            if (::waitpid(pid, &status, WNOHANG) == 0) {
                ::kill(-pid, SIGHUP);
                bool reaped = false;
                for (int i = 0; i < 20; ++i) {
                    if (::waitpid(pid, &status, WNOHANG) != 0) {
                        reaped = true;
                        break;
                    }
                    ::usleep(5000);
                }
                if (!reaped) {
                    ::kill(-pid, SIGTERM);
                    for (int i = 0; i < 20; ++i) {
                        if (::waitpid(pid, &status, WNOHANG) != 0) {
                            reaped = true;
                            break;
                        }
                        ::usleep(5000);
                    }
                }
                if (!reaped) {
                    ::kill(-pid, SIGKILL);
                    ::waitpid(pid, &status, 0);
                }
            }
        }
    }

    void CPtySession::write(const QByteArray& data) {
        if (!isRunning() || data.isEmpty())
            return;
        if (mQueuedBytes + static_cast<size_t>(data.size()) > kMaxWriteQueueBytes)
            return;
        mWriteQueue.push_back(data);
        mQueuedBytes += static_cast<size_t>(data.size());
        flushWriteQueue();
    }

    void CPtySession::resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx) {
        if (!mMasterFd.isValid())
            return;
        struct winsize ws{};
        ws.ws_col    = std::max<uint16_t>(cols, 1);
        ws.ws_row    = std::max<uint16_t>(rows, 1);
        ws.ws_xpixel = static_cast<unsigned short>(std::min<uint32_t>(widthPx, 65535u));
        ws.ws_ypixel = static_cast<unsigned short>(std::min<uint32_t>(heightPx, 65535u));
        ::ioctl(mMasterFd.get(), TIOCSWINSZ, &ws);
    }

    bool CPtySession::isShellIdleForeground() const noexcept {
        if (!mMasterFd.isValid() || mChildPid <= 0)
            return false;
        const pid_t fg = ::tcgetpgrp(mMasterFd.get());
        return fg > 0 && fg == mChildPid;
    }

    void CPtySession::onReadReady() {
        if (!mMasterFd.isValid())
            return;

        std::array<char, kReadChunkBytes> buf{};
        QByteArray                        batch;
        for (int iter = 0; iter < 16; ++iter) {
            const ssize_t n = ::read(mMasterFd.get(), buf.data(), buf.size());
            if (n > 0) {
                batch.append(buf.data(), static_cast<qsizetype>(n));
                continue;
            }
            if (n == 0) {
                if (!batch.isEmpty())
                    Q_EMIT dataReceived(batch);
                handleEof();
                return;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            if (errno == EINTR)
                continue;
            if (!batch.isEmpty())
                Q_EMIT dataReceived(batch);
            handleEof();
            return;
        }

        if (!batch.isEmpty())
            Q_EMIT dataReceived(batch);
    }

    void CPtySession::onWriteReady() {
        flushWriteQueue();
    }

    void CPtySession::flushWriteQueue() {
        if (!mMasterFd.isValid())
            return;

        while (!mWriteQueue.empty()) {
            QByteArray&   front = mWriteQueue.front();
            const ssize_t n     = ::write(mMasterFd.get(), front.constData(), static_cast<size_t>(front.size()));
            if (n > 0) {
                mQueuedBytes -= static_cast<size_t>(n);
                if (n == front.size())
                    mWriteQueue.pop_front();
                else
                    front.remove(0, static_cast<qsizetype>(n));
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                break;
            if (n < 0 && errno == EINTR)
                continue;
            handleEof();
            return;
        }

        if (mWriteNotifier)
            mWriteNotifier->setEnabled(!mWriteQueue.empty());
    }

    void CPtySession::handleEof() {
        if (mReadNotifier)
            mReadNotifier->setEnabled(false);
        if (mWriteNotifier)
            mWriteNotifier->setEnabled(false);
        mWriteQueue.clear();
        mQueuedBytes = 0;
        mMasterFd.reset();

        int exitCode = 0;
        if (mChildPid > 0) {
            const pid_t pid = mChildPid;
            mChildPid       = -1;
            int status      = 0;
            if (::waitpid(pid, &status, WNOHANG) == 0) {
                for (int i = 0; i < 10; ++i) {
                    if (::waitpid(pid, &status, WNOHANG) != 0)
                        break;
                    ::usleep(5000);
                }
            }
            if (WIFEXITED(status))
                exitCode = WEXITSTATUS(status);
            else if (WIFSIGNALED(status))
                exitCode = 128 + WTERMSIG(status);
        }
        Q_EMIT exited(exitCode);
    }

} // namespace loaf::terminal
