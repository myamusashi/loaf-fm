pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Loaf.Dialog {
    id: symlinkModal

    required property Theme appTheme
    required property LoafCore coreBackend
    property string inDir: ""

    signal symlinkCreated(string fullLink)
    signal symlinkFailed(string errorMessage)

    title: qsTr("Create Symlink")
    dialogWidth: 420

    function openFor(dirPath: string): void {
        inDir = dirPath;
        targetField.text = "";
        linkNameField.text = "";
        linkNameField.autoNamed = false;
        open();
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 12

        Text {
            text: qsTr("Target file or folder path:")
            color: symlinkModal.appTheme.textMain
            font.pixelSize: symlinkModal.appTheme.fs(12)
        }
        Loaf.TextField {
            id: targetField
            Layout.fillWidth: true
            placeholderText: "/path/to/target/file"
            onTextChanged: {
                if (linkNameField.text.length === 0 || linkNameField.autoNamed) {
                    var p = text.trim();
                    var parts = p.split("/").filter(function (x) {
                        return x.length > 0;
                    });
                    if (parts.length > 0) {
                        linkNameField.text = parts[parts.length - 1];
                        linkNameField.autoNamed = true;
                    }
                }
            }
        }

        Text {
            text: qsTr("Symlink name in %1:").arg(symlinkModal.inDir)
            color: symlinkModal.appTheme.textMain
            font.pixelSize: symlinkModal.appTheme.fs(12)
            elide: Text.ElideMiddle
            Layout.fillWidth: true
        }
        Loaf.TextField {
            id: linkNameField
            property bool autoNamed: false
            Layout.fillWidth: true
            placeholderText: qsTr("Link name")
            onTextEdited: autoNamed = false
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item {
                Layout.fillWidth: true
            }
            Loaf.Button {
                text: qsTr("Cancel")
                variant: "text"
                onClicked: symlinkModal.close()
            }
            Loaf.Button {
                text: qsTr("Create Link")
                variant: "filled"
                enabled: targetField.text.trim().length > 0 && linkNameField.text.trim().length > 0
                onClicked: {
                    var target = targetField.text.trim();
                    var linkName = linkNameField.text.trim();
                    var fullLink = symlinkModal.inDir + "/" + linkName;
                    symlinkModal.close();
                    var err = symlinkModal.coreBackend.create_symlink(target, fullLink);
                    if (err.length === 0)
                        symlinkModal.symlinkCreated(fullLink);
                    else
                        symlinkModal.symlinkFailed(err);
                }
            }
        }
    }
}
