pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Rectangle {
    id: tile

    required property Theme appTheme
    property string icon: ""
    property string label: ""
    property string value: ""
    property int shape: MaterialShape.Cookie9Sided
    property color tone: appTheme.primaryContainer
    property color toneFg: appTheme.primaryContainerFg

    Layout.fillWidth: true
    Layout.preferredWidth: 1
    implicitHeight: 76
    radius: tile.appTheme.radiusL
    color: tile.appTheme.surfaceContainer
    border.width: 1
    border.color: tile.appTheme.outlineAlpha(tile.appTheme.borderSubtle)

    RowLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 12

        Item {
            Layout.preferredWidth: 36
            Layout.preferredHeight: 36

            MaterialShape {
                anchors.fill: parent
                shape: tile.shape
                color: tile.tone
            }

            Loaf.Icon {
                anchors.centerIn: parent
                name: tile.icon
                size: 18
                color: tile.toneFg
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Text {
                Layout.fillWidth: true
                text: tile.value
                color: tile.appTheme.textMain
                font.pixelSize: tile.appTheme.fs(15)
                font.bold: true
                elide: Text.ElideRight
            }

            Text {
                Layout.fillWidth: true
                text: tile.label
                color: tile.appTheme.textMuted
                font.pixelSize: tile.appTheme.fs(11)
                elide: Text.ElideRight
            }
        }
    }
}
