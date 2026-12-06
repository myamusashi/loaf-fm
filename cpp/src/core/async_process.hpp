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
        std::size_t                        maxOutputBytes = 64U * 1024U * 1024U;
        std::shared_ptr<std::atomic<bool>> cancelFlag;
    };

    struct SAsyncProcessResult {
        bool        ok        = false;
        bool        cancelled = false;
        bool        timedOut  = false;
        int         exitCode  = -1;
        std::string stdoutText;
        std::string stderrText;
    };

    // Runs an OS subprocess asynchronously on the Qt event loop without blocking the UI thread or CWorkerThread.
    // Self-deletes via deleteLater() once completion callback has fired.
    class CAsyncProcess : public QObject {
        Q_OBJECT

      public:
        using TCallback = std::move_only_function<void(SAsyncProcessResult)>;

        static void start(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent = nullptr);

      private:
        CAsyncProcess(SAsyncProcessSpec spec, TCallback onFinished, QObject* parent);
        void              launch();
        void              pollCancel();
        void              onTimeout();
        void              finish(bool ok, int exitCode);

        SAsyncProcessSpec mSpec;
        TCallback         mCallback;
        QProcess*         mProcess      = nullptr;
        QTimer*           mTimeoutTimer = nullptr;
        QTimer*           mCancelTimer  = nullptr;
        QByteArray        mStdout;
        QByteArray        mStderr;
        bool              mFinished  = false;
        bool              mCancelled = false;
        bool              mTimedOut  = false;
    };

} // namespace loaf
