#include "TerminalController.hpp"

#include "TerminalPalette.hpp"

#include "qclipboard.h"
#include "qdesktopservices.h"
#include "qdir.h"
#include "qfileinfo.h"
#include "qguiapplication.h"
#include "qurl.h"

#include <algorithm>
#include <span>

namespace loaf::terminal {

    namespace {

        constexpr int              kLoafSyncDebounceMs   = 75;
        constexpr int              kRenderHoldWatchdogMs = 100;

        [[nodiscard]] ECursorStyle parseCursorStyle(const QString& style) noexcept {
            if (style == QLatin1StringView("block"))
                return ECursorStyle::Block;
            if (style == QLatin1StringView("underline"))
                return ECursorStyle::Underline;
            return ECursorStyle::Bar;
        }

    } // namespace

    CTerminalController::CTerminalController(QObject* parent) : QObject(parent), mTerminal(new CGhosttyTerminal(80, 24, this)), mPty(new CPtySession(this)) {
        mClock.start();

        mLoafSyncDebounce.setSingleShot(true);
        mLoafSyncDebounce.setInterval(kLoafSyncDebounceMs);
        connect(&mLoafSyncDebounce, &QTimer::timeout, this, &CTerminalController::flushDebouncedLoafLocation);

        mRenderHoldWatchdog.setSingleShot(true);
        mRenderHoldWatchdog.setInterval(kRenderHoldWatchdogMs);
        connect(&mRenderHoldWatchdog, &QTimer::timeout, this, &CTerminalController::frameUpdated);

        connect(mPty, &CPtySession::dataReceived, this, &CTerminalController::onPtyData);
        connect(mPty, &CPtySession::exited, this, &CTerminalController::onPtyExited);

        connect(mTerminal, &CGhosttyTerminal::ptyWriteRequested, mPty, &CPtySession::write);
        connect(mTerminal, &CGhosttyTerminal::titleChanged, this, [this](const QString& next) {
            if (mTitle != next) {
                mTitle = next;
                Q_EMIT titleChanged();
            }
        });
        connect(mTerminal, &CGhosttyTerminal::pwdChanged, this, &CTerminalController::onTerminalPwdChanged);
        connect(mTerminal, &CGhosttyTerminal::promptStateChanged, this, &CTerminalController::onPromptStateChanged);
        connect(mTerminal, &CGhosttyTerminal::bellRang, this, [this]() {
            ++mBellCounter;
            Q_EMIT bellCounterChanged();
        });
        connect(mTerminal, &CGhosttyTerminal::renderHoldChanged, this, [this](bool held) {
            if (held) {
                mRenderHoldWatchdog.start();
            } else {
                mRenderHoldWatchdog.stop();
                Q_EMIT frameUpdated();
            }
        });
        connect(mTerminal, &CGhosttyTerminal::clipboardWriteRequested, this, [this](const QString& text, bool primary) {
            if (!mAllowOsc52Write)
                return;
            if (QClipboard* clip = QGuiApplication::clipboard()) {
                const QClipboard::Mode mode = (primary && clip->supportsSelection()) ? QClipboard::Selection : QClipboard::Clipboard;
                clip->setText(text, mode);
            }
        });
        connect(mTerminal, &CGhosttyTerminal::desktopNotificationRequested, this, [this](const QString& title, const QString& body) {
            QString msg;
            if (title.isEmpty())
                msg = body;
            else if (body.isEmpty())
                msg = title;
            else
                msg = QStringLiteral("%1: %2").arg(title, body);
            if (!msg.isEmpty())
                Q_EMIT toastRequested(QStringLiteral("info"), msg);
        });
        connect(mTerminal, &CGhosttyTerminal::terminalReset, this, [this]() {
            mTitle.clear();
            Q_EMIT titleChanged();
            Q_EMIT fullRedrawRequested();
        });
    }

    CTerminalController::~CTerminalController() {
        stop();
    }

    QString CTerminalController::shellName() const {
        const QString prog = mPty ? mPty->shellProgram() : QString();
        return prog.isEmpty() ? QStringLiteral("shell") : QFileInfo(prog).fileName();
    }

    void CTerminalController::setSyncMode(const QString& mode) {
        const ESyncMode parsed = CTerminalSync::parseSyncMode(mode);
        if (mSync.syncMode() == parsed)
            return;
        mSync.setSyncMode(parsed);
        Q_EMIT syncModeChanged();
        Q_EMIT syncStateChanged();
    }

