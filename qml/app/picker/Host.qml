import QtQuick
import Loaf.Core
import "." as Local

// Manages portal file-picker windows and local disk-image picker dialogs.
Item {
    id: pickerHost

    required property LoafCore coreBackend
    property var pickerWindows: ({})

    signal usbFlashImageSelected(string path)

    visible: false

    Component {
        id: pickerComponent
        Local.Window {}
    }

    function openPicker(handle: string, specJson: string): void {
        var win = pickerComponent.createObject(null, {
            request: JSON.parse(specJson)
        });
        if (!win)
            return;
        pickerWindows[handle] = win;
        win.finished.connect(pickerHost.pickerFinished);
    }

    function pickerFinished(handle: string): void {
        delete pickerWindows[handle];
    }

    function closePicker(handle: string): void {
        var win = pickerWindows[handle];
        if (!win)
            return;
        delete pickerWindows[handle];
        win.dismiss();
    }

    function browseUsbFlashImage(startPath: string): void {
        var startDir = "";
        if (startPath && startPath.length > 0) {
            var slash = startPath.lastIndexOf("/");
            if (slash > 0)
                startDir = startPath.substring(0, slash);
        }
        if (startDir.length === 0)
            startDir = coreBackend.user_dir("DOWNLOAD") || coreBackend.user_dir("HOME") || "";
        var win = pickerComponent.createObject(null, {
            request: {
                local: true,
                handle: "local-usb-flash-picker",
                kind: "open",
                title: qsTr("Select Disk Image"),
                accept_label: qsTr("Select"),
                multiple: false,
                directory: false,
                modal: true,
                current_folder: startDir,
                filters: [
                    {
                        name: qsTr("Disk images"),
                        patterns: [[0, "*.iso"], [0, "*.img"], [0, "*.raw"], [0, "*.wic"], [0, "*.hddimg"], [0, "*.bin"], [0, "*.iso.gz"], [0, "*.iso.xz"], [0, "*.iso.zst"], [0, "*.iso.bz2"], [0, "*.img.gz"], [0, "*.img.xz"], [0, "*.img.zst"], [0, "*.img.bz2"], [0, "*.raw.gz"], [0, "*.raw.xz"], [0, "*.raw.zst"], [0, "*.raw.bz2"], [0, "*.wic.gz"], [0, "*.wic.xz"], [0, "*.wic.zst"], [0, "*.wic.bz2"]]
                    }
                ],
                current_filter: {
                    name: qsTr("Disk images")
                }
            }
        });
        if (!win)
            return;
        win.localCompleted.connect(function (code, uris) {
            if (code === 0 && uris && uris.length > 0) {
                var paths = NativeBridge.urlsToPaths(uris);
                if (paths.length > 0)
                    pickerHost.usbFlashImageSelected(paths[0]);
            }
        });
    }
}
