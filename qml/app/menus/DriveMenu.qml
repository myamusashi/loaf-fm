import QtQuick
import Loaf.Core
import Loaf.Theme

// Shared context-menu item builder for storage/MTP/ADB/loop drives (used by sidebar and This PC).
QtObject {
    id: driveMenu

    required property Theme appTheme
    required property LoafCore coreBackend

    signal openDriveRequested(var drive, bool newTab)
    signal propertiesRequested(var paths, bool initialAnalysis)
    signal openUsbFlashRequested(string imagePath, string targetDisk)
    signal openDiskFormatRequested(string preferredDevice, string preferredDisk)
    signal openDriveRenameRequested(var drive)

    function buildModel(d: var): var {
        if (!d)
            return [];
        var mounted = !!(d.is_mounted && d.mount_point && d.mount_point.length > 0);
        var external = d.is_external === true;
        var isMtp = d.provider === "mtp";
        var isAdb = d.provider === "adb";
        var isGvfsMtp = d.provider === "gvfs-mtp";
        var isLoop = d.provider === "loop";
        var isVirtual = isMtp || isAdb;
        var items = [];
        items.push({
            text: qsTr("Open"),
            icon: "folder-open",
            enabled: mounted || isVirtual,
            action: function () {
                driveMenu.openDriveRequested(d, false);
            }
        });
        if (!mounted) {
            items.push({
                text: isVirtual ? (isAdb && d.is_locked ? qsTr("Authorize USB Debugging") : qsTr("Browse")) : qsTr("Mount"),
                icon: isVirtual ? "plugs-connected" : "download",
                separatorBefore: true,
                action: function () {
                    if (isVirtual)
                        driveMenu.openDriveRequested(d, false);
                    else if (d.is_locked && d.crypt_device)
                        driveMenu.coreBackend.unlock_drive(d.crypt_device, "", false);
                    else if (d.is_locked && d.device)
                        driveMenu.coreBackend.unlock_drive(d.device, "", false);
                    else if (d.device)
                        driveMenu.coreBackend.mount_drive(d.device);
                }
            });
        }
        if (mounted && !isVirtual && !isGvfsMtp && d.mount_point && d.mount_point.indexOf("/") === 0 && driveMenu.coreBackend.is_disk_usage_supported(d.mount_point)) {
            items.push({
                text: qsTr("Analyze Disk Usage"),
                icon: "chart-donut",
                action: function () {
                    driveMenu.propertiesRequested([d.mount_point], true);
                }
            });
        }
        if (mounted && !isVirtual) {
            items.push({
                text: qsTr("Unmount"),
                icon: "eject",
                separatorBefore: true,
                action: function () {
                    if (d.device)
                        driveMenu.coreBackend.unmount_drive(d.device);
                }
            });
        }
        if (isLoop && d.disk) {
            items.push({
                text: qsTr("Detach Image"),
                icon: "eject",
                separatorBefore: !mounted,
                action: function () {
                    driveMenu.coreBackend.eject_drive(d.disk);
                }
            });
        } else if (external && d.disk && !isVirtual && !isGvfsMtp) {
            if (d.disk.indexOf("/dev/") === 0) {
                items.push({
                    text: qsTr("Flash Image to Drive…"),
                    icon: "usb",
                    separatorBefore: !mounted,
                    action: function () {
                        driveMenu.openUsbFlashRequested("", d.disk);
                    }
                });
                items.push({
                    text: qsTr("Format…"),
                    icon: "eraser",
                    action: function () {
                        driveMenu.openDiskFormatRequested(d.crypt_device || d.device || "", d.disk);
                    }
                });
            }
            items.push({
                text: qsTr("Eject (Safely Remove)"),
                icon: "eject",
                separatorBefore: !mounted && d.disk.indexOf("/dev/") !== 0,
                action: function () {
                    driveMenu.coreBackend.eject_drive(d.disk);
                }
            });
        }
        if (d.is_encrypted && d.crypt_device && !isVirtual && !isGvfsMtp && !isLoop) {
            items.push({
                text: qsTr("Lock Encrypted Drive"),
                icon: "lock",
                enabled: !mounted,
                action: function () {
                    driveMenu.coreBackend.lock_drive(d.crypt_device);
                }
            });
        }
        if (!isVirtual && !isGvfsMtp && !isLoop && d.device) {
            items.push({
                text: qsTr("Rename"),
                icon: "pencil-simple",
                separatorBefore: true,
                action: function () {
                    driveMenu.openDriveRenameRequested(d);
                }
            });
        }
        var driveId = d.device || d.name || "";
        if (driveId.length > 0) {
            var isHidden = driveMenu.appTheme.isDriveHiddenInSidebar(driveId);
            items.push({
                text: isHidden ? qsTr("Show in Sidebar") : qsTr("Hide from Sidebar"),
                icon: isHidden ? "eye" : "eye-slash",
                separatorBefore: true,
                action: function () {
                    driveMenu.appTheme.setDriveHiddenInSidebar(driveId, !isHidden);
                }
            });
        }
        return items;
    }
}
