#pragma once

#include "GhosttyTerminal.hpp"
#include "PtySession.hpp"
#include "TerminalSync.hpp"

#include "qcolor.h"
#include "qelapsedtimer.h"
#include "qobject.h"
#include "qstring.h"
#include "qtimer.h"

#include <cstdint>

namespace loaf::terminal {

    // QML-facing terminal controller gluing CPtySession, CGhosttyTerminal, CTerminalSync, and CTerminalPalette.
    // Ownership: QML-parented QObject when instantiated inside TerminalPanel.qml.
    class CTerminalController : public QObject {
        Q_OBJECT

        Q_PROPERTY(bool running READ running NOTIFY runningChanged)
        Q_PROPERTY(QString title READ title NOTIFY titleChanged)
        Q_PROPERTY(QString cwd READ cwd NOTIFY cwdChanged)
        Q_PROPERTY(QString shellName READ shellName NOTIFY runningChanged)
        Q_PROPERTY(QString syncMode READ syncMode WRITE setSyncMode NOTIFY syncModeChanged)
        Q_PROPERTY(QString syncState READ syncState NOTIFY syncStateChanged)
        Q_PROPERTY(QString pendingSyncDir READ pendingSyncDir NOTIFY syncStateChanged)
        Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
        Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchChanged)
        Q_PROPERTY(int searchMatchCount READ searchMatchCount NOTIFY searchChanged)
        Q_PROPERTY(int searchCurrentIndex READ searchCurrentIndex NOTIFY searchChanged)
        Q_PROPERTY(QString hoveredHyperlink READ hoveredHyperlink NOTIFY hoveredHyperlinkChanged)
        Q_PROPERTY(bool unsafePastePending READ unsafePastePending NOTIFY unsafePasteChanged)
        Q_PROPERTY(int unsafePasteLineCount READ unsafePasteLineCount NOTIFY unsafePasteChanged)
        Q_PROPERTY(int scrollTotal READ scrollTotal NOTIFY scrollbarChanged)
        Q_PROPERTY(int scrollOffset READ scrollOffset NOTIFY scrollbarChanged)
        Q_PROPERTY(int scrollPageLen READ scrollPageLen NOTIFY scrollbarChanged)
        Q_PROPERTY(bool isAtBottom READ isAtBottom NOTIFY scrollbarChanged)
        Q_PROPERTY(int bellCounter READ bellCounter NOTIFY bellCounterChanged)

      public:
        explicit CTerminalController(QObject* parent = nullptr);
        ~CTerminalController() override;

        [[nodiscard]] CGhosttyTerminal* terminal() const noexcept {
            return mTerminal;
        }
        [[nodiscard]] CPtySession* pty() const noexcept {
            return mPty;
        }

        [[nodiscard]] bool running() const noexcept {
            return mPty && mPty->isRunning();
        }
        [[nodiscard]] QString title() const {
            return mTitle;
        }
        [[nodiscard]] QString cwd() const {
            return mCwd;
        }
        [[nodiscard]] QString shellName() const;
        [[nodiscard]] QString syncMode() const {
            return CTerminalSync::syncModeToString(mSync.syncMode());
        }
        void                  setSyncMode(const QString& mode);
        [[nodiscard]] QString syncState() const {
            return CTerminalSync::syncStateToString(mSync.syncState());
        }
        [[nodiscard]] QString pendingSyncDir() const {
            return mSync.pendingDirectory();
        }
        [[nodiscard]] bool hasSelection() const {
            return mTerminal && mTerminal->hasSelection();
        }
        [[nodiscard]] QString searchQuery() const {
            return mSearchQuery;
        }
        [[nodiscard]] int searchMatchCount() const {
            return mSearchMatchCount;
        }
        [[nodiscard]] int searchCurrentIndex() const {
            return mSearchCurrentIndex;
        }
        [[nodiscard]] QString hoveredHyperlink() const {
            return mHoveredHyperlink;
        }
        void               setHoveredHyperlink(const QString& uri);
        [[nodiscard]] bool unsafePastePending() const noexcept {
            return !mPendingUnsafePaste.isEmpty();
        }
        [[nodiscard]] int unsafePasteLineCount() const noexcept {
            return mPendingUnsafePasteLines;
        }
        [[nodiscard]] int scrollTotal() const noexcept {
            return mScrollTotal;
        }
        [[nodiscard]] int scrollOffset() const noexcept {
            return mScrollOffset;
        }
        [[nodiscard]] int scrollPageLen() const noexcept {
            return mScrollPageLen;
        }
        [[nodiscard]] bool isAtBottom() const noexcept {
            return mIsAtBottom;
        }
        [[nodiscard]] int bellCounter() const noexcept {
            return mBellCounter;
        }

