#include "ViewItem.hpp"

#include "qcursor.h"
#include "qevent.h"

#include <algorithm>
#include <cmath>

namespace loaf::terminal {

    std::pair<uint16_t, uint16_t> CTerminalViewItem::pixelToCell(const QPointF& pos) const noexcept {
        auto*     controller = mController.data();
        auto*     term       = controller ? controller->terminal() : nullptr;
        const int maxCol     = term ? std::max<int>(0, term->cols() - 1) : 0;
        const int maxRow     = term ? std::max<int>(0, term->rows() - 1) : 0;
        const int col        = std::clamp(static_cast<int>(std::floor((pos.x() - mMetrics.padX) / mMetrics.cellWidth)), 0, maxCol);
        const int row        = std::clamp(static_cast<int>(std::floor((pos.y() - mMetrics.padY) / mMetrics.cellHeight)), 0, maxRow);
        return {static_cast<uint16_t>(col), static_cast<uint16_t>(row)};
    }

    void CTerminalViewItem::keyPressEvent(QKeyEvent* event) {
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term) {
            event->ignore();
            return;
        }

        const Qt::KeyboardModifiers mods = event->modifiers();
        const int                   key  = event->key();
        const bool                  ctrl = (mods & Qt::ControlModifier) != 0;
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;

        // If shell exited, Enter restarts seamlessly.
        if (!controller->running() && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
            controller->restart();
            event->accept();
            return;
        }

        // Terminal-scoped shortcuts.
        if (ctrl && shft && key == Qt::Key_C) {
            controller->copySelection();
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_V) {
            controller->pasteClipboard(false);
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_F) {
            Q_EMIT searchRequested();
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_Up) {
            controller->jumpToPreviousPrompt();
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_Down) {
            controller->jumpToNextPrompt();
            event->accept();
            return;
        }
        if (ctrl && !shft && (key == Qt::Key_Equal || key == Qt::Key_Plus)) {
            Q_EMIT zoomDeltaRequested(1);
            event->accept();
            return;
        }
        if (ctrl && !shft && key == Qt::Key_Minus) {
            Q_EMIT zoomDeltaRequested(-1);
            event->accept();
            return;
        }
        if (ctrl && !shft && key == Qt::Key_0) {
            Q_EMIT zoomResetRequested();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_PageUp) {
            term->scrollByRows(-std::max<intptr_t>(1, term->rows() - 2));
            controller->refreshScrollbarState();
            requestFullRedraw();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_PageDown) {
            term->scrollByRows(std::max<intptr_t>(1, term->rows() - 2));
            controller->refreshScrollbarState();
            requestFullRedraw();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_Home) {
            term->scrollToTop();
            controller->refreshScrollbarState();
            requestFullRedraw();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_End) {
            controller->scrollToBottom();
            event->accept();
            return;
        }

