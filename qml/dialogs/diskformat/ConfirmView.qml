pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Explicit destructive wipe confirmation step before formatting a removable disk or partition.
ColumnLayout {
    id: root

    required property Theme appTheme
    property string scope: "partition"
    property var targetItem: null
    property string partitionTable: "gpt"
    property var selectedFs: null
    property string labelText: ""
    property bool eraseZero: false
    property bool encryptLuks2: false
    property bool remountAfter: true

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
                    text: root.scope === "whole_disk" ? qsTr("All partitions and data on this entire drive will be permanently erased.") : qsTr("All data on this partition will be permanently erased.")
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
                    text: root.targetItem ? qsTr("Target: %1 (%2 · %3)").arg(String(root.targetItem.title || "")).arg(String(root.targetItem.device || "")).arg(String(root.targetItem.size_str || "")) : ""
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(12)
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    text: {
                        var fsName = root.selectedFs ? String(root.selectedFs.display_name || root.selectedFs.id) : "";
                        var modeStr = root.scope === "whole_disk" ? qsTr("Whole disk (%1)").arg(root.partitionTable === "dos" ? "MBR / DOS" : "GPT") : qsTr("In-place partition");
                        return qsTr("Action: %1 · %2%3").arg(modeStr).arg(fsName).arg(root.encryptLuks2 ? " (LUKS2)" : "");
                    }
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(12)
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    visible: root.labelText.trim().length > 0
                    text: qsTr("Volume name: %1").arg(root.labelText.trim())
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(12)
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Text {
                    visible: !!(root.targetItem && root.targetItem.mounted_summary && root.targetItem.mounted_summary.length > 0)
                    text: qsTr("Mounted volumes to unmount: %1").arg(root.targetItem && root.targetItem.mounted_summary ? root.targetItem.mounted_summary.join(", ") : "")
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Options: %1 · %2").arg(root.eraseZero ? qsTr("Full zero-erase") : qsTr("Quick format")).arg(root.remountAfter ? qsTr("Auto-remount on") : qsTr("Leave unmounted"))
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
            text: qsTr("Erase & Format")
            icon: "eraser"
            variant: "danger"
            onClicked: root.confirmRequested()
        }
    }
}
