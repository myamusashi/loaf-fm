#pragma once

#include "qobject.h"
#include "qstring.h"
#include "qvariant.h"

namespace loaf {

    // Typed application preferences backed by CSettingsStore with clamping and legacy migrations.
    // Ownership: QML-parented when instantiated inside Theme, or C++-parented in tests.
    class CAppPreferences : public QObject {
        Q_OBJECT

        Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
        Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
        Q_PROPERTY(double backgroundOpacity READ backgroundOpacity WRITE setBackgroundOpacity NOTIFY backgroundOpacityChanged)
        Q_PROPERTY(double panelOpacity READ panelOpacity WRITE setPanelOpacity NOTIFY panelOpacityChanged)
        Q_PROPERTY(QString accentName READ accentName WRITE setAccentName NOTIFY accentNameChanged)
        Q_PROPERTY(QString wallpaperPaletteSource READ wallpaperPaletteSource WRITE setWallpaperPaletteSource NOTIFY wallpaperPaletteSourceChanged)
        Q_PROPERTY(QString iconSource READ iconSource WRITE setIconSource NOTIFY iconSourceChanged)
        Q_PROPERTY(QString customIconTheme READ customIconTheme WRITE setCustomIconTheme NOTIFY customIconThemeChanged)
        Q_PROPERTY(QString phosphorWeight READ phosphorWeight WRITE setPhosphorWeight NOTIFY phosphorWeightChanged)
        Q_PROPERTY(QString dragAction READ dragAction WRITE setDragAction NOTIFY dragActionChanged)
        Q_PROPERTY(bool showThumbnails READ showThumbnails WRITE setShowThumbnails NOTIFY showThumbnailsChanged)
        Q_PROPERTY(QString thumbnailShape READ thumbnailShape WRITE setThumbnailShape NOTIFY thumbnailShapeChanged)
        Q_PROPERTY(bool showExperimentalIcons READ showExperimentalIcons WRITE setShowExperimentalIcons NOTIFY showExperimentalIconsChanged)
        Q_PROPERTY(bool showAdvancedArchives READ showAdvancedArchives WRITE setShowAdvancedArchives NOTIFY showAdvancedArchivesChanged)
        Q_PROPERTY(bool shareViaLinkEnabled READ shareViaLinkEnabled WRITE setShareViaLinkEnabled NOTIFY shareViaLinkEnabledChanged)
        Q_PROPERTY(bool smbAutoDiscovery READ smbAutoDiscovery WRITE setSmbAutoDiscovery NOTIFY smbAutoDiscoveryChanged)
        Q_PROPERTY(QString shareProvider READ shareProvider WRITE setShareProvider NOTIFY shareProviderChanged)
        Q_PROPERTY(bool shareCompressFolders READ shareCompressFolders WRITE setShareCompressFolders NOTIFY shareCompressFoldersChanged)
        Q_PROPERTY(bool shareCompressFiles READ shareCompressFiles WRITE setShareCompressFiles NOTIFY shareCompressFilesChanged)
        Q_PROPERTY(QString shareCompressFormat READ shareCompressFormat WRITE setShareCompressFormat NOTIFY shareCompressFormatChanged)
        Q_PROPERTY(QString sharePassword READ sharePassword WRITE setSharePassword NOTIFY sharePasswordChanged)
        Q_PROPERTY(int shareExpirationHours READ shareExpirationHours WRITE setShareExpirationHours NOTIFY shareExpirationHoursChanged)
        Q_PROPERTY(int shareThrottleKbps READ shareThrottleKbps WRITE setShareThrottleKbps NOTIFY shareThrottleKbpsChanged)
        Q_PROPERTY(QString contextMenuMode READ contextMenuMode WRITE setContextMenuMode NOTIFY contextMenuModeChanged)
        Q_PROPERTY(QVariantMap disabledMenuItems READ disabledMenuItems WRITE setDisabledMenuItems NOTIFY disabledMenuItemsChanged)
        Q_PROPERTY(bool hideTrashWhenEmpty READ hideTrashWhenEmpty WRITE setHideTrashWhenEmpty NOTIFY hideTrashWhenEmptyChanged)
        Q_PROPERTY(QString toolbarOperations READ toolbarOperations WRITE setToolbarOperations NOTIFY toolbarOperationsChanged)
        Q_PROPERTY(bool showNewTabButton READ showNewTabButton WRITE setShowNewTabButton NOTIFY showNewTabButtonChanged)
        Q_PROPERTY(bool showNewWindowButton READ showNewWindowButton WRITE setShowNewWindowButton NOTIFY showNewWindowButtonChanged)
        Q_PROPERTY(QString pathBarMode READ pathBarMode WRITE setPathBarMode NOTIFY pathBarModeChanged)
        Q_PROPERTY(QString openFolderMode READ openFolderMode WRITE setOpenFolderMode NOTIFY openFolderModeChanged)
        Q_PROPERTY(QString archiveOpenAction READ archiveOpenAction WRITE setArchiveOpenAction NOTIFY archiveOpenActionChanged)
        Q_PROPERTY(QString quickLookMode READ quickLookMode WRITE setQuickLookMode NOTIFY quickLookModeChanged)
        Q_PROPERTY(QString clickToOpen READ clickToOpen WRITE setClickToOpen NOTIFY clickToOpenChanged)
        Q_PROPERTY(int scrollStrength READ scrollStrength WRITE setScrollStrength NOTIFY scrollStrengthChanged)
        Q_PROPERTY(QString iconColorMode READ iconColorMode WRITE setIconColorMode NOTIFY iconColorModeChanged)
        Q_PROPERTY(QString iconColor READ iconColor WRITE setIconColor NOTIFY iconColorChanged)
        Q_PROPERTY(bool showTooltips READ showTooltips WRITE setShowTooltips NOTIFY showTooltipsChanged)
        Q_PROPERTY(bool showOutlines READ showOutlines WRITE setShowOutlines NOTIFY showOutlinesChanged)
        Q_PROPERTY(int outlineIntensity READ outlineIntensity WRITE setOutlineIntensity NOTIFY outlineIntensityChanged)
        Q_PROPERTY(bool showBackgroundShapes READ showBackgroundShapes WRITE setShowBackgroundShapes NOTIFY showBackgroundShapesChanged)
        Q_PROPERTY(QString lowPowerSetting READ lowPowerSetting WRITE setLowPowerSetting NOTIFY lowPowerSettingChanged)
        Q_PROPERTY(bool reduceMotionSetting READ reduceMotionSetting WRITE setReduceMotionSetting NOTIFY reduceMotionSettingChanged)
        Q_PROPERTY(int zoomIndex READ zoomIndex WRITE setZoomIndex NOTIFY zoomIndexChanged)
        Q_PROPERTY(double fontScaleSetting READ fontScaleSetting WRITE setFontScaleSetting NOTIFY fontScaleSettingChanged)
        Q_PROPERTY(bool clickToRename READ clickToRename WRITE setClickToRename NOTIFY clickToRenameChanged)
        Q_PROPERTY(bool searchContents READ searchContents WRITE setSearchContents NOTIFY searchContentsChanged)
        Q_PROPERTY(QString fontChoice READ fontChoice WRITE setFontChoice NOTIFY fontChoiceChanged)
        Q_PROPERTY(QString customFontFamily READ customFontFamily WRITE setCustomFontFamily NOTIFY customFontFamilyChanged)
        Q_PROPERTY(QString monoFontFamily READ monoFontFamily WRITE setMonoFontFamily NOTIFY monoFontFamilyChanged)
        Q_PROPERTY(QString density READ density WRITE setDensity NOTIFY densityChanged)
        Q_PROPERTY(int fontWeight READ fontWeight WRITE setFontWeight NOTIFY fontWeightChanged)
        Q_PROPERTY(bool highContrast READ highContrast WRITE setHighContrast NOTIFY highContrastChanged)
        Q_PROPERTY(int cornerRadius READ cornerRadius WRITE setCornerRadius NOTIFY cornerRadiusChanged)
        Q_PROPERTY(QString terminalSyncMode READ terminalSyncMode WRITE setTerminalSyncMode NOTIFY terminalSyncModeChanged)
        Q_PROPERTY(QString terminalDockPosition READ terminalDockPosition WRITE setTerminalDockPosition NOTIFY terminalDockPositionChanged)
        Q_PROPERTY(int terminalPanelSize READ terminalPanelSize WRITE setTerminalPanelSize NOTIFY terminalPanelSizeChanged)
        Q_PROPERTY(int terminalFontSize READ terminalFontSize WRITE setTerminalFontSize NOTIFY terminalFontSizeChanged)
        Q_PROPERTY(QString terminalShell READ terminalShell WRITE setTerminalShell NOTIFY terminalShellChanged)
        Q_PROPERTY(int terminalScrollbackMb READ terminalScrollbackMb WRITE setTerminalScrollbackMb NOTIFY terminalScrollbackMbChanged)
        Q_PROPERTY(QString terminalCursorStyle READ terminalCursorStyle WRITE setTerminalCursorStyle NOTIFY terminalCursorStyleChanged)
        Q_PROPERTY(bool terminalCursorBlink READ terminalCursorBlink WRITE setTerminalCursorBlink NOTIFY terminalCursorBlinkChanged)
        Q_PROPERTY(bool terminalAllowOsc52Write READ terminalAllowOsc52Write WRITE setTerminalAllowOsc52Write NOTIFY terminalAllowOsc52WriteChanged)
        Q_PROPERTY(bool loaded READ loaded NOTIFY loadedChanged)

