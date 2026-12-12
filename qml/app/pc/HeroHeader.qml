pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

RowLayout {
    id: root

    required property Theme appTheme
    required property string deviceType
    required property string pcName
    required property string hostname
    required property real totalInternalBytes
    required property real freeInternalBytes
    required property bool showDecorations
    required property bool customizing

    signal pcMenuRequested(real sceneX, real sceneY)
    signal toggleCustomizingRequested

    spacing: 20

    Item {
        Layout.preferredWidth: 104
        Layout.preferredHeight: 104

        MaterialShape {
            anchors.fill: parent
            shape: heroMouse.containsMouse ? MaterialShape.Cookie9Sided : MaterialShape.Cookie12Sided
            color: root.appTheme.primaryContainer
            animationDuration: root.appTheme.animate ? 350 : 0
            rotation: heroMouse.containsMouse ? 30 : 0
            Behavior on rotation {
                enabled: root.appTheme.animate
                SpringAnimation {
                    spring: root.appTheme.springDefault
                    damping: root.appTheme.springDefaultDamping
                }
            }
        }
        MaterialShape {
            width: 30
            height: 30
            x: parent.width - 22
            y: -4
            shape: heroMouse.containsMouse ? MaterialShape.VerySunny : MaterialShape.Sunny
            color: root.appTheme.tertiaryContainer
            animationDuration: root.appTheme.animate ? 350 : 0
            rotation: heroMouse.containsMouse ? -45 : 0
            Behavior on rotation {
                enabled: root.appTheme.animate
                SpringAnimation {
                    spring: root.appTheme.springDefault
                    damping: root.appTheme.springDefaultDamping
                }
            }
        }
        Rectangle {
            width: 14
            height: 14
            radius: root.appTheme.scaledRadius(7)
            x: 2
            y: parent.height - 16
            color: root.appTheme.secondaryContainer
        }
        Loaf.Icon {
            anchors.centerIn: parent
            name: root.deviceType === "laptop" ? "laptop" : "desktop"
            size: 52
            color: root.appTheme.primaryContainerFg
        }
        MouseArea {
            id: heroMouse
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 4

        Text {
            id: pcNameText
            text: root.pcName || root.hostname || qsTr("This PC")
            color: root.appTheme.textMain
            font.pixelSize: root.appTheme.fs(32)
            font.bold: true
            font.letterSpacing: -0.8
            Layout.fillWidth: true
            elide: Text.ElideRight

            // Only the name itself opens the page context menu.
            MouseArea {
                width: Math.min(parent.width, pcNameText.contentWidth)
                height: parent.height
                acceptedButtons: Qt.RightButton
                onClicked: function (mouse) {
                    var p = mapToItem(Window.contentItem, mouse.x, mouse.y);
                    root.pcMenuRequested(p.x, p.y);
                }
            }
        }
        Text {
            text: {
                var kind = root.deviceType === "laptop" ? qsTr("Laptop") : qsTr("Desktop");
                if (root.totalInternalBytes <= 0)
                    return kind;
                var freeStr = qsTr("%1 free of %2").arg(LoafFormat.formatBytes(root.freeInternalBytes)).arg(LoafFormat.formatBytes(root.totalInternalBytes));
                return [kind, freeStr].join("  ·  ");
            }
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(14)
            Layout.fillWidth: true
            elide: Text.ElideRight
        }
    }

    // Decorative cluster; hidden on narrow windows.
    Item {
        visible: root.showDecorations
        Layout.preferredWidth: 132
        Layout.preferredHeight: 96

        MaterialShape {
            width: 72
            height: 72
            x: 0
            y: 14
            shape: MaterialShape.Flower
            color: root.appTheme.tertiaryContainer
            animationDuration: root.appTheme.animate ? 350 : 0
            rotation: 12
        }
        MaterialShape {
            width: 48
            height: 48
            x: 64
            y: 0
            shape: MaterialShape.Clover4Leaf
            color: root.appTheme.primaryContainer
            animationDuration: root.appTheme.animate ? 350 : 0
            rotation: 45
        }
        Rectangle {
            width: 18
            height: 18
            radius: root.appTheme.scaledRadius(9)
            x: 100
            y: 66
            color: root.appTheme.primary
        }
    }

    Loaf.Button {
        id: customizeBtn
        Layout.alignment: Qt.AlignTop
        text: root.customizing ? qsTr("Done") : qsTr("Customize")
        icon: root.customizing ? "check" : "sliders-horizontal"
        variant: root.customizing ? "tonal" : "outlined"
        onClicked: root.toggleCustomizingRequested()
    }
}
