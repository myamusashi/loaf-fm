import QtQuick
import Loaf.Core

// Coordinates async drive mount, unlock, unmount, image mount, and auto-navigation on completion.
Item {
    id: drives

    required property LoafCore coreBackend
    required property string activeView

    property string pendingMountDevice: ""
    property string pendingMountImagePath: ""
    property bool pendingMountInNewTab: false
    property string pendingMountView: ""

    signal navigatePathRequested(string path, bool inNewTab)
    signal toastRequested(string kind, string message)

    visible: false

    function cancelDriveOpen(): void {
        pendingMountDevice = "";
        pendingMountImagePath = "";
        pendingMountInNewTab = false;
        pendingMountView = "";
    }

    function openDrive(d: var, inNewTab: bool): void {
        if (!d || !d.device)
            return;
        if (d.provider === "adb") {
            cancelDriveOpen();
            if (d.is_locked) {
                toastRequested("info", qsTr("Unlock your Android device and tap “Allow USB debugging”, then try again."));
                coreBackend.load_drives();
                return;
            }
            navigatePathRequested(d.device, !!inNewTab);
            return;
        }
        if (d.provider === "mtp") {
            cancelDriveOpen();
            navigatePathRequested(d.device, !!inNewTab);
            return;
        }
        if (d.is_mounted && d.mount_point) {
            cancelDriveOpen();
            navigatePathRequested(d.mount_point, !!inNewTab);
            return;
        }
        if (coreBackend.busy || pendingMountDevice.length > 0)
            return;

        pendingMountDevice = d.device || "";
        pendingMountInNewTab = !!inNewTab;
        pendingMountView = activeView;
        mountDrive(d);
    }

    function mountDrive(d: var): void {
        if (!d)
            return;
        if (d.provider === "mtp" || d.provider === "adb") {
            openDrive(d, false);
            return;
        }
        if (coreBackend.busy)
            return;
        if (d.is_locked)
            coreBackend.unlock_drive(d.device, "", false);
        else
            coreBackend.mount_drive(d.device);
    }

    function unmountDrive(d: var): void {
        if (!d || coreBackend.busy)
            return;
        coreBackend.unmount_drive(d.device);
    }

    function mountImage(path: string): void {
        if (!path || path.length === 0)
            return;
        if (coreBackend.busy || pendingMountImagePath.length > 0)
            return;
        pendingMountDevice = "";
        pendingMountImagePath = path;
        pendingMountInNewTab = false;
        pendingMountView = activeView;
        coreBackend.mount_image(path);
    }

    function handleActiveViewChanged(nextView: string): void {
        if ((pendingMountDevice.length > 0 || pendingMountImagePath.length > 0) && nextView !== pendingMountView)
            cancelDriveOpen();
    }

    function handleDrivesJsonChanged(): void {
        if (pendingMountDevice.length === 0)
            return;
        var list = JSON.parse(coreBackend.drives_json || "[]");
        var present = list.some(function (d) {
            return d.device === pendingMountDevice || d.crypt_device === pendingMountDevice;
        });
        if (!present)
            cancelDriveOpen();
    }

    function handleDriveOperationFinished(ok: bool, r: var, isRetryingUnlock: bool): void {
        if (!r)
            return;
        if (r.action === "mount_image" && pendingMountImagePath.length > 0 && r.device === pendingMountImagePath) {
            var imgNewTab = pendingMountInNewTab;
            cancelDriveOpen();
            if (ok && r.mount_point)
                navigatePathRequested(r.mount_point, imgNewTab);
            return;
        }
        if ((r.action === "mount" || r.action === "unlock") && pendingMountDevice.length > 0 && r.device === pendingMountDevice) {
            if (!isRetryingUnlock) {
                var inNewTab = pendingMountInNewTab;
                cancelDriveOpen();
                if (ok && r.mount_point)
                    navigatePathRequested(r.mount_point, inNewTab);
            }
        }
    }
}
