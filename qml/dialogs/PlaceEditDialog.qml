import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Edit a custom sidebar bookmark's display name and target directory.
Loaf.Dialog {
    id: placeEdit
    title: qsTr("Edit Sidebar Entry")
    dialogWidth: 440

    property var place: ({})

    function openFor(p) {
        place = p;
        nameField.text = theme.resolveRustMessage(p.name || "");
        pathField.text = p.path;
        open();
    }

    onOpened: {
        nameField.forceActiveFocus();
        nameField.selectAll();
    }

    Text {
        text: qsTr("Name")
        color: theme.textMuted
        font.pixelSize: theme.fs(12)
    }
    Loaf.TextField {
        id: nameField
        Layout.fillWidth: true
        color: theme.textMain
    }
    Text {
        text: qsTr("Folder")
        color: theme.textMuted
        font.pixelSize: theme.fs(12)
    }
    Loaf.TextField {
        id: pathField
        Layout.fillWidth: true
        color: theme.textMain
        font.family: theme.monoFont
        Keys.onTabPressed: function (e) {
            text = core.complete_path(text, true);
            e.accepted = true;
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            text: qsTr("Cancel")
            variant: "text"
            onClicked: placeEdit.close()
        }
        Loaf.Button {
            text: qsTr("Save")
            variant: "filled"
            onClicked: {
                core.edit_place(placeEdit.place.id, nameField.text.trim() || theme.resolveRustMessage(placeEdit.place.name || ""), pathField.text.trim());
                placeEdit.close();
            }
        }
    }
}
