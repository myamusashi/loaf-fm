#include "GioRunner.hpp"

#include "../../core/Message.hpp"
#include "../../utils/StringUtil.hpp"
#include "../keyring/Service.hpp"

#include "qcoreapplication.h"
#include "qelapsedtimer.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qprocess.h"
#include "qthread.h"
#include "qtimer.h"

#include <csignal>
#include <unistd.h>

#include <algorithm>

namespace loaf {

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

    namespace mount {

        namespace {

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

            class CGioMountRunner : public QObject {
              public:
                static void start(SGioMountAttempt attempt, std::move_only_function<void(SGioAttemptResult)> onFinished) {
                    QObject* owner = QCoreApplication::instance();
                    if (owner == nullptr) {
                        if (onFinished) {
                            SGioAttemptResult result;
                            result.stderrText = "Qt application event loop unavailable";
                            onFinished(std::move(result));
                        }
                        return;
                    }
                    if (QThread::currentThread() != owner->thread()) {
                        QPointer<QObject> guard(owner);
                        QMetaObject::invokeMethod(
                            owner,
                            [guard, attempt = std::move(attempt), onFinished = std::move(onFinished)]() mutable {
                                auto* ownerObj = guard.data();
                                if (!ownerObj) {
                                    if (onFinished) {
                                        SGioAttemptResult result;
                                        result.stderrText = "Cancelled";
                                        onFinished(std::move(result));
                                    }
                                    return;
                                }
                                auto* runner = new CGioMountRunner(std::move(attempt), std::move(onFinished), ownerObj);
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

        } // namespace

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

    } // namespace mount

} // namespace loaf
