#include "AppPreferences.hpp"

#include "../core/SettingsStore.hpp"

#include "qjsondocument.h"
#include "qjsonobject.h"

#include <algorithm>
#include <cmath>

namespace loaf {

    namespace {

        QString readRawSetting(std::string_view key) {
            const auto value = CSettingsStore::get(key);
            return value ? QString::fromStdString(*value) : QString{};
        }

        bool isAllowed(const QString& value, std::initializer_list<QLatin1StringView> allowed) {
            for (const QLatin1StringView candidate : allowed) {
                if (value == candidate)
                    return true;
            }
            return false;
        }

        double parseFiniteDouble(const QString& raw, bool& ok) {
            const QString trimmed = raw.trimmed();
            if (trimmed.isEmpty()) {
                ok = false;
                return 0.0;
            }
            const double val = trimmed.toDouble(&ok);
            ok               = ok && std::isfinite(val);
            return ok ? val : 0.0;
        }

        int parseIntDefault(const QString& raw, int fallback) {
            bool      ok  = false;
            const int val = raw.trimmed().toInt(&ok);
            return ok ? val : fallback;
        }

        QVariantMap parseMapJson(const QString& raw) {
            const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
            return doc.isObject() ? doc.object().toVariantMap() : QVariantMap{};
        }

