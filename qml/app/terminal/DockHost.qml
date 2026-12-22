import QtQuick
import Loaf.Theme

// Manages the docked built-in terminal lifecycle, resize handle, and lazy Panel instantiation.
Item {
    id: dockHost

    required property Theme appTheme
    required property string activeView
    required property string currentPath
    required property string locationKind

    property bool terminalOpened: false
    property bool terminalVisible: false
    property string terminalInitialDir: ""

    readonly property bool terminalHasFocus: !!(terminalLoader.item && terminalLoader.item.terminalHasFocus)
    readonly property bool showTerminalDock: terminalVisible && activeView === "files"
    readonly property bool dockRight: appTheme.terminalDockPosition === "right"
    readonly property real dockGap: 12
    readonly property real maxDockSize: dockRight ? Math.max(220, Math.round(width * 0.62)) : Math.max(160, Math.round(height * 0.65))
    readonly property real dockSize: showTerminalDock ? Math.max(160, Math.min(maxDockSize, appTheme.terminalPanelSize)) : 0

    signal restoreFocusRequested
    signal navigateLoafRequested(string localDir)
    signal toastRequested(string kind, string text)

    function toggleTerminal(): void {
        if (!terminalOpened) {
            terminalInitialDir = "";
            terminalOpened = true;
            terminalVisible = true;
            return;
        }
        terminalVisible = !terminalVisible;
        if (terminalVisible) {
            if (terminalLoader.item)
                Qt.callLater(terminalLoader.item.focusTerminal);
        } else {
            restoreFocusRequested();
        }
    }

    function openBuiltinTerminalIn(dir: string): void {
        var target = (typeof dir === "string" && dir.length > 0) ? dir : currentPath;
        if (!terminalOpened) {
            terminalInitialDir = target;
            terminalOpened = true;
            terminalVisible = true;
            return;
        }
        terminalVisible = true;
        if (terminalLoader.item)
            terminalLoader.item.openDirectory(target);
    }

    function closeTerminal(): void {
        terminalVisible = false;
        terminalOpened = false;
        terminalInitialDir = "";
        restoreFocusRequested();
    }

    Item {
        id: resizeHandle
        visible: dockHost.showTerminalDock
        x: dockHost.dockRight ? (dockHost.width - dockHost.dockSize - dockHost.dockGap) : 0
        y: dockHost.dockRight ? 0 : (dockHost.height - dockHost.dockSize - dockHost.dockGap)
        width: dockHost.dockRight ? dockHost.dockGap : dockHost.width
        height: dockHost.dockRight ? dockHost.height : dockHost.dockGap

        Rectangle {
            anchors.centerIn: parent
            width: dockHost.dockRight ? 4 : 44
            height: dockHost.dockRight ? 44 : 4
            radius: 2
            color: resizeDrag.containsMouse || resizeDrag.pressed ? dockHost.appTheme.primary : dockHost.appTheme.outlineVariant
            opacity: resizeDrag.containsMouse || resizeDrag.pressed ? 0.95 : 0.45
        }

        MouseArea {
            id: resizeDrag
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: dockHost.dockRight ? Qt.SplitHCursor : Qt.SplitVCursor
            property real startPos: 0
            property real startSize: 0
            onPressed: function (ev) {
                var p = mapToItem(dockHost, ev.x, ev.y);
                startPos = dockHost.dockRight ? p.x : p.y;
                startSize = dockHost.appTheme.terminalPanelSize;
            }
            onPositionChanged: function (ev) {
                if (!pressed)
                    return;
                var p = mapToItem(dockHost, ev.x, ev.y);
                var delta = startPos - (dockHost.dockRight ? p.x : p.y);
                dockHost.appTheme.terminalPanelSize = Math.round(Math.max(160, Math.min(dockHost.maxDockSize, startSize + delta)));
            }
        }
    }

    Item {
        id: dockContainer
        visible: dockHost.showTerminalDock
        x: dockHost.dockRight ? (dockHost.width - dockHost.dockSize) : 0
        y: dockHost.dockRight ? 0 : (dockHost.height - dockHost.dockSize)
        width: dockHost.dockRight ? dockHost.dockSize : dockHost.width
        height: dockHost.dockRight ? dockHost.height : dockHost.dockSize

        Loader {
            id: terminalLoader
            anchors.fill: parent
            active: dockHost.terminalOpened
            sourceComponent: Panel {
                appTheme: dockHost.appTheme
                loafPath: dockHost.currentPath
                loafLocationKind: dockHost.locationKind
                initialDirOverride: dockHost.terminalInitialDir
                panelShown: dockHost.showTerminalDock
                onHideRequested: dockHost.toggleTerminal()
                onCloseRequested: dockHost.closeTerminal()
                onNavigateLoafRequested: function (localDir) {
                    dockHost.navigateLoafRequested(localDir);
                }
                onToastRequested: function (kind, text) {
                    dockHost.toastRequested(kind, text);
                }
            }
        }
    }
}
