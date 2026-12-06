#pragma once

#include "util.hpp"

#include "qbytearray.h"
#include "qobject.h"
#include "qstring.h"
#include "qstringlist.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

class QProcess;
class QTimer;

namespace loaf {

    struct SAsyncProcessSpec {
        QString                            program;
        QStringList                        args;
        QString                            workingDir;
        std::optional<QByteArray>          stdinData;
        int                                timeoutMs      = -1;
        bool                               cLocale        = false;
        bool                               detachSession  = false;
        bool                               discardOutput  = false;
        bool                               failOnOverflow = false;
        std::size_t                        maxOutputBytes = 64U * 1024U * 1024U;
        std::size_t                        maxStderrBytes = 2U * 1024U * 1024U;
        std::shared_ptr<std::atomic<bool>> cancelFlag;
        std::function<bool()>              cancelCheck;
    };

    struct SAsyncProcessResult {
        bool        ok             = false;
        bool        cancelled      = false;
        bool        timedOut       = false;
        bool        outputOverflow = false;
        bool        failedToStart  = false;
        int         exitCode       = -1;
        std::string stdoutText;
        std::string stderrText;
        std::string errorString;
    };

    // Runs an OS subprocess asynchronously on the Qt event loop without blocking the UI thread or CWorkerThread.
    // Safe to invoke from any thread; self-deletes via deleteLater() once the completion callback has fired.
    class CAsyncProcess : public QObject {
        Q_OBJECT

      public:
        using TCallback = std::move_only_function<void(SAsyncProcessResult)>;

        static void start(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent = nullptr);

      private:
        CAsyncProcess(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent);
        void               launch();
        [[nodiscard]] bool isCancellationRequested() const;
        void               terminateProcess();
        void               drainPipes();
        void               pollCancel();
        void               onTimeout();
        void               finish(bool ok, int exitCode);

        SAsyncProcessSpec  mSpec;
        TCallback          mCallback;
        QProcess*          mProcess      = nullptr;
        QTimer*            mTimeoutTimer = nullptr;
        QTimer*            mCancelTimer  = nullptr;
        QByteArray         mStdout;
        QByteArray         mStderr;
        std::string        mErrorString;
        bool               mFinished       = false;
        bool               mCancelled      = false;
        bool               mTimedOut       = false;
        bool               mOutputOverflow = false;
        bool               mFailedToStart  = false;
    };

} // namespace loaf
