import QtQuick
import Loaf.Core
import Loaf.Components.Loaf as Loaf

Loaf.Menu {
    id: crumbMenu

    required property LoafCore coreBackend

    signal newTabRequested(string path)
    signal pasteIntoRequested(string destPath)
    signal toastRequested(string kind, string message)
    signal propertiesRequested(var paths, bool initialAnalysis)

    menuMinWidth: 200

    function showFor(path: string, x: real, y: real): void {
        if (path.indexOf("/") !== 0)
            return;
        model = [
            {
                text: qsTr("Open in New Tab"),
                icon: "tabs",
                action: function () {
                    crumbMenu.newTabRequested(path);
                }
            },
            {
                text: qsTr("Paste Into Folder"),
                icon: "clipboard",
                enabled: NativeBridge.clipboardHasFiles(),
                action: function () {
                    crumbMenu.pasteIntoRequested(path);
                }
            },
            {
                text: qsTr("Copy Path"),
                icon: "copy-simple",
                action: function () {
                    NativeBridge.setClipboardText(path);
                    crumbMenu.toastRequested("info", qsTr("Path copied"));
                }
            },
            {
                text: qsTr("Add to Sidebar"),
                icon: "push-pin",
                action: function () {
                    crumbMenu.coreBackend.add_bookmark(path);
                }
            },
            {
                text: qsTr("Properties"),
                icon: "info",
                separatorBefore: true,
                action: function () {
                    crumbMenu.propertiesRequested([path], false);
                }
            }
        ];
        openAt(x, y);
    }
}