    void CTerminalController::setHoveredHyperlink(const QString& uri) {
        if (mHoveredHyperlink == uri)
            return;
        mHoveredHyperlink = uri;
        Q_EMIT hoveredHyperlinkChanged();
    }

    bool CTerminalController::start(const QString& initialDir, const QString& locationKind, const QString& shellOverride) {
        mShellOverride = shellOverride;
        mLastLoafPath  = initialDir;
        mLastLoafKind  = locationKind;

        const auto    resolved = CTerminalSync::resolveLocalDirectory(initialDir, locationKind);
        const QString spawnDir = resolved ? *resolved : QDir::homePath();

        mTerminal->reset();
        mTerminal->resize(mCols, mRows, mCellWidthPx, mCellHeightPx);

        const uint32_t widthPx  = static_cast<uint32_t>(mCols) * mCellWidthPx;
        const uint32_t heightPx = static_cast<uint32_t>(mRows) * mCellHeightPx;
        const bool     ok       = mPty->start(spawnDir, mCols, mRows, widthPx, heightPx, shellOverride, true);
        if (ok) {
            mSync.setShellSyntax(mPty->shellSyntax());
            mSync.setInitialDirectory(spawnDir);
            mCwd = spawnDir;
            Q_EMIT cwdChanged();
            Q_EMIT syncStateChanged();
        }
        Q_EMIT runningChanged();
        Q_EMIT fullRedrawRequested();
        return ok;
    }

    void CTerminalController::restart() {
        start(mLastLoafPath.isEmpty() ? mCwd : mLastLoafPath, mLastLoafKind.isEmpty() ? QStringLiteral("dir") : mLastLoafKind, mShellOverride);
    }

    void CTerminalController::stop() {
        mLoafSyncDebounce.stop();
        mRenderHoldWatchdog.stop();
        if (mPty && mPty->isRunning()) {
            mPty->stop();
            Q_EMIT runningChanged();
        }
    }

    void CTerminalController::setLoafLocation(const QString& path, const QString& locationKind) {
        if (path == mLastLoafPath && locationKind == mLastLoafKind)
            return;
        mLastLoafPath = path;
        mLastLoafKind = locationKind;
        if (!running())
            return;
        mLoafSyncDebounce.start();
    }

    void CTerminalController::flushDebouncedLoafLocation() {
        if (!running())
            return;
        const auto cmd = mSync.onLoafLocationChanged(mLastLoafPath, mLastLoafKind, mPty->isShellIdleForeground(), mTerminal->promptState(), mClock.elapsed());
        Q_EMIT syncStateChanged();
        if (cmd)
            mPty->write(*cmd);
    }

