#include "async_process.hpp"

#include "qcoreapplication.h"
#include "qmetaobject.h"
#include "qpointer.h"
#include "qprocess.h"
#include "qthread.h"
#include "qtimer.h"

#include <algorithm>
#include <csignal>
#include <unistd.h>
#include <utility>

namespace loaf {

    void CAsyncProcess::start(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent) {
        QObject* owner = parent != nullptr ? parent : QCoreApplication::instance();
        if (owner == nullptr) {
            if (onFinished) {
                SAsyncProcessResult res;
                res.failedToStart = true;
                res.errorString   = "Qt application event loop unavailable";
                onFinished(std::move(res));
            }
            return;
        }
        if (QThread::currentThread() != owner->thread()) {
            QPointer<QObject> guard(owner);
            QMetaObject::invokeMethod(
                owner,
                [guard, spec = std::move(spec), onFinished = std::move(onFinished)]() mutable {
                    if (!guard) {
                        if (onFinished) {
                            SAsyncProcessResult res;
                            res.cancelled = true;
                            onFinished(std::move(res));
                        }
                        return;
                    }
                    auto* runner = new CAsyncProcess(std::move(spec), std::move(onFinished), guard.data());
                    runner->launch();
                },
                Qt::QueuedConnection);
            return;
        }
        auto* runner = new CAsyncProcess(std::move(spec), std::move(onFinished), owner);
        runner->launch();
    }

    CAsyncProcess::CAsyncProcess(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent) : QObject(parent), mSpec(std::move(spec)), mCallback(std::move(onFinished)) {}

    bool CAsyncProcess::isCancellationRequested() const {
        if (mSpec.cancelFlag && mSpec.cancelFlag->load(std::memory_order_relaxed))
            return true;
        if (mSpec.cancelCheck && mSpec.cancelCheck())
            return true;
        return false;
    }

    void CAsyncProcess::terminateProcess() {
        if (mProcess == nullptr || mProcess->state() == QProcess::NotRunning)
            return;
        if (mSpec.detachSession) {
            const qint64 pid = mProcess->processId();
            if (pid > 0)
                (void)::kill(-static_cast<pid_t>(pid), SIGKILL);
        }
        mProcess->kill();
    }

    void CAsyncProcess::drainPipes() {
        if (mProcess == nullptr || mSpec.discardOutput)
            return;
        const QByteArray outChunk = mProcess->readAllStandardOutput();
        if (!outChunk.isEmpty()) {
            if (static_cast<std::size_t>(mStdout.size()) + static_cast<std::size_t>(outChunk.size()) > mSpec.maxOutputBytes) {
                if (mSpec.failOnOverflow) {
                    mOutputOverflow = true;
                } else if (static_cast<std::size_t>(mStdout.size()) < mSpec.maxOutputBytes) {
                    const std::size_t room = mSpec.maxOutputBytes - static_cast<std::size_t>(mStdout.size());
                    mStdout.append(outChunk.constData(), static_cast<qsizetype>(std::min<std::size_t>(static_cast<std::size_t>(outChunk.size()), room)));
                }
            } else {
                mStdout.append(outChunk);
            }
        }
        const QByteArray errChunk = mProcess->readAllStandardError();
        if (!errChunk.isEmpty() && static_cast<std::size_t>(mStderr.size()) < mSpec.maxStderrBytes) {
            const std::size_t room = mSpec.maxStderrBytes - static_cast<std::size_t>(mStderr.size());
            mStderr.append(errChunk.constData(), static_cast<qsizetype>(std::min<std::size_t>(static_cast<std::size_t>(errChunk.size()), room)));
        }
        if (mOutputOverflow && !mFinished)
            terminateProcess();
    }

    void CAsyncProcess::launch() {
        if (isCancellationRequested()) {
            mCancelled = true;
            finish(false, -1);
            return;
        }

        mProcess = new QProcess(this);
        mProcess->setProgram(mSpec.program);
        mProcess->setArguments(mSpec.args);
        if (!mSpec.workingDir.isEmpty())
            mProcess->setWorkingDirectory(mSpec.workingDir);
        if (mSpec.cLocale) {
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
            mProcess->setProcessEnvironment(env);
        }
        if (mSpec.detachSession) {
            // Detach from any controlling TTY so tools like p7zip read passwords from stdin instead of blocking on /dev/tty.
            mProcess->setChildProcessModifier([]() { ::setsid(); });
        }
        if (mSpec.discardOutput) {
            mProcess->setStandardOutputFile(QProcess::nullDevice());
            mProcess->setStandardErrorFile(QProcess::nullDevice());
        } else {
            connect(mProcess, &QProcess::readyReadStandardOutput, this, &CAsyncProcess::drainPipes);
            connect(mProcess, &QProcess::readyReadStandardError, this, &CAsyncProcess::drainPipes);
        }

        connect(mProcess, &QProcess::started, this, [this]() {
            if (mProcess == nullptr)
                return;
            if (mSpec.stdinData.has_value())
                mProcess->write(*mSpec.stdinData);
            mProcess->closeWriteChannel();
        });
        connect(mProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
            if (err == QProcess::FailedToStart) {
                mFailedToStart = true;
                if (mProcess != nullptr)
                    mErrorString = mProcess->errorString().toStdString();
                finish(false, -1);
            }
        });
        connect(mProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int exitCode, QProcess::ExitStatus status) {
            drainPipes();
            const bool ok = !mCancelled && !mTimedOut && !mOutputOverflow && status == QProcess::NormalExit && exitCode == 0;
            finish(ok, exitCode);
        });

        if (mSpec.timeoutMs > 0) {
            mTimeoutTimer = new QTimer(this);
            mTimeoutTimer->setSingleShot(true);
            connect(mTimeoutTimer, &QTimer::timeout, this, &CAsyncProcess::onTimeout);
            mTimeoutTimer->start(mSpec.timeoutMs);
        }
        if (mSpec.cancelFlag || mSpec.cancelCheck) {
            mCancelTimer = new QTimer(this);
            mCancelTimer->setInterval(50);
            connect(mCancelTimer, &QTimer::timeout, this, &CAsyncProcess::pollCancel);
            mCancelTimer->start();
        }

        mProcess->start();
    }

    void CAsyncProcess::pollCancel() {
        if (mFinished || !isCancellationRequested())
            return;
        mCancelled = true;
        if (mProcess != nullptr && mProcess->state() != QProcess::NotRunning)
            terminateProcess();
        else
            finish(false, -1);
    }

    void CAsyncProcess::onTimeout() {
        if (mFinished)
            return;
        mTimedOut = true;
        if (mProcess != nullptr && mProcess->state() != QProcess::NotRunning)
            terminateProcess();
        else
            finish(false, -1);
    }

    void CAsyncProcess::finish(bool ok, int exitCode) {
        if (mFinished)
            return;
        mFinished = true;
        if (mTimeoutTimer != nullptr)
            mTimeoutTimer->stop();
        if (mCancelTimer != nullptr)
            mCancelTimer->stop();

        SAsyncProcessResult result;
        result.ok             = ok;
        result.cancelled      = mCancelled;
        result.timedOut       = mTimedOut;
        result.outputOverflow = mOutputOverflow;
        result.failedToStart  = mFailedToStart;
        result.exitCode       = exitCode;
        result.stdoutText     = mStdout.toStdString();
        result.stderrText     = mStderr.toStdString();
        result.errorString    = std::move(mErrorString);

        auto cb = std::move(mCallback);
        if (cb)
            cb(std::move(result));
        deleteLater();
    }

} // namespace loaf
