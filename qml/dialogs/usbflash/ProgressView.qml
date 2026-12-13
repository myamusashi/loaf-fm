pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Active progress and final status view for UsbFlash.Dialog.
ColumnLayout {
    id: root

    required property Theme appTheme
    required property LoafCore coreBackend
    property var flashState: ({})

    signal cancelRequested
    signal hideRequested
    signal resetRequested
    signal doneRequested

    readonly property bool active: root.flashState.active === true
    readonly property string phase: String(root.flashState.phase || "idle")
    readonly property real progress: root.flashState.progress !== undefined ? Number(root.flashState.progress) : -1
    readonly property bool succeeded: root.phase === "succeeded"
    readonly property bool failed: root.phase === "failed"
    readonly property bool cancelled: root.phase === "cancelled"
    readonly property string phaseHeadline: {
        switch (root.phase) {
        case "preparing":
            return qsTr("Preparing image and drive…");
        case "unmounting":
            return qsTr("Unmounting partitions…");
        case "authorizing":
            return qsTr("Waiting for authorization…");
        case "writing":
            return qsTr("Flashing image to USB…");
        case "syncing":
            return qsTr("Flushing buffers to drive…");
        case "verifying":
            return qsTr("Verifying written data (SHA-256)…");
        case "ejecting":
            return qsTr("Safely ejecting USB drive…");
        case "succeeded":
            return root.flashState.verified ? qsTr("Flash complete and verified") : qsTr("Flash complete");
        case "cancelled":
            return qsTr("Flash cancelled");
        case "failed":
            return qsTr("Flash failed");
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
                        text: "%1  →  %2 (%3)".arg(String(root.flashState.image_name || "")).arg(String(root.flashState.target_name || "")).arg(String(root.flashState.target_device || ""))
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
                barColor: root.phase === "verifying" ? root.appTheme.success : root.appTheme.primary
            }

            Basic.ProgressBar {
                visible: root.active && root.progress < 0
                Layout.fillWidth: true
                indeterminate: true
                palette.dark: root.appTheme.primary
                palette.midlight: root.appTheme.outlineVariant
            }

            RowLayout {
                visible: root.active || root.succeeded
                Layout.fillWidth: true
                spacing: 10

                Text {
                    text: {
                        var doneStr = String(root.flashState.bytes_done_str || "");
                        var totalStr = String(root.flashState.bytes_total_str || "");
                        if (doneStr.length === 0)
                            return "";
                        return totalStr.length > 0 ? qsTr("%1 / %2").arg(doneStr).arg(totalStr) : qsTr("%1 written").arg(doneStr);
                    }
                    visible: text.length > 0
                    color: root.appTheme.textMuted
                    font.family: root.appTheme.monoFont
                    font.pixelSize: root.appTheme.fs(11)
                    Layout.fillWidth: true
                }
                Text {
                    text: {
                        var parts = [];
                        if (root.flashState.speed_str)
                            parts.push(String(root.flashState.speed_str));
                        if (root.flashState.eta_str)
                            parts.push(qsTr("ETA %1").arg(String(root.flashState.eta_str)));
                        return parts.join("  ·  ");
                    }
                    visible: root.active && text.length > 0
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                }
            }

            RowLayout {
                visible: root.succeeded && String(root.flashState.sha256 || "").length > 0
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: qsTr("SHA-256: %1").arg(String(root.flashState.sha256 || ""))
                    color: root.appTheme.textMuted
                    font.family: root.appTheme.monoFont
                    font.pixelSize: root.appTheme.fs(10)
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                }
                Loaf.Button {
                    icon: "copy-simple"
                    variant: "text"
                    tooltipText: qsTr("Copy SHA-256")
                    onClicked: root.coreBackend.copy_text(String(root.flashState.sha256 || ""))
                }
            }

            Text {
                visible: root.succeeded && root.flashState.ejected === true
                text: qsTr("Drive safely ejected. You can unplug it now.")
                color: root.appTheme.success
                font.pixelSize: root.appTheme.fs(12)
                Layout.fillWidth: true
            }

            Text {
                visible: (root.failed || root.cancelled) && String(root.flashState.error || "").length > 0
                text: root.appTheme.resolveRustMessage(String(root.flashState.error || ""))
                color: root.failed ? root.appTheme.danger : root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(12)
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            Text {
                visible: root.succeeded && String(root.flashState.warning || "").length > 0
                text: qsTr("Note: %1").arg(root.appTheme.resolveRustMessage(String(root.flashState.warning || "")))
                color: root.appTheme.warning
                font.pixelSize: root.appTheme.fs(11)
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
            text: qsTr("Run in Background")
            variant: "text"
            onClicked: root.hideRequested()
        }
        Loaf.Button {
            visible: root.active
            text: qsTr("Cancel")
            variant: "danger"
            onClicked: root.cancelRequested()
        }
        Loaf.Button {
            visible: !root.active
            text: qsTr("Flash Another")
            variant: "tonal"
            onClicked: root.resetRequested()
        }
        Loaf.Button {
            visible: !root.active
            text: qsTr("Done")
            variant: "filled"
            onClicked: root.doneRequested()
        }
    }
}
