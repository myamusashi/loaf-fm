#include "TerminalSync.hpp"

#include "qdir.h"
#include "qfileinfo.h"

namespace loaf::terminal {

    namespace {

        constexpr qint64   kEchoSuppressionMs = 2500;

        [[nodiscard]] bool isVirtualLocationKind(const QString& kind) noexcept {
            return kind == QLatin1StringView("trash") || kind == QLatin1StringView("recent") || kind == QLatin1StringView("starred") || kind == QLatin1StringView("search") ||
                kind == QLatin1StringView("mtp") || kind == QLatin1StringView("adb") || kind == QLatin1StringView("pc") || kind == QLatin1StringView("settings") ||
                kind == QLatin1StringView("archive");
        }

        [[nodiscard]] QString normalizePath(const QString& path) {
            if (path.isEmpty())
                return {};
            return QDir::cleanPath(path);
        }

    } // namespace

    std::optional<QString> CTerminalSync::resolveLocalDirectory(const QString& path, const QString& locationKind) {
        if (path.isEmpty() || isVirtualLocationKind(locationKind))
            return std::nullopt;
        if (!path.startsWith(QLatin1Char('/')))
            return std::nullopt;
        const QString   cleaned = normalizePath(path);
        const QFileInfo info(cleaned);
        if (info.exists() && info.isDir())
            return cleaned;
        return std::nullopt;
    }

    std::optional<QByteArray> CTerminalSync::buildShellCdCommand(const QString& directory, EShellSyntax syntax) {
        if (directory.isEmpty() || !directory.startsWith(QLatin1Char('/')))
            return std::nullopt;
        for (QChar ch : directory) {
            const ushort code = ch.unicode();
            if (code == 0 || code == '\n' || code == '\r')
                return std::nullopt;
        }

        const QByteArray utf8 = directory.toUtf8();
        QByteArray       cmd;
        cmd.reserve(utf8.size() + 16);

        if (syntax == EShellSyntax::Nushell) {
            // Nushell double-quoted strings do not interpolate $ and only escape \ and ".
            cmd.append(" cd -- \"");
            for (char c : utf8) {
                if (c == '\\' || c == '"')
                    cmd.append('\\');
                cmd.append(c);
            }
            cmd.append("\"\n");
            return cmd;
        }

        // Leading space keeps automatic cd commands out of bash/zsh/fish shell history.
        cmd.append(" cd -- '");
        for (char c : utf8) {
            if (c == '\'')
                cmd.append("'\\''");
            else
                cmd.append(c);
        }
        cmd.append("'\n");
        return cmd;
    }

    ESyncMode CTerminalSync::parseSyncMode(const QString& value) noexcept {
        if (value == QLatin1StringView("loaf_to_terminal"))
            return ESyncMode::LoafToTerminal;
        if (value == QLatin1StringView("manual"))
            return ESyncMode::Manual;
        return ESyncMode::TwoWay;
    }

    QString CTerminalSync::syncModeToString(ESyncMode mode) {
        switch (mode) {
            case ESyncMode::LoafToTerminal: return QStringLiteral("loaf_to_terminal");
            case ESyncMode::Manual: return QStringLiteral("manual");
            case ESyncMode::TwoWay: return QStringLiteral("two_way");
        }
        return QStringLiteral("two_way");
    }

    QString CTerminalSync::syncStateToString(ESyncState state) {
        switch (state) {
            case ESyncState::Deferred: return QStringLiteral("deferred");
            case ESyncState::Manual: return QStringLiteral("manual");
            case ESyncState::VirtualLocation: return QStringLiteral("virtual");
            case ESyncState::Synced: return QStringLiteral("synced");
        }
        return QStringLiteral("synced");
    }

    void CTerminalSync::setSyncMode(ESyncMode mode) noexcept {
        mMode = mode;
        if (mMode == ESyncMode::Manual) {
            mPendingLoafDir.clear();
            mState = ESyncState::Manual;
        } else if (mState == ESyncState::Manual) {
            mState = mLastLoafDir == mLastShellDir ? ESyncState::Synced : ESyncState::Deferred;
        }
    }

    void CTerminalSync::setInitialDirectory(const QString& localDir) {
        const QString cleaned = normalizePath(localDir);
        mLastLoafDir          = cleaned;
        mLastShellDir         = cleaned;
        mPendingLoafDir.clear();
        mExpectedEchoDir.clear();
        mExpectedEchoExpiryMs = 0;
        mState                = mMode == ESyncMode::Manual ? ESyncState::Manual : ESyncState::Synced;
    }

    bool CTerminalSync::isPromptSafeForCd(bool ptyIdleForeground, EPromptState promptState) noexcept {
        if (!ptyIdleForeground)
            return false;
        // If shell integration is active (non-Unknown), require the shell to be at a prompt/input state.
        if (promptState == EPromptState::Running)
            return false;
        return true;
    }