      public:
        explicit CAppPreferences(QObject* parent = nullptr);

        [[nodiscard]] QString themeMode() const {
            return mThemeMode;
        }
        void                  setThemeMode(const QString& value);

        [[nodiscard]] QString language() const {
            return mLanguage;
        }
        void                 setLanguage(const QString& value);

        [[nodiscard]] double backgroundOpacity() const {
            return mBackgroundOpacity;
        }
        void                 setBackgroundOpacity(double value);

        [[nodiscard]] double panelOpacity() const {
            return mPanelOpacity;
        }
        void                  setPanelOpacity(double value);

        [[nodiscard]] QString accentName() const {
            return mAccentName;
        }
        void                  setAccentName(const QString& value);

        [[nodiscard]] QString wallpaperPaletteSource() const {
            return mWallpaperPaletteSource;
        }
        void                  setWallpaperPaletteSource(const QString& value);

        [[nodiscard]] QString iconSource() const {
            return mIconSource;
        }
        void                  setIconSource(const QString& value);

        [[nodiscard]] QString customIconTheme() const {
            return mCustomIconTheme;
        }
        void                  setCustomIconTheme(const QString& value);

        [[nodiscard]] QString phosphorWeight() const {
            return mPhosphorWeight;
        }
        void                  setPhosphorWeight(const QString& value);

