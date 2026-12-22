#pragma once

#include "ghostty/Terminal.hpp"

#include "qcolor.h"
#include "qfont.h"
#include "qimage.h"
#include "qpainter.h"
#include "qstring.h"

#include <functional>
#include <vector>

namespace loaf::terminal {

    struct SPaintMetrics {
        double cellWidth  = 8.0;
        double cellHeight = 16.0;
        double baseline   = 12.0;
        double padX       = 0.0;
        double padY       = 0.0;
        QFont  regularFont;
        QFont  boldFont;
        QFont  italicFont;
        QFont  boldItalicFont;
    };

    // Stateless QPainter helpers for crisp terminal row rendering, underlines, cursors, search highlights, and Kitty images.
    class CTerminalPainter {
      public:
        static void paintRow(QPainter& painter, const SRenderRow& row, const SPaintMetrics& metrics, const SRenderColors& colors, const QColor& selectionColor, int hoveredLinkRow,
                             int hoveredLinkCol);
        static void paintUnderline(QPainter& painter, EUnderlineStyle style, double x, double baselineY, double width, const QColor& color);
        static void paintCursor(QPainter& painter, const SCursorState& cursor, const SPaintMetrics& metrics, const QColor& cursorColor, const QColor& bgColor, bool focused);
        static void paintSearchHighlights(QPainter& painter, const std::vector<SSearchHighlight>& highlights, const SPaintMetrics& metrics, const QColor& matchColor,
                                          const QColor& activeColor);
        static void paintPreedit(QPainter& painter, const SCursorState& cursor, const QString& preeditText, const SPaintMetrics& metrics, const SRenderColors& colors);
        static void paintImageLayer(QPainter& painter, const std::vector<SImagePlacement>& placements, EImageLayer layer, const SPaintMetrics& metrics,
                                    const std::function<QImage(uint32_t, uint64_t)>& resolveImage);
    };

} // namespace loaf::terminal
