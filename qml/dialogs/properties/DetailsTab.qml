pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: detailsTab

    required property Theme appTheme
    required property bool loading
    required property bool loaded
    required property var detailGroups

    spacing: 8

    Text {
        visible: detailsTab.loading
        text: qsTr("Reading metadata…")
        color: detailsTab.appTheme.textMuted
        font.pixelSize: detailsTab.appTheme.fs(12)
        Layout.margins: 8
    }

    ColumnLayout {
        visible: !detailsTab.loading && detailsTab.loaded && detailsTab.detailGroups.length === 0
        Layout.fillWidth: true
        Layout.topMargin: 32
        spacing: 10

        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 64
            Layout.preferredHeight: 64

            MaterialShape {
                anchors.fill: parent
                shape: MaterialShape.Flower
                color: detailsTab.appTheme.surfaceContainerHighest
            }

            Loaf.Icon {
                anchors.centerIn: parent
                name: "list-bullets"
                size: 26
                color: detailsTab.appTheme.textMuted
            }
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("No extra metadata for this file")
            color: detailsTab.appTheme.textMuted
            font.pixelSize: detailsTab.appTheme.fs(13)
        }
    }

    Repeater {
        model: detailsTab.detailGroups

        delegate: ColumnLayout {
            id: detailGroup
            required property var modelData

            Layout.fillWidth: true
            spacing: 8

            Text {
                text: detailGroup.modelData.name
                color: detailsTab.appTheme.primary
                font.pixelSize: detailsTab.appTheme.fs(12)
                font.bold: true
                Layout.leftMargin: 4
                Layout.topMargin: 6
            }

            Loaf.ListGroup {
                Repeater {
                    model: detailGroup.modelData.rows

                    delegate: InfoRow {
                        id: detailRow
                        required property var modelData

                        appTheme: detailsTab.appTheme
                        label: detailRow.modelData.label
                        value: detailRow.modelData.value
                    }
                }
            }
        }
    }
}
