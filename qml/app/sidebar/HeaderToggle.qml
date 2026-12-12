pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Expand / collapse header button with animated Loaf / sidebar glyph handover.
Item {
    id: root

    required property Theme appTheme
    required property bool expanded
    readonly property bool isHovered: toggleMouse.containsMouse

    signal toggleRequested
    signal contextMenuRequested(Item sourceItem, real localX, real localY)

    implicitHeight: 44
    height: 44

    Rectangle {
        x: 12
        width: root.expanded ? (parent.width - 24) : 44
        height: 44
        radius: root.appTheme.scaledRadius(22)
        color: root.isHovered ? root.appTheme.hoverOverlay : "transparent"
        Behavior on color {
            enabled: root.appTheme.animate
            ColorAnimation {
                duration: root.appTheme.durationFast
            }
        }
        Behavior on width {
            enabled: root.appTheme.animate
            SpringAnimation {
                spring: root.appTheme.springFast
                damping: root.appTheme.springFastDamping
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: root.expanded ? 16 : 12
        spacing: 8

        Item {
            width: 44
            height: 44

            // Two marks that hand over to each other without spinning.
            Loaf.Icon {
                anchors.centerIn: parent
                name: "sidebar-simple"
                size: 20
                color: root.appTheme.textMain
                opacity: root.expanded ? 0.0 : 1.0
                scale: root.expanded ? 0.65 : 1.0
                Behavior on opacity {
                    enabled: root.appTheme.animate
                    NumberAnimation {
                        duration: 170
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on scale {
                    enabled: root.appTheme.animate
                    SpringAnimation {
                        spring: root.appTheme.springFast
                        damping: root.appTheme.springFastDamping
                    }
                }
            }

            Loaf.Icon {
                anchors.centerIn: parent
                name: root.isHovered ? "sidebar" : "bread"
                size: 20
                color: root.appTheme.primary
                opacity: root.expanded ? 1.0 : 0.0
                scale: root.expanded ? (root.isHovered ? 1.10 : 1.0) : 0.65
                Behavior on opacity {
                    enabled: root.appTheme.animate
                    NumberAnimation {
                        duration: 170
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on scale {
                    enabled: root.appTheme.animate
                    SpringAnimation {
                        spring: root.appTheme.springFast
                        damping: root.appTheme.springFastDamping
                    }
                }
            }
        }

        Text {
            visible: opacity > 0.01
            opacity: root.expanded ? 1.0 : 0.0
            scale: root.expanded ? 1.0 : 0.7
            transformOrigin: Item.Left
            transform: Translate {
                x: root.expanded ? 0 : -10
                Behavior on x {
                    enabled: root.appTheme.animate
                    SpringAnimation {
                        spring: root.appTheme.springFast
                        damping: root.appTheme.springFastDamping
                    }
                }
            }
            text: root.isHovered ? qsTr("Collapse") : "Loaf"
            color: root.isHovered ? root.appTheme.primary : root.appTheme.textMain
            font.pixelSize: root.appTheme.fs(14)
            font.bold: !root.isHovered
            elide: Text.ElideRight
            Layout.fillWidth: true
            Behavior on opacity {
                enabled: root.appTheme.animate
                NumberAnimation {
                    duration: 180
                }
            }
            Behavior on scale {
                enabled: root.appTheme.animate
                SpringAnimation {
                    spring: root.appTheme.springFast
                    damping: root.appTheme.springFastDamping
                }
            }
            Behavior on color {
                enabled: root.appTheme.animate
                ColorAnimation {
                    duration: root.appTheme.durationFast
                }
            }
        }
    }

    MouseArea {
        id: toggleMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: function (mouse) {
            if (mouse.button === Qt.RightButton)
                root.contextMenuRequested(toggleMouse, mouse.x, mouse.y);
            else
                root.toggleRequested();
        }
    }
}
