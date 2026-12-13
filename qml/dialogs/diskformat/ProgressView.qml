pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Live progress and completion summary view for DiskFormat.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    property var formatState: ({})

    signal cancelRequested
    signal hideRequested
    signal resetRequested
    signal openMountRequested(string mountPoint)
    signal doneRequested

    readonly property bool active: root.formatState.active === true
    readonly property string phase: String(root.formatState.phase || "idle")
    readonly property real progress: root.formatState.progress !== undefined ? Number(root.formatState.progress) : -1
    readonly property bool succeeded: root.phase === "succeeded"
    readonly property bool failed: root.phase === "failed"
    readonly property bool cancelled: root.phase === "cancelled"
    readonly property string mountPoint: String(root.formatState.mount_point || "")
    readonly property string phaseHeadline: {
        switch (root.phase) {
        case "preparing":
            return qsTr("Preparing drive…");
        case "unmounting":
            return qsTr("Unmounting volumes…");
        case "authorizing":
            return qsTr("Waiting for authorization…");
        case "partitioning":
            return root.formatState.erase_zero ? qsTr("Erasing drive and creating partition table…") : qsTr("Creating partition table…");
        case "formatting":
            return root.formatState.erase_zero ? qsTr("Erasing and formatting volume…") : qsTr("Formatting volume…");
        case "remounting":
            return qsTr("Mounting formatted drive…");
        case "succeeded":
            return root.mountPoint.length > 0 ? qsTr("Format complete and mounted") : qsTr("Format complete");
        case "cancelled":
            return qsTr("Format cancelled");
        case "failed":
            return qsTr("Format failed");
        default:
            return "";
        }
    }

    spacing: 14

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: statusCol.implicitHeight + 28
        radius: root.appTheme.radiusL
        color: root.succeeded ? root.appTheme.successContainer : (root.failed ? root.appTheme.dangerContainer : root.appTheme.surfaceContainer)
        border.color: root.succeeded ? root.appTheme.success : (root.failed ? root.appTheme.danger : root.appTheme.outlineAlpha(root.appTheme.borderSubtle))
        border.width: 1

        ColumnLayout {
            id: statusCol
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                ExpressiveSpinner {
                    visible: root.active
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    running: root.active
                }
                Loaf.Icon {
                    visible: !root.active
                    name: root.succeeded ? "check-circle" : (root.failed ? "warning-circle" : "info")
                    size: 22
                    color: root.succeeded ? root.appTheme.success : (root.failed ? root.appTheme.danger : root.appTheme.textMuted)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: root.phaseHeadline
                        color: root.appTheme.textMain
                        font.pixelSize: root.appTheme.fs(14)
                        font.bold: true
                        Layout.fillWidth: true
                    }
                    Text {
                        text: "%1 (%2) · %3%4".arg(String(root.formatState.target_name || "")).arg(String(root.formatState.formatted_device || root.formatState.target_device || "")).arg(String(root.formatState.fs_type || "").toUpperCase()).arg(root.formatState.encrypted ? " · LUKS2" : "")
                        color: root.appTheme.textMuted
                        font.pixelSize: root.appTheme.fs(11)
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }
            }

            UsageBar {
                visible: root.active && root.progress >= 0
                Layout.fillWidth: true
                value: root.progress
                barColor: root.appTheme.primary
            }

            Basic.ProgressBar {
                visible: root.active && root.progress < 0
                Layout.fillWidth: true
                indeterminate: true
                palette.dark: root.appTheme.primary
                palette.midlight: root.appTheme.outlineVariant
            }

            Text {
                visible: root.active && (String(root.formatState.rate_str || "").length > 0 || String(root.formatState.eta_str || "").length > 0)
                text: {
                    var parts = [];
                    if (root.progress >= 0)
                        parts.push(Math.round(root.progress * 100) + "%");
                    if (root.formatState.rate_str)
                        parts.push(String(root.formatState.rate_str));
                    if (root.formatState.eta_str)
                        parts.push(qsTr("ETA %1").arg(String(root.formatState.eta_str)));
                    return parts.join("  ·  ");
                }
                color: root.appTheme.textMuted
                font.family: root.appTheme.monoFont
                font.pixelSize: root.appTheme.fs(11)
                Layout.fillWidth: true
            }

            Text {
                visible: root.succeeded && root.mountPoint.length > 0
                text: qsTr("Mounted at %1").arg(root.mountPoint)
                color: root.appTheme.textMuted
                font.family: root.appTheme.monoFont
                font.pixelSize: root.appTheme.fs(11)
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }

            Text {
                visible: String(root.formatState.warning || "").length > 0
                text: root.appTheme.resolveRustMessage(String(root.formatState.warning || ""))
                color: root.appTheme.warning
                font.pixelSize: root.appTheme.fs(11)
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Text {
                visible: (root.failed || root.cancelled) && String(root.formatState.error || "").length > 0
                text: root.appTheme.resolveRustMessage(String(root.formatState.error || ""))
                color: root.failed ? root.appTheme.danger : root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(12)
                wrapMode: Text.Wrap
                Layout.fillWidth: true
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
            visible: root.active
            text: qsTr("Hide")
            variant: "text"
            onClicked: root.hideRequested()
        }
        Loaf.Button {
            visible: root.active && root.formatState.cancelable === true
            text: qsTr("Cancel")
            variant: "danger"
            onClicked: root.cancelRequested()
        }
        Loaf.Button {
            visible: !root.active && !root.succeeded
            text: qsTr("Try Again")
            variant: "tonal"
            onClicked: root.resetRequested()
        }
        Loaf.Button {
            visible: root.succeeded && root.mountPoint.length > 0
            text: qsTr("Open Drive")
            icon: "folder-open"
            variant: "tonal"
            onClicked: root.openMountRequested(root.mountPoint)
        }
        Loaf.Button {
            visible: !root.active
            text: qsTr("Done")
            variant: "filled"
            onClicked: root.doneRequested()
        }
    }
}
