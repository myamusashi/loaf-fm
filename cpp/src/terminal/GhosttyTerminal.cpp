#include "GhosttyTerminal.hpp"

#include "GhosttyHandle.hpp"
#include "GhosttyKeyMap.hpp"

#include "qhostinfo.h"
#include "qurl.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace loaf::terminal {

    namespace {

        constexpr size_t              kDefaultScrollbackBytes = 10u * 1024u * 1024u;
        constexpr uint64_t            kDefaultKittyImageLimit = 32ULL * 1024ULL * 1024ULL;
        constexpr char                kXtVersionString[]      = "loaf " LOAF_VERSION;
        constexpr char                kTerminfoName[]         = "xterm-256color";

        [[nodiscard]] GhosttyColorRgb toGhosttyRgb(const QColor& c) noexcept {
            return GhosttyColorRgb{
                .r = static_cast<uint8_t>(std::clamp(c.red(), 0, 255)),
                .g = static_cast<uint8_t>(std::clamp(c.green(), 0, 255)),
                .b = static_cast<uint8_t>(std::clamp(c.blue(), 0, 255)),
            };
        }

        [[nodiscard]] QColor fromGhosttyRgb(const GhosttyColorRgb& rgb) noexcept {
            return QColor(rgb.r, rgb.g, rgb.b);
        }

        [[nodiscard]] QColor resolveStyleColor(const GhosttyStyleColor& color, const GhosttyColorRgb (&palette)[256], bool& hasColor) noexcept {
            switch (color.tag) {
                case GHOSTTY_STYLE_COLOR_PALETTE: hasColor = true; return fromGhosttyRgb(palette[color.value.palette]);
                case GHOSTTY_STYLE_COLOR_RGB: hasColor = true; return fromGhosttyRgb(color.value.rgb);
                default: hasColor = false; return {};
            }
        }

        [[nodiscard]] ECursorStyle mapCursorStyle(GhosttyCursorStyle style) noexcept {
            switch (style) {
                case GHOSTTY_CURSOR_STYLE_BAR: return ECursorStyle::Bar;
                case GHOSTTY_CURSOR_STYLE_UNDERLINE: return ECursorStyle::Underline;
                case GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW: return ECursorStyle::BlockHollow;
                default: return ECursorStyle::Block;
            }
        }

        [[nodiscard]] GhosttyCursorStyle toGhosttyCursorStyle(ECursorStyle style) noexcept {
            switch (style) {
                case ECursorStyle::Bar: return GHOSTTY_CURSOR_STYLE_BAR;
                case ECursorStyle::Underline: return GHOSTTY_CURSOR_STYLE_UNDERLINE;
                case ECursorStyle::BlockHollow: return GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW;
                default: return GHOSTTY_CURSOR_STYLE_BLOCK;
            }
        }

        [[nodiscard]] EUnderlineStyle mapUnderlineStyle(int style) noexcept {
            switch (style) {
                case GHOSTTY_SGR_UNDERLINE_SINGLE: return EUnderlineStyle::Single;
                case GHOSTTY_SGR_UNDERLINE_DOUBLE: return EUnderlineStyle::Double;
                case GHOSTTY_SGR_UNDERLINE_CURLY: return EUnderlineStyle::Curly;
                case GHOSTTY_SGR_UNDERLINE_DOTTED: return EUnderlineStyle::Dotted;
                case GHOSTTY_SGR_UNDERLINE_DASHED: return EUnderlineStyle::Dashed;
                default: return EUnderlineStyle::None;
            }
        }

        void fillDefault256Cube(GhosttyColorRgb (&palette)[256], const std::array<QColor, 16>& ansi16) noexcept {
            for (size_t i = 0; i < 16; ++i)
                palette[i] = toGhosttyRgb(ansi16[i]);

            constexpr std::array<uint8_t, 6> kLevels = {0, 95, 135, 175, 215, 255};
            size_t                           idx     = 16;
            for (uint8_t r : kLevels) {
                for (uint8_t g : kLevels) {
                    for (uint8_t b : kLevels)
                        palette[idx++] = GhosttyColorRgb{.r = r, .g = g, .b = b};
                }
            }
            for (uint8_t i = 0; i < 24; ++i) {
                const auto v   = static_cast<uint8_t>(8 + i * 10);
                palette[idx++] = GhosttyColorRgb{.r = v, .g = v, .b = v};
            }
        }

        void onWritePty(GhosttyTerminal /*terminal*/, void* userdata, const uint8_t* data, size_t len) {
            if (auto* self = static_cast<CGhosttyTerminal*>(userdata))
                self->handleWritePty(data, len);
        }

        void onBell(GhosttyTerminal /*terminal*/, void* userdata) {
            if (auto* self = static_cast<CGhosttyTerminal*>(userdata))
                self->handleBell();
        }

        void onTitleChanged(GhosttyTerminal /*terminal*/, void* userdata) {
            if (auto* self = static_cast<CGhosttyTerminal*>(userdata))
                self->handleTitleChanged();
        }

        void onPwdChanged(GhosttyTerminal /*terminal*/, void* userdata) {
            if (auto* self = static_cast<CGhosttyTerminal*>(userdata))
                self->handlePwdChanged();
        }

        void onRenderHold(GhosttyTerminal /*terminal*/, void* userdata, bool held) {
            if (auto* self = static_cast<CGhosttyTerminal*>(userdata))
                self->handleRenderHold(held);
        }

        void onReset(GhosttyTerminal /*terminal*/, void* userdata) {
            if (auto* self = static_cast<CGhosttyTerminal*>(userdata))
                self->handleReset();
        }

        void onSemanticPrompt(GhosttyTerminal /*terminal*/, void* userdata, const GhosttyTerminalSemanticPrompt* event) {
            auto* self = static_cast<CGhosttyTerminal*>(userdata);
            if (!self || !event)
                return;
            EPromptState state = EPromptState::Unknown;
            switch (event->kind) {
                case GHOSTTY_SEMANTIC_PROMPT_PROMPT_START: state = EPromptState::Prompt; break;
                case GHOSTTY_SEMANTIC_PROMPT_INPUT_START: state = EPromptState::Input; break;
                case GHOSTTY_SEMANTIC_PROMPT_OUTPUT_START: state = EPromptState::Running; break;
                case GHOSTTY_SEMANTIC_PROMPT_COMMAND_END: state = EPromptState::Finished; break;
                default: return;
            }
            self->handleSemanticPrompt(state, event->has_exit_code, static_cast<int>(event->exit_code));
        }

        bool onColorScheme(GhosttyTerminal /*terminal*/, void* userdata, GhosttyColorScheme* outScheme) {
            auto* self = static_cast<CGhosttyTerminal*>(userdata);
            if (!self || !outScheme)
                return false;
            *outScheme = self->isDarkTheme() ? GHOSTTY_COLOR_SCHEME_DARK : GHOSTTY_COLOR_SCHEME_LIGHT;
            return true;
        }

        bool onSizeReport(GhosttyTerminal /*terminal*/, void* userdata, GhosttySizeReportSize* outSize) {
            auto* self = static_cast<CGhosttyTerminal*>(userdata);
            if (!self || !outSize)
                return false;
            outSize->columns     = self->cols();
            outSize->rows        = self->rows();
            outSize->cell_width  = 8;
            outSize->cell_height = 16;
            return true;
        }

        GhosttyString onXtVersion(GhosttyTerminal /*terminal*/, void* /*userdata*/) {
            return GhosttyString{
                .ptr = reinterpret_cast<const uint8_t*>(kXtVersionString),
                .len = sizeof(kXtVersionString) - 1,
            };
        }

        void onClipboardWrite(GhosttyTerminal /*terminal*/, void* userdata, const GhosttyClipboardWrite* write) {
            if (!write)
                return;
            auto*                      self  = static_cast<CGhosttyTerminal*>(userdata);
            GhosttyClipboardWriteReply reply = GHOSTTY_INIT_SIZED(GhosttyClipboardWriteReply);
            reply.result                     = GHOSTTY_CLIPBOARD_WRITE_RESULT_UNSUPPORTED;

            if (self) {
                const bool primary = write->location == GHOSTTY_CLIPBOARD_LOCATION_PRIMARY || write->location == GHOSTTY_CLIPBOARD_LOCATION_SELECTION;
                if (write->contents_len == 0) {
                    self->handleClipboardWrite({}, primary);
                    reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
                } else if (write->contents) {
                    for (size_t i = 0; i < write->contents_len; ++i) {
                        const auto&      entry = write->contents[i];
                        const QByteArray mime(reinterpret_cast<const char*>(entry.mime.ptr), static_cast<qsizetype>(entry.mime.len));
                        if (mime.startsWith("text/plain") || mime.isEmpty()) {
                            const QString text = QString::fromUtf8(reinterpret_cast<const char*>(entry.data.ptr), static_cast<qsizetype>(entry.data.len));
                            self->handleClipboardWrite(text, primary);
                            reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
                            break;
                        }
                    }
                }
            }
            if (write->reply)
                write->reply(write, &reply);
        }

        void onDesktopNotification(GhosttyTerminal /*terminal*/, void* userdata, const GhosttyTerminalDesktopNotification* note) {
            auto* self = static_cast<CGhosttyTerminal*>(userdata);
            if (!self || !note)
                return;
            const QString title = note->title.ptr ? QString::fromUtf8(reinterpret_cast<const char*>(note->title.ptr), static_cast<qsizetype>(note->title.len)) : QString();
            const QString body  = note->body.ptr ? QString::fromUtf8(reinterpret_cast<const char*>(note->body.ptr), static_cast<qsizetype>(note->body.len)) : QString();
            self->handleDesktopNotification(title, body);
        }

    } // namespace

    CGhosttyTerminal::CGhosttyTerminal(uint16_t cols, uint16_t rows, QObject* parent) : QObject(parent), mState(std::make_unique<SGhosttyTerminalState>()) {
        mState->cols = std::max<uint16_t>(cols, 1);
        mState->rows = std::max<uint16_t>(rows, 1);

        GhosttyTerminal rawTerm = nullptr;
        if (ghostty_terminal_new(nullptr, &rawTerm, mState->cols, mState->rows) != GHOSTTY_SUCCESS || !rawTerm)
            return;
        mState->terminal.reset(rawTerm);

        GhosttyRenderState rawRender = nullptr;
        if (ghostty_render_state_new(nullptr, &rawRender) == GHOSTTY_SUCCESS)
            mState->renderState.reset(rawRender);

        GhosttyRenderStateRowIterator rawRowIter = nullptr;
        if (ghostty_render_state_row_iterator_new(nullptr, &rawRowIter) == GHOSTTY_SUCCESS)
            mState->rowIterator.reset(rawRowIter);

        GhosttyRenderStateRowCells rawRowCells = nullptr;
        if (ghostty_render_state_row_cells_new(nullptr, &rawRowCells) == GHOSTTY_SUCCESS)
            mState->rowCells.reset(rawRowCells);

        GhosttyRenderStateImageIterator rawImgIter = nullptr;
        if (ghostty_render_state_image_iterator_new(nullptr, &rawImgIter) == GHOSTTY_SUCCESS)
            mState->imageIterator.reset(rawImgIter);

        GhosttyKeyEncoder rawKeyEnc = nullptr;
        if (ghostty_key_encoder_new(nullptr, &rawKeyEnc) == GHOSTTY_SUCCESS)
            mState->keyEncoder.reset(rawKeyEnc);

        GhosttyKeyEvent rawKeyEv = nullptr;
        if (ghostty_key_event_new(nullptr, &rawKeyEv) == GHOSTTY_SUCCESS)
            mState->keyEvent.reset(rawKeyEv);

        GhosttyMouseEncoder rawMouseEnc = nullptr;
        if (ghostty_mouse_encoder_new(nullptr, &rawMouseEnc) == GHOSTTY_SUCCESS) {
            mState->mouseEncoder.reset(rawMouseEnc);
            const bool trackLastCell = true;
            ghostty_mouse_encoder_set(mState->mouseEncoder.get(), GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &trackLastCell);
        }

        GhosttyMouseEvent rawMouseEv = nullptr;
        if (ghostty_mouse_event_new(nullptr, &rawMouseEv) == GHOSTTY_SUCCESS)
            mState->mouseEvent.reset(rawMouseEv);

        GhosttySelectionGesture rawGesture = nullptr;
        if (ghostty_selection_gesture_new(nullptr, &rawGesture) == GHOSTTY_SUCCESS)
            mState->selectionGesture = SelectionGestureHandle(rawGesture, SGhosttySelectionGestureDeleter{mState->terminal.get()});

        GhosttySelectionGestureEvent rawEv = nullptr;
        if (ghostty_selection_gesture_event_new(nullptr, &rawEv, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS) == GHOSTTY_SUCCESS)
            mState->pressEvent.reset(rawEv);
        rawEv = nullptr;
        if (ghostty_selection_gesture_event_new(nullptr, &rawEv, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG) == GHOSTTY_SUCCESS)
            mState->dragEvent.reset(rawEv);
        rawEv = nullptr;
        if (ghostty_selection_gesture_event_new(nullptr, &rawEv, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE) == GHOSTTY_SUCCESS)
            mState->releaseEvent.reset(rawEv);

        GhosttySearch rawSearch = nullptr;
        if (ghostty_search_new(nullptr, &rawSearch, mState->terminal.get()) == GHOSTTY_SUCCESS)
            mState->search.reset(rawSearch);

        installCallbacks();
        setScrollbackMaxBytes(kDefaultScrollbackBytes);
    }

    CGhosttyTerminal::~CGhosttyTerminal() = default;

    void CGhosttyTerminal::installCallbacks() {
        GhosttyTerminal term = mState->terminal.get();
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_USERDATA, this);
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_WRITE_PTY, reinterpret_cast<const void*>(onWritePty));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_BELL, reinterpret_cast<const void*>(onBell));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, reinterpret_cast<const void*>(onTitleChanged));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_PWD_CHANGED, reinterpret_cast<const void*>(onPwdChanged));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_RENDER_HOLD, reinterpret_cast<const void*>(onRenderHold));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_SEMANTIC_PROMPT, reinterpret_cast<const void*>(onSemanticPrompt));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_SCHEME, reinterpret_cast<const void*>(onColorScheme));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_SIZE, reinterpret_cast<const void*>(onSizeReport));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_XTVERSION, reinterpret_cast<const void*>(onXtVersion));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, reinterpret_cast<const void*>(onClipboardWrite));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION, reinterpret_cast<const void*>(onDesktopNotification));
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_RESET, reinterpret_cast<const void*>(onReset));

        const GhosttyString terminfo{
            .ptr = reinterpret_cast<const uint8_t*>(kTerminfoName),
            .len = sizeof(kTerminfoName) - 1,
        };
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &terminfo);

        const uint64_t imageLimit = kDefaultKittyImageLimit;
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_KITTY_IMAGE_STORAGE_LIMIT, &imageLimit);
    }

    bool CGhosttyTerminal::isValid() const noexcept {
        return mState && mState->terminal && mState->renderState;
    }

    uint16_t CGhosttyTerminal::cols() const noexcept {
        return mState ? mState->cols : 0;
    }

    uint16_t CGhosttyTerminal::rows() const noexcept {
        return mState ? mState->rows : 0;
    }

    bool CGhosttyTerminal::isRenderHeld() const noexcept {
        return mState && mState->renderHeld;
    }

    bool CGhosttyTerminal::isDarkTheme() const noexcept {
        return mState ? mState->isDark : true;
    }

    void CGhosttyTerminal::writeVt(std::span<const uint8_t> bytes) {
        if (!isValid() || bytes.empty())
            return;
        mInVtWrite = true;
        ghostty_terminal_vt_write(mState->terminal.get(), bytes.data(), bytes.size());
        mInVtWrite = false;
        flushDeferredEffects();
    }

    void CGhosttyTerminal::flushDeferredEffects() {
        if (mPendingPtyWrites.empty())
            return;
        auto pending = std::move(mPendingPtyWrites);
        mPendingPtyWrites.clear();
        for (const auto& chunk : pending)
            Q_EMIT ptyWriteRequested(chunk);
    }

    void CGhosttyTerminal::resize(uint16_t cols, uint16_t rows, uint32_t cellWidthPx, uint32_t cellHeightPx) {
        if (!isValid())
            return;
        const uint16_t safeCols = std::max<uint16_t>(cols, 1);
        const uint16_t safeRows = std::max<uint16_t>(rows, 1);
        const uint32_t safeW    = std::max<uint32_t>(cellWidthPx, 1);
        const uint32_t safeH    = std::max<uint32_t>(cellHeightPx, 1);
        mState->cols            = safeCols;
        mState->rows            = safeRows;
        mState->cellWidthPx     = safeW;
        mState->cellHeightPx    = safeH;
        mInVtWrite              = true;
        ghostty_terminal_resize(mState->terminal.get(), safeCols, safeRows, safeW, safeH);
        mInVtWrite = false;
        flushDeferredEffects();
    }

    void CGhosttyTerminal::reset() {
        if (!isValid())
            return;
        mPromptState       = EPromptState::Unknown;
        mState->renderHeld = false;
        ghostty_terminal_reset(mState->terminal.get());
    }

    void CGhosttyTerminal::setScrollbackMaxBytes(size_t maxBytes) {
        if (!isValid())
            return;
        ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &maxBytes);
    }

    void CGhosttyTerminal::setDefaultCursor(ECursorStyle style, bool blink) {
        if (!isValid())
            return;
        const GhosttyCursorStyle mapped = toGhosttyCursorStyle(style);
        ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &mapped);
        ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_BLINK, &blink);
    }

    void CGhosttyTerminal::applyPalette(const SPaletteConfig& palette) {
        if (!isValid())
            return;
        const bool wasDark = mState->isDark;
        mState->isDark     = palette.isDark;

        const GhosttyColorRgb fg     = toGhosttyRgb(palette.foreground);
        const GhosttyColorRgb bg     = toGhosttyRgb(palette.background);
        const GhosttyColorRgb cursor = toGhosttyRgb(palette.cursor);

        GhosttyColorRgb       fullPalette[256]{};
        fillDefault256Cube(fullPalette, palette.ansi16);

        GhosttyTerminal term = mState->terminal.get();
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &fg);
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &bg);
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, &cursor);
        ghostty_terminal_set(term, GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, &fullPalette);

        if (wasDark != mState->isDark) {
            GhosttyTerminalModeConfig cfg{.mode = GHOSTTY_MODE_REPORT_COLOR_SCHEME, .value = false};
            if (ghostty_terminal_get(term, GHOSTTY_TERMINAL_DATA_MODE, &cfg) == GHOSTTY_SUCCESS && cfg.value) {
                std::array<uint8_t, 32>  buf{};
                size_t                   written = 0;
                const GhosttyColorScheme scheme  = mState->isDark ? GHOSTTY_COLOR_SCHEME_DARK : GHOSTTY_COLOR_SCHEME_LIGHT;
                if (ghostty_color_scheme_report_encode(scheme, buf.data(), buf.size(), &written) == GHOSTTY_SUCCESS && written > 0)
                    Q_EMIT ptyWriteRequested(QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<qsizetype>(written)));
            }
        }
    }

    void CGhosttyTerminal::scrollByRows(intptr_t delta) {
        if (!isValid() || delta == 0)
            return;
        GhosttyTerminalScrollViewport req{};
        req.tag         = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
        req.value.delta = delta;
        ghostty_terminal_scroll_viewport(mState->terminal.get(), req);
    }

    void CGhosttyTerminal::scrollToRow(size_t row) {
        if (!isValid())
            return;
        GhosttyTerminalScrollViewport req{};
        req.tag       = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW;
        req.value.row = row;
        ghostty_terminal_scroll_viewport(mState->terminal.get(), req);
    }

    void CGhosttyTerminal::scrollToTop() {
        if (!isValid())
            return;
        GhosttyTerminalScrollViewport req{};
        req.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_TOP;
        ghostty_terminal_scroll_viewport(mState->terminal.get(), req);
    }

    void CGhosttyTerminal::scrollToBottom() {
        if (!isValid())
            return;
        GhosttyTerminalScrollViewport req{};
        req.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM;
        ghostty_terminal_scroll_viewport(mState->terminal.get(), req);
    }

    void CGhosttyTerminal::scrollByPrompt(intptr_t delta) {
        if (!isValid() || delta == 0)
            return;
        GhosttyTerminalScrollViewport req{};
        req.tag                = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA_PROMPT;
        req.value.delta_prompt = delta;
        ghostty_terminal_scroll_viewport(mState->terminal.get(), req);
    }

    SScrollbarState CGhosttyTerminal::scrollbarState() const {
        SScrollbarState out{};
        if (!isValid())
            return out;
        GhosttyTerminalScrollbar raw{};
        if (ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_SCROLLBAR, &raw) == GHOSTTY_SUCCESS) {
            out.total  = raw.total;
            out.offset = raw.offset;
            out.len    = raw.len;
        }
        return out;
    }

    bool CGhosttyTerminal::isViewportActive() const {
        bool active = true;
        if (isValid())
            ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_VIEWPORT_ACTIVE, &active);
        return active;
    }

    EDirtyState CGhosttyTerminal::updateRenderState() {
        if (!isValid())
            return EDirtyState::Clean;
        if (ghostty_render_state_update(mState->renderState.get(), mState->terminal.get()) != GHOSTTY_SUCCESS)
            return EDirtyState::Clean;
        GhosttyRenderStateDirty dirty = GHOSTTY_RENDER_STATE_DIRTY_FALSE;
        ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_DIRTY, &dirty);
        if (dirty == GHOSTTY_RENDER_STATE_DIRTY_FULL)
            return EDirtyState::Full;
        if (dirty == GHOSTTY_RENDER_STATE_DIRTY_PARTIAL)
            return EDirtyState::Partial;
        return EDirtyState::Clean;
    }

    SRenderColors CGhosttyTerminal::renderColors() const {
        SRenderColors out{};
        if (!isValid())
            return out;
        GhosttyRenderStateColors raw = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
        if (ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_COLORS, &raw) == GHOSTTY_SUCCESS) {
            out.background        = fromGhosttyRgb(raw.background);
            out.foreground        = fromGhosttyRgb(raw.foreground);
            out.hasExplicitCursor = raw.cursor_has_value;
            if (raw.cursor_has_value)
                out.cursor = fromGhosttyRgb(raw.cursor);
        }
        return out;
    }

    SCursorState CGhosttyTerminal::renderCursor() const {
        SCursorState out{};
        if (!isValid())
            return out;
        GhosttyRenderStateCursor raw = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
        if (ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_CURSOR, &raw) == GHOSTTY_SUCCESS) {
            out.inViewport    = raw.viewport_has_value;
            out.col           = raw.viewport_has_value ? raw.viewport_x : 0;
            out.row           = raw.viewport_has_value ? raw.viewport_y : 0;
            out.wideTail      = raw.viewport_has_value && raw.wide_tail;
            out.visible       = raw.visible;
            out.blinking      = raw.blinking;
            out.passwordInput = raw.password_input;
            out.style         = mapCursorStyle(raw.visual_style);
        }
        return out;
    }

    void CGhosttyTerminal::readDirtyRows(std::vector<SRenderRow>& outRows) const {
        outRows.clear();
        if (!isValid() || !mState->rowIterator || !mState->rowCells)
            return;

        GhosttyRenderStateColors colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
        ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_COLORS, &colors);

        GhosttyRenderStateRowIterator rowIter = mState->rowIterator.get();
        if (ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rowIter) != GHOSTTY_SUCCESS)
            return;

        uint16_t                   rowY = 0;
        std::array<uint8_t, 64>    utf8Stack{};
        std::vector<uint8_t>       utf8Heap;
        GhosttyRenderStateRowCells rowCells = mState->rowCells.get();

        while (ghostty_render_state_row_iterator_next_dirty(rowIter, &rowY)) {
            SRenderRow rowOut{};
            rowOut.row = rowY;
            rowOut.cells.reserve(mState->cols);

            GhosttyRenderStateRowSelection rowSel    = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
            const bool                     hasRowSel = ghostty_render_state_row_get(rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &rowSel) == GHOSTTY_SUCCESS;

            if (ghostty_render_state_row_get(rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &rowCells) != GHOSTTY_SUCCESS)
                continue;

            uint16_t col = 0;
            while (ghostty_render_state_row_cells_next(rowCells)) {
                SCellData cell{};
                if (hasRowSel && col >= rowSel.start_x && col <= rowSel.end_x)
                    cell.selected = true;

                GhosttyCell rawCell = 0;
                if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW, &rawCell) == GHOSTTY_SUCCESS) {
                    GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
                    ghostty_cell_get(rawCell, GHOSTTY_CELL_DATA_WIDE, &wide);
                    cell.wide           = (wide == GHOSTTY_CELL_WIDE_WIDE);
                    cell.wideSpacerTail = (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL);

                    bool hasLink = false;
                    ghostty_cell_get(rawCell, GHOSTTY_CELL_DATA_HAS_HYPERLINK, &hasLink);
                    cell.hasHyperlink = hasLink;

                    bool hasText = false;
                    ghostty_cell_get(rawCell, GHOSTTY_CELL_DATA_HAS_TEXT, &hasText);
                    if (hasText && !cell.wideSpacerTail) {
                        GhosttyBuffer buf{.ptr = utf8Stack.data(), .cap = utf8Stack.size(), .len = 0};
                        GhosttyResult r = ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &buf);
                        if (r == GHOSTTY_SUCCESS && buf.len > 0) {
                            cell.text = QString::fromUtf8(reinterpret_cast<const char*>(utf8Stack.data()), static_cast<qsizetype>(buf.len));
                        } else if (r == GHOSTTY_OUT_OF_SPACE && buf.len > 0) {
                            utf8Heap.resize(buf.len);
                            GhosttyBuffer dyn{.ptr = utf8Heap.data(), .cap = utf8Heap.size(), .len = 0};
                            if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_UTF8, &dyn) == GHOSTTY_SUCCESS && dyn.len > 0)
                                cell.text = QString::fromUtf8(reinterpret_cast<const char*>(utf8Heap.data()), static_cast<qsizetype>(dyn.len));
                        }
                    }
                }

                GhosttyColorRgb bgRgb{};
                if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &bgRgb) == GHOSTTY_SUCCESS) {
                    cell.hasExplicitBg = true;
                    cell.bg            = fromGhosttyRgb(bgRgb);
                }
                GhosttyColorRgb fgRgb{};
                if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &fgRgb) == GHOSTTY_SUCCESS) {
                    cell.hasExplicitFg = true;
                    cell.fg            = fromGhosttyRgb(fgRgb);
                }

                bool hasStyling = false;
                if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING, &hasStyling) == GHOSTTY_SUCCESS && hasStyling) {
                    GhosttyStyle style{};
                    if (ghostty_render_state_row_cells_get(rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style) == GHOSTTY_SUCCESS) {
                        cell.bold           = (style.flags & GHOSTTY_STYLE_FLAG_BOLD) != 0;
                        cell.italic         = (style.flags & GHOSTTY_STYLE_FLAG_ITALIC) != 0;
                        cell.faint          = (style.flags & GHOSTTY_STYLE_FLAG_FAINT) != 0;
                        cell.inverse        = (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) != 0;
                        cell.invisible      = (style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE) != 0;
                        cell.strikethrough  = (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) != 0;
                        cell.overline       = (style.flags & GHOSTTY_STYLE_FLAG_OVERLINE) != 0;
                        cell.underline      = mapUnderlineStyle(GHOSTTY_STYLE_UNDERLINE(style));
                        cell.underlineColor = resolveStyleColor(style.underline_color, colors.palette, cell.hasUnderlineClr);
                    }
                }

                rowOut.cells.push_back(std::move(cell));
                ++col;
            }
            outRows.push_back(std::move(rowOut));
        }
    }

    void CGhosttyTerminal::cleanRenderState() {
        if (isValid())
            ghostty_render_state_clean(mState->renderState.get());
    }

    QString CGhosttyTerminal::title() const {
        if (!isValid())
            return {};
        GhosttyString raw{};
        if (ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_TITLE, &raw) == GHOSTTY_SUCCESS && raw.ptr && raw.len > 0)
            return QString::fromUtf8(reinterpret_cast<const char*>(raw.ptr), static_cast<qsizetype>(raw.len));
        return {};
    }

    QString CGhosttyTerminal::pwd() const {
        if (!isValid())
            return {};
        GhosttyString raw{};
        if (ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_PWD, &raw) == GHOSTTY_SUCCESS && raw.ptr && raw.len > 0)
            return decodeOsc7Pwd(QString::fromUtf8(reinterpret_cast<const char*>(raw.ptr), static_cast<qsizetype>(raw.len)));
        return {};
    }

    bool CGhosttyTerminal::cursorAtPrompt() const {
        bool atPrompt = false;
        if (isValid())
            ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_CURSOR_AT_PROMPT, &atPrompt);
        return atPrompt;
    }

    QString CGhosttyTerminal::decodeOsc7Pwd(const QString& rawPwd) {
        if (rawPwd.isEmpty())
            return {};
        if (rawPwd.startsWith(QLatin1Char('/')))
            return rawPwd;
        if (rawPwd.startsWith(QLatin1StringView("file://"), Qt::CaseInsensitive)) {
            const QUrl url(rawPwd);
            if (!url.isValid())
                return {};
            const QString host = url.host();
            if (!host.isEmpty() && host.compare(QLatin1StringView("localhost"), Qt::CaseInsensitive) != 0 && host.compare(QHostInfo::localHostName(), Qt::CaseInsensitive) != 0)
                return {};
            return url.path();
        }
        return {};
    }

    void CGhosttyTerminal::handleWritePty(const uint8_t* data, size_t len) {
        if (!data || len == 0)
            return;
        QByteArray chunk(reinterpret_cast<const char*>(data), static_cast<qsizetype>(len));
        if (mInVtWrite)
            mPendingPtyWrites.push_back(std::move(chunk));
        else
            Q_EMIT ptyWriteRequested(chunk);
    }

    void CGhosttyTerminal::handleBell() {
        Q_EMIT bellRang();
    }

    void CGhosttyTerminal::handleTitleChanged() {
        const QString next = title();
        if (next != mLastTitle) {
            mLastTitle = next;
            Q_EMIT titleChanged(next);
        }
    }

    void CGhosttyTerminal::handlePwdChanged() {
        const QString next = pwd();
        if (next != mLastPwd) {
            mLastPwd = next;
            Q_EMIT pwdChanged(next);
        }
    }

    void CGhosttyTerminal::handleRenderHold(bool held) {
        if (mState && mState->renderHeld != held) {
            mState->renderHeld = held;
            Q_EMIT renderHoldChanged(held);
        }
    }

    void CGhosttyTerminal::handleSemanticPrompt(EPromptState state, bool hasExitCode, int exitCode) {
        mPromptState = state;
        Q_EMIT promptStateChanged(state, hasExitCode, exitCode);
    }

    void CGhosttyTerminal::handleClipboardWrite(const QString& text, bool primarySelection) {
        Q_EMIT clipboardWriteRequested(text, primarySelection);
    }

    void CGhosttyTerminal::handleDesktopNotification(const QString& title, const QString& body) {
        Q_EMIT desktopNotificationRequested(title, body);
    }

    void CGhosttyTerminal::handleReset() {
        mPromptState = EPromptState::Unknown;
        mLastTitle.clear();
        mLastPwd.clear();
        if (mState)
            mState->renderHeld = false;
        Q_EMIT terminalReset();
    }

} // namespace loaf::terminal
