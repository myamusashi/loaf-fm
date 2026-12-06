#include "async_process.hpp"

#include "qcoreapplication.h"
#include "qprocess.h"
#include "qtimer.h"

#include <algorithm>
#include <utility>

namespace loaf {

    void CAsyncProcess::start(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent) {
        QObject* owner  = parent != nullptr ? parent : QCoreApplication::instance();
        auto*    runner = new CAsyncProcess(std::move(spec), std::move(onFinished), owner);
        runner->launch();
    }

    CAsyncProcess::CAsyncProcess(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent) : QObject(parent), mSpec(std::move(spec)), mCallback(std::move(onFinished)) {}

    void CAsyncProcess::launch() {
        if (mSpec.cancelFlag && mSpec.cancelFlag->load(std::memory_order_relaxed)) {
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

        connect(mProcess, &QProcess::readyReadStandardOutput, this, [this]() {
            if (mProcess == nullptr)
                return;
            const QByteArray chunk = mProcess->readAllStandardOutput();
            if (static_cast<std::size_t>(mStdout.size()) < mSpec.maxOutputBytes) {
                const std::size_t room = mSpec.maxOutputBytes - static_cast<std::size_t>(mStdout.size());
                mStdout.append(chunk.constData(), static_cast<qsizetype>(std::min<std::size_t>(static_cast<std::size_t>(chunk.size()), room)));
            }
        });
        connect(mProcess, &QProcess::readyReadStandardError, this, [this]() {
            if (mProcess == nullptr)
                return;
            const QByteArray chunk = mProcess->readAllStandardError();
            if (static_cast<std::size_t>(mStderr.size()) < mSpec.maxOutputBytes) {
                const std::size_t room = mSpec.maxOutputBytes - static_cast<std::size_t>(mStderr.size());
                mStderr.append(chunk.constData(), static_cast<qsizetype>(std::min<std::size_t>(static_cast<std::size_t>(chunk.size()), room)));
            }
        });
        connect(mProcess, &QProcess::started, this, [this]() {
            if (mProcess == nullptr)
                return;
            if (mSpec.stdinData.has_value())
                mProcess->write(*mSpec.stdinData);
            mProcess->closeWriteChannel();
        });
        connect(mProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
            if (err == QProcess::FailedToStart)
                finish(false, -1);
        });
        connect(mProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int exitCode, QProcess::ExitStatus status) {
            if (mProcess != nullptr) {
                const QByteArray tailOut = mProcess->readAllStandardOutput();
                if (static_cast<std::size_t>(mStdout.size()) < mSpec.maxOutputBytes) {
                    const std::size_t room = mSpec.maxOutputBytes - static_cast<std::size_t>(mStdout.size());
                    mStdout.append(tailOut.constData(), static_cast<qsizetype>(std::min<std::size_t>(static_cast<std::size_t>(tailOut.size()), room)));
                }
                const QByteArray tailErr = mProcess->readAllStandardError();
                if (static_cast<std::size_t>(mStderr.size()) < mSpec.maxOutputBytes) {
                    const std::size_t room = mSpec.maxOutputBytes - static_cast<std::size_t>(mStderr.size());
                    mStderr.append(tailErr.constData(), static_cast<qsizetype>(std::min<std::size_t>(static_cast<std::size_t>(tailErr.size()), room)));
                }
            }
            const bool ok = !mCancelled && !mTimedOut && status == QProcess::NormalExit && exitCode == 0;
            finish(ok, exitCode);
        });

        if (mSpec.timeoutMs > 0) {
            mTimeoutTimer = new QTimer(this);
            mTimeoutTimer->setSingleShot(true);
            connect(mTimeoutTimer, &QTimer::timeout, this, &CAsyncProcess::onTimeout);
            mTimeoutTimer->start(mSpec.timeoutMs);
        }
        if (mSpec.cancelFlag) {
            mCancelTimer = new QTimer(this);
            mCancelTimer->setInterval(50);
            connect(mCancelTimer, &QTimer::timeout, this, &CAsyncProcess::pollCancel);
            mCancelTimer->start();
        }

        mProcess->start();
    }

    void CAsyncProcess::pollCancel() {
        if (mFinished || !mSpec.cancelFlag || !mSpec.cancelFlag->load(std::memory_order_relaxed))
            return;
        mCancelled = true;
        if (mProcess != nullptr && mProcess->state() != QProcess::NotRunning)
            mProcess->kill();
        else
            finish(false, -1);
    }

    void CAsyncProcess::onTimeout() {
        if (mFinished)
            return;
        mTimedOut = true;
        if (mProcess != nullptr && mProcess->state() != QProcess::NotRunning)
            mProcess->kill();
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
        result.ok         = ok;
        result.cancelled  = mCancelled;
        result.timedOut   = mTimedOut;
        result.exitCode   = exitCode;
        result.stdoutText = mStdout.toStdString();
        result.stderrText = mStderr.toStdString();

        auto cb = std::move(mCallback);
        if (cb)
            cb(std::move(result));
        deleteLater();
    }

} // namespace loaf