    std::optional<QByteArray> CTerminalSync::emitCdTo(const QString& targetDir, qint64 nowMs) {
        auto cmd = buildShellCdCommand(targetDir, mShellSyntax);
        if (!cmd)
            return std::nullopt;
        mPendingLoafDir.clear();
        mExpectedEchoDir      = targetDir;
        mExpectedEchoExpiryMs = nowMs + kEchoSuppressionMs;
        mLastShellDir         = targetDir;
        mState                = ESyncState::Synced;
        return cmd;
    }

    std::optional<QByteArray> CTerminalSync::onLoafLocationChanged(const QString& path, const QString& locationKind, bool ptyIdleForeground, EPromptState promptState,
                                                                   qint64 nowMs) {
        const auto resolved = resolveLocalDirectory(path, locationKind);
        if (!resolved) {
            mPendingLoafDir.clear();
            mState = mMode == ESyncMode::Manual ? ESyncState::Manual : ESyncState::VirtualLocation;
            return std::nullopt;
        }

        mLastLoafDir = *resolved;
        if (mMode == ESyncMode::Manual) {
            mState = ESyncState::Manual;
            return std::nullopt;
        }

        if (*resolved == mLastShellDir) {
            mPendingLoafDir.clear();
            mState = ESyncState::Synced;
            return std::nullopt;
        }

        if (!isPromptSafeForCd(ptyIdleForeground, promptState)) {
            mPendingLoafDir = *resolved;
            mState          = ESyncState::Deferred;
            return std::nullopt;
        }

        return emitCdTo(*resolved, nowMs);
    }

    std::optional<QByteArray> CTerminalSync::onPromptBecameIdle(bool ptyIdleForeground, EPromptState promptState, qint64 nowMs) {
        if (mMode == ESyncMode::Manual || mPendingLoafDir.isEmpty())
            return std::nullopt;
        if (!isPromptSafeForCd(ptyIdleForeground, promptState))
            return std::nullopt;
        if (mPendingLoafDir == mLastShellDir) {
            mPendingLoafDir.clear();
            mState = ESyncState::Synced;
            return std::nullopt;
        }
        return emitCdTo(mPendingLoafDir, nowMs);
    }

    std::optional<QByteArray> CTerminalSync::forceSyncToLoaf(bool ptyIdleForeground, qint64 nowMs) {
        if (mLastLoafDir.isEmpty() || !ptyIdleForeground)
            return std::nullopt;
        if (mLastLoafDir == mLastShellDir) {
            mPendingLoafDir.clear();
            mState = mMode == ESyncMode::Manual ? ESyncState::Manual : ESyncState::Synced;
            return std::nullopt;
        }
        return emitCdTo(mLastLoafDir, nowMs);
    }

    std::optional<QByteArray> CTerminalSync::forceCdTo(const QString& targetDir, bool ptyIdleForeground, qint64 nowMs) {
        const QString cleaned = normalizePath(targetDir);
        if (cleaned.isEmpty())
            return std::nullopt;
        if (cleaned == mLastShellDir) {
            mPendingLoafDir.clear();
            mState = mMode == ESyncMode::Manual ? ESyncState::Manual : ESyncState::Synced;
            return std::nullopt;
        }
        if (!ptyIdleForeground) {
            mPendingLoafDir = cleaned;
            mState          = ESyncState::Deferred;
            return std::nullopt;
        }
        return emitCdTo(cleaned, nowMs);
    }

    std::optional<QString> CTerminalSync::onTerminalPwdChanged(const QString& shellDir, qint64 nowMs) {
        const QString cleaned = normalizePath(shellDir);
        if (cleaned.isEmpty() || !cleaned.startsWith(QLatin1Char('/')))
            return std::nullopt;

        mLastShellDir = cleaned;

        // Suppress echo from our own Loaf -> Terminal cd command.
        if (!mExpectedEchoDir.isEmpty()) {
            if (nowMs <= mExpectedEchoExpiryMs && cleaned == mExpectedEchoDir) {
                mExpectedEchoDir.clear();
                mExpectedEchoExpiryMs = 0;
                if (mPendingLoafDir.isEmpty() && mMode != ESyncMode::Manual)
                    mState = ESyncState::Synced;
                return std::nullopt;
            }
            if (nowMs > mExpectedEchoExpiryMs) {
                mExpectedEchoDir.clear();
                mExpectedEchoExpiryMs = 0;
            }
        }

        if (mMode != ESyncMode::TwoWay)
            return std::nullopt;

        if (cleaned == mLastLoafDir) {
            mState = ESyncState::Synced;
            return std::nullopt;
        }

        const QFileInfo info(cleaned);
        if (!info.exists() || !info.isDir())
            return std::nullopt;

        mLastLoafDir = cleaned;
        mPendingLoafDir.clear();
        mState = ESyncState::Synced;
        return cleaned;
    }

} // namespace loaf::terminal