        [[nodiscard]] QString dragAction() const {
            return mDragAction;
        }
        void               setDragAction(const QString& value);

        [[nodiscard]] bool showThumbnails() const {
            return mShowThumbnails;
        }
        void                  setShowThumbnails(bool value);

        [[nodiscard]] QString thumbnailShape() const {
            return mThumbnailShape;
        }
        void               setThumbnailShape(const QString& value);

        [[nodiscard]] bool showExperimentalIcons() const {
            return mShowExperimentalIcons;
        }
        void               setShowExperimentalIcons(bool value);

        [[nodiscard]] bool showAdvancedArchives() const {
            return mShowAdvancedArchives;
        }
        void               setShowAdvancedArchives(bool value);

        [[nodiscard]] bool shareViaLinkEnabled() const {
            return mShareViaLinkEnabled;
        }
        void               setShareViaLinkEnabled(bool value);

        [[nodiscard]] bool smbAutoDiscovery() const {
            return mSmbAutoDiscovery;
        }
        void                  setSmbAutoDiscovery(bool value);

        [[nodiscard]] QString shareProvider() const {
            return mShareProvider;
        }
        void               setShareProvider(const QString& value);

        [[nodiscard]] bool shareCompressFolders() const {
            return mShareCompressFolders;
        }
        void               setShareCompressFolders(bool value);

        [[nodiscard]] bool shareCompressFiles() const {
            return mShareCompressFiles;
        }
        void                  setShareCompressFiles(bool value);

