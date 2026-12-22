pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Integrated terminal panel powered by libghostty-vt, styled to match Loaf-FM's M3 surfaces.
Rectangle {
    id: panel

    required property Theme appTheme
    required property string loafPath
    required property string loafLocationKind
    required property bool panelShown
    property string initialDirOverride: ""

    property bool searchOpen: false
    property string contextLink: ""

    readonly property bool terminalHasFocus: termView.activeFocus || (searchBar.visible && searchBar.activeFocus)

    signal hideRequested
    signal closeRequested
    signal navigateLoafRequested(string localDir)
    signal toastRequested(string kind, string text)

    function focusTerminal() {
        termView.forceActiveFocus();
    }

    function openDirectory(dir) {
        if (dir && dir.length > 0)
            termCtrl.openInDirectory(dir);
        Qt.callLater(panel.focusTerminal);
    }

    function syncThemeToTerminal() {
        var bg = appTheme.surfaceContainerLowest;
        var fg = appTheme.textMain;
        var primary = appTheme.primary;
        var muted = appTheme.textMuted;
        termCtrl.applyTheme(appTheme.accentName, appTheme.isDark, bg, fg, primary, muted);
    }

    radius: appTheme.radiusXl
    color: appTheme.backdropSurface(appTheme.surfaceContainerLowest)
    clip: true

    // Crisp rounded border drawn above children so terminal content never overlaps the rounded corners.
    Rectangle {
        id: borderOverlay
        anchors.fill: parent
        z: 20
        radius: panel.radius
        color: "transparent"
        border.width: termView.activeFocus ? 2 : 1
        border.color: termView.activeFocus ? panel.appTheme.primary : panel.appTheme.outlineAlpha(panel.appTheme.outlineVariant)

        Behavior on border.color {
            enabled: panel.appTheme.animate
            ColorAnimation {
                duration: panel.appTheme.durationFast
            }
        }
        Behavior on border.width {
            enabled: panel.appTheme.animate
            NumberAnimation {
                duration: panel.appTheme.durationFast
            }
        }
    }

    TerminalController {
        id: termCtrl
        syncMode: panel.appTheme.terminalSyncMode

        onNavigateLoafRequested: function (dir) {
            panel.navigateLoafRequested(dir);
        }
        onToastRequested: function (kind, text) {
            panel.toastRequested(kind, text);
        }
    }

    Component.onCompleted: {
        panel.syncThemeToTerminal();
        termCtrl.setScrollbackMb(panel.appTheme.terminalScrollbackMb);
        termCtrl.setCursorOptions(panel.appTheme.terminalCursorStyle, panel.appTheme.terminalCursorBlink && panel.appTheme.animate);
        termCtrl.setAllowOsc52Write(panel.appTheme.terminalAllowOsc52Write);
        var startDir = panel.initialDirOverride.length > 0 ? panel.initialDirOverride : panel.loafPath;
        var startKind = panel.initialDirOverride.length > 0 ? "dir" : panel.loafLocationKind;
        termCtrl.start(startDir, startKind, panel.appTheme.terminalShell);
        if (panel.panelShown)
            Qt.callLater(panel.focusTerminal);
    }

    onLoafPathChanged: termCtrl.setLoafLocation(panel.loafPath, panel.loafLocationKind)
    onLoafLocationKindChanged: termCtrl.setLoafLocation(panel.loafPath, panel.loafLocationKind)

    Connections {
        target: panel.appTheme
        function onIsDarkChanged() {
            panel.syncThemeToTerminal();
        }
        function onAccentNameChanged() {
            panel.syncThemeToTerminal();
        }
        function onSurfaceContainerLowestChanged() {
            panel.syncThemeToTerminal();
        }
        function onPrimaryChanged() {
            panel.syncThemeToTerminal();
        }
        function onTerminalScrollbackMbChanged() {
            termCtrl.setScrollbackMb(panel.appTheme.terminalScrollbackMb);
        }
        function onTerminalCursorStyleChanged() {
            termCtrl.setCursorOptions(panel.appTheme.terminalCursorStyle, panel.appTheme.terminalCursorBlink && panel.appTheme.animate);
        }
        function onTerminalCursorBlinkChanged() {
            termCtrl.setCursorOptions(panel.appTheme.terminalCursorStyle, panel.appTheme.terminalCursorBlink && panel.appTheme.animate);
        }
        function onTerminalAllowOsc52WriteChanged() {
            termCtrl.setAllowOsc52Write(panel.appTheme.terminalAllowOsc52Write);
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TerminalHeader {
            id: header
            Layout.fillWidth: true
            appTheme: panel.appTheme
            titleText: termCtrl.title.length > 0 ? termCtrl.title : termCtrl.shellName
            cwdText: termCtrl.cwd
            syncMode: termCtrl.syncMode
            syncState: termCtrl.syncState
            running: termCtrl.running
            searchOpen: panel.searchOpen
            dockPosition: panel.appTheme.terminalDockPosition
            panelRadius: panel.radius

            onSyncChipClicked: {
                if (termCtrl.syncState === "deferred") {
                    termCtrl.syncNow();
                } else {
                    var next = panel.appTheme.terminalSyncMode === "two_way" ? "loaf_to_terminal" : (panel.appTheme.terminalSyncMode === "loaf_to_terminal" ? "manual" : "two_way");
                    panel.appTheme.terminalSyncMode = next;
                }
            }
            onSearchToggled: {
                panel.searchOpen = !panel.searchOpen;
                if (panel.searchOpen)
                    Qt.callLater(searchBar.focusInput);
                else {
                    termCtrl.clearSearch();
                    panel.focusTerminal();
                }
            }
            onDockPositionToggled: {
                panel.appTheme.terminalDockPosition = panel.appTheme.terminalDockPosition === "bottom" ? "right" : "bottom";
            }
            onRestartRequested: {
                termCtrl.restart();
                panel.focusTerminal();
            }
            onHideRequested: panel.hideRequested()
            onCloseRequested: {
                termCtrl.stop();
                panel.closeRequested();
            }
        }

        // Unsafe multi-line paste inline confirmation bar
        Rectangle {
            visible: termCtrl.unsafePastePending
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 36 : 0
            color: panel.appTheme.tertiaryContainer

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 8
                spacing: 8

                Loaf.Icon {
                    name: "warning"
                    size: 15
                    color: panel.appTheme.primary
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Paste %1 lines into the shell?").arg(termCtrl.unsafePasteLineCount)
                    color: panel.appTheme.textMain
                    font.pixelSize: panel.appTheme.fs(12)
                    elide: Text.ElideRight
                }
                Loaf.Button {
                    text: qsTr("Paste")
                    variant: "filled"
                    implicitHeight: 26
                    onClicked: {
                        termCtrl.pasteClipboard(true);
                        panel.focusTerminal();
                    }
                }
                Loaf.Button {
                    text: qsTr("Cancel")
                    variant: "text"
                    implicitHeight: 26
                    onClicked: {
                        termCtrl.cancelUnsafePaste();
                        panel.focusTerminal();
                    }
                }
            }
        }

        Item {
            id: viewportHost
            Layout.fillWidth: true
            Layout.fillHeight: true

            TerminalViewItem {
                id: termView
                anchors.fill: parent
                anchors.rightMargin: scrollTrack.visible ? 10 : 0
                controller: termCtrl
                fontFamily: panel.appTheme.monoFontFamily
                fontSize: panel.appTheme.terminalFontSize
                selectionColor: Qt.rgba(panel.appTheme.primary.r, panel.appTheme.primary.g, panel.appTheme.primary.b, 0.30)
                searchMatchColor: Qt.rgba(panel.appTheme.primary.r, panel.appTheme.primary.g, panel.appTheme.primary.b, 0.24)
                searchActiveColor: Qt.rgba(panel.appTheme.primary.r, panel.appTheme.primary.g, panel.appTheme.primary.b, 0.52)
                cursorBlinkEnabled: panel.appTheme.terminalCursorBlink
                animate: panel.appTheme.animate
                bottomCornerRadius: panel.radius

                onSearchRequested: {
                    panel.searchOpen = true;
                    Qt.callLater(searchBar.focusInput);
                }
                onZoomDeltaRequested: function (delta) {
                    panel.appTheme.terminalFontSize = panel.appTheme.terminalFontSize + delta;
                }
                onZoomResetRequested: {
                    panel.appTheme.terminalFontSize = 11;
                }
                onContextMenuRequested: function (mx, my, link) {
                    panel.contextLink = link;
                    contextMenu.model = panel.buildContextMenuModel();
                    var pt = termView.mapToItem(null, mx, my);
                    contextMenu.openAt(pt.x, pt.y);
                }
            }

            // Minimal M3 scrollback indicator & drag track
            Item {
                id: scrollTrack
                visible: termCtrl.scrollTotal > termCtrl.scrollPageLen && termCtrl.scrollTotal > 0
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.topMargin: 4
                anchors.rightMargin: 4
                anchors.bottomMargin: Math.max(8, Math.round(panel.radius * 0.65))
                width: 6

                readonly property real thumbFrac: visible ? Math.max(0.08, Math.min(1.0, termCtrl.scrollPageLen / termCtrl.scrollTotal)) : 1.0
                readonly property real maxOffset: Math.max(1, termCtrl.scrollTotal - termCtrl.scrollPageLen)
                readonly property real posFrac: visible ? Math.max(0.0, Math.min(1.0, termCtrl.scrollOffset / maxOffset)) : 1.0

                Rectangle {
                    id: thumb
                    width: parent.width
                    height: Math.max(24, Math.round(parent.height * scrollTrack.thumbFrac))
                    y: Math.round((parent.height - height) * scrollTrack.posFrac)
                    radius: 3
                    color: scrollMouse.containsMouse || scrollMouse.pressed ? panel.appTheme.primary : panel.appTheme.outline
                    opacity: scrollMouse.containsMouse || scrollMouse.pressed ? 0.85 : 0.45
                }

                MouseArea {
                    id: scrollMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: function (ev) {
                        var frac = Math.max(0.0, Math.min(1.0, ev.y / Math.max(1, parent.height)));
                        termCtrl.scrollToRow(Math.round(frac * scrollTrack.maxOffset));
                    }
                    onPositionChanged: function (ev) {
                        if (pressed) {
                            var frac = Math.max(0.0, Math.min(1.0, ev.y / Math.max(1, parent.height)));
                            termCtrl.scrollToRow(Math.round(frac * scrollTrack.maxOffset));
                        }
                    }
                }
            }

            // Floating jump-to-bottom pill when scrolled up into history
            Loaf.Button {
                visible: !termCtrl.isAtBottom
                anchors.right: scrollTrack.visible ? scrollTrack.left : parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                icon: "arrow-down"
                variant: "tonal"
                implicitWidth: 32
                implicitHeight: 32
                accessibleName: qsTr("Scroll to bottom")
                onClicked: {
                    termCtrl.scrollToBottom();
                    panel.focusTerminal();
                }
            }

            // Floating OSC 8 hyperlink preview pill
            Rectangle {
                visible: termCtrl.hoveredHyperlink.length > 0
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.leftMargin: Math.max(10, Math.round(panel.radius * 0.55))
                anchors.bottomMargin: 8
                height: 24
                width: Math.min(parent.width - 60, linkPreviewText.implicitWidth + 18)
                radius: 8
                color: panel.appTheme.surfaceContainerHigh
                border.width: 1
                border.color: panel.appTheme.outlineAlpha(panel.appTheme.outlineVariant)

                Text {
                    id: linkPreviewText
                    anchors.centerIn: parent
                    width: parent.width - 14
                    text: termCtrl.hoveredHyperlink
                    color: panel.appTheme.primary
                    font.pixelSize: panel.appTheme.fs(11)
                    elide: Text.ElideMiddle
                }
            }

            TerminalSearchBar {
                id: searchBar
                visible: panel.searchOpen
                anchors.top: parent.top
                anchors.right: scrollTrack.visible ? scrollTrack.left : parent.right
                anchors.margins: 8
                appTheme: panel.appTheme
                matchCount: termCtrl.searchMatchCount
                currentIndex: termCtrl.searchCurrentIndex
                onQueryChanged: function (q) {
                    termCtrl.setSearchQuery(q);
                }
                onNextRequested: termCtrl.searchNext()
                onPrevRequested: termCtrl.searchPrev()
                onCloseRequested: {
                    panel.searchOpen = false;
                    termCtrl.clearSearch();
                    panel.focusTerminal();
                }
            }
        }
    }

    Loaf.Menu {
        id: contextMenu
    }

    function buildContextMenuModel() {
        var items = [
            {
                text: qsTr("Copy"),
                icon: "copy",
                shortcut: "Ctrl+Shift+C",
                enabled: termCtrl.hasSelection,
                action: function () {
                    termCtrl.copySelection();
                }
            },
            {
                text: qsTr("Paste"),
                icon: "clipboard-text",
                shortcut: "Ctrl+Shift+V",
                enabled: termCtrl.running,
                action: function () {
                    termCtrl.pasteClipboard(false);
                }
            },
            {
                text: qsTr("Search…"),
                icon: "magnifying-glass",
                shortcut: "Ctrl+Shift+F",
                separatorBefore: true,
                action: function () {
                    panel.searchOpen = true;
                    Qt.callLater(searchBar.focusInput);
                }
            },
            {
                text: qsTr("Sync to current folder"),
                icon: "folder-open",
                enabled: termCtrl.running,
                action: function () {
                    termCtrl.syncNow();
                }
            },
            {
                text: qsTr("Clear scrollback"),
                icon: "trash",
                action: function () {
                    termCtrl.clearScrollback();
                }
            }
        ];
        if (panel.contextLink.length > 0) {
            items.unshift({
                text: qsTr("Open link"),
                icon: "link",
                action: function () {
                    termCtrl.activateHyperlink(panel.contextLink);
                }
            });
        }
        return items;
    }
}
