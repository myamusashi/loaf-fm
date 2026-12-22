#include "TerminalPainter.hpp"

#include "qpainterpath.h"
#include "qpen.h"

#include <algorithm>
#include <cmath>

namespace loaf::terminal {

    void CTerminalPainter::paintUnderline(QPainter& painter, EUnderlineStyle style, double x, double baselineY, double width, const QColor& color) {
        if (style == EUnderlineStyle::None || width <= 0.0)
            return;

        const double y = baselineY + 2.0;
        QPen         pen(color, 1.25);
        pen.setCapStyle(Qt::FlatCap);

        switch (style) {
            case EUnderlineStyle::Single:
                painter.setPen(pen);
                painter.drawLine(QPointF(x, y), QPointF(x + width, y));
                break;
            case EUnderlineStyle::Double:
                pen.setWidthF(1.0);
                painter.setPen(pen);
                painter.drawLine(QPointF(x, y - 0.8), QPointF(x + width, y - 0.8));
                painter.drawLine(QPointF(x, y + 1.4), QPointF(x + width, y + 1.4));
                break;
            case EUnderlineStyle::Curly: {
                QPainterPath path;
                const double amp = 1.4;
                const double wl  = 4.0;
                path.moveTo(x, y);
                for (double dx = 0.0; dx <= width; dx += 1.0)
                    path.lineTo(x + dx, y + std::sin(dx * 3.14159265 / (wl * 0.5)) * amp);
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing, true);
                painter.setPen(pen);
                painter.drawPath(path);
                painter.restore();
                break;
            }
            case EUnderlineStyle::Dotted:
                pen.setStyle(Qt::DotLine);
                painter.setPen(pen);
                painter.drawLine(QPointF(x, y), QPointF(x + width, y));
                break;
            case EUnderlineStyle::Dashed:
                pen.setStyle(Qt::DashLine);
                painter.setPen(pen);
                painter.drawLine(QPointF(x, y), QPointF(x + width, y));
                break;
            case EUnderlineStyle::None: break;
        }
    }

    void CTerminalPainter::paintRow(QPainter& painter, const SRenderRow& row, const SPaintMetrics& metrics, const SRenderColors& colors, const QColor& selectionColor,
                                    int hoveredLinkRow, int hoveredLinkCol) {
        const double rowY = metrics.padY + static_cast<double>(row.row) * metrics.cellHeight;
        const double cw   = metrics.cellWidth;
        const double ch   = metrics.cellHeight;

        // Pass 1: cell backgrounds and selection highlights.
        for (size_t col = 0; col < row.cells.size(); ++col) {
            const SCellData& cell = row.cells[col];
            const double     x    = metrics.padX + static_cast<double>(col) * cw;

            QColor           bg;
            bool             drawBg = false;
            if (cell.inverse) {
                bg     = cell.hasExplicitFg ? cell.fg : colors.foreground;
                drawBg = true;
            } else if (cell.hasExplicitBg) {
                bg     = cell.bg;
                drawBg = true;
            }

            if (drawBg)
                painter.fillRect(QRectF(x, rowY, cw + 0.5, ch + 0.5), bg);

            if (cell.selected)
                painter.fillRect(QRectF(x, rowY, cw + 0.5, ch + 0.5), selectionColor);
        }

        // Pass 2: glyphs and text decorations.
        const double textY = rowY + metrics.baseline;
        for (size_t col = 0; col < row.cells.size(); ++col) {
            const SCellData& cell = row.cells[col];
            if (cell.wideSpacerTail)
                continue;

            const double spanW = cell.wide ? cw * 2.0 : cw;
            const double x     = metrics.padX + static_cast<double>(col) * cw;

            QColor       fg;
            if (cell.inverse)
                fg = cell.hasExplicitBg ? cell.bg : colors.background;
            else
                fg = cell.hasExplicitFg ? cell.fg : colors.foreground;

            if (cell.faint)
                fg.setAlphaF(fg.alphaF() * 0.58);

            if (!cell.invisible && !cell.text.isEmpty()) {
                const QFont& f = (cell.bold && cell.italic) ? metrics.boldItalicFont : cell.bold ? metrics.boldFont : cell.italic ? metrics.italicFont : metrics.regularFont;
                painter.setFont(f);
                painter.setPen(fg);
                painter.drawText(QPointF(x, textY), cell.text);
            }

            const bool            hoverLink = cell.hasHyperlink && static_cast<int>(row.row) == hoveredLinkRow && hoveredLinkCol >= 0;
            const EUnderlineStyle ulStyle   = hoverLink && cell.underline == EUnderlineStyle::None ? EUnderlineStyle::Single : cell.underline;
            if (ulStyle != EUnderlineStyle::None) {
                const QColor ulColor = cell.hasUnderlineClr ? cell.underlineColor : fg;
                paintUnderline(painter, ulStyle, x, textY, spanW, ulColor);
            }

            if (cell.strikethrough) {
                const double strikeY = rowY + ch * 0.52;
                painter.setPen(QPen(fg, 1.1));
                painter.drawLine(QPointF(x, strikeY), QPointF(x + spanW, strikeY));
            }
            if (cell.overline) {
                painter.setPen(QPen(fg, 1.1));
                painter.drawLine(QPointF(x, rowY + 1.0), QPointF(x + spanW, rowY + 1.0));
            }
        }
    }

    void CTerminalPainter::paintCursor(QPainter& painter, const SCursorState& cursor, const SPaintMetrics& metrics, const QColor& cursorColor, const QColor& /*bgColor*/,
                                       bool focused) {
        if (!cursor.visible || !cursor.inViewport)
            return;

        const double x = metrics.padX + static_cast<double>(cursor.col) * metrics.cellWidth;
        const double y = metrics.padY + static_cast<double>(cursor.row) * metrics.cellHeight;
        const double w = metrics.cellWidth;
        const double h = metrics.cellHeight;

        if (!focused || cursor.style == ECursorStyle::BlockHollow) {
            painter.save();
            painter.setPen(QPen(cursorColor, 1.25));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(x + 0.75, y + 0.75, w - 1.5, h - 1.5), 2.0, 2.0);
            painter.restore();
            return;
        }

        switch (cursor.style) {
            case ECursorStyle::Bar: painter.fillRect(QRectF(x, y + 1.0, 2.0, h - 2.0), cursorColor); break;
            case ECursorStyle::Underline: painter.fillRect(QRectF(x, y + h - 2.2, w, 2.2), cursorColor); break;
            case ECursorStyle::Block: {
                QColor fill = cursorColor;
                fill.setAlphaF(0.65);
                painter.fillRect(QRectF(x, y, w, h), fill);
                break;
            }
            case ECursorStyle::BlockHollow: break;
        }
    }

    void CTerminalPainter::paintSearchHighlights(QPainter& painter, const std::vector<SSearchHighlight>& highlights, const SPaintMetrics& metrics, const QColor& matchColor,
                                                 const QColor& activeColor) {
        for (const auto& hl : highlights) {
            const double x = metrics.padX + static_cast<double>(hl.startCol) * metrics.cellWidth;
            const double y = metrics.padY + static_cast<double>(hl.row) * metrics.cellHeight;
            const double w = static_cast<double>(hl.endCol - hl.startCol + 1) * metrics.cellWidth;
            const QRectF rect(x, y, w, metrics.cellHeight);
            painter.fillRect(rect, hl.isSelected ? activeColor : matchColor);
            if (hl.isSelected) {
                QColor border = activeColor;
                border.setAlpha(235);
                painter.setPen(QPen(border, 1.25));
                painter.drawRect(rect.adjusted(0.5, 0.5, -0.5, -0.5));
            }
        }
    }

    void CTerminalPainter::paintPreedit(QPainter& painter, const SCursorState& cursor, const QString& preeditText, const SPaintMetrics& metrics, const SRenderColors& colors) {
        if (preeditText.isEmpty() || !cursor.inViewport)
            return;
        const double x = metrics.padX + static_cast<double>(cursor.col) * metrics.cellWidth;
        const double y = metrics.padY + static_cast<double>(cursor.row) * metrics.cellHeight;
        const double w = std::max(metrics.cellWidth, static_cast<double>(preeditText.size()) * metrics.cellWidth);
        const QRectF rect(x, y, w, metrics.cellHeight);
        painter.fillRect(rect, colors.background);
        painter.setFont(metrics.regularFont);
        painter.setPen(colors.foreground);
        painter.drawText(QPointF(x, y + metrics.baseline), preeditText);
        paintUnderline(painter, EUnderlineStyle::Single, x, y + metrics.baseline, w, colors.foreground);
    }

    void CTerminalPainter::paintImageLayer(QPainter& painter, const std::vector<SImagePlacement>& placements, EImageLayer layer, const SPaintMetrics& metrics,
                                           const std::function<QImage(uint32_t, uint64_t)>& resolveImage) {
        for (const auto& p : placements) {
            if (p.layer != layer || p.pixelWidth == 0 || p.pixelHeight == 0)
                continue;
            const QImage img = resolveImage(p.imageId, p.generation);
            if (img.isNull())
                continue;

            const double destX = metrics.padX + static_cast<double>(p.col) * metrics.cellWidth + static_cast<double>(p.cellOffsetX);
            const double destY = metrics.padY + static_cast<double>(p.row) * metrics.cellHeight + static_cast<double>(p.cellOffsetY);
            const QRectF destRect(destX, destY, static_cast<double>(p.pixelWidth), static_cast<double>(p.pixelHeight));
            const QRectF srcRect(static_cast<double>(p.sourceX), static_cast<double>(p.sourceY),
                                 p.sourceWidth > 0 ? static_cast<double>(p.sourceWidth) : static_cast<double>(img.width()),
                                 p.sourceHeight > 0 ? static_cast<double>(p.sourceHeight) : static_cast<double>(img.height()));
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter.drawImage(destRect, img, srcRect);
            painter.restore();
        }
    }

} // namespace loaf::terminal
