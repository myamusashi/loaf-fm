pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Optional LUKS2 passphrase section for Linux filesystems (ext4, Btrfs) in DiskFormat.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    property bool encryptEnabled: false
    property string passphrase: ""
    property string confirmPassphrase: ""
    property bool revealPassphrase: false

    readonly property bool mismatch: root.encryptEnabled && root.confirmPassphrase.length > 0 && root.passphrase !== root.confirmPassphrase
    readonly property bool valid: !root.encryptEnabled || (root.passphrase.length > 0 && root.passphrase === root.confirmPassphrase)

    signal encryptToggled(bool checked)
    signal passphraseEdited(string value)
    signal confirmPassphraseEdited(string value)

    spacing: 8

    function clearSecrets(): void {
        passField.text = "";
        confirmField.text = "";
        root.revealPassphrase = false;
    }

    Loaf.Switch {
        Layout.fillWidth: true
        label: qsTr("Password protect volume (LUKS2 encryption)")
        checked: root.encryptEnabled
        onToggled: function (c) {
            root.encryptToggled(c);
        }
    }

    ColumnLayout {
        visible: root.encryptEnabled
        Layout.fillWidth: true
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Loaf.TextField {
                id: passField
                Layout.fillWidth: true
                placeholderText: qsTr("Enter passphrase")
                echoMode: root.revealPassphrase ? TextInput.Normal : TextInput.Password
                onTextEdited: root.passphraseEdited(text)
            }
            Loaf.Button {
                icon: root.revealPassphrase ? "eye-slash" : "eye"
                variant: "tonal"
                tooltipText: root.revealPassphrase ? qsTr("Hide passphrase") : qsTr("Show passphrase")
                onClicked: root.revealPassphrase = !root.revealPassphrase
            }
        }

        Loaf.TextField {
            id: confirmField
            Layout.fillWidth: true
            placeholderText: qsTr("Confirm passphrase")
            echoMode: root.revealPassphrase ? TextInput.Normal : TextInput.Password
            onTextEdited: root.confirmPassphraseEdited(text)
        }

        Text {
            visible: root.mismatch
            text: qsTr("Passphrases do not match.")
            color: root.appTheme.danger
            font.pixelSize: root.appTheme.fs(11)
            Layout.fillWidth: true
        }
    }
}
