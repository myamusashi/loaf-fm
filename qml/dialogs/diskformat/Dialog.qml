pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Removable disk and partition formatting dialog: setup, explicit wipe confirmation, and live progress.
Loaf.Dialog {
    id: dialog

    required property Theme appTheme
    required property LoafCore coreBackend

    property string scope: "partition"
    property string selectedDevice: ""
    property string preferredDevice: ""
    property string preferredDisk: ""
    property string partitionTable: "gpt"
    property string fsType: "ext4"
    property string labelError: ""
    property bool eraseZero: false
    property bool encryptLuks2: false
    property string passphrase: ""
    property string confirmPassphrase: ""
    property bool remountAfter: true
    property bool confirming: false

    readonly property var targets: {
        try {
            return JSON.parse(dialog.coreBackend.format_targets_json || "[]");
        } catch (e) {
            return [];
        }
    }
    readonly property var filesystems: {
        try {
            return JSON.parse(dialog.coreBackend.format_filesystems_json || "[]");
        } catch (e) {
            return [];
        }
    }
    readonly property var formatState: {
        try {
            return JSON.parse(dialog.coreBackend.format_state_json || "{}");
        } catch (e) {
            return ({});
        }
    }
    readonly property var filesystemOptions: {
        var out = [];
        for (var i = 0; i < dialog.filesystems.length; ++i) {
            var fs = dialog.filesystems[i];
            var suffix = fs.available === false ? qsTr(" (unavailable)") : (" — " + String(fs.description || ""));
            out.push({
                value: String(fs.id || ""),
                label: String(fs.display_name || fs.id || "") + suffix
            });
        }
        return out;
    }
    readonly property var selectedFs: {
        for (var i = 0; i < dialog.filesystems.length; ++i) {
            if (String(dialog.filesystems[i].id || "") === dialog.fsType)
                return dialog.filesystems[i];
        }
        return null;
    }
    readonly property var targetItems: {
        var out = [];
        for (var i = 0; i < dialog.targets.length; ++i) {
            var t = dialog.targets[i];
            if (dialog.scope === "whole_disk") {
                var tbl = t.partition_table_type ? String(t.partition_table_type).toUpperCase() : qsTr("No table");
                out.push({
                    device: String(t.device || ""),
                    title: String(t.display_name || t.device || ""),
                    subtitle: "%1  ·  %2  ·  %3".arg(String(t.device || "")).arg(String(t.size_str || "")).arg(tbl),
                    size_str: String(t.size_str || ""),
                    is_encrypted: false,
                    mounted_count: t.mounted_summary ? t.mounted_summary.length : 0,
                    mounted_summary: t.mounted_summary || []
                });
            } else {
                var parts = t.partitions || [];
                for (var j = 0; j < parts.length; ++j) {
                    var p = parts[j];
                    var pLabel = p.label ? String(p.label) : qsTr("Partition %1").arg(p.partition_number || (j + 1));
                    var fsLabel = p.fs_type ? String(p.fs_type).toUpperCase() : qsTr("Unformatted");
                    var mounts = p.mount_points || [];
                    out.push({
                        device: String(p.device || ""),
                        cleartext_device: String(p.cleartext_device || ""),
                        disk_device: String(t.device || ""),
                        title: "%1 · %2".arg(pLabel).arg(String(t.display_name || "")),
                        subtitle: "%1  ·  %2  ·  %3".arg(String(p.device || "")).arg(String(p.size_str || "")).arg(fsLabel),
                        size_str: String(p.size_str || ""),
                        is_encrypted: p.is_encrypted === true,
                        mounted_count: mounts.length,
                        mounted_summary: mounts.length > 0 ? [p.label ? (p.label + " (" + p.device + ")") : String(p.device)] : []
                    });
                }
                if (parts.length === 0) {
                    out.push({
                        device: String(t.device || ""),
                        cleartext_device: "",
                        disk_device: String(t.device || ""),
                        title: String(t.display_name || t.device || ""),
                        subtitle: "%1  ·  %2  ·  %3".arg(String(t.device || "")).arg(String(t.size_str || "")).arg(t.fs_type ? String(t.fs_type).toUpperCase() : qsTr("Unformatted")),
                        size_str: String(t.size_str || ""),
                        is_encrypted: false,
                        mounted_count: t.mounted_summary ? t.mounted_summary.length : 0,
                        mounted_summary: t.mounted_summary || []
                    });
                }
            }
        }
        return out;
    }
    readonly property var selectedTargetItem: {
        for (var i = 0; i < dialog.targetItems.length; ++i) {
            if (String(dialog.targetItems[i].device || "") === dialog.selectedDevice)
                return dialog.targetItems[i];
        }
        return null;
    }
    readonly property bool isFormatting: dialog.formatState.active === true
    readonly property bool inProgressView: dialog.isFormatting || String(dialog.formatState.phase || "idle") !== "idle"
    readonly property bool fsAvailable: !dialog.selectedFs || dialog.selectedFs.available !== false
    readonly property bool canProceed: dialog.selectedTargetItem !== null && dialog.fsAvailable && dialog.labelError.length === 0 && setupView.encryptionValid

    signal openMountPointRequested(string mountPoint)

    title: qsTr("Format Drive")
    dialogWidth: 530
    closePolicy: dialog.isFormatting ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnEscape

    onTargetsChanged: dialog.reconcileTargetSelection()
    onScopeChanged: dialog.reconcileTargetSelection()
    onClosed: dialog.clearSecrets()

    function clearSecrets(): void {
        dialog.passphrase = "";
        dialog.confirmPassphrase = "";
        setupView.clearSecrets();
    }

    function openFor(preferredDevice: string, preferredDisk: string): void {
        dialog.confirming = false;
        dialog.clearSecrets();
        dialog.preferredDevice = preferredDevice || "";
        dialog.preferredDisk = preferredDisk || "";
        dialog.scope = (dialog.preferredDevice.length > 0 && dialog.preferredDevice !== dialog.preferredDisk) ? "partition" : "whole_disk";
        if (!dialog.isFormatting)
            dialog.coreBackend.reset_disk_format_state();
        dialog.coreBackend.refresh_format_targets();
        dialog.revalidateLabel(setupView.labelText);
        dialog.reconcileTargetSelection();
        dialog.open();
    }

    function revalidateLabel(text: string): void {
        try {
            var res = JSON.parse(dialog.coreBackend.validate_format_label(dialog.fsType, text || ""));
            dialog.labelError = res.valid ? "" : String(res.error || "");
        } catch (e) {
            dialog.labelError = "";
        }
    }

    function reconcileTargetSelection(): void {
        var pref = dialog.scope === "whole_disk" ? (dialog.preferredDisk || dialog.preferredDevice) : (dialog.preferredDevice || dialog.preferredDisk);
        if (pref.length > 0) {
            for (var i = 0; i < dialog.targetItems.length; ++i) {
                var item = dialog.targetItems[i];
                if (String(item.device || "") === pref || String(item.cleartext_device || "") === pref) {
                    dialog.selectedDevice = String(item.device || "");
                    return;
                }
            }
        }
        if (dialog.selectedTargetItem !== null)
            return;
        dialog.selectedDevice = dialog.targetItems.length === 1 ? String(dialog.targetItems[0].device || "") : "";
    }

    SetupView {
        id: setupView
        visible: !dialog.inProgressView && !dialog.confirming
        Layout.fillWidth: true
        appTheme: dialog.appTheme
        scope: dialog.scope
        targetItems: dialog.targetItems
        selectedDevice: dialog.selectedDevice
        partitionTable: dialog.partitionTable
        filesystemOptions: dialog.filesystemOptions
        selectedFs: dialog.selectedFs
        fsType: dialog.fsType
        labelError: dialog.labelError
        eraseZero: dialog.eraseZero
        encryptLuks2: dialog.encryptLuks2
        passphrase: dialog.passphrase
        confirmPassphrase: dialog.confirmPassphrase
        remountAfter: dialog.remountAfter
        canProceed: dialog.canProceed
        onScopeSelected: function (s) {
            dialog.scope = s;
        }
        onRefreshRequested: dialog.coreBackend.refresh_format_targets()
        onTargetSelected: function (dev) {
            dialog.selectedDevice = dev;
        }
        onTableSelected: function (tbl) {
            dialog.partitionTable = tbl;
        }
        onFsSelected: function (fsId) {
            dialog.fsType = fsId;
            if (!dialog.selectedFs || !dialog.selectedFs.supports_encryption) {
                dialog.encryptLuks2 = false;
                dialog.clearSecrets();
            }
            dialog.revalidateLabel(setupView.labelText);
        }
        onLabelEdited: function (text) {
            dialog.revalidateLabel(text);
        }
        onEraseToggled: function (c) {
            dialog.eraseZero = c;
        }
        onEncryptToggled: function (c) {
            dialog.encryptLuks2 = c;
            if (!c)
                dialog.clearSecrets();
        }
        onPassphraseEdited: function (v) {
            dialog.passphrase = v;
        }
        onConfirmPassphraseEdited: function (v) {
            dialog.confirmPassphrase = v;
        }
        onRemountToggled: function (c) {
            dialog.remountAfter = c;
        }
        onCancelRequested: dialog.close()
        onFormatRequested: {
            dialog.confirming = true;
            confirmView.focusDefault();
        }
    }

    ConfirmView {
        id: confirmView
        visible: !dialog.inProgressView && dialog.confirming
        Layout.fillWidth: true
        appTheme: dialog.appTheme
        scope: dialog.scope
        targetItem: dialog.selectedTargetItem
        partitionTable: dialog.partitionTable
        selectedFs: dialog.selectedFs
        labelText: setupView.labelText
        eraseZero: dialog.eraseZero
        encryptLuks2: dialog.encryptLuks2
        remountAfter: dialog.remountAfter
        onBackRequested: dialog.confirming = false
        onConfirmRequested: {
            var pass = dialog.encryptLuks2 ? dialog.passphrase : "";
            dialog.confirming = false;
            dialog.clearSecrets();
            dialog.coreBackend.start_disk_format(dialog.scope, dialog.selectedDevice, dialog.partitionTable, dialog.fsType, setupView.labelText.trim(), dialog.eraseZero, dialog.encryptLuks2, pass, dialog.remountAfter);
        }
    }

    ProgressView {
        visible: dialog.inProgressView
        Layout.fillWidth: true
        appTheme: dialog.appTheme
        formatState: dialog.formatState
        onCancelRequested: dialog.coreBackend.cancel_disk_format()
        onHideRequested: dialog.close()
        onResetRequested: dialog.coreBackend.reset_disk_format_state()
        onOpenMountRequested: function (mp) {
            dialog.openMountPointRequested(mp);
            dialog.coreBackend.reset_disk_format_state();
            dialog.close();
        }
        onDoneRequested: {
            dialog.coreBackend.reset_disk_format_state();
            dialog.close();
        }
    }
}
