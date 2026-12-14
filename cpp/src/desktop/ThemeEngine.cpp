#include "ThemeEngine.hpp"

#include "../core/Util.hpp"

#include "qcoreapplication.h"
#include "qdbusconnection.h"
#include "qdbusextratypes.h"
#include "qdbusmessage.h"
#include "qguiapplication.h"
#include "qjsonarray.h"
#include "qjsondocument.h"
#include "qjsonobject.h"
#include "qstylehints.h"
#include "qthread.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <meta>
#include <utility>
#include <vector>

namespace loaf {

    namespace {

        struct SHsl {
            float h = 0.0F;
            float s = 0.0F;
            float l = 0.0F;
        };

        std::string_view trimView(std::string_view s) {
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0)
                s.remove_prefix(1);
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0)
                s.remove_suffix(1);
            return s;
        }

        std::string toLowerAscii(std::string_view s) {
            std::string out(s);
            for (char& ch : out)
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return out;
        }

        std::optional<std::string> readTextFile(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in)
                return std::nullopt;
            const auto sz = in.tellg();
            if (sz < 0)
                return std::nullopt;
            std::string out(static_cast<std::size_t>(sz), '\0');
            in.seekg(0, std::ios::beg);
            if (!out.empty() && !in.read(out.data(), static_cast<std::streamsize>(out.size())))
                return std::nullopt;
            return out;
        }

        SHsl rgbToHsl(SRgb rgb) {
            const float rf   = static_cast<float>(rgb.r) / 255.0F;
            const float gf   = static_cast<float>(rgb.g) / 255.0F;
            const float bf   = static_cast<float>(rgb.b) / 255.0F;
            const float maxV = std::max({rf, gf, bf});
            const float minV = std::min({rf, gf, bf});
            const float d    = maxV - minV;
            const float l    = (maxV + minV) / 2.0F;
            if (std::abs(d) < 1e-4F)
                return {0.0F, 0.0F, l};

            const float s = (l > 0.5F) ? (d / (2.0F - maxV - minV)) : (d / (maxV + minV));
            float       h = 0.0F;
            if (std::abs(maxV - rf) < 1e-4F)
                h = (gf - bf) / d + (gf < bf ? 6.0F : 0.0F);
            else if (std::abs(maxV - gf) < 1e-4F)
                h = (bf - rf) / d + 2.0F;
            else
                h = (rf - gf) / d + 4.0F;
            h *= 60.0F;
            return {h, s, l};
        }

        float hueToRgb(float p, float q, float t) {
            if (t < 0.0F)
                t += 1.0F;
            if (t > 1.0F)
                t -= 1.0F;
            if (t < 1.0F / 6.0F)
                return p + (q - p) * 6.0F * t;
            if (t < 1.0F / 2.0F)
                return q;
            if (t < 2.0F / 3.0F)
                return p + (q - p) * (2.0F / 3.0F - t) * 6.0F;
            return p;
        }

        SRgb hslToRgb(SHsl hsl) {
            const float lClamped = std::clamp(hsl.l, 0.0F, 1.0F);
            if (hsl.s <= 1e-4F) {
                const auto val = static_cast<std::uint8_t>(std::lround(lClamped * 255.0F));
                return {val, val, val};
            }
            const float q     = (lClamped < 0.5F) ? (lClamped * (1.0F + hsl.s)) : (lClamped + hsl.s - lClamped * hsl.s);
            const float p     = 2.0F * lClamped - q;
            float       hWrap = std::fmod(hsl.h, 360.0F);
            if (hWrap < 0.0F)
                hWrap += 360.0F;
            const float hNorm = hWrap / 360.0F;
            const auto  r     = static_cast<std::uint8_t>(std::lround(std::clamp(hueToRgb(p, q, hNorm + 1.0F / 3.0F), 0.0F, 1.0F) * 255.0F));
            const auto  g     = static_cast<std::uint8_t>(std::lround(std::clamp(hueToRgb(p, q, hNorm), 0.0F, 1.0F) * 255.0F));
            const auto  b     = static_cast<std::uint8_t>(std::lround(std::clamp(hueToRgb(p, q, hNorm - 1.0F / 3.0F), 0.0F, 1.0F) * 255.0F));
            return {r, g, b};
        }

        float channelLum(std::uint8_t c) noexcept {
            static const std::array<float, 256> kLut = []() {
                std::array<float, 256> lut{};
                for (std::size_t i = 0; i < 256; ++i) {
                    const float v = static_cast<float>(i) / 255.0F;
                    lut[i]        = (v <= 0.04045F) ? (v / 12.92F) : std::pow((v + 0.055F) / 1.055F, 2.4F);
                }
                return lut;
            }();
            return kLut[c];
        }

        std::string toCamelCase(std::string_view snake) {
            std::string out;
            out.reserve(snake.size());
            bool upper = false;
            for (const char ch : snake) {
                if (ch == '_') {
                    upper = true;
                    continue;
                }
                out.push_back(upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch);
                upper = false;
            }
            return out;
        }

        std::optional<std::string> jsonColor(const QJsonObject& obj, std::string_view snakeKey) {
            auto tryKey = [&](const QString& k) -> std::optional<std::string> {
                const QJsonValue v = obj.value(k);
                if (!v.isString())
                    return std::nullopt;
                const std::string raw = v.toString().trimmed().toStdString();
                if (const auto rgb = CThemeEngine::parseHex(raw); rgb.has_value())
                    return CThemeEngine::toHex(*rgb);
                return std::nullopt;
            };
            if (auto s = tryKey(QString::fromUtf8(snakeKey.data(), static_cast<qsizetype>(snakeKey.size()))))
                return s;
            const std::string camel = toCamelCase(snakeKey);
            if (camel != snakeKey) {
                if (auto s = tryKey(QString::fromStdString(camel)))
                    return s;
            }
            return std::nullopt;
        }

        std::optional<bool> darkFromQtStyleHints() {
            auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
            if (app == nullptr || QThread::currentThread() != app->thread())
                return std::nullopt;
            const Qt::ColorScheme scheme = app->styleHints()->colorScheme();
            if (scheme == Qt::ColorScheme::Dark)
                return true;
            if (scheme == Qt::ColorScheme::Light)
                return false;
            return std::nullopt;
        }

        QVariant readPortalSetting(const QString& ns, const QString& key) {
            QDBusConnection bus = QDBusConnection::sessionBus();
            if (!bus.isConnected())
                return {};
            QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                               QStringLiteral("org.freedesktop.portal.Settings"), QStringLiteral("Read"));
            call << ns << key;
            const QDBusMessage reply = bus.call(call, QDBus::Block, 500);
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
                return {};

            QVariant outer = reply.arguments().constFirst();
            if (outer.canConvert<QDBusVariant>())
                outer = outer.value<QDBusVariant>().variant();
            if (outer.canConvert<QDBusVariant>())
                outer = outer.value<QDBusVariant>().variant();
            return outer;
        }

        std::optional<bool> darkFromPortal() {
            if (const QVariant valVar = readPortalSetting(QStringLiteral("org.freedesktop.appearance"), QStringLiteral("color-scheme")); valVar.isValid()) {
                bool       ok  = false;
                const uint val = valVar.toUInt(&ok);
                if (ok) {
                    if (val == 1U)
                        return true;
                    if (val == 2U)
                        return false;
                }
            }
            if (const QVariant gnomeVar = readPortalSetting(QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("color-scheme")); gnomeVar.isValid()) {
                const std::string low = toLowerAscii(gnomeVar.toString().toStdString());
                if (low.find("prefer-dark") != std::string::npos)
                    return true;
                if (low.find("prefer-light") != std::string::npos)
                    return false;
            }
            return std::nullopt;
        }

        std::optional<bool> darkFromGtkSettings() {
            const std::vector<std::filesystem::path> candidates = {
                configHome() / "gtk-3.0/settings.ini",
                configHome() / "gtk-4.0/settings.ini",
                homeDir() / ".config/gtk-3.0/settings.ini",
                homeDir() / ".config/gtk-4.0/settings.ini",
            };
            for (const auto& candidate : candidates) {
                const auto content = readTextFile(candidate);
                if (!content.has_value())
                    continue;
                std::string_view sv(*content);
                std::size_t      pos = 0;
                while (pos < sv.size()) {
                    const std::size_t      nl      = sv.find('\n', pos);
                    const std::size_t      end     = (nl == std::string_view::npos) ? sv.size() : nl;
                    const std::string_view trimmed = trimView(sv.substr(pos, end - pos));
                    pos                            = (nl == std::string_view::npos) ? sv.size() : nl + 1;
                    const std::size_t eq           = trimmed.find('=');
                    if (eq == std::string_view::npos)
                        continue;
                    if (trimView(trimmed.substr(0, eq)) != "gtk-application-prefer-dark-theme")
                        continue;
                    const std::string val = toLowerAscii(trimView(trimmed.substr(eq + 1)));
                    if (val == "1" || val == "true" || val == "yes" || val == "on")
                        return true;
                    if (val == "0" || val == "false" || val == "no" || val == "off")
                        return false;
                }
            }
            return std::nullopt;
        }

        struct SPaletteScheme {
            std::string background;
            std::string surfaceContainerLowest;
            std::string surfaceContainerLow;
            std::string surfaceContainer;
            std::string surfaceContainerHigh;
            std::string surfaceContainerHighest;
            std::string primary;
            std::string onPrimary;
            std::string primaryContainer;
            std::string onPrimaryContainer;
            std::string secondaryContainer;
            std::string onSecondaryContainer;
            std::string tertiaryContainer;
            std::string onSurface;
            std::string onSurfaceVariant;
            std::string outline;
            std::string outlineVariant;
        };

        consteval std::string_view camelToSnakeStatic(std::string_view ident) {
            std::string out;
            out.reserve(ident.size() + 4);
            for (std::size_t i = 0; i < ident.size(); ++i) {
                const char ch = ident[i];
                if (ch >= 'A' && ch <= 'Z') {
                    if (i > 0)
                        out.push_back('_');
                    out.push_back(static_cast<char>(ch + ('a' - 'A')));
                } else {
                    out.push_back(ch);
                }
            }
            return std::string_view(std::define_static_string(out));
        }

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
        QJsonObject schemeToJson(const SPaletteScheme& scheme) {
            QJsonObject obj;
            template for (constexpr auto mem : std::define_static_array(std::meta::nonstatic_data_members_of(^^SPaletteScheme, std::meta::access_context::current()))) {
                constexpr std::string_view key = camelToSnakeStatic(std::meta::identifier_of(mem));
                obj.insert(QString::fromLatin1(key.data(), static_cast<qsizetype>(key.size())), QString::fromStdString(scheme.[:mem:]));
            }
            return obj;
        }
