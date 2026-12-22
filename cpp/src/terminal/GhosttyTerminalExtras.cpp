#include "GhosttyTerminal.hpp"

#include "GhosttyHandle.hpp"
#include "GhosttyKeyMap.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace loaf::terminal {

    namespace {

        [[nodiscard]] GhosttyPoint viewportPoint(uint16_t col, uint16_t row) noexcept {
            GhosttyPoint pt{};
            pt.tag              = GHOSTTY_POINT_TAG_VIEWPORT;
            pt.value.coordinate = GhosttyPointCoordinate{.x = col, .y = row};
            return pt;
        }

        [[nodiscard]] EImageLayer mapImageLayer(GhosttyImageLayer layer) noexcept {
            switch (layer) {
                case GHOSTTY_IMAGE_LAYER_BELOW_BACKGROUND: return EImageLayer::BelowBackground;
                case GHOSTTY_IMAGE_LAYER_ABOVE_TEXT: return EImageLayer::AboveText;
                default: return EImageLayer::BelowText;
            }
        }

        void appendSelectionHighlights(GhosttyTerminal terminal, uint16_t cols, uint16_t rows, const GhosttySelection& sel, bool isSelected, std::vector<SSearchHighlight>& out) {
            GhosttySelection ordered = sel;
            ghostty_terminal_selection_ordered(terminal, &sel, GHOSTTY_SELECTION_ORDER_FORWARD, &ordered);

            GhosttyPointCoordinate startPt{};
            GhosttyPointCoordinate endPt{};
            const bool             hasStart = ghostty_terminal_point_from_grid_ref(terminal, &ordered.start, GHOSTTY_POINT_TAG_VIEWPORT, &startPt) == GHOSTTY_SUCCESS;
            const bool             hasEnd   = ghostty_terminal_point_from_grid_ref(terminal, &ordered.end, GHOSTTY_POINT_TAG_VIEWPORT, &endPt) == GHOSTTY_SUCCESS;
            if (!hasStart && !hasEnd)
                return;

            const uint32_t startRow = hasStart ? startPt.y : 0;
            const uint32_t endRow   = hasEnd ? std::min<uint32_t>(endPt.y, rows > 0 ? rows - 1 : 0) : (rows > 0 ? rows - 1 : 0);
            if (startRow >= rows || startRow > endRow)
                return;

            for (uint32_t r = startRow; r <= endRow; ++r) {
                const uint16_t colStart = (r == startRow && hasStart) ? startPt.x : 0;
                const uint16_t colEnd   = (r == endRow && hasEnd) ? endPt.x : (cols > 0 ? cols - 1 : 0);
                if (colStart <= colEnd) {
                    out.push_back(SSearchHighlight{
                        .row        = static_cast<uint16_t>(r),
                        .startCol   = colStart,
                        .endCol     = colEnd,
                        .isSelected = isSelected,
                    });
                }
            }
        }

    } // namespace

    QByteArray CGhosttyTerminal::encodeKey(int qtKey, Qt::KeyboardModifiers mods, const QString& text, bool isPress, bool isRepeat) {
        if (!isValid())
            return {};
        return encodeGhosttyKey(*mState, qtKey, mods, text, isPress, isRepeat);
    }

    QByteArray CGhosttyTerminal::encodeMouse(int action, int qtButton, Qt::KeyboardModifiers mods, float xPx, float yPx, uint32_t screenW, uint32_t screenH, uint32_t cellW,
                                             uint32_t cellH, bool anyButtonPressed) {
        if (!isValid())
            return {};
        return encodeGhosttyMouse(*mState, action, qtButton, mods, xPx, yPx, screenW, screenH, cellW, cellH, anyButtonPressed);
    }

    bool CGhosttyTerminal::isMouseTrackingActive() const {
        bool tracking = false;
        if (isValid())
            ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &tracking);
        return tracking;
    }

    QByteArray CGhosttyTerminal::encodeFocus(bool focused) const {
        if (!isValid())
            return {};
        GhosttyTerminalModeConfig cfg{.mode = GHOSTTY_MODE_FOCUS_EVENT, .value = false};
        if (ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_MODE, &cfg) != GHOSTTY_SUCCESS || !cfg.value)
            return {};

        std::array<uint8_t, 16> buf{};
        size_t                  written = 0;
        const GhosttyFocusEvent ev      = focused ? GHOSTTY_FOCUS_GAINED : GHOSTTY_FOCUS_LOST;
        if (ghostty_focus_encode(ev, buf.data(), buf.size(), &written) == GHOSTTY_SUCCESS && written > 0)
            return QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<qsizetype>(written));
        return {};
    }

    bool CGhosttyTerminal::isBracketedPasteActive() const {
        if (!isValid())
            return false;
        GhosttyTerminalModeConfig cfg{.mode = GHOSTTY_MODE_BRACKETED_PASTE, .value = false};
        return ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_MODE, &cfg) == GHOSTTY_SUCCESS && cfg.value;
    }

    bool CGhosttyTerminal::isPasteSafe(const QString& text) const {
        if (text.isEmpty())
            return true;
        const QByteArray utf8 = text.toUtf8();
        if (isBracketedPasteActive())
            return !utf8.contains("\x1b[201~");
        return ghostty_paste_is_safe(utf8.constData(), static_cast<size_t>(utf8.size()));
    }

    QByteArray CGhosttyTerminal::encodePaste(const QString& text) const {
        return encodeGhosttyPaste(text, isBracketedPasteActive());
    }

    void CGhosttyTerminal::selectionPress(uint16_t col, uint16_t row, double xPx, double yPx, uint64_t timeNs) {
        if (!isValid() || !mState->selectionGesture || !mState->pressEvent)
            return;
        GhosttyGridRef ref{};
        if (ghostty_terminal_grid_ref(mState->terminal.get(), viewportPoint(col, row), &ref) != GHOSTTY_SUCCESS)
            return;

        const GhosttySurfacePosition pos{.x = xPx, .y = yPx};
        ghostty_selection_gesture_event_set(mState->pressEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
        ghostty_selection_gesture_event_set(mState->pressEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
        ghostty_selection_gesture_event_set(mState->pressEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS, &timeNs);

        GhosttySelection    sel{};
        const GhosttyResult res = ghostty_selection_gesture_event(mState->selectionGesture.get(), mState->terminal.get(), mState->pressEvent.get(), &sel);
        if (res == GHOSTTY_SUCCESS)
            ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_SELECTION, &sel);
        else
            ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
    }

    void CGhosttyTerminal::selectionDrag(uint16_t col, uint16_t row, double xPx, double yPx, uint32_t cellWidthPx, uint32_t screenHeightPx, bool rectangle) {
        if (!isValid() || !mState->selectionGesture || !mState->dragEvent || cellWidthPx == 0 || screenHeightPx == 0)
            return;
        GhosttyGridRef ref{};
        if (ghostty_terminal_grid_ref(mState->terminal.get(), viewportPoint(col, row), &ref) != GHOSTTY_SUCCESS)
            return;

        const GhosttySurfacePosition          pos{.x = xPx, .y = yPx};
        const GhosttySelectionGestureGeometry geom{
            .columns       = mState->cols,
            .cell_width    = cellWidthPx,
            .padding_left  = 0,
            .screen_height = screenHeightPx,
        };
        ghostty_selection_gesture_event_set(mState->dragEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
        ghostty_selection_gesture_event_set(mState->dragEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
        ghostty_selection_gesture_event_set(mState->dragEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geom);
        ghostty_selection_gesture_event_set(mState->dragEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &rectangle);

        GhosttySelection sel{};
        if (ghostty_selection_gesture_event(mState->selectionGesture.get(), mState->terminal.get(), mState->dragEvent.get(), &sel) == GHOSTTY_SUCCESS)
            ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_SELECTION, &sel);
    }

    void CGhosttyTerminal::selectionRelease(std::optional<std::pair<uint16_t, uint16_t>> cell) {
        if (!isValid() || !mState->selectionGesture || !mState->releaseEvent)
            return;
        if (cell) {
            GhosttyGridRef ref{};
            if (ghostty_terminal_grid_ref(mState->terminal.get(), viewportPoint(cell->first, cell->second), &ref) == GHOSTTY_SUCCESS)
                ghostty_selection_gesture_event_set(mState->releaseEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &ref);
            else
                ghostty_selection_gesture_event_set(mState->releaseEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, nullptr);
        } else {
            ghostty_selection_gesture_event_set(mState->releaseEvent.get(), GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, nullptr);
        }
        ghostty_selection_gesture_event(mState->selectionGesture.get(), mState->terminal.get(), mState->releaseEvent.get(), nullptr);
    }

    void CGhosttyTerminal::clearSelection() {
        if (!isValid())
            return;
        if (mState->selectionGesture)
            ghostty_selection_gesture_reset(mState->selectionGesture.get(), mState->terminal.get());
        ghostty_terminal_set(mState->terminal.get(), GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
    }

    bool CGhosttyTerminal::hasSelection() const {
        if (!isValid())
            return false;
        GhosttySelection sel{};
        return ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_SELECTION, &sel) == GHOSTTY_SUCCESS;
    }

    QString CGhosttyTerminal::selectedText() const {
        if (!isValid())
            return {};
        GhosttySelection sel{};
        if (ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_SELECTION, &sel) != GHOSTTY_SUCCESS)
            return {};

        GhosttyFormatter rawFmt = nullptr;
        if (ghostty_formatter_terminal_new(nullptr, &rawFmt, mState->terminal.get()) != GHOSTTY_SUCCESS || !rawFmt)
            return {};
        FormatterHandle              fmt(rawFmt);

        const GhosttyFormatterFormat emitFmt = GHOSTTY_FORMATTER_FORMAT_PLAIN;
        const bool                   unwrap  = true;
        const bool                   trim    = true;
        ghostty_formatter_set(fmt.get(), GHOSTTY_FORMATTER_OPT_EMIT, &emitFmt);
        ghostty_formatter_set(fmt.get(), GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);
        ghostty_formatter_set(fmt.get(), GHOSTTY_FORMATTER_OPT_TRIM, &trim);
        ghostty_formatter_set(fmt.get(), GHOSTTY_FORMATTER_OPT_SELECTION, &sel);

        uint8_t* rawBuf = nullptr;
        size_t   len    = 0;
        if (ghostty_formatter_format_alloc(fmt.get(), nullptr, &rawBuf, &len) != GHOSTTY_SUCCESS || !rawBuf || len == 0)
            return {};
        GhosttyBufferHandle owned(rawBuf, SGhosttyBufferDeleter{len});
        return QString::fromUtf8(reinterpret_cast<const char*>(owned.get()), static_cast<qsizetype>(len));
    }

    QString CGhosttyTerminal::allText() const {
        if (!isValid())
            return {};
        GhosttyFormatter rawFmt = nullptr;
        if (ghostty_formatter_terminal_new(nullptr, &rawFmt, mState->terminal.get()) != GHOSTTY_SUCCESS || !rawFmt)
            return {};
        FormatterHandle              fmt(rawFmt);

        const GhosttyFormatterFormat emitFmt = GHOSTTY_FORMATTER_FORMAT_PLAIN;
        const bool                   trim    = true;
        ghostty_formatter_set(fmt.get(), GHOSTTY_FORMATTER_OPT_EMIT, &emitFmt);
        ghostty_formatter_set(fmt.get(), GHOSTTY_FORMATTER_OPT_TRIM, &trim);

        uint8_t* rawBuf = nullptr;
        size_t   len    = 0;
        if (ghostty_formatter_format_alloc(fmt.get(), nullptr, &rawBuf, &len) != GHOSTTY_SUCCESS || !rawBuf || len == 0)
            return {};
        GhosttyBufferHandle owned(rawBuf, SGhosttyBufferDeleter{len});
        return QString::fromUtf8(reinterpret_cast<const char*>(owned.get()), static_cast<qsizetype>(len));
    }

    QString CGhosttyTerminal::hyperlinkAt(uint16_t col, uint16_t row) const {
        if (!isValid())
            return {};
        GhosttyGridRef ref{};
        if (ghostty_terminal_grid_ref(mState->terminal.get(), viewportPoint(col, row), &ref) != GHOSTTY_SUCCESS)
            return {};
        GhosttyCell cell = 0;
        if (ghostty_grid_ref_cell(&ref, &cell) != GHOSTTY_SUCCESS)
            return {};
        bool hasLink = false;
        if (ghostty_cell_get(cell, GHOSTTY_CELL_DATA_HAS_HYPERLINK, &hasLink) != GHOSTTY_SUCCESS || !hasLink)
            return {};

        size_t needed = 0;
        if (ghostty_grid_ref_hyperlink_uri(&ref, nullptr, 0, &needed) != GHOSTTY_OUT_OF_SPACE || needed == 0)
            return {};
        QByteArray uri(static_cast<qsizetype>(needed), Qt::Uninitialized);
        size_t     written = 0;
        if (ghostty_grid_ref_hyperlink_uri(&ref, reinterpret_cast<uint8_t*>(uri.data()), static_cast<size_t>(uri.size()), &written) != GHOSTTY_SUCCESS)
            return {};
        uri.truncate(static_cast<qsizetype>(written));
        return QString::fromUtf8(uri);
    }

    void CGhosttyTerminal::setSearchQuery(const QString& query) {
        if (!isValid() || !mState->search)
            return;
        if (query.isEmpty()) {
            ghostty_search_set(mState->search.get(), GHOSTTY_SEARCH_OPT_NEEDLE, nullptr);
            return;
        }
        const QByteArray    utf8 = query.toUtf8();
        const GhosttyString needle{
            .ptr = reinterpret_cast<const uint8_t*>(utf8.constData()),
            .len = static_cast<size_t>(utf8.size()),
        };
        ghostty_search_set(mState->search.get(), GHOSTTY_SEARCH_OPT_NEEDLE, &needle);
        ghostty_search_run(mState->search.get());
    }

    bool CGhosttyTerminal::searchNext() {
        if (!isValid() || !mState->search)
            return false;
        return ghostty_search_select_next(mState->search.get()) == GHOSTTY_SUCCESS;
    }

    bool CGhosttyTerminal::searchPrev() {
        if (!isValid() || !mState->search)
            return false;
        return ghostty_search_select_prev(mState->search.get()) == GHOSTTY_SUCCESS;
    }

    size_t CGhosttyTerminal::searchTotalMatches() const {
        size_t total = 0;
        if (isValid() && mState->search)
            ghostty_search_get(mState->search.get(), GHOSTTY_SEARCH_DATA_TOTAL_MATCHES, &total);
        return total;
    }

    std::optional<size_t> CGhosttyTerminal::searchSelectedIndex() const {
        if (!isValid() || !mState->search)
            return std::nullopt;
        size_t idx = 0;
        if (ghostty_search_get(mState->search.get(), GHOSTTY_SEARCH_DATA_SELECTED_INDEX, &idx) == GHOSTTY_SUCCESS)
            return idx;
        return std::nullopt;
    }

    std::vector<SSearchHighlight> CGhosttyTerminal::viewportSearchHighlights() const {
        std::vector<SSearchHighlight> out;
        if (!isValid() || !mState->search)
            return out;

        ghostty_search_run(mState->search.get());

        GhosttySelectionBuffer probe{.ptr = nullptr, .cap = 0, .len = 0};
        const GhosttyResult    r = ghostty_search_get(mState->search.get(), GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &probe);
        if ((r == GHOSTTY_OUT_OF_SPACE || r == GHOSTTY_SUCCESS) && probe.len > 0) {
            std::vector<GhosttySelection> matches(probe.len);
            GhosttySelectionBuffer        buf{.ptr = matches.data(), .cap = matches.size(), .len = 0};
            if (ghostty_search_get(mState->search.get(), GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buf) == GHOSTTY_SUCCESS) {
                for (size_t i = 0; i < buf.len; ++i)
                    appendSelectionHighlights(mState->terminal.get(), mState->cols, mState->rows, matches[i], false, out);
            }
        }

        GhosttySelection selected{};
        if (ghostty_search_get(mState->search.get(), GHOSTTY_SEARCH_DATA_SELECTED_MATCH, &selected) == GHOSTTY_SUCCESS)
            appendSelectionHighlights(mState->terminal.get(), mState->cols, mState->rows, selected, true, out);
        return out;
    }

    uint64_t CGhosttyTerminal::imagePlacementsGeneration() const {
        uint64_t gen = 0;
        if (isValid())
            ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_IMAGE_PLACEMENTS_GENERATION, &gen);
        return gen;
    }

    void CGhosttyTerminal::readImagePlacements(std::vector<SImagePlacement>& outPlacements) const {
        outPlacements.clear();
        if (!isValid() || !mState->imageIterator)
            return;

        GhosttyRenderStateImageIterator iter = mState->imageIterator.get();
        if (ghostty_render_state_get(mState->renderState.get(), GHOSTTY_RENDER_STATE_DATA_IMAGE_ITERATOR, &iter) != GHOSTTY_SUCCESS)
            return;

        while (ghostty_render_state_image_iterator_next(iter)) {
            GhosttyImageProtocol proto = GHOSTTY_IMAGE_PROTOCOL_KITTY;
            if (ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_PROTOCOL, &proto) != GHOSTTY_SUCCESS || proto != GHOSTTY_IMAGE_PROTOCOL_KITTY)
                continue;

            SImagePlacement   p{};
            GhosttyImageLayer layer = GHOSTTY_IMAGE_LAYER_BELOW_TEXT;
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_ID, &p.imageId);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_IMAGE_GENERATION, &p.generation);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_LAYER, &layer);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_Z, &p.zIndex);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_COL, &p.col);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_VIEWPORT_ROW, &p.row);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_X, &p.cellOffsetX);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_CELL_OFFSET_Y, &p.cellOffsetY);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_WIDTH, &p.pixelWidth);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_PIXEL_HEIGHT, &p.pixelHeight);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_X, &p.sourceX);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_Y, &p.sourceY);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_WIDTH, &p.sourceWidth);
            ghostty_render_state_image_get(iter, GHOSTTY_RENDER_STATE_IMAGE_DATA_SOURCE_HEIGHT, &p.sourceHeight);
            p.layer = mapImageLayer(layer);
            outPlacements.push_back(p);
        }

        std::stable_sort(outPlacements.begin(), outPlacements.end(), [](const SImagePlacement& a, const SImagePlacement& b) {
            if (a.layer != b.layer)
                return static_cast<int>(a.layer) < static_cast<int>(b.layer);
            return a.zIndex < b.zIndex;
        });
    }

    bool CGhosttyTerminal::copyImagePixels(uint32_t imageId, QImage& outImage) const {
        if (!isValid())
            return false;
        GhosttyKittyGraphics graphics = nullptr;
        if (ghostty_terminal_get(mState->terminal.get(), GHOSTTY_TERMINAL_DATA_KITTY_GRAPHICS, &graphics) != GHOSTTY_SUCCESS || !graphics)
            return false;
        GhosttyKittyGraphicsImage img = ghostty_kitty_graphics_image(graphics, imageId);
        if (!img)
            return false;

        uint32_t                width  = 0;
        uint32_t                height = 0;
        GhosttyKittyImageFormat fmt    = GHOSTTY_KITTY_IMAGE_FORMAT_RGBA;
        GhosttyString           pixels{};
        if (ghostty_kitty_graphics_image_get(img, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_WIDTH, &width) != GHOSTTY_SUCCESS ||
            ghostty_kitty_graphics_image_get(img, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_HEIGHT, &height) != GHOSTTY_SUCCESS ||
            ghostty_kitty_graphics_image_get(img, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_FORMAT, &fmt) != GHOSTTY_SUCCESS ||
            ghostty_kitty_graphics_image_get(img, GHOSTTY_KITTY_GRAPHICS_IMAGE_DATA_PIXELS, &pixels) != GHOSTTY_SUCCESS)
            return false;

        if (width == 0 || height == 0 || !pixels.ptr || pixels.len == 0)
            return false;

        QImage::Format qFmt = QImage::Format_Invalid;
        size_t         bpp  = 0;
        switch (fmt) {
            case GHOSTTY_KITTY_IMAGE_FORMAT_RGBA:
                qFmt = QImage::Format_RGBA8888;
                bpp  = 4;
                break;
            case GHOSTTY_KITTY_IMAGE_FORMAT_RGB:
                qFmt = QImage::Format_RGB888;
                bpp  = 3;
                break;
            case GHOSTTY_KITTY_IMAGE_FORMAT_GRAY:
                qFmt = QImage::Format_Grayscale8;
                bpp  = 1;
                break;
            default: return false;
        }

        const size_t rowBytes = static_cast<size_t>(width) * bpp;
        if (pixels.len < rowBytes * static_cast<size_t>(height))
            return false;

        QImage view(pixels.ptr, static_cast<int>(width), static_cast<int>(height), static_cast<qsizetype>(rowBytes), qFmt);
        outImage = view.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        return !outImage.isNull();
    }

} // namespace loaf::terminal
