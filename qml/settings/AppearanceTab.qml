import QtQuick
import QtQuick.Layouts
import Loaf.Settings.Appearance as AppearanceCards

ColumnLayout {
    id: root

    property string searchQuery: ""

    function matches(keywords) {
        return Search.matches(searchQuery, keywords);
    }

    readonly property bool isCompact: typeof settingsView !== "undefined" && settingsView.isCompact
    readonly property real segmentWidth: typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92

    readonly property bool matchTheme: matches(qsTr("theme appearance light dark auto mode color scheme"))
    readonly property bool matchPalette: matches(qsTr("theme palette accent colors wallpaper catppuccin nord tokyonight gruvbox rosepine amber lavender violet ricing"))
    readonly property bool matchOpacity: matches(qsTr("background opacity panel backing transparency translucent translucency frosted blur appearance submenu submenus menus"))
    readonly property bool matchOutlines: matches(qsTr("outline outlines border borders edge edges chrome intensity thickness stroke strength"))
    readonly property bool matchCorners: matches(qsTr("corner corners radius round square sharp pixel"))
    readonly property bool matchIconStyle: matches(qsTr("icon style vector phosphor system adwaita desktop theme custom installed papirus breeze"))
    readonly property bool matchIconWeight: matches(qsTr("phosphor weight variant thin light regular bold fill duotone stroke thickness"))
    readonly property bool matchIconColor: matches(qsTr("icon color colour tint colorize colorise accent monochrome folders files all none hue saturation"))
    readonly property bool matchTopBar: matches(qsTr("top bar toolbar operations undo redo new tab new window path bar chips text breadcrumb"))
    readonly property bool matchMenus: matches(qsTr("menus context menu right click sidebar customize places navigation layout minimal"))

    readonly property int matchCount: (searchQuery && searchQuery.trim().length > 0) ? ((matchTheme ? 1 : 0) + (matchPalette ? 1 : 0) + (matchOpacity ? 1 : 0) + (matchOutlines ? 1 : 0) + (matchCorners ? 1 : 0) + (matchIconStyle ? 1 : 0) + (matchIconWeight ? 1 : 0) + (matchIconColor ? 1 : 0) + (matchTopBar ? 1 : 0) + (matchMenus ? 1 : 0)) : 0

    Layout.fillWidth: true
    spacing: 16

    AppearanceCards.ThemeCard {
        matchTheme: root.matchTheme
        matchPalette: root.matchPalette
        segmentWidth: root.segmentWidth
        isCompact: root.isCompact
    }

    AppearanceCards.SurfacesCard {
        matchOpacity: root.matchOpacity
        matchOutlines: root.matchOutlines
        matchCorners: root.matchCorners
        isCompact: root.isCompact
    }

    AppearanceCards.IconsCard {
        matchIconStyle: root.matchIconStyle
        matchIconWeight: root.matchIconWeight
        matchIconColor: root.matchIconColor
        segmentWidth: root.segmentWidth
        isCompact: root.isCompact
    }

    AppearanceCards.TopBarCard {
        matchTopBar: root.matchTopBar
        segmentWidth: root.segmentWidth
    }

    AppearanceCards.SidebarMenusCard {
        matchMenus: root.matchMenus
        segmentWidth: root.segmentWidth
    }
}
