pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Explicit destructive wipe confirmation step before flashing a removable USB drive.
ColumnLayout {
    id: root

    required property Theme appTheme
    property var imageInfo: ({})
    property var target: null
    property bool verifyEnabled: true
    property bool ejectAfter: false

    signal backRequested
    signal confirmRequested

    spacing: 14

    function focusDefault(): void {
        backBtn.forceActiveFocus();
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: warnCol.implicitHeight + 28
        radius: root.appTheme.radiusL
        color: root.appTheme.dangerContainer
        border.color: root.appTheme.danger
        border.width: 1

        ColumnLayout {
            id: warnCol
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Loaf.Icon {
                    name: "warning-diamond"
                    size: 22
                    color: root.appTheme.danger
                }
                Text {
                    text: qsTr("All existing data on this USB drive will be permanently erased.")
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(13)
                    font.bold: true
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    text: qsTr("Image: %1 (%2)").arg(String(root.imageInfo.file_name || "")).arg(String(root.imageInfo.compressed_size_str || ""))
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(12)
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                }
                Text {
                    text: root.target ? qsTr("Target: %1 (%2 · %3)").arg(String(root.target.display_name || "")).arg(String(root.target.device || "")).arg(String(root.target.size_str || "")) : ""
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(12)
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    visible: !!(root.target && root.target.mounted_partitions && root.target.mounted_partitions.length > 0)
                    text: {
                        var parts = (root.target && root.target.mounted_partitions) ? root.target.mounted_partitions : [];
                        var labels = [];
                        for (var i = 0; i < parts.length; ++i)
                            labels.push(parts[i].label ? (parts[i].label + " (" + parts[i].device + ")") : parts[i].device);
                        return qsTr("Mounted volumes to unmount: %1").arg(labels.join(", "));
                    }
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Options: %1 · %2").arg(root.verifyEnabled ? qsTr("SHA-256 verification on") : qsTr("Verification off")).arg(root.ejectAfter ? qsTr("Auto-eject on") : qsTr("Keep attached"))
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            id: backBtn
            text: qsTr("Back")
            variant: "tonal"
            onClicked: root.backRequested()
        }
        Loaf.Button {
            text: qsTr("Erase & Flash")
            icon: "usb"
            variant: "danger"
            onClicked: root.confirmRequested()
        }
    }
}
