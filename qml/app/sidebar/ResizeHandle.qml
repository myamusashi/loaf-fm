pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Theme

// Right-edge drag handle for resizing the expanded sidebar.
Item {
    id: root

    required property Theme appTheme
    required property Item referenceParent
    required property real currentWidth
    property bool resizing: false

    signal widthChangedByDrag(real newWidth)
    signal resizeFinished(real finalWidth)

    width: 8

    Rectangle {
        anchors.centerIn: parent
        width: 3
        height: 36
        radius: 2
        color: root.appTheme.primary
        opacity: resizeMouse.pressed ? 0.85 : (resizeMouse.containsMouse ? 0.5 : 0.0)
        Behavior on opacity {
            enabled: root.appTheme.animate
            NumberAnimation {
                duration: 120
            }
        }
    }

    MouseArea {
        id: resizeMouse
        property real startX: 0
        property real startWidth: 200

        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.SizeHorCursor
        preventStealing: true

        onPressed: function (mouse) {
            var pt = mapToItem(root.referenceParent, mouse.x, 0);
            resizeMouse.startX = pt.x;
            resizeMouse.startWidth = root.currentWidth;
            root.resizing = true;
        }
        onPositionChanged: function (mouse) {
            if (!pressed)
                return;
            var pt = mapToItem(root.referenceParent, mouse.x, 0);
            var dir = Qt.application.layoutDirection === Qt.RightToLeft ? -1 : 1;
            var clamped = Math.max(160, Math.min(420, Math.round(resizeMouse.startWidth + (pt.x - resizeMouse.startX) * dir)));
            root.widthChangedByDrag(clamped);
        }
        onReleased: {
            root.resizing = false;
            root.resizeFinished(Math.round(root.currentWidth));
        }
        onCanceled: {
            root.resizing = false;
        }
    }
}
