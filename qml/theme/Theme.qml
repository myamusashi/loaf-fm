import QtQuick
import Loaf.Core

QtObject {
    id: theme

    property LoafCore coreBackend: null

    readonly property AppPreferences preferences: AppPreferences {
        id: appPrefs
        onAccentNameChanged: {
            if (appPrefs.loaded && theme.accentName === "wallpaper" && theme.coreBackend)
                theme.coreBackend.reload_wallpaper_colors();
        }
        onWallpaperPaletteSourceChanged: {
            if (appPrefs.loaded && theme.accentName === "wallpaper" && theme.coreBackend)
                theme.coreBackend.reload_wallpaper_colors();
        }
        onSmbAutoDiscoveryChanged: {
            if (appPrefs.loaded && theme.coreBackend)
                theme.coreBackend.set_smb_discovery_enabled(theme.smbAutoDiscovery);
        }
        onFontChoiceChanged: {
            if (appPrefs.loaded)
                theme.syncAppFont();
        }
        onCustomFontFamilyChanged: {
            if (appPrefs.loaded)
                theme.syncAppFont();
        }
        onFontWeightChanged: {
            if (appPrefs.loaded)
                theme.syncAppFont();
        }
        onScrollStrengthChanged: {
            if (appPrefs.loaded)
                theme.syncScrollStrength();
        }
    }

    readonly property SidebarPreferences sidebarPreferences: SidebarPreferences {
        id: sidebarPrefs
    }

    // Persisted application preferences (aliased from CAppPreferences).
    property alias themeMode: appPrefs.themeMode
    property alias language: appPrefs.language
    property alias backgroundOpacity: appPrefs.backgroundOpacity
    property alias panelOpacity: appPrefs.panelOpacity
    property alias accentName: appPrefs.accentName
    property alias wallpaperPaletteSource: appPrefs.wallpaperPaletteSource
    property alias iconSource: appPrefs.iconSource
    property alias customIconTheme: appPrefs.customIconTheme
    property alias phosphorWeight: appPrefs.phosphorWeight
    property alias dragAction: appPrefs.dragAction
    property alias showThumbnails: appPrefs.showThumbnails
    property alias thumbnailShape: appPrefs.thumbnailShape
    property alias showExperimentalIcons: appPrefs.showExperimentalIcons
    property alias showAdvancedArchives: appPrefs.showAdvancedArchives
    property alias shareViaLinkEnabled: appPrefs.shareViaLinkEnabled
    property alias smbAutoDiscovery: appPrefs.smbAutoDiscovery
    property alias shareProvider: appPrefs.shareProvider
    property alias shareCompressFolders: appPrefs.shareCompressFolders
    property alias shareCompressFiles: appPrefs.shareCompressFiles
    property alias shareCompressFormat: appPrefs.shareCompressFormat
    property alias sharePassword: appPrefs.sharePassword
    property alias shareExpirationHours: appPrefs.shareExpirationHours
    property alias shareThrottleKbps: appPrefs.shareThrottleKbps
    property alias contextMenuMode: appPrefs.contextMenuMode
    property alias disabledMenuItems: appPrefs.disabledMenuItems
    property alias hideTrashWhenEmpty: appPrefs.hideTrashWhenEmpty
    property alias toolbarOperations: appPrefs.toolbarOperations
    property alias showNewTabButton: appPrefs.showNewTabButton
    property alias showNewWindowButton: appPrefs.showNewWindowButton
    property alias pathBarMode: appPrefs.pathBarMode
    property alias openFolderMode: appPrefs.openFolderMode
    property alias archiveOpenAction: appPrefs.archiveOpenAction
    property alias quickLookMode: appPrefs.quickLookMode
    property alias clickToOpen: appPrefs.clickToOpen
    property alias scrollStrength: appPrefs.scrollStrength
    property alias iconColorMode: appPrefs.iconColorMode
    property alias iconColor: appPrefs.iconColor
    property alias showTooltips: appPrefs.showTooltips
    property alias showOutlines: appPrefs.showOutlines
    property alias outlineIntensity: appPrefs.outlineIntensity
    property alias showBackgroundShapes: appPrefs.showBackgroundShapes
    property alias lowPowerSetting: appPrefs.lowPowerSetting
    property alias reduceMotionSetting: appPrefs.reduceMotionSetting
    property alias zoomIndex: appPrefs.zoomIndex
    property alias fontScaleSetting: appPrefs.fontScaleSetting
    property alias clickToRename: appPrefs.clickToRename
    property alias searchContents: appPrefs.searchContents
    property alias fontChoice: appPrefs.fontChoice
    property alias customFontFamily: appPrefs.customFontFamily
    property alias monoFontFamily: appPrefs.monoFontFamily
    property alias density: appPrefs.density
    property alias fontWeight: appPrefs.fontWeight
    property alias highContrast: appPrefs.highContrast
    property alias cornerRadius: appPrefs.cornerRadius
    property alias terminalSyncMode: appPrefs.terminalSyncMode
    property alias terminalDockPosition: appPrefs.terminalDockPosition
    property alias terminalPanelSize: appPrefs.terminalPanelSize
    property alias terminalFontSize: appPrefs.terminalFontSize
    property alias terminalShell: appPrefs.terminalShell
    property alias terminalScrollbackMb: appPrefs.terminalScrollbackMb
    property alias terminalCursorStyle: appPrefs.terminalCursorStyle
    property alias terminalCursorBlink: appPrefs.terminalCursorBlink
    property alias terminalAllowOsc52Write: appPrefs.terminalAllowOsc52Write
    readonly property alias loaded: appPrefs.loaded

    // Persisted sidebar preferences (aliased from CSidebarPreferences).
    property alias sidebarShowInternalDrives: sidebarPrefs.showInternalDrives
    property alias sidebarHiddenDrives: sidebarPrefs.hiddenDrives
    property alias sidebarTab: sidebarPrefs.sidebarTab
    property alias sidebarCollapsedSections: sidebarPrefs.collapsedSections
    property alias sidebarCustomTabs: sidebarPrefs.customTabs

    // Detected wallpaper palette sources: [{ id, label, path }]. Populated from core.
    property var availableWallpaperPaletteSources: []
    property var keybindings: KeymapRegistry.bindingsMap()
    readonly property var defaultKeybindings: KeymapRegistry.defaultsMap()

    // Menus follow panel translucency; no separate setting.
    readonly property bool submenuEffects: effectivePanelOpacity < 1.0
    readonly property real effectiveBackgroundOpacity: lowPower ? 1.0 : (isFinite(backgroundOpacity) ? Math.max(0.0, Math.min(1.0, backgroundOpacity)) : 1.0)
    readonly property real effectivePanelOpacity: lowPower ? 1.0 : (isFinite(panelOpacity) ? Math.max(0.0, Math.min(1.0, panelOpacity)) : 1.0)

    // Window background RGB is premultiplied by alpha for Wayland compositors.
    readonly property color windowBackground: {
        var a = effectiveBackgroundOpacity;
        return Qt.rgba(background.r * a, background.g * a, background.b * a, a);
    }

    // Low-power mode turns on by itself with software rendering or on low-end hardware.
    readonly property bool softwareRendering: typeof NativeBridge !== "undefined" && NativeBridge ? NativeBridge.softwareRendering : false
    readonly property bool lowPower: softwareRendering || lowPowerSetting === "on" || (lowPowerSetting === "auto" && theme.coreBackend !== null && theme.coreBackend.low_end_hardware)
    // Every Behavior / transition checks this; false makes changes instant.
    readonly property bool animate: !reduceMotionSetting && !lowPower

    // Icon size in the file views (Ctrl + scroll / Ctrl +/-).
    readonly property list<real> zoomLevels: [0.75, 0.875, 1.0, 1.25, 1.5, 2.0, 4.0, 6.0, 8.0]
    readonly property real zoom: zoomLevels[Math.max(0, Math.min(zoomLevels.length - 1, zoomIndex))]

    // Text size multiplier (standard 10-12pt desktop fonts map to 1.0x so 100% matches designed pixel sizes).
    readonly property real systemFontFactor: {
        var importedFactor = 0;
        if (typeof NativeBridge !== "undefined" && NativeBridge && NativeBridge.isAdmin && theme.coreBackend) {
            importedFactor = theme.coreBackend.imported_admin_font_factor();
            if (importedFactor > 0)
                return importedFactor;
        }
        var pt = Qt.application.font.pointSize;
        if (pt <= 0 || (pt >= 10 && pt <= 12))
            return 1.0;
        return Math.max(0.85, Math.min(1.4, pt < 10 ? pt / 10.0 : pt / 12.0));
    }
    readonly property real fontScale: fontScaleSetting * systemFontFactor

    // The foreground Material color the tint uses.
    readonly property color iconColorValue: iconColor === "secondary" ? secondaryContainerFg : iconColor === "tertiary" ? tertiaryContainer : iconColor === "danger" ? danger : iconColor === "textMain" ? textMain : iconColor === "textMuted" ? textMuted : primary

    readonly property Messages messages: Messages {}

    // Only the weight in use is loaded (each file is ~0.5 MB; there are six).
    readonly property string iconFontFile: ({
            bold: "Phosphor-Bold",
            fill: "Phosphor-Fill",
            duotone: "Phosphor-Duotone",
            light: "Phosphor-Light",
            thin: "Phosphor-Thin"
        })[phosphorWeight] || "Phosphor"
    readonly property FontLoader iconFont: FontLoader {
        source: "qrc:/loaf/fonts/" + theme.iconFontFile + ".ttf"
    }

    // The other weights load only once a custom icon or the icon picker needs them.
    property bool allIconWeights: appPrefs.readSetting("customIcons").indexOf("glyph") >= 0
    readonly property var iconWeightFiles: ({
            regular: "Phosphor",
            bold: "Phosphor-Bold",
            fill: "Phosphor-Fill",
            duotone: "Phosphor-Duotone",
            light: "Phosphor-Light",
            thin: "Phosphor-Thin"
        })
    readonly property FontLoader wRegular: FontLoader {
        source: theme.allIconWeights ? "qrc:/loaf/fonts/Phosphor.ttf" : ""
    }
    readonly property FontLoader wBold: FontLoader {
        source: theme.allIconWeights ? "qrc:/loaf/fonts/Phosphor-Bold.ttf" : ""
    }
    readonly property FontLoader wFill: FontLoader {
        source: theme.allIconWeights ? "qrc:/loaf/fonts/Phosphor-Fill.ttf" : ""
    }
    readonly property FontLoader wDuotone: FontLoader {
        source: theme.allIconWeights ? "qrc:/loaf/fonts/Phosphor-Duotone.ttf" : ""
    }
    readonly property FontLoader wLight: FontLoader {
        source: theme.allIconWeights ? "qrc:/loaf/fonts/Phosphor-Light.ttf" : ""
    }
    readonly property FontLoader wThin: FontLoader {
        source: theme.allIconWeights ? "qrc:/loaf/fonts/Phosphor-Thin.ttf" : ""
    }

    readonly property real densityFactor: density === "compact" ? 0.85 : (density === "spacious" ? 1.18 : 1.0)
    // Only load bundled fonts when selected so unused TTFs stay out of RAM at startup.
    readonly property FontLoader googleFlexFont: FontLoader {
        source: theme.fontChoice === "google_flex" ? "qrc:/loaf/fonts/GoogleSansFlex-Regular.ttf" : ""
    }
    readonly property FontLoader openDyslexicFont: FontLoader {
        source: theme.fontChoice === "opendyslexic" ? "qrc:/loaf/fonts/OpenDyslexic-Regular.ttf" : ""
    }

    readonly property string defaultFontFamily: {
        var importedFont = "";
        if (fontChoice === "google_flex")
            return googleFlexFont.status === FontLoader.Ready ? googleFlexFont.name : "Google Sans Flex";
        if (fontChoice === "opendyslexic")
            return openDyslexicFont.status === FontLoader.Ready ? openDyslexicFont.name : "OpenDyslexic";
        if (fontChoice === "custom")
            return customFontFamily;
        if (typeof NativeBridge !== "undefined" && NativeBridge) {
            if (NativeBridge.isAdmin && theme.coreBackend) {
                importedFont = theme.coreBackend.imported_admin_font_family();
                if (importedFont !== "")
                    return importedFont;
            }
            return NativeBridge.systemFontFamily();
        }
        return "";
    }
    readonly property string fontFamily: defaultFontFamily
    readonly property string monoFont: monoFontFamily.length > 0 ? monoFontFamily : "monospace"
    readonly property string activeIconFontFamily: iconFont.status === FontLoader.Ready ? iconFont.name : iconFontFile

    readonly property bool isDark: themeMode === "dark" ? true : (themeMode === "light" ? false : (theme.coreBackend !== null && theme.coreBackend.is_dark))
    readonly property string wallpaperColorsJson: theme.coreBackend ? (theme.coreBackend.wallpaper_colors_json || "{}") : "{}"

    readonly property var palettes: ({
            wallpaper: ThemePalette.paletteFor("wallpaper", wallpaperColorsJson),
            lavender: ThemePalette.paletteFor("lavender", "{}"),
            amber: ThemePalette.paletteFor("amber", "{}"),
            catppuccin: ThemePalette.paletteFor("catppuccin", "{}"),
            nord: ThemePalette.paletteFor("nord", "{}"),
            tokyonight: ThemePalette.paletteFor("tokyonight", "{}"),
            gruvbox: ThemePalette.paletteFor("gruvbox", "{}"),
            rosepine: ThemePalette.paletteFor("rosepine", "{}")
        })

    readonly property var activePalette: ThemePalette.paletteFor(accentName || "lavender", wallpaperColorsJson)

    // Background & Surfaces
    readonly property color background: highContrast ? (isDark ? "#000000" : "#ffffff") : (isDark ? activePalette.darkBg : activePalette.lightBg)
    readonly property color surfaceDim: highContrast ? (isDark ? "#080808" : "#f0f0f0") : (isDark ? activePalette.darkBg : activePalette.lightSurfaceLow)
    readonly property color surface: highContrast ? (isDark ? "#0c0c0e" : "#f8f8fa") : (isDark ? activePalette.darkBg : activePalette.lightBg)
    readonly property color surfaceBright: highContrast ? (isDark ? "#2a2a30" : "#ffffff") : (isDark ? activePalette.darkSurfaceHighest : activePalette.lightSurfaceLowest)
    readonly property color surfaceContainerLowest: highContrast ? (isDark ? "#050505" : "#ffffff") : (isDark ? activePalette.darkSurfaceLowest : activePalette.lightSurfaceLowest)
    readonly property color surfaceContainerLow: highContrast ? (isDark ? "#101014" : "#f2f2f4") : (isDark ? activePalette.darkSurfaceLow : activePalette.lightSurfaceLow)
    readonly property color surfaceContainer: highContrast ? (isDark ? "#18181c" : "#e8e8ec") : (isDark ? activePalette.darkSurface : activePalette.lightSurface)
    readonly property color surfaceContainerHigh: highContrast ? (isDark ? "#222228" : "#dedee4") : (isDark ? activePalette.darkSurfaceHigh : activePalette.lightSurfaceHigh)
    readonly property color surfaceContainerHighest: highContrast ? (isDark ? "#2c2c34" : "#d4d4dc") : (isDark ? activePalette.darkSurfaceHighest : activePalette.lightSurfaceHighest)

    // Primary Accents
    readonly property color rawPrimary: isDark ? activePalette.darkPrimary : activePalette.lightPrimary
    readonly property color primary: highContrast ? (isDark ? Qt.lighter(rawPrimary, 1.25) : Qt.darker(rawPrimary, 1.35)) : rawPrimary
    readonly property color primaryFg: isDark ? activePalette.darkFg : activePalette.lightFg
    readonly property color primaryContainer: isDark ? activePalette.darkContainer : activePalette.lightContainer
    readonly property color primaryContainerFg: highContrast ? (isDark ? "#ffffff" : "#000000") : (isDark ? activePalette.darkContainerFg : activePalette.lightContainerFg)

    // Secondary Accents
    readonly property color secondaryContainer: isDark ? activePalette.darkSecondaryContainer : activePalette.lightSecondaryContainer
    readonly property color secondaryContainerFg: highContrast ? (isDark ? "#ffffff" : "#000000") : (isDark ? activePalette.darkSecondaryContainerFg : activePalette.lightSecondaryContainerFg)
    readonly property color tertiaryContainer: isDark ? activePalette.darkTertiaryContainer : activePalette.lightTertiaryContainer

    // Text & Outlines
    readonly property color textMain: highContrast ? (isDark ? "#ffffff" : "#000000") : (isDark ? activePalette.darkTextMain : activePalette.lightTextMain)
    readonly property color textMuted: highContrast ? (isDark ? "#e4e4e8" : "#242428") : (isDark ? activePalette.darkTextMuted : activePalette.lightTextMuted)
    readonly property color outline: highContrast ? (isDark ? "#dcdce2" : "#24242c") : (isDark ? activePalette.darkOutline : activePalette.lightOutline)
    readonly property color outlineVariant: highContrast ? (isDark ? "#8e8e98" : "#60606a") : (isDark ? activePalette.darkOutlineVariant : activePalette.lightOutlineVariant)

    // Semantic component tokens (derived so components never pick raw surface tokens)
    readonly property color menuSurface: isDark ? activePalette.darkSurfaceHigh : activePalette.lightSurfaceLowest
    readonly property color hoverOverlay: isDark ? Qt.rgba(1.0, 1.0, 1.0, 0.08) : Qt.rgba(0.0, 0.0, 0.0, 0.06)
    readonly property color activeOverlay: isDark ? Qt.rgba(1.0, 1.0, 1.0, 0.14) : Qt.rgba(0.0, 0.0, 0.0, 0.10)
    readonly property color menuItemHover: isDark ? Qt.rgba(1.0, 1.0, 1.0, 0.09) : Qt.rgba(0.0, 0.0, 0.0, 0.05)
    readonly property color scrim: isDark ? Qt.rgba(0.0, 0.0, 0.0, 0.60) : Qt.rgba(0.0, 0.0, 0.0, 0.35)
    readonly property color shadow: isDark ? Qt.rgba(0.0, 0.0, 0.0, 0.45) : Qt.rgba(0.0, 0.0, 0.0, 0.14)
    readonly property color selectionBox: Qt.rgba(primary.r, primary.g, primary.b, isDark ? 0.24 : 0.16)
    readonly property color syntaxString: isDark ? tertiaryContainer : primary
    readonly property color syntaxNumber: isDark ? secondaryContainerFg : primary
    readonly property color syntaxKeyword: primary
    readonly property color danger: isDark ? "#e8a191" : "#a33d2a"
    readonly property color dangerContainer: isDark ? "#4d211a" : "#f5ded6"
    readonly property color dangerFg: isDark ? "#690005" : "#ffffff"
    readonly property color warning: isDark ? "#f0c36d" : "#946200"
    readonly property color success: isDark ? "#7dd89b" : "#1f7a43"
    readonly property color successContainer: isDark ? "#193826" : "#d8f3e2"
    readonly property color track: isDark ? activePalette.darkSurfaceHighest : activePalette.lightSurfaceHigh
    readonly property color borderSubtle: outlineVariant
    readonly property color separator: outlineVariant

    readonly property real radiusXl: scaledRadius(28)
    readonly property real radiusL: scaledRadius(18)
    readonly property real radiusM: cornerRadius
    readonly property real radiusS: scaledRadius(8)

    // M3 Expressive motion scheme as Qt SpringAnimation parameters.
    readonly property real springFast: 4.0
    readonly property real springFastDamping: 0.3
    readonly property real springDefault: 2.0
    readonly property real springDefaultDamping: 0.3
    readonly property real springSlow: 1.0
    readonly property real springSlowDamping: 0.2
    readonly property real effectsFast: 10.0
    readonly property real effectsFastDamping: 0.6
    readonly property real effectsDefault: 6.0
    readonly property real effectsDefaultDamping: 0.5
    readonly property real effectsSlow: 3.0
    readonly property real effectsSlowDamping: 0.35

    readonly property int durationFast: animate ? 150 : 0
    readonly property int durationNormal: animate ? 250 : 0

    function backdropSurface(color) {
        if (effectivePanelOpacity >= 1.0)
            return color;
        return Qt.rgba(color.r, color.g, color.b, effectivePanelOpacity);
    }

    function shortcutFor(id) {
        return KeymapRegistry.revision >= 0 ? KeymapRegistry.shortcutFor(id) : "";
    }

    function setShortcut(id, seq) {
        KeymapRegistry.setShortcut(id, seq || "");
        keybindings = KeymapRegistry.bindingsMap();
    }

    function resetShortcut(id) {
        KeymapRegistry.resetShortcut(id);
        keybindings = KeymapRegistry.bindingsMap();
    }

    function resetAllKeybindings() {
        KeymapRegistry.resetAll();
        keybindings = KeymapRegistry.bindingsMap();
    }

    function keyEventToSequence(event) {
        return KeymapRegistry.keyEventToSequence(event.key, event.modifiers, event.text || "");
    }

    function formatBytes(bytes) {
        return LoafFormat.formatBytes(Number(bytes) || 0);
    }

    function stepZoom(dir) {
        zoomIndex = Math.max(0, Math.min(zoomLevels.length - 1, zoomIndex + dir));
    }

    function fs(px) {
        return Math.round(px * fontScale);
    }

    function tintIcon(isDir) {
        if (iconColorMode === "all")
            return true;
        if (iconColorMode === "none")
            return false;
        if (iconColorMode === "files")
            return !isDir;
        return isDir;
    }

    function outlineAlpha(base) {
        if (!showOutlines)
            return "transparent";
        return Qt.rgba(base.r, base.g, base.b, base.a * Math.max(0, Math.min(100, outlineIntensity)) / 100);
    }

    function onColor(c) {
        return ThemePalette.onColor(c);
    }

    function plural(n, one, many) {
        return LoafFormat.plural(Number(n) || 0, one, many);
    }

    function number(n) {
        return LoafFormat.number(Number(n) || 0);
    }

    function relativeTime(timestampSeconds) {
        return LoafFormat.relativeTime(Number(timestampSeconds) || 0);
    }

    function substitute(template, values) {
        return LoafFormat.substitute(template, values || []);
    }

    // Structured {key,args} JSON for backend messages; non-JSON text shown verbatim.
    function resolveRustMessage(text) {
        if (!text || text.length === 0 || text.charAt(0) !== "{")
            return text || "";
        var decoded;
        try {
            decoded = JSON.parse(text);
        } catch (e) {
            return text;
        }
        if (!decoded || decoded.v !== 1)
            return text;
        if (typeof decoded.raw === "string")
            return decoded.raw;
        var key = decoded && decoded.key;
        var a = (decoded && decoded.args) || [];
        var resolvedArgs = a.map(function (item) {
            return (item !== null && typeof item === "object") ? resolveRustMessage(JSON.stringify(item)) : item;
        });
        var out = messages.resolve(key, resolvedArgs);
        if (out === undefined)
            return text;
        return LoafFormat.substitute(out, resolvedArgs);
    }

    function categoryName(key) {
        return LoafFormat.categoryName(key || "");
    }

    function iconFontFor(weight) {
        if (!weight || weight === phosphorWeight)
            return getFontFamily();
        var l = ({
                regular: wRegular,
                bold: wBold,
                fill: wFill,
                duotone: wDuotone,
                light: wLight,
                thin: wThin
            })[weight];
        return l && l.status === FontLoader.Ready ? l.name : getFontFamily();
    }

    function fw(isBold) {
        return isBold ? Math.min(900, Math.max(600, fontWeight + 250)) : fontWeight;
    }

    function weightName(w) {
        if (w <= 200)
            return qsTr("Thin");
        if (w <= 300)
            return qsTr("Light");
        if (w <= 400)
            return qsTr("Regular");
        if (w <= 500)
            return qsTr("Medium");
        if (w <= 600)
            return qsTr("SemiBold");
        if (w <= 700)
            return qsTr("Bold");
        return qsTr("Heavy");
    }

    function syncAppFont() {
        if (typeof NativeBridge !== "undefined" && NativeBridge)
            NativeBridge.setApplicationFont(defaultFontFamily, fontWeight);
    }

    function syncScrollStrength() {
        if (typeof NativeBridge !== "undefined" && NativeBridge && "scrollStrength" in NativeBridge)
            NativeBridge.scrollStrength = scrollStrength;
        if (typeof NativeBridge !== "undefined" && NativeBridge && "animate" in NativeBridge)
            NativeBridge.animate = animate;
    }

    function getFontFamily() {
        return activeIconFontFamily;
    }

    function paletteFor(name) {
        return ThemePalette.paletteFor(name || "lavender", wallpaperColorsJson);
    }

    function scaledRadius(base: real): real {
        return base * cornerRadius / 12;
    }

    // 0 = square, 12 = full pill (default), >12 = full pill.
    function pillRadius(width: real, height: real): real {
        return Math.min(width, height) / 2 * Math.min(cornerRadius / 12, 1);
    }

    function readSetting(key) {
        return appPrefs.readSetting(String(key));
    }

    function writeSetting(key, value) {
        appPrefs.writeSetting(String(key), String(value));
    }

    function loadSettings() {
        appPrefs.load();
        sidebarPrefs.load();
        if (accentName === "wallpaper" && theme.coreBackend)
            theme.coreBackend.reload_wallpaper_colors();
        if (theme.coreBackend) {
            try {
                availableWallpaperPaletteSources = JSON.parse(theme.coreBackend.wallpaperPaletteSourcesJson() || "[]");
            } catch (e) {
                availableWallpaperPaletteSources = [];
            }
        }
        KeymapRegistry.reload();
        keybindings = KeymapRegistry.bindingsMap();
        syncAppFont();
        syncScrollStrength();
    }

    function isDriveHiddenInSidebar(deviceId) {
        return sidebarPrefs.isDriveHidden(deviceId || "");
    }

    function setDriveHiddenInSidebar(deviceId, hidden) {
        sidebarPrefs.setDriveHidden(deviceId || "", Boolean(hidden));
    }

    function isSectionCollapsed(secKey) {
        return sidebarPrefs.isSectionCollapsed(secKey || "");
    }

    function toggleSectionCollapsed(secKey) {
        sidebarPrefs.toggleSectionCollapsed(secKey || "");
    }

    function setSectionCollapsed(secKey, collapsed) {
        sidebarPrefs.setSectionCollapsed(secKey || "", Boolean(collapsed));
    }

    function addCustomTab(name, icon) {
        return sidebarPrefs.addCustomTab(String(name || ""), icon || "folder-simple");
    }

    function removeCustomTab(tabId) {
        sidebarPrefs.removeCustomTab(tabId || "");
    }

    function renameCustomTab(tabId, newName) {
        sidebarPrefs.renameCustomTab(tabId || "", String(newName || ""));
    }

    function addCustomTabItem(tabId, item) {
        sidebarPrefs.addCustomTabItem(tabId || "", item || {});
    }

    function removeCustomTabItem(tabId, itemId) {
        sidebarPrefs.removeCustomTabItem(tabId || "", itemId || "");
    }

    onAnimateChanged: syncScrollStrength()
    onDefaultFontFamilyChanged: syncAppFont()
    Component.onCompleted: loadSettings()
}