#pragma GCC diagnostic pop

    } // namespace

    bool CThemeEngine::detectSystemDarkMode() {
        if (const auto dark = darkFromQtStyleHints(); dark.has_value())
            return *dark;
        if (const auto dark = darkFromPortal(); dark.has_value())
            return *dark;
        if (const auto dark = darkFromGtkSettings(); dark.has_value())
            return *dark;
        return true;
    }

    std::optional<bool> CThemeEngine::detectDarkModeFromGtk() {
        return darkFromGtkSettings();
    }

    std::string CThemeEngine::readSystemHostname() {
        if (const auto s = readTextFile("/proc/sys/kernel/hostname"); s.has_value()) {
            const std::string_view trimmed = trimView(*s);
            if (!trimmed.empty())
                return std::string(trimmed);
        }
        return "PC";
    }

    std::string CThemeEngine::detectDeviceType() {
        if (const auto chassis = readTextFile("/sys/class/dmi/id/chassis_type"); chassis.has_value()) {
            const std::string_view t = trimView(*chassis);
            if (t == "8" || t == "9" || t == "10" || t == "11" || t == "14" || t == "30" || t == "31" || t == "32")
                return "laptop";
        }
        std::error_code ec;
        if (std::filesystem::exists("/sys/class/power_supply/BAT0", ec) || std::filesystem::exists("/sys/class/power_supply/BAT1", ec))
            return "laptop";
        return "desktop";
    }

    std::optional<SRgb> CThemeEngine::parseHex(std::string_view hex) {
        hex = trimView(hex);
        if (!hex.empty() && hex.front() == '#')
            hex.remove_prefix(1);

        auto parseByte = [](std::string_view sv) -> std::optional<std::uint8_t> {
            unsigned int val = 0;
            const auto   res = std::from_chars(sv.data(), sv.data() + sv.size(), val, 16);
            if (res.ec != std::errc{} || res.ptr != sv.data() + sv.size() || val > 255U)
                return std::nullopt;
            return static_cast<std::uint8_t>(val);
        };

        if (hex.size() == 3) {
            const auto r = parseByte(hex.substr(0, 1));
            const auto g = parseByte(hex.substr(1, 1));
            const auto b = parseByte(hex.substr(2, 1));
            if (!r || !g || !b)
                return std::nullopt;
            return SRgb{static_cast<std::uint8_t>(*r * 17U), static_cast<std::uint8_t>(*g * 17U), static_cast<std::uint8_t>(*b * 17U)};
        }
        if (hex.size() == 6) {
            const auto r = parseByte(hex.substr(0, 2));
            const auto g = parseByte(hex.substr(2, 2));
            const auto b = parseByte(hex.substr(4, 2));
            if (!r || !g || !b)
                return std::nullopt;
            return SRgb{*r, *g, *b};
        }
        return std::nullopt;
    }

    std::string CThemeEngine::toHex(SRgb rgb) {
        return std::format("#{:02x}{:02x}{:02x}", rgb.r, rgb.g, rgb.b);
    }

    float CThemeEngine::relativeLuminance(SRgb rgb) {
        return 0.2126F * channelLum(rgb.r) + 0.7152F * channelLum(rgb.g) + 0.0722F * channelLum(rgb.b);
    }

    float CThemeEngine::contrastRatio(SRgb c1, SRgb c2) {
        const float l1     = relativeLuminance(c1);
        const float l2     = relativeLuminance(c2);
        const float bright = std::max(l1, l2);
        const float dark   = std::min(l1, l2);
        return (bright + 0.05F) / (dark + 0.05F);
    }

    std::string CThemeEngine::ensureContrast(std::string_view textHex, std::string_view bgHex, float minContrast, bool preferLight) {
        contract_assert(minContrast >= 1.0F);
        const auto bgRgb   = parseHex(bgHex);
        const auto textRgb = parseHex(textHex);
        if (!bgRgb || !textRgb)
            return std::string(textHex);
        if (contrastRatio(*textRgb, *bgRgb) >= minContrast)
            return std::string(textHex);

        const auto [h, s, lUnused] = rgbToHsl(*textRgb);
        (void)lUnused;
        for (int i = 1; i < 25; ++i) {
            const float candidateL = preferLight ? std::clamp(0.5F + static_cast<float>(i) * 0.02F, 0.04F, 0.98F) : std::clamp(0.5F - static_cast<float>(i) * 0.02F, 0.04F, 0.98F);
            const SRgb  candidateRgb = hslToRgb({h, s * 0.7F, candidateL});
            if (contrastRatio(candidateRgb, *bgRgb) >= minContrast)
                return toHex(candidateRgb);
        }
        const float fallbackL = preferLight ? 0.96F : 0.08F;
        return toHex(hslToRgb({h, s * 0.5F, fallbackL}));
    }

    std::filesystem::path CThemeEngine::colorsFilePath() {
        return configHome() / "loaf" / "colors.json";
    }

    std::string CThemeEngine::normalizeWallpaperColors(std::string_view content) {
        const QJsonDocument doc = QJsonDocument::fromJson(QByteArray::fromRawData(content.data(), static_cast<qsizetype>(content.size())));
        if (!doc.isObject() || doc.object().isEmpty())
            return "{}";
        const QJsonObject val = doc.object();

        const QJsonObject colorsObj = val.contains(QStringLiteral("colors")) ? val.value(QStringLiteral("colors")).toObject() : val.value(QStringLiteral("colours")).toObject();
        const QJsonObject darkObj   = val.contains(QStringLiteral("dark")) ? val.value(QStringLiteral("dark")).toObject() : colorsObj.value(QStringLiteral("dark")).toObject();
        const QJsonObject lightObj  = val.contains(QStringLiteral("light")) ? val.value(QStringLiteral("light")).toObject() : colorsObj.value(QStringLiteral("light")).toObject();

        auto              pickFirst = [](std::initializer_list<const QJsonObject*> objs, std::string_view k, auto&& fallbackFn) -> std::string {
            for (const QJsonObject* o : objs) {
                if (o != nullptr && !o->isEmpty()) {
                    if (auto found = jsonColor(*o, k); found.has_value())
                        return std::move(*found);
                }
            }
            return fallbackFn();
        };

        auto pickPair = [](const QJsonObject& a, std::string_view ka, const QJsonObject& b, std::string_view kb, auto&& fallbackFn) -> std::string {
            if (!a.isEmpty()) {
                if (auto found = jsonColor(a, ka); found.has_value())
                    return std::move(*found);
            }
            if (!b.isEmpty()) {
                if (auto found = jsonColor(b, kb); found.has_value())
                    return std::move(*found);
            }
            return fallbackFn();
        };

        const std::string rawPrimary = pickFirst({&val, &darkObj, &lightObj, &colorsObj}, "primary", []() { return std::string("#cfc6ab"); });
        const std::string rawBg      = pickFirst({&val, &darkObj, &colorsObj}, "background", []() { return std::string("#141311"); });

        const SRgb        primaryRgb = parseHex(rawPrimary).value_or(SRgb{207, 198, 171});
        const SHsl        pHsl       = rgbToHsl(primaryRgb);
        const SRgb        bgRgb      = parseHex(rawBg).value_or(SRgb{20, 19, 17});
        const SHsl        bgHsl      = rgbToHsl(bgRgb);
        const float       tintH      = (bgHsl.s > 0.05F) ? bgHsl.h : pHsl.h;
        const float       tintS      = std::clamp(bgHsl.s, 0.04F, 0.25F);
        const bool        srcLight   = darkObj.isEmpty() && relativeLuminance(bgRgb) > 0.40F;

        auto              darkToken = [&](std::string_view k, auto&& fallbackFn) -> std::string {
            if (srcLight)
                return pickFirst({&darkObj}, k, fallbackFn);
            return pickFirst({&darkObj, &val, &colorsObj}, k, fallbackFn);
        };
        auto lightToken = [&](std::string_view k, auto&& fallbackFn) -> std::string {
            if (srcLight)
                return pickFirst({&lightObj, &val, &colorsObj}, k, fallbackFn);
            return pickFirst({&lightObj}, k, fallbackFn);
        };
        auto              hslHex = [](float h, float s, float l) { return [h, s, l]() { return toHex(hslToRgb({h, s, l})); }; };

        const std::string darkBg =
            srcLight ? pickPair(darkObj, "background", val, "inverse_surface", hslHex(tintH, tintS * 0.8F, 0.07F)) : darkToken("background", [&]() { return rawBg; });
        const std::string darkSurfLowest  = darkToken("surface_container_lowest", hslHex(tintH, srcLight ? tintS * 0.8F : tintS, 0.04F));
        const std::string darkSurfLow     = darkToken("surface_container_low", hslHex(tintH, srcLight ? tintS * 0.8F : tintS, 0.09F));
        const std::string darkSurf        = srcLight ? pickPair(darkObj, "surface_container", val, "inverse_surface", hslHex(tintH, tintS * 0.8F, 0.13F)) :
                                                       darkToken("surface_container", hslHex(tintH, tintS, 0.13F));
        const std::string darkSurfHigh    = darkToken("surface_container_high", hslHex(tintH, srcLight ? tintS * 0.8F : tintS, 0.17F));
        const std::string darkSurfHighest = darkToken("surface_container_highest", hslHex(tintH, srcLight ? tintS * 0.8F : tintS, 0.22F));
        const std::string darkPrimary =
            srcLight ? pickPair(darkObj, "primary", val, "inverse_primary", hslHex(pHsl.h, std::max(pHsl.s, 0.4F), 0.76F)) : darkToken("primary", [&]() { return rawPrimary; });
        const std::string    darkOnPrimary   = darkToken("on_primary", hslHex(pHsl.h, pHsl.s * 0.7F, 0.14F));
        const std::string    darkContainer   = darkToken("primary_container", hslHex(pHsl.h, pHsl.s * 0.6F, 0.28F));
        const std::string    darkOnContainer = darkToken("on_primary_container", hslHex(pHsl.h, pHsl.s * 0.5F, 0.92F));
        const std::string    darkSecCont     = darkToken("secondary_container", hslHex(std::fmod(pHsl.h + 25.0F, 360.0F), std::max(pHsl.s * 0.5F, 0.12F), 0.24F));
        const std::string    darkOnSecCont   = darkToken("on_secondary_container", hslHex(std::fmod(pHsl.h + 25.0F, 360.0F), std::max(pHsl.s * 0.4F, 0.10F), 0.90F));
        const std::string    darkTertCont    = darkToken("tertiary_container", hslHex(std::fmod(pHsl.h + 50.0F, 360.0F), std::max(pHsl.s * 0.4F, 0.10F), 0.22F));
        const std::string    rawDarkText     = srcLight ? pickPair(darkObj, "on_surface", val, "inverse_on_surface", []() { return std::string("#e6e2dd"); }) :
                                                          darkToken("on_surface", [&]() { return pickFirst({&val, &colorsObj}, "foreground", []() { return std::string("#e6e2dd"); }); });
        const std::string    rawDarkMuted    = darkToken("on_surface_variant", hslHex(tintH, 0.12F, 0.72F));
        const std::string    darkText        = ensureContrast(rawDarkText, darkSurf, 9.0F, true);
        const std::string    darkMuted       = ensureContrast(rawDarkMuted, darkSurf, 4.5F, true);
        const std::string    darkOutline     = darkToken("outline", hslHex(tintH, 0.10F, 0.56F));
        const std::string    darkOutlineVar  = darkToken("outline_variant", hslHex(tintH, 0.15F, 0.28F));

        const std::string    lightBg          = lightToken("background", hslHex(tintH, tintS * 0.6F, 0.98F));
        const std::string    lightSurfLowest  = lightToken("surface_container_lowest", []() { return std::string("#ffffff"); });
        const std::string    lightSurfLow     = lightToken("surface_container_low", hslHex(tintH, tintS * 0.6F, 0.96F));
        const std::string    lightSurf        = lightToken("surface_container", hslHex(tintH, tintS * 0.6F, 0.93F));
        const std::string    lightSurfHigh    = lightToken("surface_container_high", hslHex(tintH, tintS * 0.6F, 0.89F));
        const std::string    lightSurfHighest = lightToken("surface_container_highest", hslHex(tintH, tintS * 0.6F, 0.85F));
        const std::string    lightPrimary     = srcLight ? rawPrimary : pickPair(lightObj, "primary", val, "inverse_primary", hslHex(pHsl.h, std::max(pHsl.s, 0.65F), 0.38F));
        const std::string    lightOnPrimary   = lightToken("on_primary", []() { return std::string("#ffffff"); });
        const std::string    lightContainer   = lightToken("primary_container", hslHex(pHsl.h, std::max(pHsl.s * 0.55F, 0.15F), 0.88F));
        const std::string    lightOnContainer = lightToken("on_primary_container", hslHex(pHsl.h, std::max(pHsl.s * 0.75F, 0.30F), 0.14F));
        const std::string    lightSecCont     = lightToken("secondary_container", hslHex(std::fmod(pHsl.h + 25.0F, 360.0F), std::max(pHsl.s * 0.45F, 0.12F), 0.87F));
        const std::string    lightOnSecCont   = lightToken("on_secondary_container", hslHex(std::fmod(pHsl.h + 25.0F, 360.0F), std::max(pHsl.s * 0.70F, 0.25F), 0.15F));
        const std::string    lightTertCont    = lightToken("tertiary_container", hslHex(std::fmod(pHsl.h + 50.0F, 360.0F), std::max(pHsl.s * 0.35F, 0.10F), 0.88F));
        const std::string    rawLightText     = lightToken("on_surface", [&]() { return srcLight ? std::string("#1d1b19") : toHex(hslToRgb({tintH, 0.12F, 0.12F})); });
        const std::string    rawLightMuted    = lightToken("on_surface_variant", hslHex(tintH, 0.15F, 0.36F));
        const std::string    lightText        = ensureContrast(rawLightText, lightSurf, 9.0F, false);
        const std::string    lightMuted       = ensureContrast(rawLightMuted, lightSurf, 4.5F, false);
        const std::string    lightOutline     = lightToken("outline", hslHex(tintH, 0.12F, 0.48F));
        const std::string    lightOutlineVar  = lightToken("outline_variant", hslHex(tintH, 0.15F, 0.78F));

        const SPaletteScheme darkScheme{
            .background              = darkBg,
            .surfaceContainerLowest  = darkSurfLowest,
            .surfaceContainerLow     = darkSurfLow,
            .surfaceContainer        = darkSurf,
            .surfaceContainerHigh    = darkSurfHigh,
            .surfaceContainerHighest = darkSurfHighest,
            .primary                 = darkPrimary,
            .onPrimary               = darkOnPrimary,
            .primaryContainer        = darkContainer,
            .onPrimaryContainer      = darkOnContainer,
            .secondaryContainer      = darkSecCont,
            .onSecondaryContainer    = darkOnSecCont,
            .tertiaryContainer       = darkTertCont,
            .onSurface               = darkText,
            .onSurfaceVariant        = darkMuted,
            .outline                 = darkOutline,
            .outlineVariant          = darkOutlineVar,
        };
        const SPaletteScheme lightScheme{
            .background              = lightBg,
            .surfaceContainerLowest  = lightSurfLowest,
            .surfaceContainerLow     = lightSurfLow,
            .surfaceContainer        = lightSurf,
            .surfaceContainerHigh    = lightSurfHigh,
            .surfaceContainerHighest = lightSurfHighest,
            .primary                 = lightPrimary,
            .onPrimary               = lightOnPrimary,
            .primaryContainer        = lightContainer,
            .onPrimaryContainer      = lightOnContainer,
            .secondaryContainer      = lightSecCont,
            .onSecondaryContainer    = lightOnSecCont,
            .tertiaryContainer       = lightTertCont,
            .onSurface               = lightText,
            .onSurfaceVariant        = lightMuted,
            .outline                 = lightOutline,
            .outlineVariant          = lightOutlineVar,
        };

        const QJsonObject darkMap  = schemeToJson(darkScheme);
        const QJsonObject lightMap = schemeToJson(lightScheme);

        QJsonObject       out = darkMap;
        out.insert(QStringLiteral("dark"), darkMap);
        out.insert(QStringLiteral("light"), lightMap);
        return QJsonDocument(out).toJson(QJsonDocument::Compact).toStdString();
    }

    std::string CThemeEngine::readWallpaperColorsFrom(const std::filesystem::path& path) {
        const auto raw = readTextFile(path);
        if (!raw.has_value())
            return "{}";
        return normalizeWallpaperColors(*raw);
    }

    std::string CThemeEngine::readWallpaperColors() {
        return readWallpaperColorsFrom(colorsFilePath());
    }

    std::string CThemeEngine::wallpaperColorSourcesJson() {
        return "[]";
    }

} // namespace loaf
