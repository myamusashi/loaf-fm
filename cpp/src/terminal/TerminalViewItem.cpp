#include "TerminalViewItem.hpp"

#include "qcursor.h"
#include "qevent.h"
#include "qfontdatabase.h"
#include "qfontmetrics.h"
#include "qpainterpath.h"
#include "qquickwindow.h"
#include "qsgsimpletexturenode.h"

#include <algorithm>
#include <cmath>

namespace loaf::terminal {

    namespace {

        constexpr int              kCursorBlinkMs = 530;
        constexpr double           kPaddingPx     = 6.0;
        constexpr size_t           kMaxImageCache = 32;

        [[nodiscard]] QPainterPath buildBottomRoundedClip(double w, double h, double radius) {
            QPainterPath path;
            const double r = std::clamp(radius, 0.0, std::min(w * 0.5, h));
            if (r <= 0.5) {
                path.addRect(0.0, 0.0, w, h);
                return path;
            }
            path.moveTo(0.0, 0.0);
            path.lineTo(w, 0.0);
            path.lineTo(w, h - r);
            path.arcTo(QRectF(w - 2.0 * r, h - 2.0 * r, 2.0 * r, 2.0 * r), 0.0, -90.0);
            path.lineTo(r, h);
            path.arcTo(QRectF(0.0, h - 2.0 * r, 2.0 * r, 2.0 * r), 270.0, -90.0);
            path.closeSubpath();
            return path;
        }

    } // namespace

    CTerminalViewItem::CTerminalViewItem(QQuickItem* parent) : QQuickItem(parent) {
        setFlag(ItemHasContents, true);
        setFlag(ItemAcceptsInputMethod, true);
        setAcceptedMouseButtons(Qt::AllButtons);
        setAcceptHoverEvents(true);
        setActiveFocusOnTab(true);
        setCursor(Qt::IBeamCursor);

        mClickClock.start();
        mCursorBlinkTimer.setInterval(kCursorBlinkMs);
        connect(&mCursorBlinkTimer, &QTimer::timeout, this, [this]() {
            mCursorBlinkOn    = !mCursorBlinkOn;
            mForceFullRepaint = true;
            polish();
        });

        rebuildFontMetrics();
    }

    void CTerminalViewItem::setControllerObject(QObject* obj) {
        auto* next = qobject_cast<CTerminalController*>(obj);
        if (mController == next)
            return;

        if (mController)
            disconnect(mController, nullptr, this, nullptr);

        mController = next;
        if (mController) {
            connect(mController, &CTerminalController::frameUpdated, this, [this]() {
                mCursorBlinkOn = true;
                polish();
            });
            connect(mController, &CTerminalController::fullRedrawRequested, this, &CTerminalViewItem::requestFullRedraw);
            syncTerminalGridSize();
            requestFullRedraw();
        }
        Q_EMIT controllerChanged();
    }

    void CTerminalViewItem::setFontFamily(const QString& family) {
        if (mFontFamily == family)
            return;
        mFontFamily = family;
        rebuildFontMetrics();
        syncTerminalGridSize();
        requestFullRedraw();
        Q_EMIT fontChanged();
    }

    void CTerminalViewItem::setFontSize(double pt) {
        const double clamped = std::clamp(pt, 7.0, 36.0);
        if (std::abs(mFontSize - clamped) < 0.01)
            return;
        mFontSize = clamped;
        rebuildFontMetrics();
        syncTerminalGridSize();
        requestFullRedraw();
        Q_EMIT fontChanged();
    }

    void CTerminalViewItem::setSelectionColor(const QColor& c) {
        if (mSelectionColor == c)
            return;
        mSelectionColor = c;
        requestFullRedraw();
        Q_EMIT colorsChanged();
    }

    void CTerminalViewItem::setSearchMatchColor(const QColor& c) {
        if (mSearchMatchColor == c)
            return;
        mSearchMatchColor = c;
        requestFullRedraw();
        Q_EMIT colorsChanged();
    }

    void CTerminalViewItem::setSearchActiveColor(const QColor& c) {
        if (mSearchActiveColor == c)
            return;
        mSearchActiveColor = c;
        requestFullRedraw();
        Q_EMIT colorsChanged();
    }

