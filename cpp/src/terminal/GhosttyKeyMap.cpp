#include "GhosttyKeyMap.hpp"

#include <array>
#include <string>
#include <vector>

namespace loaf::terminal {

    namespace {

        [[nodiscard]] uint32_t unshiftedAsciiCodepoint(int qtKey) noexcept {
            if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
                return static_cast<uint32_t>('a' + (qtKey - Qt::Key_A));
            if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
                return static_cast<uint32_t>('0' + (qtKey - Qt::Key_0));
            switch (qtKey) {
                case Qt::Key_Space: return ' ';
                case Qt::Key_Minus:
                case Qt::Key_Underscore: return '-';
                case Qt::Key_Equal:
                case Qt::Key_Plus: return '=';
                case Qt::Key_BracketLeft:
                case Qt::Key_BraceLeft: return '[';
                case Qt::Key_BracketRight:
                case Qt::Key_BraceRight: return ']';
                case Qt::Key_Backslash:
                case Qt::Key_Bar: return '\\';
                case Qt::Key_Semicolon:
                case Qt::Key_Colon: return ';';
                case Qt::Key_Apostrophe:
                case Qt::Key_QuoteDbl: return '\'';
                case Qt::Key_Comma:
                case Qt::Key_Less: return ',';
                case Qt::Key_Period:
                case Qt::Key_Greater: return '.';
                case Qt::Key_Slash:
                case Qt::Key_Question: return '/';
                case Qt::Key_QuoteLeft:
                case Qt::Key_AsciiTilde: return '`';
                default: return 0;
            }
        }

        [[nodiscard]] bool isControlOnlyText(const QString& text) noexcept {
            if (text.isEmpty())
                return true;
            if (text.size() == 1) {
                const uint16_t code = text.at(0).unicode();
                if (code <= 0x1Fu || code == 0x7Fu)
                    return true;
            }
            return false;
        }

    } // namespace

    GhosttyMods mapQtModsToGhostty(Qt::KeyboardModifiers mods) noexcept {
        GhosttyMods out = 0;
        if (mods & Qt::ShiftModifier)
            out |= GHOSTTY_MODS_SHIFT;
        if (mods & Qt::ControlModifier)
            out |= GHOSTTY_MODS_CTRL;
        if (mods & Qt::AltModifier)
            out |= GHOSTTY_MODS_ALT;
        if (mods & Qt::MetaModifier)
            out |= GHOSTTY_MODS_SUPER;
        return out;
    }

    GhosttyKey mapQtKeyToGhostty(int qtKey, Qt::KeyboardModifiers mods) noexcept {
        const bool keypad = (mods & Qt::KeypadModifier) != 0;
        if (keypad) {
            if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
                return static_cast<GhosttyKey>(GHOSTTY_KEY_NUMPAD_0 + (qtKey - Qt::Key_0));
            switch (qtKey) {
                case Qt::Key_Enter:
                case Qt::Key_Return: return GHOSTTY_KEY_NUMPAD_ENTER;
                case Qt::Key_Plus: return GHOSTTY_KEY_NUMPAD_ADD;
                case Qt::Key_Minus: return GHOSTTY_KEY_NUMPAD_SUBTRACT;
                case Qt::Key_Asterisk: return GHOSTTY_KEY_NUMPAD_MULTIPLY;
                case Qt::Key_Slash: return GHOSTTY_KEY_NUMPAD_DIVIDE;
                case Qt::Key_Period: return GHOSTTY_KEY_NUMPAD_DECIMAL;
                case Qt::Key_Equal: return GHOSTTY_KEY_NUMPAD_EQUAL;
                default: break;
            }
        }

        if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
            return static_cast<GhosttyKey>(GHOSTTY_KEY_A + (qtKey - Qt::Key_A));
        if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
            return static_cast<GhosttyKey>(GHOSTTY_KEY_DIGIT_0 + (qtKey - Qt::Key_0));
        if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24)
            return static_cast<GhosttyKey>(GHOSTTY_KEY_F1 + (qtKey - Qt::Key_F1));

