pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Loaf.Dialog {
    id: overwriteDialog

    required property Theme appTheme
    property var targets: []
    property int existingCount: 0
    readonly property bool many: overwriteDialog.existingCount > 1

    signal confirmed(var targets)

    width: 420
    title: overwriteDialog.many ? qsTr("Replace files?") : qsTr("Replace file?")

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: overwriteDialog.appTheme.textMain
        font.pixelSize: overwriteDialog.appTheme.fs(13)
        text: overwriteDialog.many ? qsTr("%n of the files already exists in this folder. Replace it?", "", overwriteDialog.existingCount) : qsTr("“%1” already exists. Replace it?").arg(overwriteDialog.targets.length > 0 ? overwriteDialog.targets[0].split("/").pop() : "")
    }

    RowLayout {
        Layout.alignment: Qt.AlignRight
        spacing: 10
        Loaf.Button {
            text: qsTr("Cancel")
            variant: "text"
            onClicked: overwriteDialog.close()
        }
        Loaf.Button {
            text: qsTr("Replace")
            variant: "danger"
            onClicked: {
                overwriteDialog.close();
                overwriteDialog.confirmed(overwriteDialog.targets);
            }
        }
    }
}
