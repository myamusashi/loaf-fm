#pragma once

#include "ghostty/Terminal.hpp"

#include "qcolor.h"
#include "qstring.h"

namespace loaf::terminal {

    // Derives harmonious, high-contrast ANSI 16 + fg/bg/cursor palettes matching Loaf-FM themes.
    class CTerminalPalette {
      public:
        [[nodiscard]] static SPaletteConfig resolve(const QString& accentName, bool isDark, const QColor& background, const QColor& foreground, const QColor& primary,
                                                    const QColor& muted);
    };

} // namespace loaf::terminal
