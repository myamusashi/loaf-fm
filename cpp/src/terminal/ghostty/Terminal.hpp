#pragma once

#include "qbytearray.h"
#include "qcolor.h"
#include "qimage.h"
#include "qnamespace.h"
#include "qobject.h"
#include "qstring.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace loaf::terminal {

    struct SGhosttyTerminalState;

    enum class EPromptState {
        Unknown = 0,
        Prompt,
        Input,
        Running,
        Finished,
    };

    enum class ECursorStyle {
        Bar = 0,
        Block,
        Underline,
        BlockHollow,
    };

    enum class EUnderlineStyle {
        None = 0,
        Single,
        Double,
        Curly,
        Dotted,
        Dashed,
    };

    enum class EDirtyState {
        Clean = 0,
        Partial,
        Full,
    };

    enum class EImageLayer {
        BelowBackground = 0,
        BelowText,
        AboveText,
    };

    struct SScrollbarState {
        uint64_t total  = 0;
        uint64_t offset = 0;
        uint64_t len    = 0;
    };

    struct SCellData {
        QString         text;
        QColor          fg;
        QColor          bg;
        QColor          underlineColor;
        bool            hasExplicitBg   = false;
        bool            hasExplicitFg   = false;
        bool            hasUnderlineClr = false;
        bool            bold            = false;
        bool            italic          = false;
        bool            faint           = false;
        bool            inverse         = false;
        bool            invisible       = false;
        bool            strikethrough   = false;
        bool            overline        = false;
        bool            selected        = false;
        bool            wide            = false;
        bool            wideSpacerTail  = false;
        bool            hasHyperlink    = false;
        EUnderlineStyle underline       = EUnderlineStyle::None;
    };

    struct SRenderRow {
        uint16_t               row = 0;
        std::vector<SCellData> cells;
    };

    struct SCursorState {
        bool         inViewport    = false;
        uint16_t     col           = 0;
        uint16_t     row           = 0;
        bool         wideTail      = false;
        bool         visible       = true;
        bool         blinking      = false;
        bool         passwordInput = false;
        ECursorStyle style         = ECursorStyle::Block;
    };

    struct SRenderColors {
        QColor background;
        QColor foreground;
        QColor cursor;
        bool   hasExplicitCursor = false;
    };

    struct SImagePlacement {
        uint32_t    imageId      = 0;
        uint64_t    generation   = 0;
        EImageLayer layer        = EImageLayer::BelowText;
        int32_t     zIndex       = 0;
        int32_t     col          = 0;
        int32_t     row          = 0;
        uint32_t    cellOffsetX  = 0;
        uint32_t    cellOffsetY  = 0;
        uint32_t    pixelWidth   = 0;
        uint32_t    pixelHeight  = 0;
        uint32_t    sourceX      = 0;
        uint32_t    sourceY      = 0;
        uint32_t    sourceWidth  = 0;
        uint32_t    sourceHeight = 0;
    };

    struct SSearchHighlight {
        uint16_t row        = 0;
        uint16_t startCol   = 0;
        uint16_t endCol     = 0;
        bool     isSelected = false;
    };

    struct SPaletteConfig {
        QColor                 background;
        QColor                 foreground;
        QColor                 cursor;
        std::array<QColor, 16> ansi16;
        bool                   isDark = true;
    };

    // Single-threaded RAII wrapper over libghostty-vt (terminal, render state, encoders, selection, search, formatter).
    // Ownership: QObject parented by CTerminalController (or stack-allocated in unit tests).
    class CGhosttyTerminal : public QObject {
        Q_OBJECT

      public:
        explicit CGhosttyTerminal(uint16_t cols = 80, uint16_t rows = 24, QObject* parent = nullptr);
        ~CGhosttyTerminal() override;

        CGhosttyTerminal(const CGhosttyTerminal&)                        = delete;
        CGhosttyTerminal&             operator=(const CGhosttyTerminal&) = delete;

        [[nodiscard]] bool            isValid() const noexcept;
        [[nodiscard]] uint16_t        cols() const noexcept;
        [[nodiscard]] uint16_t        rows() const noexcept;
        [[nodiscard]] bool            isRenderHeld() const noexcept;

        void                          writeVt(std::span<const uint8_t> bytes);
        void                          resize(uint16_t cols, uint16_t rows, uint32_t cellWidthPx, uint32_t cellHeightPx);
        void                          reset();
        void                          setScrollbackMaxBytes(size_t maxBytes);
        void                          setDefaultCursor(ECursorStyle style, bool blink);
        void                          applyPalette(const SPaletteConfig& palette);

        void                          scrollByRows(intptr_t delta);
        void                          scrollToRow(size_t row);
        void                          scrollToTop();
        void                          scrollToBottom();
        void                          scrollByPrompt(intptr_t delta);
        [[nodiscard]] SScrollbarState scrollbarState() const;
        [[nodiscard]] bool            isViewportActive() const;

        [[nodiscard]] EDirtyState     updateRenderState();
        [[nodiscard]] SRenderColors   renderColors() const;
        [[nodiscard]] SCursorState    renderCursor() const;
        void                          readDirtyRows(std::vector<SRenderRow>& outRows) const;
        void                          cleanRenderState();

        [[nodiscard]] uint64_t        imagePlacementsGeneration() const;
        void                          readImagePlacements(std::vector<SImagePlacement>& outPlacements) const;
        [[nodiscard]] bool            copyImagePixels(uint32_t imageId, QImage& outImage) const;

        [[nodiscard]] QByteArray      encodeKey(int qtKey, Qt::KeyboardModifiers mods, const QString& text, bool isPress, bool isRepeat);
        [[nodiscard]] QByteArray      encodeMouse(int action, int qtButton, Qt::KeyboardModifiers mods, float xPx, float yPx, uint32_t screenW, uint32_t screenH, uint32_t cellW,
                                                  uint32_t cellH, bool anyButtonPressed);
        [[nodiscard]] bool            isMouseTrackingActive() const;
        [[nodiscard]] QByteArray      encodeFocus(bool focused) const;
        [[nodiscard]] bool            isBracketedPasteActive() const;
        [[nodiscard]] bool            isPasteSafe(const QString& text) const;
        [[nodiscard]] QByteArray      encodePaste(const QString& text) const;

        void                          selectionPress(uint16_t col, uint16_t row, double xPx, double yPx, uint64_t timeNs);
        void                          selectionDrag(uint16_t col, uint16_t row, double xPx, double yPx, uint32_t cellWidthPx, uint32_t screenHeightPx, bool rectangle);
        void                          selectionRelease(std::optional<std::pair<uint16_t, uint16_t>> cell);
        void                          clearSelection();
        [[nodiscard]] bool            hasSelection() const;
        [[nodiscard]] QString         selectedText() const;
        [[nodiscard]] QString         allText() const;

        [[nodiscard]] QString         hyperlinkAt(uint16_t col, uint16_t row) const;

        void                          setSearchQuery(const QString& query);
        bool                          searchNext();
        bool                          searchPrev();
        [[nodiscard]] size_t          searchTotalMatches() const;
        [[nodiscard]] std::optional<size_t>         searchSelectedIndex() const;
        [[nodiscard]] std::vector<SSearchHighlight> viewportSearchHighlights() const;

        [[nodiscard]] QString                       title() const;
        [[nodiscard]] QString                       pwd() const;
        [[nodiscard]] EPromptState                  promptState() const noexcept {
            return mPromptState;
        }
        [[nodiscard]] bool           cursorAtPrompt() const;

        [[nodiscard]] static QString decodeOsc7Pwd(const QString& rawPwd);

        // Internal callback sinks invoked from static C trampolines during writeVt().
        void               handleWritePty(const uint8_t* data, size_t len);
        void               handleBell();
        void               handleTitleChanged();
        void               handlePwdChanged();
        void               handleRenderHold(bool held);
        void               handleSemanticPrompt(EPromptState state, bool hasExitCode, int exitCode);
        void               handleClipboardWrite(const QString& text, bool primarySelection);
        void               handleDesktopNotification(const QString& title, const QString& body);
        void               handleReset();
        [[nodiscard]] bool isDarkTheme() const noexcept;

      Q_SIGNALS:
        void ptyWriteRequested(const QByteArray& data);
        void titleChanged(const QString& title);
        void pwdChanged(const QString& localPath);
        void promptStateChanged(loaf::terminal::EPromptState state, bool hasExitCode, int exitCode);
        void bellRang();
        void renderHoldChanged(bool held);
        void clipboardWriteRequested(const QString& text, bool primarySelection);
        void desktopNotificationRequested(const QString& title, const QString& body);
        void terminalReset();

      private:
        void                                   flushDeferredEffects();
        void                                   installCallbacks();

        std::unique_ptr<SGhosttyTerminalState> mState;
        EPromptState                           mPromptState = EPromptState::Unknown;
        QString                                mLastTitle;
        QString                                mLastPwd;
        bool                                   mInVtWrite = false;
        std::vector<QByteArray>                mPendingPtyWrites;
    };

} // namespace loaf::terminal
