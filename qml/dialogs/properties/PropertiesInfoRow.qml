pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme

Item {
    id: infoRow

    required property Theme appTheme
    property string label: ""
    property string value: ""
    property string note: ""
    property bool mono: false

    Layout.fillWidth: true
    implicitHeight: Math.max(36, valueCol.implicitHeight + 12)

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 16

        Text {
            text: infoRow.label
            color: infoRow.appTheme.textMuted
            font.pixelSize: infoRow.appTheme.fs(12)
            Layout.preferredWidth: 128
            Layout.alignment: Qt.AlignVCenter
            elide: Text.ElideRight
        }

        ColumnLayout {
            id: valueCol
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 1

            TextEdit {
                Layout.fillWidth: true
                text: infoRow.value.length > 0 ? infoRow.value : "–"
                color: infoRow.appTheme.textMain
                font.pixelSize: infoRow.appTheme.fs(13)
                font.family: infoRow.mono ? infoRow.appTheme.monoFont : Qt.application.font.family
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                readOnly: true
                selectByMouse: true
                selectionColor: infoRow.appTheme.primary
                selectedTextColor: infoRow.appTheme.primaryFg
            }

            Text {
                visible: infoRow.note.length > 0
                text: infoRow.note
                color: infoRow.appTheme.textMuted
                font.pixelSize: infoRow.appTheme.fs(11)
            }
        }
    }
}
