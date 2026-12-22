#pragma once

#include <ghostty/vt.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace loaf::terminal {

    struct SGhosttyTerminalDeleter {
        void operator()(GhosttyTerminal ptr) const noexcept {
            if (ptr)
                ghostty_terminal_free(ptr);
        }
    };
    using TerminalHandle = std::unique_ptr<std::remove_pointer_t<GhosttyTerminal>, SGhosttyTerminalDeleter>;

    struct SGhosttyRenderStateDeleter {
        void operator()(GhosttyRenderState ptr) const noexcept {
            if (ptr)
                ghostty_render_state_free(ptr);
        }
    };
    using RenderStateHandle = std::unique_ptr<std::remove_pointer_t<GhosttyRenderState>, SGhosttyRenderStateDeleter>;

    struct SGhosttyRowIteratorDeleter {
        void operator()(GhosttyRenderStateRowIterator ptr) const noexcept {
            if (ptr)
                ghostty_render_state_row_iterator_free(ptr);
        }
    };
    using RowIteratorHandle = std::unique_ptr<std::remove_pointer_t<GhosttyRenderStateRowIterator>, SGhosttyRowIteratorDeleter>;

    struct SGhosttyRowCellsDeleter {
        void operator()(GhosttyRenderStateRowCells ptr) const noexcept {
            if (ptr)
                ghostty_render_state_row_cells_free(ptr);
        }
    };
    using RowCellsHandle = std::unique_ptr<std::remove_pointer_t<GhosttyRenderStateRowCells>, SGhosttyRowCellsDeleter>;

    struct SGhosttyImageIteratorDeleter {
        void operator()(GhosttyRenderStateImageIterator ptr) const noexcept {
            if (ptr)
                ghostty_render_state_image_iterator_free(ptr);
        }
    };
    using ImageIteratorHandle = std::unique_ptr<std::remove_pointer_t<GhosttyRenderStateImageIterator>, SGhosttyImageIteratorDeleter>;

    struct SGhosttyKeyEncoderDeleter {
        void operator()(GhosttyKeyEncoder ptr) const noexcept {
            if (ptr)
                ghostty_key_encoder_free(ptr);
        }
    };
    using KeyEncoderHandle = std::unique_ptr<std::remove_pointer_t<GhosttyKeyEncoder>, SGhosttyKeyEncoderDeleter>;

    struct SGhosttyKeyEventDeleter {
        void operator()(GhosttyKeyEvent ptr) const noexcept {
            if (ptr)
                ghostty_key_event_free(ptr);
        }
    };
    using KeyEventHandle = std::unique_ptr<std::remove_pointer_t<GhosttyKeyEvent>, SGhosttyKeyEventDeleter>;

    struct SGhosttyMouseEncoderDeleter {
        void operator()(GhosttyMouseEncoder ptr) const noexcept {
            if (ptr)
                ghostty_mouse_encoder_free(ptr);
        }
    };
    using MouseEncoderHandle = std::unique_ptr<std::remove_pointer_t<GhosttyMouseEncoder>, SGhosttyMouseEncoderDeleter>;

    struct SGhosttyMouseEventDeleter {
        void operator()(GhosttyMouseEvent ptr) const noexcept {
            if (ptr)
                ghostty_mouse_event_free(ptr);
        }
    };
    using MouseEventHandle = std::unique_ptr<std::remove_pointer_t<GhosttyMouseEvent>, SGhosttyMouseEventDeleter>;

    struct SGhosttySelectionGestureDeleter {
        GhosttyTerminal terminal = nullptr;
        void            operator()(GhosttySelectionGesture ptr) const noexcept {
            if (ptr)
                ghostty_selection_gesture_free(ptr, terminal);
        }
    };
    using SelectionGestureHandle = std::unique_ptr<std::remove_pointer_t<GhosttySelectionGesture>, SGhosttySelectionGestureDeleter>;

    struct SGhosttySelectionGestureEventDeleter {
        void operator()(GhosttySelectionGestureEvent ptr) const noexcept {
            if (ptr)
                ghostty_selection_gesture_event_free(ptr);
        }
    };
    using SelectionGestureEventHandle = std::unique_ptr<std::remove_pointer_t<GhosttySelectionGestureEvent>, SGhosttySelectionGestureEventDeleter>;

    struct SGhosttySearchDeleter {
        void operator()(GhosttySearch ptr) const noexcept {
            if (ptr)
                ghostty_search_free(ptr);
        }
    };
    using SearchHandle = std::unique_ptr<std::remove_pointer_t<GhosttySearch>, SGhosttySearchDeleter>;

    struct SGhosttyFormatterDeleter {
        void operator()(GhosttyFormatter ptr) const noexcept {
            if (ptr)
                ghostty_formatter_free(ptr);
        }
    };
    using FormatterHandle = std::unique_ptr<std::remove_pointer_t<GhosttyFormatter>, SGhosttyFormatterDeleter>;

    struct SGhosttyBufferDeleter {
        size_t length = 0;
        void   operator()(uint8_t* ptr) const noexcept {
            if (ptr)
                ghostty_free(nullptr, ptr, length);
        }
    };
    using GhosttyBufferHandle = std::unique_ptr<uint8_t, SGhosttyBufferDeleter>;

    // Private implementation state shared across GhosttyTerminal.cpp and GhosttyTerminalExtras.cpp.
    // Declaration order guarantees dependent handles (selection gesture, search) are freed before terminal.
    struct SGhosttyTerminalState {
        TerminalHandle              terminal;
        RenderStateHandle           renderState;
        RowIteratorHandle           rowIterator;
        RowCellsHandle              rowCells;
        ImageIteratorHandle         imageIterator;
        KeyEncoderHandle            keyEncoder;
        KeyEventHandle              keyEvent;
        MouseEncoderHandle          mouseEncoder;
        MouseEventHandle            mouseEvent;
        SelectionGestureHandle      selectionGesture;
        SelectionGestureEventHandle pressEvent;
        SelectionGestureEventHandle dragEvent;
        SelectionGestureEventHandle releaseEvent;
        SearchHandle                search;
        uint16_t                    cols         = 80;
        uint16_t                    rows         = 24;
        uint32_t                    cellWidthPx  = 8;
        uint32_t                    cellHeightPx = 16;
        bool                        isDark       = true;
        bool                        renderHeld   = false;
    };

} // namespace loaf::terminal
