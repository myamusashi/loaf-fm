pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Coordinates drag-and-drop state, drag ghost rendering, URI mime data, and spring-open folder hover.
Item {
    id: coordinator

    required property Theme appTheme
    required property var activePane

    readonly property alias dragManager: dragManager
    readonly property alias dragProxy: dragProxy

    visible: false

    QtObject {
        id: dragManager
        property bool active: false
        property bool asCopy: false
        property bool isRmb: false
        property var paths: []
        property string hoverTarget: ""
        // Engine of the pane the hovered folder is in (split view).
        property var hoverEngine: null
        property point cursorPos: Qt.point(0, 0)

        // Never spring-open a folder that is itself being dragged.
        function hover(path: string, eng: var): void {
            if (paths.indexOf(path) >= 0)
                return;
            hoverTarget = path;
            hoverEngine = eng;
        }

        function begin(list: var, mouse: var): void {
            if (!list || list.length === 0)
                return;
            paths = list;
            isRmb = (mouse.button === Qt.RightButton || !!(mouse.buttons & Qt.RightButton));
            asCopy = !!(mouse.modifiers & Qt.ControlModifier);
            active = true;
            hoverTarget = "";
            dragProxy.x = cursorPos.x;
            dragProxy.y = cursorPos.y;
            dragGhost.visible = true;
            dragGhost.grabToImage(function (result) {
                dragProxy.ghostImageSource = result.url;
                dragGhost.visible = false;
                if (dragManager.active)
                    dragProxy.Drag.active = true;
            });
        }

        function end(): void {
            active = false;
            hoverTarget = "";
            dragProxy.Drag.active = false;
        }
    }

    Item {
        id: dragProxy
        property url ghostImageSource: ""

        visible: false
        width: 1
        height: 1
        Drag.active: false
        Drag.dragType: Drag.Automatic
        Drag.keys: ["text/uri-list"]
        Drag.source: dragProxy
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction | Qt.LinkAction
        Drag.proposedAction: dragManager.asCopy ? Qt.CopyAction : Qt.MoveAction
        Drag.hotSpot.x: dragGhost.width / 2
        Drag.hotSpot.y: dragGhost.height / 2
        Drag.imageSource: ghostImageSource
        Drag.mimeData: ({
                "text/uri-list": dragManager.paths.map(function (p) {
                    return NativeBridge.fileUri(p);
                }).join("\r\n"),
                "text/plain": dragManager.paths.join("\n")
            })
        Drag.onDragFinished: dragManager.end()
    }

    Rectangle {
        id: dragGhost
        parent: Window.contentItem
        visible: false
        z: 9999
        width: Math.max(120, ghostRow.implicitWidth + 28)
        height: 52
        radius: coordinator.appTheme.radiusL
        color: coordinator.appTheme.surfaceContainerHighest
        border.color: coordinator.appTheme.primary
        border.width: 1.5

        Row {
            id: ghostRow
            anchors.centerIn: parent
            spacing: 10
            Loaf.Icon {
                anchors.verticalCenter: parent.verticalCenter
                name: dragManager.paths.length > 1 ? "files" : "file"
                size: 22
                color: coordinator.appTheme.primary
            }
            Text {
                id: ghostLabel
                anchors.verticalCenter: parent.verticalCenter
                text: dragManager.paths.length > 1 ? qsTr("%n file(s)", "", dragManager.paths.length) : (dragManager.paths.length === 1 ? LoafFormat.elideFileName(dragManager.paths[0].split("/").pop(), ghostLabel.font, 180, 1, false) : "")
                color: coordinator.appTheme.textMain
                font.pixelSize: coordinator.appTheme.fs(12)
                font.bold: true
                elide: Text.ElideRight
                width: Math.min(implicitWidth, 180)
            }
        }
    }

    // Hovering a folder during a drag opens it.
    Timer {
        interval: 750
        running: dragManager.active && dragManager.hoverTarget.length > 0
        onTriggered: {
            if (dragManager.active && dragManager.hoverTarget.length > 0) {
                var t = dragManager.hoverTarget;
                var eng = dragManager.hoverEngine || (coordinator.activePane ? coordinator.activePane.engine : null);
                dragManager.hoverTarget = "";
                if (eng)
                    eng.set_path(t);
            }
        }
    }
}