    void CTerminalController::applyTheme(const QString& accentName, bool isDark, const QColor& background, const QColor& foreground, const QColor& primary, const QColor& muted) {
        const SPaletteConfig cfg = CTerminalPalette::resolve(accentName, isDark, background, foreground, primary, muted);
        mTerminal->applyPalette(cfg);
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::setScrollbackMb(int megabytes) {
        const int clamped = std::clamp(megabytes, 1, 64);
        mTerminal->setScrollbackMaxBytes(static_cast<size_t>(clamped) * 1024u * 1024u);
    }

    void CTerminalController::setCursorOptions(const QString& style, bool blink) {
        mTerminal->setDefaultCursor(parseCursorStyle(style), blink);
        Q_EMIT frameUpdated();
    }

    void CTerminalController::setAllowOsc52Write(bool allow) {
        mAllowOsc52Write = allow;
    }

    void CTerminalController::copySelection() {
        const QString text = mTerminal->selectedText();
        if (text.isEmpty())
            return;
        if (QClipboard* clip = QGuiApplication::clipboard())
            clip->setText(text, QClipboard::Clipboard);
        Q_EMIT toastRequested(QStringLiteral("info"), tr("Copied selection"));
    }

    void CTerminalController::pasteClipboard(bool forceUnsafe) {
        if (forceUnsafe && !mPendingUnsafePaste.isEmpty()) {
            const QString pending = std::move(mPendingUnsafePaste);
            mPendingUnsafePaste.clear();
            mPendingUnsafePasteLines = 0;
            Q_EMIT unsafePasteChanged();
            writePasteText(pending, true);
            return;
        }
        if (QClipboard* clip = QGuiApplication::clipboard())
            writePasteText(clip->text(QClipboard::Clipboard), forceUnsafe);
    }

    void CTerminalController::pastePrimarySelection() {
        if (QClipboard* clip = QGuiApplication::clipboard(); clip && clip->supportsSelection())
            writePasteText(clip->text(QClipboard::Selection), false);
    }

    void CTerminalController::writePasteText(const QString& text, bool forceUnsafe) {
        if (text.isEmpty() || !running())
            return;
        if (!forceUnsafe && !mTerminal->isPasteSafe(text)) {
            mPendingUnsafePaste      = text;
            mPendingUnsafePasteLines = static_cast<int>(text.count(QLatin1Char('\n'))) + 1;
            Q_EMIT unsafePasteChanged();
            return;
        }
        const QByteArray encoded = mTerminal->encodePaste(text);
        if (!encoded.isEmpty())
            sendInputBytes(encoded, true);
    }

    void CTerminalController::cancelUnsafePaste() {
        if (mPendingUnsafePaste.isEmpty())
            return;
        mPendingUnsafePaste.clear();
        mPendingUnsafePasteLines = 0;
        Q_EMIT unsafePasteChanged();
    }

    void CTerminalController::clearScrollback() {
        // CSI 3 J (clear scrollback) + CSI 2 J + CSI H
        static constexpr uint8_t kClearSeq[] = "\x1b[3J\x1b[2J\x1b[H";
        mTerminal->writeVt(std::span<const uint8_t>(kClearSeq, sizeof(kClearSeq) - 1));
        if (running() && mPty->isShellIdleForeground())
            mPty->write("\x0c"); // Ctrl+L to redraw prompt cleanly
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::syncNow() {
        if (!running())
            return;
        const auto cmd = mSync.forceSyncToLoaf(mPty->isShellIdleForeground(), mClock.elapsed());
        Q_EMIT syncStateChanged();
        if (cmd)
            mPty->write(*cmd);
        else
            Q_EMIT toastRequested(QStringLiteral("info"), tr("Terminal is busy — exit the running program to sync"));
    }

    void CTerminalController::openInDirectory(const QString& dir) {
        if (dir.isEmpty())
            return;
        if (!running()) {
            start(dir, QStringLiteral("dir"), mShellOverride);
            return;
        }
        const auto resolved = CTerminalSync::resolveLocalDirectory(dir, QStringLiteral("dir"));
        if (!resolved || *resolved == mCwd)
            return;
        const auto cmd = mSync.forceCdTo(*resolved, mPty->isShellIdleForeground(), mClock.elapsed());
        Q_EMIT syncStateChanged();
        if (cmd)
            mPty->write(*cmd);
        else
            Q_EMIT toastRequested(QStringLiteral("info"), tr("Terminal is busy — exit the running program to sync"));
    }

    void CTerminalController::setSearchQuery(const QString& query) {
        if (mSearchQuery == query)
            return;
        mSearchQuery = query;
        mTerminal->setSearchQuery(query);
        if (!query.isEmpty())
            mTerminal->searchNext();
        updateSearchMetrics();
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::searchNext() {
        if (mSearchQuery.isEmpty())
            return;
        mTerminal->searchNext();
        updateSearchMetrics();
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::searchPrev() {
        if (mSearchQuery.isEmpty())
            return;
        mTerminal->searchPrev();
        updateSearchMetrics();
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::clearSearch() {
        setSearchQuery({});
    }

    void CTerminalController::scrollToBottom() {
        mTerminal->scrollToBottom();
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::scrollToRow(int row) {
        mTerminal->scrollToRow(static_cast<size_t>(std::max(row, 0)));
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::jumpToPreviousPrompt() {
        mTerminal->scrollByPrompt(-1);
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::jumpToNextPrompt() {
        mTerminal->scrollByPrompt(1);
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::activateHyperlink(const QString& uri) {
        if (uri.isEmpty())
            return;
        const QString localPath = CGhosttyTerminal::decodeOsc7Pwd(uri);
        if (!localPath.isEmpty()) {
            const QFileInfo info(localPath);
            if (info.isDir()) {
                Q_EMIT navigateLoafRequested(info.canonicalFilePath());
                return;
            }
            if (info.exists()) {
                Q_EMIT navigateLoafRequested(info.absolutePath());
                return;
            }
        }
        const QUrl url(uri);
        if (url.isValid() && (url.scheme() == QLatin1StringView("http") || url.scheme() == QLatin1StringView("https") || url.scheme() == QLatin1StringView("mailto")))
            QDesktopServices::openUrl(url);
    }

    void CTerminalController::resizeTerminal(uint16_t cols, uint16_t rows, uint32_t cellWidthPx, uint32_t cellHeightPx) {
        const uint16_t safeCols = std::max<uint16_t>(cols, 2);
        const uint16_t safeRows = std::max<uint16_t>(rows, 2);
        const uint32_t safeW    = std::max<uint32_t>(cellWidthPx, 1);
        const uint32_t safeH    = std::max<uint32_t>(cellHeightPx, 1);

        if (safeCols == mCols && safeRows == mRows && safeW == mCellWidthPx && safeH == mCellHeightPx)
            return;
        mCols         = safeCols;
        mRows         = safeRows;
        mCellWidthPx  = safeW;
        mCellHeightPx = safeH;

        mTerminal->resize(mCols, mRows, mCellWidthPx, mCellHeightPx);
        if (running())
            mPty->resize(mCols, mRows, static_cast<uint32_t>(mCols) * mCellWidthPx, static_cast<uint32_t>(mRows) * mCellHeightPx);
        refreshScrollbarState();
        Q_EMIT fullRedrawRequested();
    }

    void CTerminalController::sendInputBytes(const QByteArray& bytes, bool scrollToBottomFirst) {
        if (!running() || bytes.isEmpty())
            return;
        if (scrollToBottomFirst && !mTerminal->isViewportActive()) {
            mTerminal->scrollToBottom();
            refreshScrollbarState();
        }
        mPty->write(bytes);
    }

    void CTerminalController::notifySelectionChanged() {
        Q_EMIT selectionChanged();
        Q_EMIT frameUpdated();
    }

    void CTerminalController::refreshScrollbarState() {
        const SScrollbarState sb     = mTerminal->scrollbarState();
        const bool            bottom = mTerminal->isViewportActive();
        const int             total  = static_cast<int>(std::min<uint64_t>(sb.total, 10000000));
        const int             offset = static_cast<int>(std::min<uint64_t>(sb.offset, 10000000));
        const int             len    = static_cast<int>(std::min<uint64_t>(sb.len, 10000000));
        if (total != mScrollTotal || offset != mScrollOffset || len != mScrollPageLen || bottom != mIsAtBottom) {
            mScrollTotal   = total;
            mScrollOffset  = offset;
            mScrollPageLen = len;
            mIsAtBottom    = bottom;
            Q_EMIT scrollbarChanged();
        }
    }

    void CTerminalController::onPtyData(const QByteArray& data) {
        mTerminal->writeVt(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())));
        refreshScrollbarState();
        if (!mSearchQuery.isEmpty())
            updateSearchMetrics();
        if (!mTerminal->isRenderHeld())
            Q_EMIT frameUpdated();
    }

    void CTerminalController::onPtyExited(int exitCode) {
        const QByteArray banner = QStringLiteral("\r\n\x1b[2m[Process exited with code %1 — click Restart or press Enter]\x1b[0m\r\n").arg(exitCode).toUtf8();
        mTerminal->writeVt(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(banner.constData()), static_cast<size_t>(banner.size())));
        Q_EMIT runningChanged();
        Q_EMIT frameUpdated();
    }

    void CTerminalController::onTerminalPwdChanged(const QString& localDir) {
        if (localDir.isEmpty())
            return;
        if (mCwd != localDir) {
            mCwd = localDir;
            Q_EMIT cwdChanged();
        }
        const auto navTarget = mSync.onTerminalPwdChanged(localDir, mClock.elapsed());
        Q_EMIT syncStateChanged();
        if (navTarget)
            Q_EMIT navigateLoafRequested(*navTarget);
    }

    void CTerminalController::onPromptStateChanged(EPromptState state, bool /*hasExitCode*/, int /*exitCode*/) {
        if (state == EPromptState::Prompt || state == EPromptState::Input) {
            const auto cmd = mSync.onPromptBecameIdle(mPty->isShellIdleForeground(), state, mClock.elapsed());
            Q_EMIT syncStateChanged();
            if (cmd)
                mPty->write(*cmd);
        }
    }

    void CTerminalController::updateSearchMetrics() {
        const int  total = static_cast<int>(mTerminal->searchTotalMatches());
        const auto idx   = mTerminal->searchSelectedIndex();
        const int  cur   = idx ? static_cast<int>(*idx) : -1;
        if (total != mSearchMatchCount || cur != mSearchCurrentIndex) {
            mSearchMatchCount   = total;
            mSearchCurrentIndex = cur;
            Q_EMIT searchChanged();
        }
    }

} // namespace loaf::terminal
