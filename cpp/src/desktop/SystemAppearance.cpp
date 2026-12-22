#include "SystemAppearance.hpp"

#include "../utils/DbusUtil.hpp"
#include "../utils/FileUtil.hpp"
#include "../utils/StringUtil.hpp"

#include "qcoreapplication.h"
#include "qguiapplication.h"
#include "qicon.h"
#include "qstylehints.h"
#include "qthread.h"

#include <filesystem>
#include <vector>

namespace loaf {

    namespace {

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
                const std::string low = toLowerCopy(gnomeVar.toString().toStdString());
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
                std::optional<bool> found;
                forEachLine(*content, [&](std::string_view line) {
                    const std::string_view trimmed = trimView(line);
                    const std::size_t      eq      = trimmed.find('=');
                    if (eq == std::string_view::npos)
                        return true;
                    if (trimView(trimmed.substr(0, eq)) != "gtk-application-prefer-dark-theme")
                        return true;
                    const std::string val = toLowerCopy(trimView(trimmed.substr(eq + 1)));
                    if (val == "1" || val == "true" || val == "yes" || val == "on") {
                        found = true;
                        return false;
                    }
                    if (val == "0" || val == "false" || val == "no" || val == "off") {
                        found = false;
                        return false;
                    }
                    return true;
                });
                if (found.has_value())
                    return found;
            }
            return std::nullopt;
        }

    } // namespace

    bool detectSystemDarkMode() {
        if (const auto dark = darkFromQtStyleHints(); dark.has_value())
            return *dark;
        if (const auto dark = darkFromPortal(); dark.has_value())
            return *dark;
        if (const auto dark = darkFromGtkSettings(); dark.has_value())
            return *dark;
        return true;
    }

    std::optional<bool> detectDarkModeFromGtk() {
        return darkFromGtkSettings();
    }

    std::optional<std::string> detectSystemIconTheme(bool allowPortalDbus, std::string_view qtThemeHint) {
        if (allowPortalDbus) {
            const QVariant    outer = readPortalSetting(QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("icon-theme"));
            const std::string val   = trimCopy(outer.toString().toStdString());
            if (!val.empty())
                return val;
        }
        std::string val = trimCopy(qtThemeHint);
        if (val.empty()) {
            auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
            if (app != nullptr && QThread::currentThread() == app->thread())
                val = trimCopy(QIcon::themeName().toStdString());
        }
        return val.empty() ? std::nullopt : std::optional<std::string>(std::move(val));
    }

} // namespace loaf
