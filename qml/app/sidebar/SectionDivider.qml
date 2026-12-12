pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Collapsible section divider row in the sidebar.
Item {
    id: root

    required property Theme appTheme
    required property string title
    required property bool collapsed
    required property bool customSection

    signal toggleCollapsedRequested
    signal urlsDropped(var urls)
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)

    implicitHeight: 18
    height: 18

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: 20
        width: parent.width - 40
        height: 1
        color: root.appTheme.separator
        opacity: secMouse.containsMouse ? 0.6 : 0.3
        Behavior on opacity {
            enabled: root.appTheme.animate
            NumberAnimation {
                duration: root.appTheme.durationFast
            }
        }
    }

    Rectangle {
        anchors.centerIn: parent
        width: 18
        height: 14
        radius: 7
        color: root.appTheme.surfaceContainer
        opacity: (secMouse.containsMouse || root.collapsed) ? 1 : 0
        Behavior on opacity {
            enabled: root.appTheme.animate
            NumberAnimation {
                duration: root.appTheme.durationFast
            }
        }

        Loaf.Icon {
            anchors.centerIn: parent
            name: "caret-down"
            size: 10
            color: secMouse.containsMouse ? root.appTheme.primary : root.appTheme.outline
            rotation: root.collapsed ? -90 : 0
            Behavior on rotation {
                enabled: root.appTheme.animate
                NumberAnimation {
                    duration: 120
                    easing.type: Easing.OutCubic
                }
            }
        }
    }

    DropArea {
        anchors.fill: parent
        enabled: root.customSection
        keys: ["text/uri-list"]
        onDropped: function (drop) {
            root.urlsDropped(drop.urls);
            drop.accept(Qt.LinkAction);
        }
    }

    MouseArea {
        id: secMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggleCollapsedRequested()
        onEntered: {
            if (root.title.length > 0)
                root.tooltipShowRequested(secMouse, root.title + (root.collapsed ? " (" + qsTr("collapsed") + ")" : ""));
        }
        onExited: root.tooltipHideRequested(secMouse)
    }
}