        [[nodiscard]] QString shareCompressFormat() const {
            return mShareCompressFormat;
        }
        void                  setShareCompressFormat(const QString& value);

        [[nodiscard]] QString sharePassword() const {
            return mSharePassword;
        }
        void              setSharePassword(const QString& value);

        [[nodiscard]] int shareExpirationHours() const {
            return mShareExpirationHours;
        }
        void              setShareExpirationHours(int value);

        [[nodiscard]] int shareThrottleKbps() const {
            return mShareThrottleKbps;
        }
        void                  setShareThrottleKbps(int value);

        [[nodiscard]] QString contextMenuMode() const {
            return mContextMenuMode;
        }
        void                      setContextMenuMode(const QString& value);

        [[nodiscard]] QVariantMap disabledMenuItems() const {
            return mDisabledMenuItems;
        }
        void               setDisabledMenuItems(const QVariantMap& value);

        [[nodiscard]] bool hideTrashWhenEmpty() const {
            return mHideTrashWhenEmpty;
        }
        void                  setHideTrashWhenEmpty(bool value);

        [[nodiscard]] QString toolbarOperations() const {
            return mToolbarOperations;
        }
        void               setToolbarOperations(const QString& value);

        [[nodiscard]] bool showNewTabButton() const {
            return mShowNewTabButton;
        }
        void               setShowNewTabButton(bool value);

        [[nodiscard]] bool showNewWindowButton() const {
            return mShowNewWindowButton;
        }
        void                  setShowNewWindowButton(bool value);

        [[nodiscard]] QString pathBarMode() const {
            return mPathBarMode;
        }
        void                  setPathBarMode(const QString& value);

        [[nodiscard]] QString openFolderMode() const {
            return mOpenFolderMode;
        }
        void                  setOpenFolderMode(const QString& value);

        [[nodiscard]] QString archiveOpenAction() const {
            return mArchiveOpenAction;
        }
        void                  setArchiveOpenAction(const QString& value);

        [[nodiscard]] QString quickLookMode() const {
            return mQuickLookMode;
        }
        void                  setQuickLookMode(const QString& value);

        [[nodiscard]] QString clickToOpen() const {
            return mClickToOpen;
        }
        void              setClickToOpen(const QString& value);

        [[nodiscard]] int scrollStrength() const {
            return mScrollStrength;
        }
        void                  setScrollStrength(int value);

        [[nodiscard]] QString iconColorMode() const {
            return mIconColorMode;
        }
        void                  setIconColorMode(const QString& value);

        [[nodiscard]] QString iconColor() const {
            return mIconColor;
        }
        void               setIconColor(const QString& value);

        [[nodiscard]] bool showTooltips() const {
            return mShowTooltips;
        }
        void               setShowTooltips(bool value);

        [[nodiscard]] bool showOutlines() const {
            return mShowOutlines;
        }
        void              setShowOutlines(bool value);

        [[nodiscard]] int outlineIntensity() const {
            return mOutlineIntensity;
        }
        void               setOutlineIntensity(int value);

        [[nodiscard]] bool showBackgroundShapes() const {
            return mShowBackgroundShapes;
        }
        void                  setShowBackgroundShapes(bool value);

        [[nodiscard]] QString lowPowerSetting() const {
            return mLowPowerSetting;
        }
        void               setLowPowerSetting(const QString& value);

        [[nodiscard]] bool reduceMotionSetting() const {
            return mReduceMotionSetting;
        }
        void              setReduceMotionSetting(bool value);

        [[nodiscard]] int zoomIndex() const {
            return mZoomIndex;
        }
        void                 setZoomIndex(int value);

        [[nodiscard]] double fontScaleSetting() const {
            return mFontScaleSetting;
        }
        void               setFontScaleSetting(double value);

        [[nodiscard]] bool clickToRename() const {
            return mClickToRename;
        }
        void               setClickToRename(bool value);

        [[nodiscard]] bool searchContents() const {
            return mSearchContents;
        }
        void                  setSearchContents(bool value);

        [[nodiscard]] QString fontChoice() const {
            return mFontChoice;
        }
        void                  setFontChoice(const QString& value);