        switch (qtKey) {
            case Qt::Key_Return:
            case Qt::Key_Enter: return GHOSTTY_KEY_ENTER;
            case Qt::Key_Escape: return GHOSTTY_KEY_ESCAPE;
            case Qt::Key_Backspace: return GHOSTTY_KEY_BACKSPACE;
            case Qt::Key_Tab:
            case Qt::Key_Backtab: return GHOSTTY_KEY_TAB;
            case Qt::Key_Space: return GHOSTTY_KEY_SPACE;
            case Qt::Key_Insert: return GHOSTTY_KEY_INSERT;
            case Qt::Key_Delete: return GHOSTTY_KEY_DELETE;
            case Qt::Key_Home: return GHOSTTY_KEY_HOME;
            case Qt::Key_End: return GHOSTTY_KEY_END;
            case Qt::Key_PageUp: return GHOSTTY_KEY_PAGE_UP;
            case Qt::Key_PageDown: return GHOSTTY_KEY_PAGE_DOWN;
            case Qt::Key_Left: return GHOSTTY_KEY_ARROW_LEFT;
            case Qt::Key_Right: return GHOSTTY_KEY_ARROW_RIGHT;
            case Qt::Key_Up: return GHOSTTY_KEY_ARROW_UP;
            case Qt::Key_Down: return GHOSTTY_KEY_ARROW_DOWN;
            case Qt::Key_Minus:
            case Qt::Key_Underscore: return GHOSTTY_KEY_MINUS;
            case Qt::Key_Equal:
            case Qt::Key_Plus: return GHOSTTY_KEY_EQUAL;
            case Qt::Key_BracketLeft:
            case Qt::Key_BraceLeft: return GHOSTTY_KEY_BRACKET_LEFT;
            case Qt::Key_BracketRight:
            case Qt::Key_BraceRight: return GHOSTTY_KEY_BRACKET_RIGHT;
            case Qt::Key_Backslash:
            case Qt::Key_Bar: return GHOSTTY_KEY_BACKSLASH;
            case Qt::Key_Semicolon:
            case Qt::Key_Colon: return GHOSTTY_KEY_SEMICOLON;
            case Qt::Key_Apostrophe:
            case Qt::Key_QuoteDbl: return GHOSTTY_KEY_QUOTE;
            case Qt::Key_QuoteLeft:
            case Qt::Key_AsciiTilde: return GHOSTTY_KEY_BACKQUOTE;
            case Qt::Key_Comma:
            case Qt::Key_Less: return GHOSTTY_KEY_COMMA;
            case Qt::Key_Period:
            case Qt::Key_Greater: return GHOSTTY_KEY_PERIOD;
            case Qt::Key_Slash:
            case Qt::Key_Question: return GHOSTTY_KEY_SLASH;
            case Qt::Key_Exclam: return GHOSTTY_KEY_DIGIT_1;
            case Qt::Key_At: return GHOSTTY_KEY_DIGIT_2;
            case Qt::Key_NumberSign: return GHOSTTY_KEY_DIGIT_3;
            case Qt::Key_Dollar: return GHOSTTY_KEY_DIGIT_4;
            case Qt::Key_Percent: return GHOSTTY_KEY_DIGIT_5;
            case Qt::Key_AsciiCircum: return GHOSTTY_KEY_DIGIT_6;
            case Qt::Key_Ampersand: return GHOSTTY_KEY_DIGIT_7;
            case Qt::Key_Asterisk: return GHOSTTY_KEY_DIGIT_8;
            case Qt::Key_ParenLeft: return GHOSTTY_KEY_DIGIT_9;
            case Qt::Key_ParenRight: return GHOSTTY_KEY_DIGIT_0;
            case Qt::Key_Shift: return GHOSTTY_KEY_SHIFT_LEFT;
            case Qt::Key_Control: return GHOSTTY_KEY_CONTROL_LEFT;
            case Qt::Key_Alt: return GHOSTTY_KEY_ALT_LEFT;
            case Qt::Key_Meta: return GHOSTTY_KEY_META_LEFT;
            case Qt::Key_CapsLock: return GHOSTTY_KEY_CAPS_LOCK;
            case Qt::Key_NumLock: return GHOSTTY_KEY_NUM_LOCK;
            case Qt::Key_ScrollLock: return GHOSTTY_KEY_SCROLL_LOCK;
            case Qt::Key_Print: return GHOSTTY_KEY_PRINT_SCREEN;
            case Qt::Key_Pause: return GHOSTTY_KEY_PAUSE;
            case Qt::Key_Menu: return GHOSTTY_KEY_CONTEXT_MENU;
            default: return GHOSTTY_KEY_UNIDENTIFIED;
        }
    }

    GhosttyMouseButton mapQtMouseButtonToGhostty(int qtButton) noexcept {
        switch (qtButton) {
            case Qt::LeftButton: return GHOSTTY_MOUSE_BUTTON_LEFT;
            case Qt::RightButton: return GHOSTTY_MOUSE_BUTTON_RIGHT;
            case Qt::MiddleButton: return GHOSTTY_MOUSE_BUTTON_MIDDLE;
            case Qt::BackButton: return GHOSTTY_MOUSE_BUTTON_FOUR;
            case Qt::ForwardButton: return GHOSTTY_MOUSE_BUTTON_FIVE;
            case 0x100: return GHOSTTY_MOUSE_BUTTON_FOUR;  // synthetic wheel up
            case 0x101: return GHOSTTY_MOUSE_BUTTON_FIVE;  // synthetic wheel down
            case 0x102: return GHOSTTY_MOUSE_BUTTON_SIX;   // synthetic wheel left
            case 0x103: return GHOSTTY_MOUSE_BUTTON_SEVEN; // synthetic wheel right
            default: return GHOSTTY_MOUSE_BUTTON_UNKNOWN;
        }
    }

    QByteArray encodeGhosttyKey(SGhosttyTerminalState& state, int qtKey, Qt::KeyboardModifiers mods, const QString& text, bool isPress, bool isRepeat) {
        if (!state.terminal || !state.keyEncoder || !state.keyEvent)
            return {};

        ghostty_key_encoder_set_from_terminal(state.keyEncoder.get(), state.terminal.get());

        const GhosttyKeyAction action = !isPress ? GHOSTTY_KEY_ACTION_RELEASE : (isRepeat ? GHOSTTY_KEY_ACTION_REPEAT : GHOSTTY_KEY_ACTION_PRESS);
        ghostty_key_event_set_action(state.keyEvent.get(), action);
        ghostty_key_event_set_key(state.keyEvent.get(), mapQtKeyToGhostty(qtKey, mods));
        ghostty_key_event_set_mods(state.keyEvent.get(), mapQtModsToGhostty(mods));
        ghostty_key_event_set_composing(state.keyEvent.get(), false);

        const uint32_t unshifted = unshiftedAsciiCodepoint(qtKey);
        ghostty_key_event_set_unshifted_codepoint(state.keyEvent.get(), unshifted);

        // Shift was consumed if printable text was produced with Shift (and without Ctrl/Alt/Meta).
        GhosttyMods consumed       = 0;
        const bool  hasNonShiftMod = (mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
        if ((mods & Qt::ShiftModifier) && !hasNonShiftMod && !isControlOnlyText(text))
            consumed |= GHOSTTY_MODS_SHIFT;
        ghostty_key_event_set_consumed_mods(state.keyEvent.get(), consumed);

        // Per key/event.h: never pass C0 control chars; pass empty text when Ctrl/Alt modified or control key.
        QByteArray utf8;
        if (!isControlOnlyText(text) && (mods & (Qt::ControlModifier | Qt::MetaModifier)) == 0)
            utf8 = text.toUtf8();

        const GhosttyString utf8Str{
            .ptr = utf8.isEmpty() ? nullptr : reinterpret_cast<const uint8_t*>(utf8.constData()),
            .len = static_cast<size_t>(utf8.size()),
        };
        ghostty_key_event_set_utf8(state.keyEvent.get(), utf8Str);

        std::array<uint8_t, 128> stackBuf{};
        size_t                   written = 0;
        const GhosttyResult      res     = ghostty_key_encoder_encode(state.keyEncoder.get(), state.keyEvent.get(), stackBuf.data(), stackBuf.size(), &written);
        if (res == GHOSTTY_SUCCESS && written > 0)
            return QByteArray(reinterpret_cast<const char*>(stackBuf.data()), static_cast<qsizetype>(written));

        if (res == GHOSTTY_OUT_OF_SPACE && written > 0) {
            QByteArray dynBuf(static_cast<qsizetype>(written), Qt::Uninitialized);
            size_t     finalWritten = 0;
            if (ghostty_key_encoder_encode(state.keyEncoder.get(), state.keyEvent.get(), reinterpret_cast<uint8_t*>(dynBuf.data()), static_cast<size_t>(dynBuf.size()),
                                           &finalWritten) == GHOSTTY_SUCCESS) {
                dynBuf.truncate(static_cast<qsizetype>(finalWritten));
                return dynBuf;
            }
        }
        return {};
    }

    QByteArray encodeGhosttyMouse(SGhosttyTerminalState& state, int action, int qtButton, Qt::KeyboardModifiers mods, float xPx, float yPx, uint32_t screenW, uint32_t screenH,
                                  uint32_t cellW, uint32_t cellH, bool anyButtonPressed) {
        if (!state.terminal || !state.mouseEncoder || !state.mouseEvent || cellW == 0 || cellH == 0)
            return {};

        ghostty_mouse_encoder_set_from_terminal(state.mouseEncoder.get(), state.terminal.get());

        GhosttyMouseEncoderSize size = GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize);
        size.screen_width            = screenW;
        size.screen_height           = screenH;
        size.cell_width              = cellW;
        size.cell_height             = cellH;
        ghostty_mouse_encoder_set(state.mouseEncoder.get(), GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
        ghostty_mouse_encoder_set(state.mouseEncoder.get(), GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &anyButtonPressed);

        const GhosttyMouseAction mouseAction = action == 0 ? GHOSTTY_MOUSE_ACTION_PRESS : (action == 1 ? GHOSTTY_MOUSE_ACTION_RELEASE : GHOSTTY_MOUSE_ACTION_MOTION);
        ghostty_mouse_event_set_action(state.mouseEvent.get(), mouseAction);

        const GhosttyMouseButton mappedBtn = mapQtMouseButtonToGhostty(qtButton);
        if (mappedBtn != GHOSTTY_MOUSE_BUTTON_UNKNOWN)
            ghostty_mouse_event_set_button(state.mouseEvent.get(), mappedBtn);
        else
            ghostty_mouse_event_clear_button(state.mouseEvent.get());

        ghostty_mouse_event_set_mods(state.mouseEvent.get(), mapQtModsToGhostty(mods));
        ghostty_mouse_event_set_position(state.mouseEvent.get(), GhosttyMousePosition{.x = xPx, .y = yPx});

        std::array<uint8_t, 128> buf{};
        size_t                   written = 0;
        if (ghostty_mouse_encoder_encode(state.mouseEncoder.get(), state.mouseEvent.get(), buf.data(), buf.size(), &written) == GHOSTTY_SUCCESS && written > 0)
            return QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<qsizetype>(written));
        return {};
    }

    QByteArray encodeGhosttyPaste(const QString& text, bool bracketed) {
        if (text.isEmpty())
            return {};
        QByteArray          utf8   = text.toUtf8();
        size_t              needed = 0;
        const GhosttyResult probe  = ghostty_paste_encode(utf8.data(), static_cast<size_t>(utf8.size()), bracketed, nullptr, 0, &needed);
        if (probe == GHOSTTY_SUCCESS && needed == 0)
            return {};
        if (probe != GHOSTTY_OUT_OF_SPACE || needed == 0)
            return {};

        QByteArray out(static_cast<qsizetype>(needed), Qt::Uninitialized);
        size_t     written = 0;
        if (ghostty_paste_encode(utf8.data(), static_cast<size_t>(utf8.size()), bracketed, reinterpret_cast<uint8_t*>(out.data()), static_cast<size_t>(out.size()), &written) !=
            GHOSTTY_SUCCESS)
            return {};
        out.truncate(static_cast<qsizetype>(written));
        return out;
    }

} // namespace loaf::terminal
