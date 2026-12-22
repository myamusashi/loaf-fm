#include "TerminalPalette.hpp"

#include <algorithm>
#include <array>

namespace loaf::terminal {

    namespace {

        using Hex16 = std::array<const char*, 16>;

        constexpr Hex16 kCatppuccinDark = {
            "#45475a", "#f38ba8", "#a6e3a1", "#f9e2af", "#89b4fa", "#f5c2e7", "#94e2d5", "#bac2de",
            "#585b70", "#f38ba8", "#a6e3a1", "#f9e2af", "#89b4fa", "#f5c2e7", "#94e2d5", "#a6adc8",
        };
        constexpr Hex16 kCatppuccinLight = {
            "#5c5f77", "#d20f39", "#40a02b", "#df8e1d", "#1e66f5", "#ea76cb", "#179299", "#acb0be",
            "#6c6f85", "#d20f39", "#40a02b", "#df8e1d", "#1e66f5", "#ea76cb", "#179299", "#bcc0cc",
        };

        constexpr Hex16 kNordDark = {
            "#3b4252", "#bf616a", "#a3be8c", "#ebcb8b", "#81a1c1", "#b48ead", "#88c0d0", "#e5e9f0",
            "#4c566a", "#bf616a", "#a3be8c", "#ebcb8b", "#81a1c1", "#b48ead", "#8fbcbb", "#eceff4",
        };
        constexpr Hex16 kNordLight = {
            "#3b4252", "#a83844", "#4f7c3c", "#9c6d1b", "#3b608a", "#855280", "#2f7889", "#6b778f",
            "#4c566a", "#bf4954", "#5d8f47", "#b57e22", "#4773a6", "#9a6394", "#3b8d9f", "#2e3440",
        };

        constexpr Hex16 kTokyoNightDark = {
            "#15161e", "#f7768e", "#9ece6a", "#e0af68", "#7aa2f7", "#bb9af7", "#7dcfff", "#a9b1d6",
            "#414868", "#f7768e", "#9ece6a", "#e0af68", "#7aa2f7", "#bb9af7", "#7dcfff", "#c0caf5",
        };
        constexpr Hex16 kTokyoNightLight = {
            "#343b58", "#8c4351", "#485e30", "#8f5e15", "#34548a", "#5a4a78", "#0f4b6e", "#6d738f",
            "#4e546e", "#a1495b", "#557038", "#a66d18", "#3d63a1", "#6c598f", "#145c87", "#1a1b26",
        };

        constexpr Hex16 kGruvboxDark = {
            "#282828", "#cc241d", "#98971a", "#d79921", "#458588", "#b16286", "#689d6a", "#a89984",
            "#928374", "#fb4934", "#b8bb26", "#fabd2f", "#83a598", "#d3869b", "#8ec07c", "#ebdbb2",
        };
        constexpr Hex16 kGruvboxLight = {
            "#3c3836", "#cc241d", "#98971a", "#d79921", "#458588", "#b16286", "#689d6a", "#7c6f64",
            "#665c54", "#9d0006", "#79740e", "#b57614", "#076678", "#8f3f71", "#427b58", "#282828",
        };

        constexpr Hex16 kRosePineDark = {
            "#26233a", "#eb6f92", "#31748f", "#f6c177", "#9ccfd8", "#c4a7e7", "#ebbcba", "#e0def4",
            "#6e6a86", "#eb6f92", "#31748f", "#f6c177", "#9ccfd8", "#c4a7e7", "#ebbcba", "#e0def4",
        };
        constexpr Hex16 kRosePineLight = {
            "#575279", "#b4637a", "#286983", "#ea9d34", "#56949f", "#907aa9", "#d7827e", "#797593",
            "#6e6a86", "#b4637a", "#286983", "#ea9d34", "#56949f", "#907aa9", "#d7827e", "#575279",
        };

        constexpr Hex16 kLavenderDark = {
            "#2b2933", "#f28b82", "#81c995", "#fdd663", "#8ab4f8", "#d0bcff", "#78d9ec", "#d6d3de",
            "#5f5a6b", "#f6aea9", "#a8dab5", "#fde293", "#aecbfa", "#eaddff", "#a1e4f2", "#f2eff8",
        };
        constexpr Hex16 kLavenderLight = {
            "#3c3847", "#b3261e", "#1e6e3c", "#996500", "#2f5bb5", "#65558f", "#0b6c7a", "#5e5765",
            "#5e5765", "#cf332a", "#268549", "#b57a00", "#3b6fd4", "#7b68ad", "#108294", "#1d1b20",
        };