        QString mapToJson(const QVariantMap& map) {
            return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact));
        }

    } // namespace

    CAppPreferences::CAppPreferences(QObject* parent) : QObject(parent) {}

    void CAppPreferences::persist(std::string_view key, const QString& value) const {
        if (!mLoaded)
            return;
        CSettingsStore::set(key, value.toStdString());
    }

    void CAppPreferences::persistBool(std::string_view key, bool value) const {
        persist(key, value ? QStringLiteral("true") : QStringLiteral("false"));
    }

    QString CAppPreferences::readSetting(const QString& key) const {
        return readRawSetting(key.toStdString());
    }

    void CAppPreferences::writeSetting(const QString& key, const QString& value) const {
        if (!mLoaded)
            return;
        CSettingsStore::set(key.toStdString(), value.toStdString());
    }

    void CAppPreferences::setThemeMode(const QString& value) {
        if (mThemeMode == value)
            return;
        mThemeMode = value;
        persist("themeMode", mThemeMode);
        emit themeModeChanged();
    }

    void CAppPreferences::setLanguage(const QString& value) {
        if (mLanguage == value)
            return;
        mLanguage = value;
        emit languageChanged();
    }

    void CAppPreferences::setBackgroundOpacity(double value) {
        if (qFuzzyCompare(mBackgroundOpacity, value))
            return;
        mBackgroundOpacity = value;
        persist("backgroundOpacity", QString::number(mBackgroundOpacity));
        emit backgroundOpacityChanged();
    }

    void CAppPreferences::setPanelOpacity(double value) {
        if (qFuzzyCompare(mPanelOpacity, value))
            return;
        mPanelOpacity = value;
        persist("panelOpacity", QString::number(mPanelOpacity));
        emit panelOpacityChanged();
    }

    void CAppPreferences::setAccentName(const QString& value) {
        if (mAccentName == value)
            return;
        mAccentName = value;
        persist("accentName", mAccentName);
        emit accentNameChanged();
    }

    void CAppPreferences::setWallpaperPaletteSource(const QString& value) {
        if (mWallpaperPaletteSource == value)
            return;
        mWallpaperPaletteSource = value;
        persist("wallpaperPaletteSource", mWallpaperPaletteSource);
        emit wallpaperPaletteSourceChanged();
    }

    void CAppPreferences::setIconSource(const QString& value) {
        if (mIconSource == value)
            return;
        mIconSource = value;
        persist("iconSource", mIconSource);
        emit iconSourceChanged();
    }

    void CAppPreferences::setCustomIconTheme(const QString& value) {
        if (mCustomIconTheme == value)
            return;
        mCustomIconTheme = value;
        persist("customIconTheme", mCustomIconTheme);
        emit customIconThemeChanged();
    }

    void CAppPreferences::setPhosphorWeight(const QString& value) {
        if (mPhosphorWeight == value)
            return;
        mPhosphorWeight = value;
        persist("phosphorWeight", mPhosphorWeight);
        emit phosphorWeightChanged();
    }

    void CAppPreferences::setDragAction(const QString& value) {
        if (mDragAction == value)
            return;
        mDragAction = value;
        persist("dragAction", mDragAction);
        emit dragActionChanged();
    }

    void CAppPreferences::setShowThumbnails(bool value) {
        if (mShowThumbnails == value)
            return;
        mShowThumbnails = value;
        persistBool("showThumbnails", mShowThumbnails);
        emit showThumbnailsChanged();
    }

    void CAppPreferences::setThumbnailShape(const QString& value) {
        if (mThumbnailShape == value)
            return;
        mThumbnailShape = value;
        persist("thumbnailShape", mThumbnailShape);
        emit thumbnailShapeChanged();
    }

    void CAppPreferences::setShowExperimentalIcons(bool value) {
        if (mShowExperimentalIcons == value)
            return;
        mShowExperimentalIcons = value;
        persistBool("showExperimentalIcons", mShowExperimentalIcons);
        emit showExperimentalIconsChanged();
    }

    void CAppPreferences::setShowAdvancedArchives(bool value) {
        if (mShowAdvancedArchives == value)
            return;
        mShowAdvancedArchives = value;
        persistBool("showAdvancedArchives", mShowAdvancedArchives);
        emit showAdvancedArchivesChanged();
    }

    void CAppPreferences::setShareViaLinkEnabled(bool value) {
        if (mShareViaLinkEnabled == value)
            return;
        mShareViaLinkEnabled = value;
        persistBool("shareViaLinkEnabled", mShareViaLinkEnabled);
        emit shareViaLinkEnabledChanged();
    }

    void CAppPreferences::setSmbAutoDiscovery(bool value) {
        if (mSmbAutoDiscovery == value)
            return;
        mSmbAutoDiscovery = value;
        persistBool("smbAutoDiscovery", mSmbAutoDiscovery);
        emit smbAutoDiscoveryChanged();
    }

    void CAppPreferences::setShareProvider(const QString& value) {
        if (mShareProvider == value)
            return;
        mShareProvider = value;
        persist("shareProvider", mShareProvider);
        emit shareProviderChanged();
    }

    void CAppPreferences::setShareCompressFolders(bool value) {
        if (mShareCompressFolders == value)
            return;
        mShareCompressFolders = value;
        persistBool("shareCompressFolders", mShareCompressFolders);
        emit shareCompressFoldersChanged();
    }

    void CAppPreferences::setShareCompressFiles(bool value) {
        if (mShareCompressFiles == value)
            return;
        mShareCompressFiles = value;
        persistBool("shareCompressFiles", mShareCompressFiles);
        emit shareCompressFilesChanged();
    }

    void CAppPreferences::setShareCompressFormat(const QString& value) {
        if (mShareCompressFormat == value)
            return;
        mShareCompressFormat = value;
        persist("shareCompressFormat", mShareCompressFormat);
        emit shareCompressFormatChanged();
    }

    void CAppPreferences::setSharePassword(const QString& value) {
        if (mSharePassword == value)
            return;
        mSharePassword = value;
        persist("sharePassword", mSharePassword);
        emit sharePasswordChanged();
    }

    void CAppPreferences::setShareExpirationHours(int value) {
        if (mShareExpirationHours == value)
            return;
        mShareExpirationHours = value;
        persist("shareExpirationHours", QString::number(mShareExpirationHours));
        emit shareExpirationHoursChanged();
    }

    void CAppPreferences::setShareThrottleKbps(int value) {
        if (mShareThrottleKbps == value)
            return;
        mShareThrottleKbps = value;
        persist("shareThrottleKbps", QString::number(mShareThrottleKbps));
        emit shareThrottleKbpsChanged();
    }

    void CAppPreferences::setContextMenuMode(const QString& value) {
        if (mContextMenuMode == value)
            return;
        mContextMenuMode = value;
        persist("contextMenuMode", mContextMenuMode);
        emit contextMenuModeChanged();
    }

    void CAppPreferences::setDisabledMenuItems(const QVariantMap& value) {
        if (mDisabledMenuItems == value)
            return;
        mDisabledMenuItems = value;
        persist("disabledMenuItems", mapToJson(mDisabledMenuItems));
        emit disabledMenuItemsChanged();
    }

    void CAppPreferences::setHideTrashWhenEmpty(bool value) {
        if (mHideTrashWhenEmpty == value)
            return;
        mHideTrashWhenEmpty = value;
        persistBool("hideTrashWhenEmpty", mHideTrashWhenEmpty);
        emit hideTrashWhenEmptyChanged();
    }

    void CAppPreferences::setToolbarOperations(const QString& value) {
        if (mToolbarOperations == value)
            return;
        mToolbarOperations = value;
        persist("toolbarOperations", mToolbarOperations);
        emit toolbarOperationsChanged();
    }

    void CAppPreferences::setShowNewTabButton(bool value) {
        if (mShowNewTabButton == value)
            return;
        mShowNewTabButton = value;
        persistBool("showNewTabButton", mShowNewTabButton);
        emit showNewTabButtonChanged();
    }

    void CAppPreferences::setShowNewWindowButton(bool value) {
        if (mShowNewWindowButton == value)
            return;
        mShowNewWindowButton = value;
        persistBool("showNewWindowButton", mShowNewWindowButton);
        emit showNewWindowButtonChanged();
    }

    void CAppPreferences::setPathBarMode(const QString& value) {
        if (mPathBarMode == value)
            return;
        mPathBarMode = value;
        persist("pathBarMode", mPathBarMode);
        emit pathBarModeChanged();
    }

    void CAppPreferences::setOpenFolderMode(const QString& value) {
        if (mOpenFolderMode == value)
            return;
        mOpenFolderMode = value;
        persist("openFolderMode", mOpenFolderMode);
        emit openFolderModeChanged();
    }

    void CAppPreferences::setArchiveOpenAction(const QString& value) {
        if (mArchiveOpenAction == value)
            return;
        mArchiveOpenAction = value;
        persist("archiveOpenAction", mArchiveOpenAction);
        emit archiveOpenActionChanged();
    }

    void CAppPreferences::setQuickLookMode(const QString& value) {
        const QString normalized = isAllowed(value, {QLatin1StringView("floating"), QLatin1StringView("fixed")}) ? value : QStringLiteral("floating");
        if (mQuickLookMode == normalized)
            return;
        mQuickLookMode = normalized;
        persist("quickLookMode", mQuickLookMode);
        emit quickLookModeChanged();
    }

    void CAppPreferences::setClickToOpen(const QString& value) {
        if (mClickToOpen == value)
            return;
        mClickToOpen = value;
        persist("clickToOpen", mClickToOpen);
        emit clickToOpenChanged();
    }

    void CAppPreferences::setScrollStrength(int value) {
        if (mScrollStrength == value)
            return;
        mScrollStrength = value;
        persist("scrollStrength", QString::number(mScrollStrength));
        emit scrollStrengthChanged();
    }

    void CAppPreferences::setIconColorMode(const QString& value) {
        if (mIconColorMode == value)
            return;
        mIconColorMode = value;
        persist("iconColorMode", mIconColorMode);
        emit iconColorModeChanged();
    }

    void CAppPreferences::setIconColor(const QString& value) {
        if (mIconColor == value)
            return;
        mIconColor = value;
        persist("iconColor", mIconColor);
        emit iconColorChanged();
    }

    void CAppPreferences::setShowTooltips(bool value) {
        if (mShowTooltips == value)
            return;
        mShowTooltips = value;
        persistBool("showTooltips", mShowTooltips);
        emit showTooltipsChanged();
    }

    void CAppPreferences::setShowOutlines(bool value) {
        if (mShowOutlines == value)
            return;
        mShowOutlines = value;
        persistBool("showOutlines", mShowOutlines);
        emit showOutlinesChanged();
    }

    void CAppPreferences::setOutlineIntensity(int value) {
        if (mOutlineIntensity == value)
            return;
        mOutlineIntensity = value;
        persist("outlineIntensity", QString::number(mOutlineIntensity));
        emit outlineIntensityChanged();
    }

    void CAppPreferences::setShowBackgroundShapes(bool value) {
        if (mShowBackgroundShapes == value)
            return;
        mShowBackgroundShapes = value;
        persistBool("showBackgroundShapes", mShowBackgroundShapes);
        emit showBackgroundShapesChanged();
    }

    void CAppPreferences::setLowPowerSetting(const QString& value) {
        if (mLowPowerSetting == value)
            return;
        mLowPowerSetting = value;
        persist("lowPower", mLowPowerSetting);
        emit lowPowerSettingChanged();
    }

    void CAppPreferences::setReduceMotionSetting(bool value) {
        if (mReduceMotionSetting == value)
            return;
        mReduceMotionSetting = value;
        persistBool("reduceMotion", mReduceMotionSetting);
        emit reduceMotionSettingChanged();
    }

    void CAppPreferences::setZoomIndex(int value) {
        if (mZoomIndex == value)
            return;
        mZoomIndex = value;
        persist("zoomIndex", QString::number(mZoomIndex));
        emit zoomIndexChanged();
    }

    void CAppPreferences::setFontScaleSetting(double value) {
        if (qFuzzyCompare(mFontScaleSetting, value))
            return;
        mFontScaleSetting = value;
        persist("fontScale", QString::number(mFontScaleSetting));
        emit fontScaleSettingChanged();
    }

    void CAppPreferences::setClickToRename(bool value) {
        if (mClickToRename == value)
            return;
        mClickToRename = value;
        persistBool("clickToRename", mClickToRename);
        emit clickToRenameChanged();
    }

    void CAppPreferences::setSearchContents(bool value) {
        if (mSearchContents == value)
            return;
        mSearchContents = value;
        persistBool("searchContents", mSearchContents);
        emit searchContentsChanged();
    }

    void CAppPreferences::setFontChoice(const QString& value) {
        if (mFontChoice == value)
            return;
        mFontChoice = value;
        persist("fontChoice", mFontChoice);
        emit fontChoiceChanged();
    }

    void CAppPreferences::setCustomFontFamily(const QString& value) {
        if (mCustomFontFamily == value)
            return;
        mCustomFontFamily = value;
        persist("customFontFamily", mCustomFontFamily);
        emit customFontFamilyChanged();
    }

    void CAppPreferences::setMonoFontFamily(const QString& value) {
        if (mMonoFontFamily == value)
            return;
        mMonoFontFamily = value;
        persist("monoFontFamily", mMonoFontFamily);
        emit monoFontFamilyChanged();
    }

    void CAppPreferences::setDensity(const QString& value) {
        if (mDensity == value)
            return;
        mDensity = value;
        persist("density", mDensity);
        emit densityChanged();
    }

    void CAppPreferences::setFontWeight(int value) {
        if (mFontWeight == value)
            return;
        mFontWeight = value;
        persist("fontWeight", QString::number(mFontWeight));
        emit fontWeightChanged();
    }

    void CAppPreferences::setHighContrast(bool value) {
        if (mHighContrast == value)
            return;
        mHighContrast = value;
        persistBool("highContrast", mHighContrast);
        emit highContrastChanged();
    }

    void CAppPreferences::setCornerRadius(int value) {
        if (mCornerRadius == value)
            return;
        mCornerRadius = value;
        persist("cornerRadius", QString::number(mCornerRadius));
        emit cornerRadiusChanged();
    }

    void CAppPreferences::setTerminalSyncMode(const QString& value) {
        if (!isAllowed(value, {QLatin1StringView("two_way"), QLatin1StringView("loaf_to_terminal"), QLatin1StringView("manual")}))
            return;
        if (mTerminalSyncMode == value)
            return;
        mTerminalSyncMode = value;
        persist("terminalSyncMode", mTerminalSyncMode);
        emit terminalSyncModeChanged();
    }

    void CAppPreferences::setTerminalDockPosition(const QString& value) {
        if (!isAllowed(value, {QLatin1StringView("bottom"), QLatin1StringView("right")}))
            return;
        if (mTerminalDockPosition == value)
            return;
        mTerminalDockPosition = value;
        persist("terminalDockPosition", mTerminalDockPosition);
        emit terminalDockPositionChanged();
    }

    void CAppPreferences::setTerminalPanelSize(int value) {
        const int clamped = std::clamp(value, 160, 720);
        if (mTerminalPanelSize == clamped)
            return;
        mTerminalPanelSize = clamped;
        persist("terminalPanelSize", QString::number(mTerminalPanelSize));
        emit terminalPanelSizeChanged();
    }

    void CAppPreferences::setTerminalFontSize(int value) {
        const int clamped = std::clamp(value, 8, 32);
        if (mTerminalFontSize == clamped)
            return;
        mTerminalFontSize = clamped;
        persist("terminalFontSize", QString::number(mTerminalFontSize));
        emit terminalFontSizeChanged();
    }

    void CAppPreferences::setTerminalShell(const QString& value) {
        const QString trimmed = value.trimmed();
        if (mTerminalShell == trimmed)
            return;
        mTerminalShell = trimmed;
        persist("terminalShell", mTerminalShell);
        emit terminalShellChanged();
    }

    void CAppPreferences::setTerminalScrollbackMb(int value) {
        const int clamped = std::clamp(value, 1, 64);
        if (mTerminalScrollbackMb == clamped)
            return;
        mTerminalScrollbackMb = clamped;
        persist("terminalScrollbackMb", QString::number(mTerminalScrollbackMb));
        emit terminalScrollbackMbChanged();
    }

    void CAppPreferences::setTerminalCursorStyle(const QString& value) {
        if (!isAllowed(value, {QLatin1StringView("bar"), QLatin1StringView("block"), QLatin1StringView("underline")}))
            return;
        if (mTerminalCursorStyle == value)
            return;
        mTerminalCursorStyle = value;
        persist("terminalCursorStyle", mTerminalCursorStyle);
        emit terminalCursorStyleChanged();
    }

    void CAppPreferences::setTerminalCursorBlink(bool value) {
        if (mTerminalCursorBlink == value)
            return;
        mTerminalCursorBlink = value;
        persistBool("terminalCursorBlink", mTerminalCursorBlink);
        emit terminalCursorBlinkChanged();
    }

    void CAppPreferences::setTerminalAllowOsc52Write(bool value) {
        if (mTerminalAllowOsc52Write == value)
            return;
        mTerminalAllowOsc52Write = value;
        persistBool("terminalAllowOsc52Write", mTerminalAllowOsc52Write);
        emit terminalAllowOsc52WriteChanged();
    }

    void CAppPreferences::load() {
        mLoaded                  = false;
        mThemeMode               = QStringLiteral("auto");
        mLanguage                = QString{};
        mBackgroundOpacity       = 1.0;
        mPanelOpacity            = 0.65;
        mAccentName              = QStringLiteral("wallpaper");
        mWallpaperPaletteSource  = QStringLiteral("auto");
        mIconSource              = QStringLiteral("phosphor");
        mCustomIconTheme         = QString{};
        mPhosphorWeight          = QStringLiteral("regular");
        mDragAction              = QStringLiteral("select");
        mShowThumbnails          = true;
        mThumbnailShape          = QStringLiteral("square");
        mShowExperimentalIcons   = false;
        mShowAdvancedArchives    = false;
        mShareViaLinkEnabled     = false;
        mSmbAutoDiscovery        = true;
        mShareProvider           = QStringLiteral("local");
        mShareCompressFolders    = true;
        mShareCompressFiles      = false;
        mShareCompressFormat     = QStringLiteral("zip");
        mSharePassword           = QString{};
        mShareExpirationHours    = 24;
        mShareThrottleKbps       = 0;
        mContextMenuMode         = QStringLiteral("full");
        mDisabledMenuItems       = QVariantMap{};
        mHideTrashWhenEmpty      = true;
        mToolbarOperations       = QStringLiteral("auto");
        mShowNewTabButton        = true;
        mShowNewWindowButton     = true;
        mPathBarMode             = QStringLiteral("chips");
        mOpenFolderMode          = QStringLiteral("current");
        mArchiveOpenAction       = QStringLiteral("browse");
        mClickToOpen             = QStringLiteral("double");
        mScrollStrength          = 33;
        mIconColorMode           = QStringLiteral("folders");
        mIconColor               = QStringLiteral("primary");
        mShowTooltips            = true;
        mShowOutlines            = true;
        mOutlineIntensity        = 100;
        mShowBackgroundShapes    = true;
        mLowPowerSetting         = QStringLiteral("auto");
        mReduceMotionSetting     = false;
        mZoomIndex               = 2;
        mFontScaleSetting        = 1.0;
        mClickToRename           = false;
        mSearchContents          = false;
        mFontChoice              = QStringLiteral("system");
        mCustomFontFamily        = QString{};
        mMonoFontFamily          = QString{};
        mDensity                 = QStringLiteral("comfortable");
        mFontWeight              = 400;
        mHighContrast            = false;
        mCornerRadius            = 12;
        mTerminalSyncMode        = QStringLiteral("two_way");
        mTerminalDockPosition    = QStringLiteral("bottom");
        mTerminalPanelSize       = 280;
        mTerminalFontSize        = 11;
        mTerminalShell           = QString{};
        mTerminalScrollbackMb    = 10;
        mTerminalCursorStyle     = QStringLiteral("bar");
        mTerminalCursorBlink     = true;
        mTerminalAllowOsc52Write = true;

        QString value;
        bool    ok = false;

        value = readRawSetting("themeMode");
        if (!value.isEmpty())
            mThemeMode = value;

        value = readRawSetting("language");
        if (!value.isEmpty())
            mLanguage = value;

        const double bgOpacity = parseFiniteDouble(readRawSetting("backgroundOpacity"), ok);
        if (ok)
            mBackgroundOpacity = std::clamp(bgOpacity, 0.0, 1.0);

        const double pOpacity = parseFiniteDouble(readRawSetting("panelOpacity"), ok);
        if (ok)
            mPanelOpacity = std::clamp(pOpacity, 0.0, 1.0);

        value = readRawSetting("accentName");
        if (!value.isEmpty())
            mAccentName = value;

        value = readRawSetting("wallpaperPaletteSource");
        if (!value.isEmpty())
            mWallpaperPaletteSource = value;

        value = readRawSetting("iconSource");
        if (!value.isEmpty())
            mIconSource = value;

        value = readRawSetting("customIconTheme");
        if (!value.isEmpty())
            mCustomIconTheme = value;

        value = readRawSetting("phosphorWeight");
        if (!value.isEmpty())
            mPhosphorWeight = value;

        value = readRawSetting("dragAction");
        if (!value.isEmpty())
            mDragAction = value;

        value = readRawSetting("showThumbnails");
        if (!value.isEmpty())
            mShowThumbnails = (value == QLatin1StringView("true"));

        value = readRawSetting("thumbnailShape");
        if (isAllowed(value, {QLatin1StringView("square"), QLatin1StringView("original")}))
            mThumbnailShape = value;

        value = readRawSetting("showExperimentalIcons");
        if (!value.isEmpty())
            mShowExperimentalIcons = (value == QLatin1StringView("true"));

        value = readRawSetting("showAdvancedArchives");
        if (!value.isEmpty())
            mShowAdvancedArchives = (value == QLatin1StringView("true"));

        value = readRawSetting("shareViaLinkEnabled");
        if (!value.isEmpty())
            mShareViaLinkEnabled = (value == QLatin1StringView("true"));

        value = readRawSetting("smbAutoDiscovery");
        if (!value.isEmpty())
            mSmbAutoDiscovery = (value != QLatin1StringView("false"));

        value = readRawSetting("shareProvider");
        if (value == QLatin1StringView("lan"))
            value = QStringLiteral("local");
        if (!value.isEmpty())
            mShareProvider = value;

        value = readRawSetting("shareCompressFolders");
        if (!value.isEmpty())
            mShareCompressFolders = (value == QLatin1StringView("true"));

        value = readRawSetting("shareCompressFiles");
        if (!value.isEmpty())
            mShareCompressFiles = (value == QLatin1StringView("true"));

        value = readRawSetting("shareCompressFormat");
        if (!value.isEmpty())
            mShareCompressFormat = value;

        value = readRawSetting("sharePassword");
        if (!value.isEmpty())
            mSharePassword = value;

        value = readRawSetting("shareExpirationHours");
        if (!value.isEmpty())
            mShareExpirationHours = parseIntDefault(value, 0);

        value = readRawSetting("shareThrottleKbps");
        if (!value.isEmpty())
            mShareThrottleKbps = parseIntDefault(value, 0);

        value = readRawSetting("lowPower");
        if (!value.isEmpty())
            mLowPowerSetting = value;

        value = readRawSetting("reduceMotion");
        if (!value.isEmpty())
            mReduceMotionSetting = (value == QLatin1StringView("true"));

        value = readRawSetting("zoomIndex");
        if (!value.isEmpty()) {
            bool      zoomOk = false;
            const int parsed = value.trimmed().toInt(&zoomOk);
            if (zoomOk)
                mZoomIndex = parsed;
        }

        value = readRawSetting("fontScale");
        if (!value.isEmpty()) {
            const double parsed = parseFiniteDouble(value, ok);
            mFontScaleSetting   = (ok && parsed != 0.0) ? parsed : 1.0;
        }

        value = readRawSetting("clickToRename");
        if (!value.isEmpty())
            mClickToRename = (value == QLatin1StringView("true"));

        value = readRawSetting("searchContents");
        if (!value.isEmpty())
            mSearchContents = (value == QLatin1StringView("true"));

        value = readRawSetting("contextMenuMode");
        if (!value.isEmpty())
            mContextMenuMode = value;

        value = readRawSetting("disabledMenuItems");
        if (!value.isEmpty())
            mDisabledMenuItems = parseMapJson(value);

        value = readRawSetting("hideTrashWhenEmpty");
        if (!value.isEmpty())
            mHideTrashWhenEmpty = (value == QLatin1StringView("true"));

        value = readRawSetting("toolbarOperations");
        if (!value.isEmpty())
            mToolbarOperations = value;

        const QString newTabRaw = readRawSetting("showNewTabButton");
        if (!newTabRaw.isEmpty())
            mShowNewTabButton = (newTabRaw == QLatin1StringView("true"));

        value = readRawSetting("showNewWindowButton");
        if (!value.isEmpty())
            mShowNewWindowButton = (value == QLatin1StringView("true"));

        // Migrate legacy combined toggle when per-button setting was never written.
        const QString combinedButtons = readRawSetting("showNewTabWindowButtons");
        if (!combinedButtons.isEmpty() && newTabRaw.isEmpty()) {
            const bool enabled   = (combinedButtons == QLatin1StringView("true"));
            mShowNewTabButton    = enabled;
            mShowNewWindowButton = enabled;
        }

        value = readRawSetting("pathBarMode");
        if (!value.isEmpty())
            mPathBarMode = value;

        value = readRawSetting("openFolderMode");
        if (!value.isEmpty())
            mOpenFolderMode = value;

        value = readRawSetting("archiveOpenAction");
        if (isAllowed(value, {QLatin1StringView("browse"), QLatin1StringView("extract"), QLatin1StringView("open")}))
            mArchiveOpenAction = value;

        value = readRawSetting("quickLookMode");
        if (isAllowed(value, {QLatin1StringView("floating"), QLatin1StringView("fixed")}))
            mQuickLookMode = value;

        value = readRawSetting("clickToOpen");
        if (!value.isEmpty())
            mClickToOpen = value;

        value = readRawSetting("iconColorMode");
        if (isAllowed(value, {QLatin1StringView("folders"), QLatin1StringView("files"), QLatin1StringView("all"), QLatin1StringView("none")}))
            mIconColorMode = value;

        value = readRawSetting("iconColor");
        if (isAllowed(value,
                      {QLatin1StringView("primary"), QLatin1StringView("secondary"), QLatin1StringView("tertiary"), QLatin1StringView("danger"), QLatin1StringView("textMain"),
                       QLatin1StringView("textMuted")}))
            mIconColor = value;

        value = readRawSetting("showOutlines");
        if (!value.isEmpty())
            mShowOutlines = (value != QLatin1StringView("false"));

        value = readRawSetting("outlineIntensity");
        if (!value.isEmpty()) {
            bool      parsedOk = false;
            const int parsed   = value.trimmed().toInt(&parsedOk);
            if (parsedOk)
                mOutlineIntensity = std::clamp(parsed, 0, 100);
        }

        value = readRawSetting("cornerRadius");
        if (!value.isEmpty()) {
            bool      parsedOk = false;
            const int parsed   = value.trimmed().toInt(&parsedOk);
            if (parsedOk)
                mCornerRadius = std::clamp(parsed, 0, 24);
        }

        value = readRawSetting("showTooltips");
        if (!value.isEmpty())
            mShowTooltips = (value != QLatin1StringView("false"));

        value = readRawSetting("showBackgroundShapes");
        if (!value.isEmpty())
            mShowBackgroundShapes = (value != QLatin1StringView("false"));

        value = readRawSetting("fontChoice");
        if (!value.isEmpty())
            mFontChoice = value;

        value = readRawSetting("customFontFamily");
        if (!value.isEmpty())
            mCustomFontFamily = value;

        value = readRawSetting("monoFontFamily");
        if (!value.isEmpty())
            mMonoFontFamily = value;

        value = readRawSetting("density");
        if (isAllowed(value, {QLatin1StringView("compact"), QLatin1StringView("comfortable"), QLatin1StringView("spacious")}))
            mDensity = value;

        value = readRawSetting("fontWeight");
        if (!value.isEmpty()) {
            bool      parsedOk = false;
            const int parsed   = value.trimmed().toInt(&parsedOk);
            if (parsedOk)
                mFontWeight = std::clamp(parsed, 200, 800);
        }

        value = readRawSetting("highContrast");
        if (!value.isEmpty())
            mHighContrast = (value == QLatin1StringView("true"));

        const double scrollVal = parseFiniteDouble(readRawSetting("scrollStrength"), ok);
        if (ok)
            mScrollStrength = std::clamp(static_cast<int>(std::lround(scrollVal)), 1, 100);
        else
            mScrollStrength = 33;

        value = readRawSetting("terminalSyncMode");
        if (isAllowed(value, {QLatin1StringView("two_way"), QLatin1StringView("loaf_to_terminal"), QLatin1StringView("manual")}))
            mTerminalSyncMode = value;

        value = readRawSetting("terminalDockPosition");
        if (isAllowed(value, {QLatin1StringView("bottom"), QLatin1StringView("right")}))
            mTerminalDockPosition = value;

        value = readRawSetting("terminalPanelSize");
        if (!value.isEmpty())
            mTerminalPanelSize = std::clamp(parseIntDefault(value, 280), 160, 720);

        value = readRawSetting("terminalFontSize");
        if (!value.isEmpty())
            mTerminalFontSize = std::clamp(parseIntDefault(value, 11), 8, 32);

        value = readRawSetting("terminalShell");
        if (!value.isEmpty())
            mTerminalShell = value.trimmed();

        value = readRawSetting("terminalScrollbackMb");
        if (!value.isEmpty())
            mTerminalScrollbackMb = std::clamp(parseIntDefault(value, 10), 1, 64);

        value = readRawSetting("terminalCursorStyle");
        if (isAllowed(value, {QLatin1StringView("bar"), QLatin1StringView("block"), QLatin1StringView("underline")}))
            mTerminalCursorStyle = value;

        value = readRawSetting("terminalCursorBlink");
        if (!value.isEmpty())
            mTerminalCursorBlink = (value != QLatin1StringView("false"));

        value = readRawSetting("terminalAllowOsc52Write");
        if (!value.isEmpty())
            mTerminalAllowOsc52Write = (value != QLatin1StringView("false"));

        mLoaded = true;
        emit themeModeChanged();
        emit languageChanged();
        emit backgroundOpacityChanged();
        emit panelOpacityChanged();
        emit accentNameChanged();
        emit wallpaperPaletteSourceChanged();
        emit iconSourceChanged();
        emit customIconThemeChanged();
        emit phosphorWeightChanged();
        emit dragActionChanged();
        emit showThumbnailsChanged();
        emit thumbnailShapeChanged();
        emit showExperimentalIconsChanged();
        emit showAdvancedArchivesChanged();
        emit shareViaLinkEnabledChanged();
        emit smbAutoDiscoveryChanged();
        emit shareProviderChanged();
        emit shareCompressFoldersChanged();
        emit shareCompressFilesChanged();
        emit shareCompressFormatChanged();
        emit sharePasswordChanged();
        emit shareExpirationHoursChanged();
        emit shareThrottleKbpsChanged();
        emit contextMenuModeChanged();
        emit disabledMenuItemsChanged();
        emit hideTrashWhenEmptyChanged();
        emit toolbarOperationsChanged();
        emit showNewTabButtonChanged();
        emit showNewWindowButtonChanged();
        emit pathBarModeChanged();
        emit openFolderModeChanged();
        emit archiveOpenActionChanged();
        emit quickLookModeChanged();
        emit clickToOpenChanged();
        emit scrollStrengthChanged();
        emit iconColorModeChanged();
        emit iconColorChanged();
        emit showTooltipsChanged();
        emit showOutlinesChanged();
        emit outlineIntensityChanged();
        emit showBackgroundShapesChanged();
        emit lowPowerSettingChanged();
        emit reduceMotionSettingChanged();
        emit zoomIndexChanged();
        emit fontScaleSettingChanged();
        emit clickToRenameChanged();
        emit searchContentsChanged();
        emit fontChoiceChanged();
        emit customFontFamilyChanged();
        emit monoFontFamilyChanged();
        emit densityChanged();
        emit fontWeightChanged();
        emit highContrastChanged();
        emit cornerRadiusChanged();
        emit terminalSyncModeChanged();
        emit terminalDockPositionChanged();
        emit terminalPanelSizeChanged();
        emit terminalFontSizeChanged();
        emit terminalShellChanged();
        emit terminalScrollbackMbChanged();
        emit terminalCursorStyleChanged();
        emit terminalCursorBlinkChanged();
        emit terminalAllowOsc52WriteChanged();
        emit loadedChanged();
    }

} // namespace loaf
