#pragma once

#include "../utils/GuiDispatcher.hpp"

#include "qdbusextratypes.h"
#include "qobject.h"
#include "qstring.h"

#include <filesystem>
#include <string>

namespace loaf {

    class CFolderWatcher;

    // Manages system dark mode, wallpaper palette watchers, host/hardware probes, icon theme, and language settings.
    // Ownership: Qt parent-child owned by CLoafCore.
    class CAppearanceController : public QObject {
        Q_OBJECT

      public:
        explicit CAppearanceController(QObject* parent = nullptr);
        ~CAppearanceController() override;

        [[nodiscard]] bool isDark() const {
            return mIsDark;
        }
        [[nodiscard]] QString wallpaperColorsJson() const {
            return mWallpaperColorsJson;
        }
        [[nodiscard]] QString hostname() const {
            return mHostname;
        }
        [[nodiscard]] QString deviceType() const {
            return mDeviceType;
        }
        [[nodiscard]] QString pcName() const {
            return mPcName;
        }
        [[nodiscard]] QString iconTheme() const {
            return mIconTheme;
        }
        [[nodiscard]] bool lowEndHardware() const {
            return mLowEndHardware;
        }

        void                  reloadWallpaperColors();
        [[nodiscard]] QString wallpaperPaletteSourcesJson() const;
        [[nodiscard]] QString effectiveLanguage() const;
        void                  setLanguage(const QString& lang);
        [[nodiscard]] QString availableLanguages() const;
        [[nodiscard]] bool    languageOverriddenByEnv() const;
        [[nodiscard]] QString importedAdminFontFamily() const;
        [[nodiscard]] double  importedAdminFontFactor() const;
        void                  setPcCustomName(const QString& name);
        [[nodiscard]] QString resolveIcon(const QString& source, const QString& name) const;
        [[nodiscard]] QString iconThemesJson() const;
        [[nodiscard]] QString themeIconNamesJson(const QString& theme) const;
        [[nodiscard]] QString setCustomIconSpec(const QString& path, const QString& specJson);
        void                  clearCustomIcon(const QString& path);

      signals:
        void isDarkChanged();
        void wallpaperColorsJsonChanged();
        void pcNameChanged();
        void iconThemeChanged();

      private slots:
        void onPortalSettingChanged(const QString& ns, const QString& key, const QDBusVariant& value);

      private:
        void                  syncColorsWatchers();

        CFolderWatcher*       mColorsDirWatcher    = nullptr;
        CFolderWatcher*       mColorsTargetWatcher = nullptr;
        std::filesystem::path mWatchedColorsDir;
        std::string           mWatchedColorsFile;
        std::filesystem::path mWatchedColorsTargetDir;
        std::string           mWatchedColorsTargetFile;

        bool                  mIsDark = false;
        QString               mWallpaperColorsJson;
        QString               mHostname;
        QString               mDeviceType;
        QString               mPcName;
        QString               mIconTheme      = QStringLiteral("hicolor");
        bool                  mLowEndHardware = false;
        CGuiDispatcher        mDispatcher;
    };

} // namespace loaf
