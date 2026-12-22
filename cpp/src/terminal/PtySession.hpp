#pragma once

#include "../core/ScopedFd.hpp"
#include "TerminalSync.hpp"

#include "qbytearray.h"
#include "qobject.h"
#include "qsocketnotifier.h"
#include "qstring.h"

#include <cstdint>
#include <deque>
#include <sys/types.h>

namespace loaf::terminal {

    // Async POSIX PTY session owning master fd via CScopedFd and child shell process group.
    // Ownership: QObject parented by CTerminalController (or stack-allocated in unit tests).
    class CPtySession : public QObject {
        Q_OBJECT

      public:
        explicit CPtySession(QObject* parent = nullptr);
        ~CPtySession() override;

        CPtySession(const CPtySession&)                  = delete;
        CPtySession&       operator=(const CPtySession&) = delete;

        bool               start(const QString& initialDir, uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx, const QString& shellOverride = {},
                                 bool enableShellIntegration = true);
        void               stop();

        void               write(const QByteArray& data);
        void               resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx);

        [[nodiscard]] bool isRunning() const noexcept {
            return mMasterFd.isValid() && mChildPid > 0;
        }
        [[nodiscard]] pid_t childPid() const noexcept {
            return mChildPid;
        }
        [[nodiscard]] bool    isShellIdleForeground() const noexcept;
        [[nodiscard]] QString shellProgram() const {
            return mShellProgram;
        }
        [[nodiscard]] EShellSyntax   shellSyntax() const noexcept;

        [[nodiscard]] static QString resolveDefaultShell();
        [[nodiscard]] static QString resolveDefaultShell(const QString& envShell, const QString& passwdShell);
        [[nodiscard]] static QString shellIntegrationDir();

      Q_SIGNALS:
        void dataReceived(const QByteArray& data);
        void exited(int exitCode);

      private:
        void                   onReadReady();
        void                   onWriteReady();
        void                   flushWriteQueue();
        void                   handleEof();

        CScopedFd              mMasterFd;
        pid_t                  mChildPid      = -1;
        QSocketNotifier*       mReadNotifier  = nullptr;
        QSocketNotifier*       mWriteNotifier = nullptr;
        std::deque<QByteArray> mWriteQueue;
        size_t                 mQueuedBytes = 0;
        QString                mShellProgram;
    };

} // namespace loaf::terminal