        constexpr Hex16 kAmberDark = {
            "#2e2a24", "#f28b79", "#9cc981", "#f5bd6d", "#82b4e6", "#d7a6e0", "#7ac9be", "#e3d9cc",
            "#665e53", "#f7a899", "#b6d9a0", "#ffdea7", "#a3caf0", "#e6c2ed", "#9cdcd3", "#f5ede4",
        };
        constexpr Hex16 kAmberLight = {
            "#40372c", "#b83324", "#3d6e29", "#8f5b00", "#2b5e8f", "#7e4687", "#1e6e64", "#544b3f",
            "#6b6052", "#cf3d2d", "#4c8533", "#ad6e00", "#3673ad", "#9654a1", "#26877b", "#221b14",
        };

        [[nodiscard]] std::array<QColor, 16> parseHex16(const Hex16& hexes) {
            std::array<QColor, 16> out{};
            for (size_t i = 0; i < 16; ++i)
                out[i] = QColor(QLatin1StringView(hexes[i]));
            return out;
        }

        [[nodiscard]] std::array<QColor, 16> buildDynamicAnsi16(bool isDark, const QColor& bg, const QColor& fg, const QColor& primary, const QColor& muted) {
            // Harmonize standard ANSI hues slightly toward the active wallpaper primary hue while keeping distinctness and contrast.
            const double primaryHue = primary.isValid() && primary.hslHueF() >= 0.0 ? primary.hslHueF() : 0.72;
            auto         makeHue    = [&](double baseHueDeg, double sat, double light) {
                const double base  = baseHueDeg / 360.0;
                double       delta = primaryHue - base;
                if (delta > 0.5)
                    delta -= 1.0;
                if (delta < -0.5)
                    delta += 1.0;
                // Gentle 8% pull toward wallpaper accent keeps ANSI semantics immediately recognizable.
                double h = base + delta * 0.08;
                if (h < 0.0)
                    h += 1.0;
                if (h >= 1.0)
                    h -= 1.0;
                return QColor::fromHslF(static_cast<float>(h), static_cast<float>(sat), static_cast<float>(light));
            };

            const double normL   = isDark ? 0.68 : 0.36;
            const double brightL = isDark ? 0.78 : 0.44;
            const double normS   = isDark ? 0.68 : 0.66;
            const double brightS = isDark ? 0.78 : 0.74;

            const QColor black  = isDark ? bg.lighter(155) : fg.lighter(125);
            const QColor bBlack = muted.isValid() ? muted : (isDark ? bg.lighter(240) : fg.lighter(165));
            const QColor white  = isDark ? fg.darker(112) : muted;
            const QColor bWhite = fg;

            return {
                black,
                makeHue(4.0, normS, normL),   // red
                makeHue(130.0, normS, normL), // green
                makeHue(40.0, normS, normL),  // yellow
                makeHue(215.0, normS, normL), // blue
                makeHue(285.0, normS, normL), // magenta
                makeHue(182.0, normS, normL), // cyan
                white,
                bBlack,
                makeHue(4.0, brightS, brightL),
                makeHue(130.0, brightS, brightL),
                makeHue(40.0, brightS, brightL),
                makeHue(215.0, brightS, brightL),
                makeHue(285.0, brightS, brightL),
                makeHue(182.0, brightS, brightL),
                bWhite,
            };
        }

    } // namespace

    SPaletteConfig CTerminalPalette::resolve(const QString& accentName, bool isDark, const QColor& background, const QColor& foreground, const QColor& primary,
                                             const QColor& muted) {
        SPaletteConfig cfg{};
        cfg.isDark     = isDark;
        cfg.background = background.isValid() ? background : QColor(isDark ? "#121214" : "#faf8fc");
        cfg.foreground = foreground.isValid() ? foreground : QColor(isDark ? "#e6e6e8" : "#1d1b20");
        cfg.cursor     = primary.isValid() ? primary : cfg.foreground;

        if (accentName == QLatin1StringView("catppuccin"))
            cfg.ansi16 = parseHex16(isDark ? kCatppuccinDark : kCatppuccinLight);
        else if (accentName == QLatin1StringView("nord"))
            cfg.ansi16 = parseHex16(isDark ? kNordDark : kNordLight);
        else if (accentName == QLatin1StringView("tokyonight"))
            cfg.ansi16 = parseHex16(isDark ? kTokyoNightDark : kTokyoNightLight);
        else if (accentName == QLatin1StringView("gruvbox"))
            cfg.ansi16 = parseHex16(isDark ? kGruvboxDark : kGruvboxLight);
        else if (accentName == QLatin1StringView("rosepine"))
            cfg.ansi16 = parseHex16(isDark ? kRosePineDark : kRosePineLight);
        else if (accentName == QLatin1StringView("lavender"))
            cfg.ansi16 = parseHex16(isDark ? kLavenderDark : kLavenderLight);
        else if (accentName == QLatin1StringView("amber"))
            cfg.ansi16 = parseHex16(isDark ? kAmberDark : kAmberLight);
        else
            cfg.ansi16 = buildDynamicAnsi16(isDark, cfg.background, cfg.foreground, cfg.cursor, muted);

        return cfg;
    }

} // namespace loaf::terminal