        [[nodiscard]] QString customFontFamily() const {
            return mCustomFontFamily;
        }
        void                  setCustomFontFamily(const QString& value);

        [[nodiscard]] QString monoFontFamily() const {
            return mMonoFontFamily;
        }
        void                  setMonoFontFamily(const QString& value);

        [[nodiscard]] QString density() const {
            return mDensity;
        }
        void              setDensity(const QString& value);

        [[nodiscard]] int fontWeight() const {
            return mFontWeight;
        }
        void               setFontWeight(int value);

        [[nodiscard]] bool highContrast() const {
            return mHighContrast;
        }
        void              setHighContrast(bool value);

        [[nodiscard]] int cornerRadius() const {
            return mCornerRadius;
        }
        void                  setCornerRadius(int value);

        [[nodiscard]] QString terminalSyncMode() const {
            return mTerminalSyncMode;
        }
        void                  setTerminalSyncMode(const QString& value);

        [[nodiscard]] QString terminalDockPosition() const {
            return mTerminalDockPosition;
        }
        void              setTerminalDockPosition(const QString& value);

        [[nodiscard]] int terminalPanelSize() const {
            return mTerminalPanelSize;
        }
        void              setTerminalPanelSize(int value);

        [[nodiscard]] int terminalFontSize() const {
            return mTerminalFontSize;
        }
        void                  setTerminalFontSize(int value);

        [[nodiscard]] QString terminalShell() const {
            return mTerminalShell;
        }
        void              setTerminalShell(const QString& value);

        [[nodiscard]] int terminalScrollbackMb() const {
            return mTerminalScrollbackMb;
        }
        void                  setTerminalScrollbackMb(int value);

        [[nodiscard]] QString terminalCursorStyle() const {
            return mTerminalCursorStyle;
        }
        void               setTerminalCursorStyle(const QString& value);

        [[nodiscard]] bool terminalCursorBlink() const {
            return mTerminalCursorBlink;
        }
        void               setTerminalCursorBlink(bool value);

        [[nodiscard]] bool terminalAllowOsc52Write() const {
            return mTerminalAllowOsc52Write;
        }
        void               setTerminalAllowOsc52Write(bool value);

        [[nodiscard]] bool loaded() const {
            return mLoaded;
        }

        Q_INVOKABLE void                  load();
        [[nodiscard]] Q_INVOKABLE QString readSetting(const QString& key) const;
        Q_INVOKABLE void                  writeSetting(const QString& key, const QString& value) const;

      Q_SIGNALS:
        void themeModeChanged();
        void languageChanged();
        void backgroundOpacityChanged();
        void panelOpacityChanged();
        void accentNameChanged();
        void wallpaperPaletteSourceChanged();
        void iconSourceChanged();
        void customIconThemeChanged();
        void phosphorWeightChanged();
        void dragActionChanged();
        void showThumbnailsChanged();
        void thumbnailShapeChanged();
        void showExperimentalIconsChanged();
        void showAdvancedArchivesChanged();
        void shareViaLinkEnabledChanged();
        void smbAutoDiscoveryChanged();
        void shareProviderChanged();
        void shareCompressFoldersChanged();
        void shareCompressFilesChanged();
        void shareCompressFormatChanged();
        void sharePasswordChanged();
        void shareExpirationHoursChanged();
        void shareThrottleKbpsChanged();
        void contextMenuModeChanged();
        void disabledMenuItemsChanged();
        void hideTrashWhenEmptyChanged();
        void toolbarOperationsChanged();
        void showNewTabButtonChanged();
        void showNewWindowButtonChanged();
        void pathBarModeChanged();
        void openFolderModeChanged();
        void archiveOpenActionChanged();
        void quickLookModeChanged();
        void clickToOpenChanged();
        void scrollStrengthChanged();
        void iconColorModeChanged();
        void iconColorChanged();
        void showTooltipsChanged();
        void showOutlinesChanged();
        void outlineIntensityChanged();
        void showBackgroundShapesChanged();
        void lowPowerSettingChanged();
        void reduceMotionSettingChanged();
        void zoomIndexChanged();
        void fontScaleSettingChanged();
        void clickToRenameChanged();
        void searchContentsChanged();
        void fontChoiceChanged();
        void customFontFamilyChanged();
        void monoFontFamilyChanged();
        void densityChanged();
        void fontWeightChanged();
        void highContrastChanged();
        void cornerRadiusChanged();
        void terminalSyncModeChanged();
        void terminalDockPositionChanged();
        void terminalPanelSizeChanged();
        void terminalFontSizeChanged();
        void terminalShellChanged();
        void terminalScrollbackMbChanged();
        void terminalCursorStyleChanged();
        void terminalCursorBlinkChanged();
        void terminalAllowOsc52WriteChanged();
        void loadedChanged();