        const QByteArray encoded = term->encodeKey(key, mods, event->text(), true, event->isAutoRepeat());
        if (!encoded.isEmpty()) {
            controller->sendInputBytes(encoded, true);
            mCursorBlinkOn = true;
            if (mCursorBlinkTimer.isActive())
                mCursorBlinkTimer.start();
        }
        event->accept();
    }

    void CTerminalViewItem::keyReleaseEvent(QKeyEvent* event) {
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term) {
            event->ignore();
            return;
        }
        const QByteArray encoded = term->encodeKey(event->key(), event->modifiers(), QString(), false, false);
        if (!encoded.isEmpty())
            controller->sendInputBytes(encoded, false);
        event->accept();
    }

    void CTerminalViewItem::mousePressEvent(QMouseEvent* event) {
        forceActiveFocus(Qt::MouseFocusReason);
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term) {
            event->accept();
            return;
        }

        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;
        const bool                  ctrl = (mods & Qt::ControlModifier) != 0;

        if (event->button() == Qt::RightButton && (!term->isMouseTrackingActive() || shft)) {
            const auto [col, row] = pixelToCell(pos);
            const QString link    = term->hyperlinkAt(col, row);
            Q_EMIT contextMenuRequested(pos.x(), pos.y(), link);
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton && ctrl) {
            const auto [col, row] = pixelToCell(pos);
            const QString link    = term->hyperlinkAt(col, row);
            if (!link.isEmpty()) {
                controller->activateHyperlink(link);
                event->accept();
                return;
            }
        }

        if (term->isMouseTrackingActive() && !shft) {
            const QByteArray seq =
                term->encodeMouse(0, static_cast<int>(event->button()), mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                                  static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                                  static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), true);
            controller->sendInputBytes(seq, false);
            event->accept();
            return;
        }

        if (event->button() == Qt::MiddleButton) {
            controller->pastePrimarySelection();
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton) {
            const auto [col, row] = pixelToCell(pos);
            mSelecting            = true;
            term->selectionPress(col, row, pos.x() - mMetrics.padX, pos.y() - mMetrics.padY, static_cast<uint64_t>(mClickClock.nsecsElapsed()));
            controller->notifySelectionChanged();
        }
        event->accept();
    }

    void CTerminalViewItem::mouseMoveEvent(QMouseEvent* event) {
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term) {
            event->accept();
            return;
        }
        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;

        if (term->isMouseTrackingActive() && !shft && !mSelecting) {
            const int btn = (event->buttons() & Qt::LeftButton) ? static_cast<int>(Qt::LeftButton) : ((event->buttons() & Qt::RightButton) ? static_cast<int>(Qt::RightButton) : 0);
            const QByteArray seq =
                term->encodeMouse(2, btn, mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                                  static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                                  static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), event->buttons() != Qt::NoButton);
            controller->sendInputBytes(seq, false);
            event->accept();
            return;
        }

        if (mSelecting && (event->buttons() & Qt::LeftButton)) {
            const auto [col, row] = pixelToCell(pos);
            const bool rectMode   = (mods & Qt::AltModifier) != 0;
            term->selectionDrag(col, row, pos.x() - mMetrics.padX, pos.y() - mMetrics.padY, static_cast<uint32_t>(mMetrics.cellWidth),
                                static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)), rectMode);
            controller->notifySelectionChanged();
        }
        event->accept();
    }

    void CTerminalViewItem::mouseReleaseEvent(QMouseEvent* event) {
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term) {
            event->accept();
            return;
        }
        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;

        if (term->isMouseTrackingActive() && !shft && !mSelecting) {
            const QByteArray seq =
                term->encodeMouse(1, static_cast<int>(event->button()), mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                                  static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                                  static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), event->buttons() != Qt::NoButton);
            controller->sendInputBytes(seq, false);
            event->accept();
            return;
        }

        if (mSelecting && event->button() == Qt::LeftButton) {
            mSelecting            = false;
            const auto [col, row] = pixelToCell(pos);
            term->selectionRelease(std::make_pair(col, row));
            controller->notifySelectionChanged();
        }
        event->accept();
    }

    void CTerminalViewItem::updateHoveredHyperlink(const QPointF& pos, Qt::KeyboardModifiers mods) {
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term)
            return;
        const bool ctrl = (mods & Qt::ControlModifier) != 0;
        if (!ctrl) {
            if (mHoveredLinkRow != -1) {
                mHoveredLinkRow = -1;
                mHoveredLinkCol = -1;
                setCursor(Qt::IBeamCursor);
                controller->setHoveredHyperlink({});
                requestFullRedraw();
            }
            return;
        }
        const auto [col, row] = pixelToCell(pos);
        const QString link    = term->hyperlinkAt(col, row);
        const int     nextRow = link.isEmpty() ? -1 : static_cast<int>(row);
        const int     nextCol = link.isEmpty() ? -1 : static_cast<int>(col);
        if (nextRow != mHoveredLinkRow || nextCol != mHoveredLinkCol) {
            mHoveredLinkRow = nextRow;
            mHoveredLinkCol = nextCol;
            setCursor(link.isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
            controller->setHoveredHyperlink(link);
            requestFullRedraw();
        }
    }

    void CTerminalViewItem::hoverMoveEvent(QHoverEvent* event) {
        updateHoveredHyperlink(event->position(), event->modifiers());
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (term && term->isMouseTrackingActive() && !(event->modifiers() & Qt::ShiftModifier)) {
            const QPointF    pos = event->position();
            const QByteArray seq =
                term->encodeMouse(2, 0, event->modifiers(), static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                                  static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                                  static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), false);
            controller->sendInputBytes(seq, false);
        }
    }

    void CTerminalViewItem::hoverLeaveEvent(QHoverEvent* /*event*/) {
        auto* controller = mController.data();
        if (mHoveredLinkRow != -1 && controller) {
            mHoveredLinkRow = -1;
            mHoveredLinkCol = -1;
            setCursor(Qt::IBeamCursor);
            controller->setHoveredHyperlink({});
            requestFullRedraw();
        }
    }

    void CTerminalViewItem::wheelEvent(QWheelEvent* event) {
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (!term) {
            event->ignore();
            return;
        }

        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        if (mods & Qt::ControlModifier) {
            const int dy = event->angleDelta().y();
            if (dy != 0)
                Q_EMIT zoomDeltaRequested(dy > 0 ? 1 : -1);
            event->accept();
            return;
        }

        const double deltaLines =
            (event->pixelDelta().y() != 0) ? (static_cast<double>(event->pixelDelta().y()) / mMetrics.cellHeight) : (static_cast<double>(event->angleDelta().y()) / 40.0);
        mWheelRemainder += deltaLines;
        const int wholeLines = static_cast<int>(std::trunc(mWheelRemainder));
        if (wholeLines == 0) {
            event->accept();
            return;
        }
        mWheelRemainder -= static_cast<double>(wholeLines);

        if (term->isMouseTrackingActive() && !(mods & Qt::ShiftModifier)) {
            const int btn   = wholeLines > 0 ? 0x100 : 0x101;
            const int steps = std::min(std::abs(wholeLines), 8);
            for (int i = 0; i < steps; ++i) {
                const QByteArray seq =
                    term->encodeMouse(0, btn, mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                                      static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                                      static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), false);
                controller->sendInputBytes(seq, false);
            }
        } else {
            term->scrollByRows(-static_cast<intptr_t>(wholeLines));
            controller->refreshScrollbarState();
            requestFullRedraw();
        }
        event->accept();
    }

    void CTerminalViewItem::focusInEvent(QFocusEvent* event) {
        QQuickItem::focusInEvent(event);
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (term) {
            const QByteArray seq = term->encodeFocus(true);
            if (!seq.isEmpty())
                controller->sendInputBytes(seq, false);
        }
        mCursorBlinkOn = true;
        updateBlinkTimer();
        requestFullRedraw();
    }

    void CTerminalViewItem::focusOutEvent(QFocusEvent* event) {
        QQuickItem::focusOutEvent(event);
        auto* controller = mController.data();
        auto* term       = controller ? controller->terminal() : nullptr;
        if (term) {
            const QByteArray seq = term->encodeFocus(false);
            if (!seq.isEmpty())
                controller->sendInputBytes(seq, false);
        }
        updateBlinkTimer();
        requestFullRedraw();
    }

    void CTerminalViewItem::inputMethodEvent(QInputMethodEvent* event) {
        auto* controller = mController.data();
        if (!controller || !controller->terminal())
            return;
        mPreeditText = event->preeditString();
        if (!event->commitString().isEmpty()) {
            const QByteArray utf8 = event->commitString().toUtf8();
            controller->sendInputBytes(utf8, true);
        }
        requestFullRedraw();
        event->accept();
    }

    QVariant CTerminalViewItem::inputMethodQuery(Qt::InputMethodQuery query) const {
        if (query == Qt::ImCursorRectangle) {
            const double x = mMetrics.padX + static_cast<double>(mLastCursor.col) * mMetrics.cellWidth;
            const double y = mMetrics.padY + static_cast<double>(mLastCursor.row) * mMetrics.cellHeight;
            return QRectF(x, y, mMetrics.cellWidth, mMetrics.cellHeight);
        }
        if (query == Qt::ImEnabled)
            return true;
        return QQuickItem::inputMethodQuery(query);
    }

} // namespace loaf::terminal
