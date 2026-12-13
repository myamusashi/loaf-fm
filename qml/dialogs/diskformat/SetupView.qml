pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Target, partition table, filesystem, label, erase, and encryption setup for DiskFormat.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    property string scope: "partition"
    property var targetItems: []
    property string selectedDevice: ""
    property string partitionTable: "gpt"
    property var filesystemOptions: []
    property var selectedFs: null
    property string fsType: "ext4"
    property alias labelText: labelField.text
    property string labelError: ""
    property bool eraseZero: false
    property bool encryptLuks2: false
    property string passphrase: ""
    property string confirmPassphrase: ""
    property bool remountAfter: true
    property bool canProceed: false

    readonly property bool encryptionValid: encryptionSection.valid

    signal scopeSelected(string scope)
    signal refreshRequested
    signal targetSelected(string device)
    signal tableSelected(string table)
    signal fsSelected(string fsId)
    signal labelEdited(string text)
    signal eraseToggled(bool checked)
    signal encryptToggled(bool checked)
    signal passphraseEdited(string value)
    signal confirmPassphraseEdited(string value)
    signal remountToggled(bool checked)
    signal cancelRequested
    signal formatRequested

    spacing: 10

    function clearSecrets(): void {
        encryptionSection.clearSecrets();
    }

    Loaf.Segmented {
        Layout.fillWidth: true
        value: root.scope
        options: [
            {
                value: "partition",
                label: qsTr("Partition"),
                icon: "hard-drive"
            },
            {
                value: "whole_disk",
                label: qsTr("Whole Disk"),
                icon: "usb"
            }
        ]
        onSelected: function (v) {
            root.scopeSelected(String(v));
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Text {
            text: root.scope === "whole_disk" ? qsTr("Removable Drive") : qsTr("Removable Partition")
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(12)
            Layout.fillWidth: true
        }
        Loaf.Button {
            icon: "arrows-clockwise"
            variant: "text"
            tooltipText: qsTr("Refresh drives")
            onClicked: root.refreshRequested()
        }
    }

    TargetPicker {
        Layout.fillWidth: true
        appTheme: root.appTheme
        scope: root.scope
        items: root.targetItems
        selectedDevice: root.selectedDevice
        onTargetSelected: function (dev) {
            root.targetSelected(dev);
        }
    }

    RowLayout {
        visible: root.scope === "whole_disk"
        Layout.fillWidth: true
        spacing: 10

        Text {
            text: qsTr("Partition Table")
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(12)
        }
        Loaf.Segmented {
            Layout.fillWidth: true
            value: root.partitionTable
            options: [
                {
                    value: "gpt",
                    label: qsTr("GPT (Modern)")
                },
                {
                    value: "dos",
                    label: qsTr("MBR / DOS")
                }
            ]
            onSelected: function (v) {
                root.tableSelected(String(v));
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                text: qsTr("Filesystem")
                color: root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(12)
            }
            Loaf.Select {
                Layout.fillWidth: true
                options: root.filesystemOptions
                value: root.fsType
                accessibleName: qsTr("Filesystem")
                onSelected: function (v) {
                    root.fsSelected(v);
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Text {
                text: qsTr("Volume Name")
                color: root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(12)
            }
            Loaf.TextField {
                id: labelField
                Layout.fillWidth: true
                placeholderText: qsTr("Optional label")
                onTextEdited: root.labelEdited(text)
            }
        }
    }

    Text {
        visible: !!(root.selectedFs && root.selectedFs.available === false)
        text: qsTr("Missing tool “%1” — install it to format as %2.").arg(String((root.selectedFs && root.selectedFs.missing_utility) || "")).arg(String((root.selectedFs && root.selectedFs.display_name) || root.fsType))
        color: root.appTheme.danger
        font.pixelSize: root.appTheme.fs(11)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Text {
        visible: root.labelError.length > 0
        text: root.appTheme.resolveRustMessage(root.labelError)
        color: root.appTheme.danger
        font.pixelSize: root.appTheme.fs(11)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Loaf.Switch {
        Layout.fillWidth: true
        label: qsTr("Full erase (overwrite existing data with zeros)")
        checked: root.eraseZero
        onToggled: function (c) {
            root.eraseToggled(c);
        }
    }

    EncryptionSection {
        id: encryptionSection
        visible: !!(root.selectedFs && root.selectedFs.supports_encryption === true)
        Layout.fillWidth: true
        appTheme: root.appTheme
        encryptEnabled: root.encryptLuks2
        passphrase: root.passphrase
        confirmPassphrase: root.confirmPassphrase
        onEncryptToggled: function (c) {
            root.encryptToggled(c);
        }
        onPassphraseEdited: function (v) {
            root.passphraseEdited(v);
        }
        onConfirmPassphraseEdited: function (v) {
            root.confirmPassphraseEdited(v);
        }
    }

    Loaf.Switch {
        Layout.fillWidth: true
        label: qsTr("Mount drive automatically after formatting")
        checked: root.remountAfter
        onToggled: function (c) {
            root.remountToggled(c);
        }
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
            onClicked: root.cancelRequested()
        }
        Loaf.Button {
            text: qsTr("Format…")
            icon: "eraser"
            variant: "filled"
            enabled: root.canProceed
            onClicked: root.formatRequested()
        }
    }
}
