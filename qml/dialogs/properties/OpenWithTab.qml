pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: openWithTab

    required property Theme appTheme
    required property var info
    required property var apps
    required property string defaultApp

    signal defaultAppSelected(string appId)

    spacing: 8

    Text {
        text: qsTr("Default app for %1").arg(openWithTab.info.type || qsTr("this type"))
        color: openWithTab.appTheme.primary
        font.pixelSize: openWithTab.appTheme.fs(12)
        font.bold: true
        Layout.leftMargin: 4
        Layout.topMargin: 6
    }

    Loaf.ListGroup {
        visible: openWithTab.apps.length > 0

        Repeater {
            model: openWithTab.apps

            delegate: Loaf.ListRow {
                id: appRow
                required property var modelData
                required property int index

                icon: "app-window"
                title: appRow.modelData.name
                subtitle: appRow.modelData.id === openWithTab.defaultApp ? qsTr("Default") : ""
                restingShape: [MaterialShape.Cookie9Sided, MaterialShape.Clover4Leaf, MaterialShape.SoftBurst][appRow.index % 3]
                shapeColor: appRow.modelData.id === openWithTab.defaultApp ? openWithTab.appTheme.primaryContainer : openWithTab.appTheme.surfaceContainerHighest
                iconColor: appRow.modelData.id === openWithTab.defaultApp ? openWithTab.appTheme.primaryContainerFg : openWithTab.appTheme.textMuted
                implicitHeight: 56
                onActivated: openWithTab.defaultAppSelected(appRow.modelData.id)

                Loaf.Radio {
                    checked: appRow.modelData.id === openWithTab.defaultApp
                    onClicked: openWithTab.defaultAppSelected(appRow.modelData.id)
                }
            }
        }
    }

    Text {
        visible: openWithTab.apps.length === 0
        text: qsTr("No installed application declares support for this file type.")
        color: openWithTab.appTheme.textMuted
        font.pixelSize: openWithTab.appTheme.fs(12)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.margins: 8
    }
}