        Q_INVOKABLE bool start(const QString& initialDir, const QString& locationKind, const QString& shellOverride = {});
        Q_INVOKABLE void restart();
        Q_INVOKABLE void stop();
        Q_INVOKABLE void setLoafLocation(const QString& path, const QString& locationKind);
        Q_INVOKABLE void applyTheme(const QString& accentName, bool isDark, const QColor& background, const QColor& foreground, const QColor& primary, const QColor& muted);
        Q_INVOKABLE void setScrollbackMb(int megabytes);
        Q_INVOKABLE void setCursorOptions(const QString& style, bool blink);
        Q_INVOKABLE void setAllowOsc52Write(bool allow);

        Q_INVOKABLE void copySelection();
        Q_INVOKABLE void pasteClipboard(bool forceUnsafe = false);
        Q_INVOKABLE void pastePrimarySelection();
        Q_INVOKABLE void cancelUnsafePaste();
        Q_INVOKABLE void clearScrollback();
        Q_INVOKABLE void syncNow();
        Q_INVOKABLE void openInDirectory(const QString& dir);

        Q_INVOKABLE void setSearchQuery(const QString& query);
        Q_INVOKABLE void searchNext();
        Q_INVOKABLE void searchPrev();
        Q_INVOKABLE void clearSearch();

        Q_INVOKABLE void scrollToBottom();
        Q_INVOKABLE void scrollToRow(int row);
        Q_INVOKABLE void jumpToPreviousPrompt();
        Q_INVOKABLE void jumpToNextPrompt();
        Q_INVOKABLE void activateHyperlink(const QString& uri);

        void             resizeTerminal(uint16_t cols, uint16_t rows, uint32_t cellWidthPx, uint32_t cellHeightPx);
        void             sendInputBytes(const QByteArray& bytes, bool scrollToBottomFirst = true);
        void             notifySelectionChanged();
        void             refreshScrollbarState();

      Q_SIGNALS:
        void runningChanged();
        void titleChanged();
        void cwdChanged();
        void syncModeChanged();
        void syncStateChanged();
        void selectionChanged();
        void searchChanged();
        void hoveredHyperlinkChanged();
        void unsafePasteChanged();
        void scrollbarChanged();
        void bellCounterChanged();
        void frameUpdated();
        void fullRedrawRequested();
        void navigateLoafRequested(const QString& localDir);
        void toastRequested(const QString& kind, const QString& text);

      private:
        void              onPtyData(const QByteArray& data);
        void              onPtyExited(int exitCode);
        void              onTerminalPwdChanged(const QString& localDir);
        void              onPromptStateChanged(EPromptState state, bool hasExitCode, int exitCode);
        void              flushDebouncedLoafLocation();
        void              updateSearchMetrics();
        void              writePasteText(const QString& text, bool forceUnsafe);

        CGhosttyTerminal* mTerminal = nullptr;
        CPtySession*      mPty      = nullptr;
        CTerminalSync     mSync;
        QElapsedTimer     mClock;
        QTimer            mLoafSyncDebounce;
        QTimer            mRenderHoldWatchdog;

        QString           mTitle;
        QString           mCwd;
        QString           mShellOverride;
        QString           mLastLoafPath;
        QString           mLastLoafKind;
        QString           mSearchQuery;
        QString           mHoveredHyperlink;
        QString           mPendingUnsafePaste;
        int               mPendingUnsafePasteLines = 0;
        int               mSearchMatchCount        = 0;
        int               mSearchCurrentIndex      = -1;
        int               mScrollTotal             = 0;
        int               mScrollOffset            = 0;
        int               mScrollPageLen           = 0;
        int               mBellCounter             = 0;
        bool              mIsAtBottom              = true;
        bool              mAllowOsc52Write         = true;
        uint16_t          mCols                    = 80;
        uint16_t          mRows                    = 24;
        uint32_t          mCellWidthPx             = 8;
        uint32_t          mCellHeightPx            = 16;
    };

} // namespace loaf::terminal
