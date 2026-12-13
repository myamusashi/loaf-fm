pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Selectable list of removable whole-disk USB drives for UsbFlash.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    property var targets: []
    property string selectedDevice: ""

    signal targetSelected(string device)

    spacing: 8

    Rectangle {
        visible: root.targets.length === 0
        Layout.fillWidth: true
        implicitHeight: emptyRow.implicitHeight + 28
        radius: root.appTheme.radiusL
        color: root.appTheme.surfaceContainer
        border.color: root.appTheme.outlineAlpha(root.appTheme.borderSubtle)
        border.width: 1

        RowLayout {
            id: emptyRow
            anchors.fill: parent
            anchors.margins: 14
            spacing: 12

            Loaf.Icon {
                name: "usb"
                size: 22
                color: root.appTheme.textMuted
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: qsTr("No removable USB drives detected")
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(13)
                    font.bold: true
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Insert a removable USB drive to flash. Internal and system disks are hidden for safety.")
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
    }

    Repeater {
        model: root.targets
        delegate: Rectangle {
            id: card

            required property var modelData
            readonly property bool selected: root.selectedDevice === String(card.modelData.device || "")
            readonly property int mountedCount: card.modelData.mounted_partitions ? card.modelData.mounted_partitions.length : 0

            Layout.fillWidth: true
            implicitHeight: cardRow.implicitHeight + 20
            radius: root.appTheme.radiusL
            color: card.selected ? root.appTheme.primaryContainer : (cardMouse.containsMouse ? root.appTheme.surfaceContainerHighest : root.appTheme.surfaceContainer)
            border.color: card.selected ? root.appTheme.primary : root.appTheme.outlineAlpha(root.appTheme.borderSubtle)
            border.width: card.selected ? 2 : 1

            RowLayout {
                id: cardRow
                anchors.fill: parent
                anchors.margins: 10
                spacing: 12

                Item {
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38

                    MaterialShape {
                        anchors.fill: parent
                        shape: (card.selected || cardMouse.containsMouse) ? MaterialShape.Clover8Leaf : MaterialShape.Clover4Leaf
                        color: card.selected ? root.appTheme.primary : root.appTheme.surfaceContainerHigh
                        animationDuration: root.appTheme.animate ? 350 : 0
                    }
                    Loaf.Icon {
                        anchors.centerIn: parent
                        name: "usb"
                        size: 18
                        color: card.selected ? root.appTheme.primaryFg : root.appTheme.textMain
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: String(card.modelData.display_name || card.modelData.device || "")
                        color: card.selected ? root.appTheme.primaryContainerFg : root.appTheme.textMain
                        font.pixelSize: root.appTheme.fs(13)
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        text: "%1  ·  %2  ·  %3".arg(String(card.modelData.device || "")).arg(String(card.modelData.size_str || "")).arg(String(card.modelData.connection_bus || "usb").toUpperCase())
                        color: card.selected ? root.appTheme.primaryContainerFg : root.appTheme.textMuted
                        font.family: root.appTheme.monoFont
                        font.pixelSize: root.appTheme.fs(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        visible: card.mountedCount > 0
                        text: qsTr("%n mounted partition(s) will be unmounted", "", card.mountedCount)
                        color: root.appTheme.warning
                        font.pixelSize: root.appTheme.fs(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Loaf.Icon {
                    visible: card.selected
                    name: "check-circle"
                    size: 20
                    color: root.appTheme.primary
                }
            }

            MouseArea {
                id: cardMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.targetSelected(String(card.modelData.device || ""))
            }
        }
    }
}
