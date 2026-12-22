#include "ViewItem.hpp"

#include "qcursor.h"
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

} // namespace loaf::terminal