      private:
        void        persist(std::string_view key, const QString& value) const;
        void        persistBool(std::string_view key, bool value) const;

        QString     mThemeMode = QStringLiteral("auto");
        QString     mLanguage;
        double      mBackgroundOpacity      = 1.0;
        double      mPanelOpacity           = 0.65;
        QString     mAccentName             = QStringLiteral("wallpaper");
        QString     mWallpaperPaletteSource = QStringLiteral("auto");
        QString     mIconSource             = QStringLiteral("phosphor");
        QString     mCustomIconTheme;
        QString     mPhosphorWeight        = QStringLiteral("regular");
        QString     mDragAction            = QStringLiteral("select");
        bool        mShowThumbnails        = true;
        QString     mThumbnailShape        = QStringLiteral("square");
        bool        mShowExperimentalIcons = false;
        bool        mShowAdvancedArchives  = false;
        bool        mShareViaLinkEnabled   = false;
        bool        mSmbAutoDiscovery      = true;
        QString     mShareProvider         = QStringLiteral("local");
        bool        mShareCompressFolders  = true;
        bool        mShareCompressFiles    = false;
        QString     mShareCompressFormat   = QStringLiteral("zip");
        QString     mSharePassword;
        int         mShareExpirationHours = 24;
        int         mShareThrottleKbps    = 0;
        QString     mContextMenuMode      = QStringLiteral("full");
        QVariantMap mDisabledMenuItems;
        bool        mHideTrashWhenEmpty   = true;
        QString     mToolbarOperations    = QStringLiteral("auto");
        bool        mShowNewTabButton     = true;
        bool        mShowNewWindowButton  = true;
        QString     mPathBarMode          = QStringLiteral("chips");
        QString     mOpenFolderMode       = QStringLiteral("current");
        QString     mArchiveOpenAction    = QStringLiteral("browse");
        QString     mQuickLookMode        = QStringLiteral("floating");
        QString     mClickToOpen          = QStringLiteral("double");
        int         mScrollStrength       = 33;
        QString     mIconColorMode        = QStringLiteral("folders");
        QString     mIconColor            = QStringLiteral("primary");
        bool        mShowTooltips         = true;
        bool        mShowOutlines         = true;
        int         mOutlineIntensity     = 100;
        bool        mShowBackgroundShapes = true;
        QString     mLowPowerSetting      = QStringLiteral("auto");
        bool        mReduceMotionSetting  = false;
        int         mZoomIndex            = 2;
        double      mFontScaleSetting     = 1.0;
        bool        mClickToRename        = false;
        bool        mSearchContents       = false;
        QString     mFontChoice           = QStringLiteral("system");
        QString     mCustomFontFamily;
        QString     mMonoFontFamily;
        QString     mDensity              = QStringLiteral("comfortable");
        int         mFontWeight           = 400;
        bool        mHighContrast         = false;
        int         mCornerRadius         = 12;
        QString     mTerminalSyncMode     = QStringLiteral("two_way");
        QString     mTerminalDockPosition = QStringLiteral("bottom");
        int         mTerminalPanelSize    = 280;
        int         mTerminalFontSize     = 11;
        QString     mTerminalShell;
        int         mTerminalScrollbackMb    = 10;
        QString     mTerminalCursorStyle     = QStringLiteral("bar");
        bool        mTerminalCursorBlink     = true;
        bool        mTerminalAllowOsc52Write = true;
        bool        mLoaded                  = false;
    };

} // namespace loaf