    void CTerminalViewItem::setCursorBlinkEnabled(bool enabled) {
        if (mCursorBlinkEnabled == enabled)
            return;
        mCursorBlinkEnabled = enabled;
        updateBlinkTimer();
        requestFullRedraw();
        Q_EMIT cursorBlinkEnabledChanged();
    }

    void CTerminalViewItem::setAnimate(bool enabled) {
        if (mAnimate == enabled)
            return;
        mAnimate = enabled;
        updateBlinkTimer();
        Q_EMIT animateChanged();
    }

    void CTerminalViewItem::setBottomCornerRadius(double radius) {
        const double clamped = std::max(0.0, radius);
        if (std::abs(mBottomCornerRadius - clamped) < 0.1)
            return;
        mBottomCornerRadius = clamped;
        rebuildFontMetrics();
        syncTerminalGridSize();
        requestFullRedraw();
        Q_EMIT colorsChanged();
    }

    void CTerminalViewItem::requestFullRedraw() {
        mForceFullRepaint = true;
        polish();
    }

    void CTerminalViewItem::rebuildFontMetrics() {
        QFont base = mFontFamily.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont(mFontFamily);
        base.setStyleHint(QFont::Monospace);
        base.setFixedPitch(true);
        base.setPointSizeF(mFontSize);
        base.setHintingPreference(QFont::PreferFullHinting);

        mMetrics.regularFont = base;

        mMetrics.boldFont = base;
        mMetrics.boldFont.setBold(true);

        mMetrics.italicFont = base;
        mMetrics.italicFont.setItalic(true);

        mMetrics.boldItalicFont = base;
        mMetrics.boldItalicFont.setBold(true);
        mMetrics.boldItalicFont.setItalic(true);

        const QFontMetricsF fm(base);
        mMetrics.cellWidth  = std::max(4.0, std::ceil(fm.horizontalAdvance(QLatin1Char('M'))));
        mMetrics.cellHeight = std::max(8.0, std::ceil(fm.height() + 2.0));
        mMetrics.baseline   = std::ceil(fm.ascent() + 1.0);
        mMetrics.padX       = std::max(kPaddingPx, std::min(14.0, std::round(mBottomCornerRadius * 0.35)));
        mMetrics.padY       = kPaddingPx;
    }

    void CTerminalViewItem::syncTerminalGridSize() {
        if (!mController || width() < 20.0 || height() < 20.0)
            return;
        const double usableW = std::max(1.0, width() - 2.0 * mMetrics.padX);
        const double usableH = std::max(1.0, height() - 2.0 * mMetrics.padY);
        const auto   cols    = static_cast<uint16_t>(std::clamp(static_cast<int>(usableW / mMetrics.cellWidth), 2, 500));
        const auto   rows    = static_cast<uint16_t>(std::clamp(static_cast<int>(usableH / mMetrics.cellHeight), 2, 200));
        const double dpr     = window() ? window()->devicePixelRatio() : 1.0;
        const auto   cellW   = static_cast<uint32_t>(std::max(1.0, std::round(mMetrics.cellWidth * dpr)));
        const auto   cellH   = static_cast<uint32_t>(std::max(1.0, std::round(mMetrics.cellHeight * dpr)));
        mController->resizeTerminal(cols, rows, cellW, cellH);
    }

    void CTerminalViewItem::updateBlinkTimer() {
        const bool wantBlink = hasActiveFocus() && mCursorBlinkEnabled && mAnimate && mLastCursor.visible && mLastCursor.blinking;
        if (wantBlink) {
            if (!mCursorBlinkTimer.isActive())
                mCursorBlinkTimer.start();
        } else {
            mCursorBlinkTimer.stop();
            mCursorBlinkOn = true;
        }
    }

