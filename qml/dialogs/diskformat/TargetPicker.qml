pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Selectable list of removable disks or partitions for DiskFormat.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    property string scope: "partition"
    property var items: []
    property string selectedDevice: ""

    signal targetSelected(string device)

    spacing: 8

    Rectangle {
        visible: root.items.length === 0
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
                name: "hard-drive"
                size: 22
                color: root.appTheme.textMuted
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: root.scope === "whole_disk" ? qsTr("No removable drives detected") : qsTr("No formattable removable partitions detected")
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(13)
                    font.bold: true
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Insert a removable drive to format. Internal and system disks are hidden for safety.")
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
    }

    Repeater {
        model: root.items
        delegate: Rectangle {
            id: card

            required property var modelData
            readonly property bool selected: root.selectedDevice === String(card.modelData.device || "")
            readonly property int mountedCount: card.modelData.mounted_count ? Number(card.modelData.mounted_count) : 0

            Layout.fillWidth: true
            implicitHeight: cardRow.implicitHeight + 18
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
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36

                    MaterialShape {
                        anchors.fill: parent
                        shape: (card.selected || cardMouse.containsMouse) ? MaterialShape.Clover8Leaf : MaterialShape.Clover4Leaf
                        color: card.selected ? root.appTheme.primary : root.appTheme.surfaceContainerHigh
                        animationDuration: root.appTheme.animate ? 350 : 0
                    }
                    Loaf.Icon {
                        anchors.centerIn: parent
                        name: card.modelData.is_encrypted ? "lock" : (root.scope === "whole_disk" ? "usb" : "hard-drive")
                        size: 17
                        color: card.selected ? root.appTheme.primaryFg : root.appTheme.textMain
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: String(card.modelData.title || card.modelData.device || "")
                        color: card.selected ? root.appTheme.primaryContainerFg : root.appTheme.textMain
                        font.pixelSize: root.appTheme.fs(13)
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        text: String(card.modelData.subtitle || "")
                        color: card.selected ? root.appTheme.primaryContainerFg : root.appTheme.textMuted
                        font.family: root.appTheme.monoFont
                        font.pixelSize: root.appTheme.fs(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        visible: card.mountedCount > 0
                        text: qsTr("%n mounted volume(s) will be unmounted", "", card.mountedCount)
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
