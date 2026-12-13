pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Removable USB image flasher dialog: setup, explicit wipe confirmation, and live progress.
Loaf.Dialog {
    id: dialog

    required property Theme appTheme
    required property LoafCore coreBackend

    property string selectedDevice: ""
    property string preferredDevice: ""
    property bool verifyAfter: true
    property bool ejectAfter: false
    property bool confirming: false

    readonly property var targets: {
        try {
            return JSON.parse(dialog.coreBackend.flash_targets_json || "[]");
        } catch (e) {
            return [];
        }
    }
    readonly property var imageInfo: {
        try {
            return JSON.parse(dialog.coreBackend.flash_image_json || "{}");
        } catch (e) {
            return ({});
        }
    }
    readonly property var flashState: {
        try {
            return JSON.parse(dialog.coreBackend.flash_state_json || "{}");
        } catch (e) {
            return ({});
        }
    }
    readonly property bool isFlashing: dialog.flashState.active === true
    readonly property bool inProgressView: dialog.isFlashing || String(dialog.flashState.phase || "idle") !== "idle"
    readonly property var selectedTarget: {
        for (var i = 0; i < dialog.targets.length; ++i) {
            if (String(dialog.targets[i].device || "") === dialog.selectedDevice)
                return dialog.targets[i];
        }
        return null;
    }
    readonly property bool imageTooLarge: !!(dialog.imageInfo.valid && dialog.imageInfo.has_uncompressed_size && dialog.selectedTarget && Number(dialog.imageInfo.uncompressed_size) > Number(dialog.selectedTarget.size_bytes))
    readonly property bool canProceed: dialog.imageInfo.valid === true && dialog.selectedTarget !== null && !dialog.imageTooLarge

    signal browseImageRequested(string startPath)

    title: qsTr("Flash Image to USB")
    dialogWidth: 520
    closePolicy: dialog.isFlashing ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnEscape

    onTargetsChanged: dialog.reconcileTargetSelection()

    function openFor(imagePath: string, targetDisk: string): void {
        dialog.confirming = false;
        dialog.preferredDevice = targetDisk || "";
        if (!dialog.isFlashing)
            dialog.coreBackend.reset_usb_flash_state();
        if (imagePath && imagePath.length > 0)
            dialog.setImagePath(imagePath);
        else if (setupView.imagePathText.trim().length > 0)
            dialog.coreBackend.probe_flash_image(setupView.imagePathText.trim());
        dialog.coreBackend.refresh_flash_targets();
        dialog.reconcileTargetSelection();
        dialog.open();
    }

    function setImagePath(path: string): void {
        if (!path || path.length === 0)
            return;
        setupView.imagePathText = path;
        dialog.confirming = false;
        dialog.coreBackend.probe_flash_image(path);
    }

    function reconcileTargetSelection(): void {
        if (dialog.preferredDevice.length > 0) {
            for (var i = 0; i < dialog.targets.length; ++i) {
                if (String(dialog.targets[i].device || "") === dialog.preferredDevice) {
                    dialog.selectedDevice = dialog.preferredDevice;
                    dialog.preferredDevice = "";
                    return;
                }
            }
        }
        if (dialog.selectedTarget !== null)
            return;
        dialog.selectedDevice = dialog.targets.length === 1 ? String(dialog.targets[0].device || "") : "";
    }

    SetupView {
        id: setupView
        visible: !dialog.inProgressView && !dialog.confirming
        Layout.fillWidth: true
        appTheme: dialog.appTheme
        coreBackend: dialog.coreBackend
        targets: dialog.targets
        imageInfo: dialog.imageInfo
        selectedDevice: dialog.selectedDevice
        selectedTarget: dialog.selectedTarget
        verifyAfter: dialog.verifyAfter
        ejectAfter: dialog.ejectAfter
        imageTooLarge: dialog.imageTooLarge
        canProceed: dialog.canProceed
        onImagePathEdited: function (path) {
            dialog.coreBackend.probe_flash_image(path);
        }
        onImageDropped: function (path) {
            dialog.setImagePath(path);
        }
        onBrowseRequested: function (startPath) {
            dialog.browseImageRequested(startPath);
        }
        onRefreshRequested: dialog.coreBackend.refresh_flash_targets()
        onTargetSelected: function (dev) {
            dialog.selectedDevice = dev;
        }
        onVerifyToggled: function (c) {
            dialog.verifyAfter = c;
        }
        onEjectToggled: function (c) {
            dialog.ejectAfter = c;
        }
        onCancelRequested: dialog.close()
        onFlashRequested: {
            dialog.confirming = true;
            confirmView.focusDefault();
        }
    }

    ConfirmView {
        id: confirmView
        visible: !dialog.inProgressView && dialog.confirming
        Layout.fillWidth: true
        appTheme: dialog.appTheme
        imageInfo: dialog.imageInfo
        target: dialog.selectedTarget
        verifyEnabled: dialog.verifyAfter
        ejectAfter: dialog.ejectAfter
        onBackRequested: dialog.confirming = false
        onConfirmRequested: {
            dialog.confirming = false;
            dialog.coreBackend.start_usb_flash(setupView.imagePathText.trim(), dialog.selectedDevice, dialog.verifyAfter, dialog.ejectAfter);
        }
    }

    ProgressView {
        visible: dialog.inProgressView
        Layout.fillWidth: true
        appTheme: dialog.appTheme
        coreBackend: dialog.coreBackend
        flashState: dialog.flashState
        onCancelRequested: dialog.coreBackend.cancel_usb_flash()
        onHideRequested: dialog.close()
        onResetRequested: dialog.coreBackend.reset_usb_flash_state()
        onDoneRequested: {
            dialog.coreBackend.reset_usb_flash_state();
            dialog.close();
        }
    }
}