    void CTerminalViewItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        if (newGeometry.size() != oldGeometry.size()) {
            syncTerminalGridSize();
            requestFullRedraw();
        }
    }

    QImage CTerminalViewItem::resolveCachedImage(uint32_t imageId, uint64_t generation) {
        auto it = mImageCache.find(imageId);
        if (it != mImageCache.end() && it->second.first == generation)
            return it->second.second;

        auto* ctrl = mController.data();
        if (!ctrl || !ctrl->terminal())
            return {};
        QImage img;
        if (!ctrl->terminal()->copyImagePixels(imageId, img))
            return {};

        if (mImageCache.size() >= kMaxImageCache)
            mImageCache.clear();
        mImageCache[imageId] = {generation, img};
        return img;
    }

    void CTerminalViewItem::updatePolish() {
        if (!mController || !mController->terminal() || !mController->terminal()->isValid())
            return;
        if (width() < 2.0 || height() < 2.0)
            return;

        CGhosttyTerminal* term = mController->terminal();
        if (term->isRenderHeld())
            return;

        const double dpr = window() ? std::max(1.0, window()->devicePixelRatio()) : 1.0;
        const int    pxW = std::max(1, static_cast<int>(std::ceil(width() * dpr)));
        const int    pxH = std::max(1, static_cast<int>(std::ceil(height() * dpr)));

        bool         surfaceResized = false;
        if (mBackingImage.width() != pxW || mBackingImage.height() != pxH) {
            mBackingImage = QImage(pxW, pxH, QImage::Format_ARGB32_Premultiplied);
            mBackingImage.setDevicePixelRatio(dpr);
            surfaceResized = true;
        }

        const EDirtyState       dirty = term->updateRenderState();
        std::vector<SRenderRow> dirtyRows;
        if (dirty != EDirtyState::Clean)
            term->readDirtyRows(dirtyRows);

        const uint16_t termRows = term->rows();
        if (mCachedRows.size() != termRows) {
            mCachedRows.resize(termRows);
            for (uint16_t r = 0; r < termRows; ++r)
                mCachedRows[r].row = r;
            mForceFullRepaint = true;
        }

        for (auto& row : dirtyRows) {
            if (row.row < mCachedRows.size())
                mCachedRows[row.row] = std::move(row);
        }

        const SRenderColors colors     = term->renderColors();
        const SCursorState  cursor     = term->renderCursor();
        const auto          highlights = mController->searchQuery().isEmpty() ? std::vector<SSearchHighlight>{} : term->viewportSearchHighlights();

        term->readImagePlacements(mPlacements);

        const bool cursorMoved = cursor.col != mLastCursor.col || cursor.row != mLastCursor.row || cursor.visible != mLastCursor.visible || cursor.style != mLastCursor.style ||
            cursor.inViewport != mLastCursor.inViewport;
        const bool needFull =
            mForceFullRepaint || surfaceResized || dirty == EDirtyState::Full || !highlights.empty() || !mPlacements.empty() || !mPreeditText.isEmpty() || cursorMoved;

        if (!needFull && dirtyRows.empty()) {
            term->cleanRenderState();
            return;
        }

        QPainter painter(&mBackingImage);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const auto resolveImg = [this](uint32_t id, uint64_t gen) { return resolveCachedImage(id, gen); };

        if (needFull) {
            painter.setCompositionMode(QPainter::CompositionMode_Source);
            painter.fillRect(QRectF(0.0, 0.0, width(), height()), Qt::transparent);
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        }

        if (mBottomCornerRadius > 0.5)
            painter.setClipPath(buildBottomRoundedClip(width(), height(), mBottomCornerRadius));

        if (needFull) {
            if (!mPlacements.empty()) {
                CTerminalPainter::paintImageLayer(painter, mPlacements, EImageLayer::BelowBackground, mMetrics, resolveImg);
                CTerminalPainter::paintImageLayer(painter, mPlacements, EImageLayer::BelowText, mMetrics, resolveImg);
            }

            for (const auto& row : mCachedRows)
                CTerminalPainter::paintRow(painter, row, mMetrics, colors, mSelectionColor, mHoveredLinkRow, mHoveredLinkCol);

            if (!highlights.empty())
                CTerminalPainter::paintSearchHighlights(painter, highlights, mMetrics, mSearchMatchColor, mSearchActiveColor);

            if (!mPlacements.empty())
                CTerminalPainter::paintImageLayer(painter, mPlacements, EImageLayer::AboveText, mMetrics, resolveImg);
        } else {
            // Incremental dirty-row update only.
            for (const auto& dirtyRow : mCachedRows) {
                bool isDirty = false;
                for (const auto& r : dirtyRows) {
                    if (r.row == dirtyRow.row) {
                        isDirty = true;
                        break;
                    }
                }
                if (!isDirty)
                    continue;
                const double y = mMetrics.padY + static_cast<double>(dirtyRow.row) * mMetrics.cellHeight;
                painter.setCompositionMode(QPainter::CompositionMode_Source);
                painter.fillRect(QRectF(0.0, y, width(), mMetrics.cellHeight + 0.5), Qt::transparent);
                painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
                CTerminalPainter::paintRow(painter, dirtyRow, mMetrics, colors, mSelectionColor, mHoveredLinkRow, mHoveredLinkCol);
            }
        }

        const QColor cursorColor = colors.hasExplicitCursor ? colors.cursor : colors.foreground;
        if (mCursorBlinkOn || !hasActiveFocus())
            CTerminalPainter::paintCursor(painter, cursor, mMetrics, cursorColor, colors.background, hasActiveFocus());
        if (!mPreeditText.isEmpty())
            CTerminalPainter::paintPreedit(painter, cursor, mPreeditText, mMetrics, colors);

        painter.end();

        mLastCursor       = cursor;
        mForceFullRepaint = false;
        ++mBackingGeneration;
        term->cleanRenderState();
        updateBlinkTimer();
        update();
    }

    QSGNode* CTerminalViewItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* /*data*/) {
        auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
        if (mBackingImage.isNull() || !window())
            return node;

        if (!node) {
            node = new QSGSimpleTextureNode();
            node->setOwnsTexture(true);
            node->setFiltering(QSGTexture::Nearest);
        }

        if (mUploadedGeneration != mBackingGeneration || !node->texture()) {
            node->setTexture(window()->createTextureFromImage(mBackingImage));
            mUploadedGeneration = mBackingGeneration;
        }
        node->setRect(boundingRect());
        return node;
    }

    std::pair<uint16_t, uint16_t> CTerminalViewItem::pixelToCell(const QPointF& pos) const noexcept {
        const int maxCol = mController && mController->terminal() ? std::max<int>(0, mController->terminal()->cols() - 1) : 0;
        const int maxRow = mController && mController->terminal() ? std::max<int>(0, mController->terminal()->rows() - 1) : 0;
        const int col    = std::clamp(static_cast<int>(std::floor((pos.x() - mMetrics.padX) / mMetrics.cellWidth)), 0, maxCol);
        const int row    = std::clamp(static_cast<int>(std::floor((pos.y() - mMetrics.padY) / mMetrics.cellHeight)), 0, maxRow);
        return {static_cast<uint16_t>(col), static_cast<uint16_t>(row)};
    }

    void CTerminalViewItem::keyPressEvent(QKeyEvent* event) {
        if (!mController || !mController->terminal()) {
            event->ignore();
            return;
        }

        const Qt::KeyboardModifiers mods = event->modifiers();
        const int                   key  = event->key();
        const bool                  ctrl = (mods & Qt::ControlModifier) != 0;
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;

        // If shell exited, Enter restarts seamlessly.
        if (!mController->running() && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
            mController->restart();
            event->accept();
            return;
        }

        // Terminal-scoped shortcuts.
        if (ctrl && shft && key == Qt::Key_C) {
            mController->copySelection();
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_V) {
            mController->pasteClipboard(false);
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_F) {
            Q_EMIT searchRequested();
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_Up) {
            mController->jumpToPreviousPrompt();
            event->accept();
            return;
        }
        if (ctrl && shft && key == Qt::Key_Down) {
            mController->jumpToNextPrompt();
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
            mController->terminal()->scrollByRows(-std::max<intptr_t>(1, mController->terminal()->rows() - 2));
            mController->refreshScrollbarState();
            requestFullRedraw();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_PageDown) {
            mController->terminal()->scrollByRows(std::max<intptr_t>(1, mController->terminal()->rows() - 2));
            mController->refreshScrollbarState();
            requestFullRedraw();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_Home) {
            mController->terminal()->scrollToTop();
            mController->refreshScrollbarState();
            requestFullRedraw();
            event->accept();
            return;
        }
        if (shft && !ctrl && key == Qt::Key_End) {
            mController->scrollToBottom();
            event->accept();
            return;
        }

        const QByteArray encoded = mController->terminal()->encodeKey(key, mods, event->text(), true, event->isAutoRepeat());
        if (!encoded.isEmpty()) {
            mController->sendInputBytes(encoded, true);
            mCursorBlinkOn = true;
            if (mCursorBlinkTimer.isActive())
                mCursorBlinkTimer.start();
        }
        event->accept();
    }

    void CTerminalViewItem::keyReleaseEvent(QKeyEvent* event) {
        if (!mController || !mController->terminal()) {
            event->ignore();
            return;
        }
        const QByteArray encoded = mController->terminal()->encodeKey(event->key(), event->modifiers(), QString(), false, false);
        if (!encoded.isEmpty())
            mController->sendInputBytes(encoded, false);
        event->accept();
    }

    void CTerminalViewItem::mousePressEvent(QMouseEvent* event) {
        forceActiveFocus(Qt::MouseFocusReason);
        if (!mController || !mController->terminal()) {
            event->accept();
            return;
        }

        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;
        const bool                  ctrl = (mods & Qt::ControlModifier) != 0;

        if (event->button() == Qt::RightButton && (!mController->terminal()->isMouseTrackingActive() || shft)) {
            const auto [col, row] = pixelToCell(pos);
            const QString link    = mController->terminal()->hyperlinkAt(col, row);
            Q_EMIT contextMenuRequested(pos.x(), pos.y(), link);
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton && ctrl) {
            const auto [col, row] = pixelToCell(pos);
            const QString link    = mController->terminal()->hyperlinkAt(col, row);
            if (!link.isEmpty()) {
                mController->activateHyperlink(link);
                event->accept();
                return;
            }
        }

        if (mController->terminal()->isMouseTrackingActive() && !shft) {
            const QByteArray seq = mController->terminal()->encodeMouse(
                0, static_cast<int>(event->button()), mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), true);
            mController->sendInputBytes(seq, false);
            event->accept();
            return;
        }

        if (event->button() == Qt::MiddleButton) {
            mController->pastePrimarySelection();
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton) {
            const auto [col, row] = pixelToCell(pos);
            mSelecting            = true;
            mController->terminal()->selectionPress(col, row, pos.x() - mMetrics.padX, pos.y() - mMetrics.padY, static_cast<uint64_t>(mClickClock.nsecsElapsed()));
            mController->notifySelectionChanged();
        }
        event->accept();
    }

    void CTerminalViewItem::mouseMoveEvent(QMouseEvent* event) {
        if (!mController || !mController->terminal()) {
            event->accept();
            return;
        }
        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;

        if (mController->terminal()->isMouseTrackingActive() && !shft && !mSelecting) {
            const int btn = (event->buttons() & Qt::LeftButton) ? static_cast<int>(Qt::LeftButton) : ((event->buttons() & Qt::RightButton) ? static_cast<int>(Qt::RightButton) : 0);
            const QByteArray seq = mController->terminal()->encodeMouse(
                2, btn, mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), event->buttons() != Qt::NoButton);
            mController->sendInputBytes(seq, false);
            event->accept();
            return;
        }

        if (mSelecting && (event->buttons() & Qt::LeftButton)) {
            const auto [col, row] = pixelToCell(pos);
            const bool rectMode   = (mods & Qt::AltModifier) != 0;
            mController->terminal()->selectionDrag(col, row, pos.x() - mMetrics.padX, pos.y() - mMetrics.padY, static_cast<uint32_t>(mMetrics.cellWidth),
                                                   static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)), rectMode);
            mController->notifySelectionChanged();
        }
        event->accept();
    }

    void CTerminalViewItem::mouseReleaseEvent(QMouseEvent* event) {
        if (!mController || !mController->terminal()) {
            event->accept();
            return;
        }
        const QPointF               pos  = event->position();
        const Qt::KeyboardModifiers mods = event->modifiers();
        const bool                  shft = (mods & Qt::ShiftModifier) != 0;

        if (mController->terminal()->isMouseTrackingActive() && !shft && !mSelecting) {
            const QByteArray seq = mController->terminal()->encodeMouse(
                1, static_cast<int>(event->button()), mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), event->buttons() != Qt::NoButton);
            mController->sendInputBytes(seq, false);
            event->accept();
            return;
        }

        if (mSelecting && event->button() == Qt::LeftButton) {
            mSelecting            = false;
            const auto [col, row] = pixelToCell(pos);
            mController->terminal()->selectionRelease(std::make_pair(col, row));
            mController->notifySelectionChanged();
        }
        event->accept();
    }

    void CTerminalViewItem::updateHoveredHyperlink(const QPointF& pos, Qt::KeyboardModifiers mods) {
        if (!mController || !mController->terminal())
            return;
        const bool ctrl = (mods & Qt::ControlModifier) != 0;
        if (!ctrl) {
            if (mHoveredLinkRow != -1) {
                mHoveredLinkRow = -1;
                mHoveredLinkCol = -1;
                setCursor(Qt::IBeamCursor);
                mController->setHoveredHyperlink({});
                requestFullRedraw();
            }
            return;
        }
        const auto [col, row] = pixelToCell(pos);
        const QString link    = mController->terminal()->hyperlinkAt(col, row);
        const int     nextRow = link.isEmpty() ? -1 : static_cast<int>(row);
        const int     nextCol = link.isEmpty() ? -1 : static_cast<int>(col);
        if (nextRow != mHoveredLinkRow || nextCol != mHoveredLinkCol) {
            mHoveredLinkRow = nextRow;
            mHoveredLinkCol = nextCol;
            setCursor(link.isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
            mController->setHoveredHyperlink(link);
            requestFullRedraw();
        }
    }

    void CTerminalViewItem::hoverMoveEvent(QHoverEvent* event) {
        updateHoveredHyperlink(event->position(), event->modifiers());
        if (mController && mController->terminal() && mController->terminal()->isMouseTrackingActive() && !(event->modifiers() & Qt::ShiftModifier)) {
            const QPointF    pos = event->position();
            const QByteArray seq = mController->terminal()->encodeMouse(
                2, 0, event->modifiers(), static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)), static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), false);
            mController->sendInputBytes(seq, false);
        }
    }

    void CTerminalViewItem::hoverLeaveEvent(QHoverEvent* /*event*/) {
        if (mHoveredLinkRow != -1 && mController) {
            mHoveredLinkRow = -1;
            mHoveredLinkCol = -1;
            setCursor(Qt::IBeamCursor);
            mController->setHoveredHyperlink({});
            requestFullRedraw();
        }
    }

    void CTerminalViewItem::wheelEvent(QWheelEvent* event) {
        if (!mController || !mController->terminal()) {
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

        if (mController->terminal()->isMouseTrackingActive() && !(mods & Qt::ShiftModifier)) {
            const int btn   = wholeLines > 0 ? 0x100 : 0x101;
            const int steps = std::min(std::abs(wholeLines), 8);
            for (int i = 0; i < steps; ++i) {
                const QByteArray seq = mController->terminal()->encodeMouse(0, btn, mods, static_cast<float>(pos.x() - mMetrics.padX), static_cast<float>(pos.y() - mMetrics.padY),
                                                                            static_cast<uint32_t>(std::max(1.0, width() - 2.0 * mMetrics.padX)),
                                                                            static_cast<uint32_t>(std::max(1.0, height() - 2.0 * mMetrics.padY)),
                                                                            static_cast<uint32_t>(mMetrics.cellWidth), static_cast<uint32_t>(mMetrics.cellHeight), false);
                mController->sendInputBytes(seq, false);
            }
        } else {
            mController->terminal()->scrollByRows(-static_cast<intptr_t>(wholeLines));
            mController->refreshScrollbarState();
            requestFullRedraw();
        }
        event->accept();
    }

    void CTerminalViewItem::focusInEvent(QFocusEvent* event) {
        QQuickItem::focusInEvent(event);
        if (mController && mController->terminal()) {
            const QByteArray seq = mController->terminal()->encodeFocus(true);
            if (!seq.isEmpty())
                mController->sendInputBytes(seq, false);
        }
        mCursorBlinkOn = true;
        updateBlinkTimer();
        requestFullRedraw();
    }

    void CTerminalViewItem::focusOutEvent(QFocusEvent* event) {
        QQuickItem::focusOutEvent(event);
        if (mController && mController->terminal()) {
            const QByteArray seq = mController->terminal()->encodeFocus(false);
            if (!seq.isEmpty())
                mController->sendInputBytes(seq, false);
        }
        updateBlinkTimer();
        requestFullRedraw();
    }

    void CTerminalViewItem::inputMethodEvent(QInputMethodEvent* event) {
        if (!mController || !mController->terminal())
            return;
        mPreeditText = event->preeditString();
        if (!event->commitString().isEmpty()) {
            const QByteArray utf8 = event->commitString().toUtf8();
            mController->sendInputBytes(utf8, true);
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
