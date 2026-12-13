pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Image selection, removable target picker, and flash options for UsbFlash.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    required property LoafCore coreBackend
    property alias imagePathText: imageField.text
    property var targets: []
    property var imageInfo: ({})
    property string selectedDevice: ""
    property var selectedTarget: null
    property bool verifyAfter: true
    property bool ejectAfter: false
    property bool imageTooLarge: false
    property bool canProceed: false

    signal imagePathEdited(string path)
    signal imageDropped(string path)
    signal browseRequested(string startPath)
    signal refreshRequested
    signal targetSelected(string device)
    signal verifyToggled(bool checked)
    signal ejectToggled(bool checked)
    signal cancelRequested
    signal flashRequested

    spacing: 12

    RowLayout {
        Layout.fillWidth: true
        Text {
            text: qsTr("Disk Image")
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(12)
            Layout.fillWidth: true
        }
        Text {
            visible: root.imageInfo.valid === true
            text: root.imageInfo.is_compressed ? qsTr("%1 · %2 (compressed)").arg(String(root.imageInfo.compressed_size_str || "")).arg(String(root.imageInfo.compression || "").toUpperCase()) : String(root.imageInfo.compressed_size_str || "")
            color: root.appTheme.primary
            font.pixelSize: root.appTheme.fs(11)
            font.bold: true
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Item {
            Layout.fillWidth: true
            implicitHeight: imageField.implicitHeight

            Loaf.TextField {
                id: imageField
                anchors.fill: parent
                placeholderText: qsTr("Drop an .iso, .img, or compressed image here…")
                font.family: root.appTheme.monoFont
                onTextEdited: root.imagePathEdited(text.trim())
                Keys.onTabPressed: function (event) {
                    text = root.coreBackend.complete_path(text, true);
                    root.imagePathEdited(text.trim());
                    event.accepted = true;
                }
            }
            DropArea {
                anchors.fill: parent
                onDropped: function (drop) {
                    var paths = NativeBridge.urlsToPaths(drop.urls);
                    if (paths.length > 0)
                        root.imageDropped(paths[0]);
                }
            }
        }

        Loaf.Button {
            text: qsTr("Browse…")
            icon: "folder-open"
            variant: "tonal"
            onClicked: root.browseRequested(imageField.text.trim())
        }
    }

    Text {
        visible: imageField.text.trim().length > 0 && root.imageInfo.error && String(root.imageInfo.error).length > 0
        text: root.appTheme.resolveRustMessage(String(root.imageInfo.error || ""))
        color: root.appTheme.danger
        font.pixelSize: root.appTheme.fs(11)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    RowLayout {
        Layout.fillWidth: true
        Text {
            text: qsTr("Removable USB Target")
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(12)
            Layout.fillWidth: true
        }
        Loaf.Button {
            icon: "arrows-clockwise"
            variant: "text"
            tooltipText: qsTr("Refresh USB drives")
            onClicked: root.refreshRequested()
        }
    }

    TargetList {
        Layout.fillWidth: true
        appTheme: root.appTheme
        targets: root.targets
        selectedDevice: root.selectedDevice
        onTargetSelected: function (dev) {
            root.targetSelected(dev);
        }
    }

    Text {
        visible: root.imageTooLarge
        text: qsTr("Image (%1) is larger than the selected USB drive (%2).").arg(String(root.imageInfo.uncompressed_size_str || "")).arg(root.selectedTarget ? String(root.selectedTarget.size_str || "") : "")
        color: root.appTheme.danger
        font.pixelSize: root.appTheme.fs(11)
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Loaf.Switch {
        Layout.fillWidth: true
        label: qsTr("Verify written data (SHA-256)")
        checked: root.verifyAfter
        onToggled: function (c) {
            root.verifyToggled(c);
        }
    }

    Loaf.Switch {
        Layout.fillWidth: true
        label: qsTr("Eject USB drive when finished")
        checked: root.ejectAfter
        onToggled: function (c) {
            root.ejectToggled(c);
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
            text: qsTr("Flash…")
            icon: "usb"
            variant: "filled"
            enabled: root.canProceed
            onClicked: root.flashRequested()
        }
    }
}
