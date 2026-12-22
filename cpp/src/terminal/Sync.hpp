#pragma once

#include "ghostty/Terminal.hpp"

#include "qbytearray.h"
#include "qstring.h"

#include <cstdint>
#include <optional>

namespace loaf::terminal {

    enum class EShellSyntax {
        Posix = 0,
        Nushell,
    };

    enum class ESyncMode {
        TwoWay = 0,
        LoafToTerminal,
        Manual,
    };

    enum class ESyncState {
        Synced = 0,
        Deferred,
        Manual,
        VirtualLocation,
    };

    // Pure state machine coordinating safe bidirectional directory sync between Loaf-FM and the terminal shell.
    class CTerminalSync {
      public:
        [[nodiscard]] static std::optional<QString>    resolveLocalDirectory(const QString& path, const QString& locationKind);
        [[nodiscard]] static std::optional<QByteArray> buildShellCdCommand(const QString& directory, EShellSyntax syntax = EShellSyntax::Posix);
        [[nodiscard]] static ESyncMode                 parseSyncMode(const QString& value) noexcept;
        [[nodiscard]] static QString                   syncModeToString(ESyncMode mode);
        [[nodiscard]] static QString                   syncStateToString(ESyncState state);

        void                                           setSyncMode(ESyncMode mode) noexcept;
        void                                           setShellSyntax(EShellSyntax syntax) noexcept {
            mShellSyntax = syntax;
        }
        [[nodiscard]] EShellSyntax shellSyntax() const noexcept {
            return mShellSyntax;
        }
        [[nodiscard]] ESyncMode syncMode() const noexcept {
            return mMode;
        }
        [[nodiscard]] ESyncState syncState() const noexcept {
            return mState;
        }
        [[nodiscard]] QString pendingDirectory() const {
            return mPendingLoafDir;
        }
        [[nodiscard]] QString lastShellDirectory() const {
            return mLastShellDir;
        }

        void                                    setInitialDirectory(const QString& localDir);

        [[nodiscard]] std::optional<QByteArray> onLoafLocationChanged(const QString& path, const QString& locationKind, bool ptyIdleForeground, EPromptState promptState,
                                                                      qint64 nowMs);
        [[nodiscard]] std::optional<QByteArray> onPromptBecameIdle(bool ptyIdleForeground, EPromptState promptState, qint64 nowMs);
        [[nodiscard]] std::optional<QByteArray> forceSyncToLoaf(bool ptyIdleForeground, qint64 nowMs);
        [[nodiscard]] std::optional<QByteArray> forceCdTo(const QString& targetDir, bool ptyIdleForeground, qint64 nowMs);
        [[nodiscard]] std::optional<QString>    onTerminalPwdChanged(const QString& shellDir, qint64 nowMs);

      private:
        [[nodiscard]] static bool               isPromptSafeForCd(bool ptyIdleForeground, EPromptState promptState) noexcept;
        [[nodiscard]] std::optional<QByteArray> emitCdTo(const QString& targetDir, qint64 nowMs);

        ESyncMode                               mMode        = ESyncMode::TwoWay;
        EShellSyntax                            mShellSyntax = EShellSyntax::Posix;
        ESyncState                              mState       = ESyncState::Synced;
        QString                                 mLastLoafDir;
        QString                                 mLastShellDir;
        QString                                 mPendingLoafDir;
        QString                                 mExpectedEchoDir;
        qint64                                  mExpectedEchoExpiryMs = 0;
    };

} // namespace loaf::terminal
