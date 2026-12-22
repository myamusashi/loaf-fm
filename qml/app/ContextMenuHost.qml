pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.App.Menus as Menus
import Loaf.Components.Loaf as Loaf

// Hosts all popup context menus for main.qml behind LazyOverlayLoaders and delegates filtering/ordering to CContextMenuController.
Item {
    id: host

    required property Theme appTheme
    required property LoafCore coreBackend
    required property bool sidebarExpanded
    property var canLinkDropFn: null
    readonly property var rmbDropMenu: rmbDropMenuLoader.item
    readonly property alias contextMenuLoader: contextMenuLoader

    signal newTabRequested(string path)
    signal pasteIntoRequested(string destPath)
    signal toastRequested(string kind, string message)
    signal propertiesRequested(var paths, bool initialAnalysis)
    signal toggleSidebarRequested
    signal customizeSidebarRequested
    signal openNetworkEditorRequested(var entry)
    signal openSmbEditorRequested(var entry)
    signal removeNetworkDriveRequested(string profileId, string name)
    signal newCustomTabRequested
    signal openPcRenameRequested(string currentName)
    signal openDriveRenameRequested(var drive)
    signal openUsbFlashRequested(string imagePath, string targetDisk)
    signal openDiskFormatRequested(string preferredDevice, string preferredDisk)
    signal openPlaceEditRequested(var place)
    signal openDriveRequested(var drive, bool newTab)
    signal transferRequested(var paths, string dest, string mode)

    visible: false

    function filterAndOrderItems(items: var): var {
        var keys = [];
        for (var i = 0; i < items.length; ++i)
            keys.push((items[i] && items[i].itemKey) ? String(items[i].itemKey) : "");
        var indices = menuController.filterAndOrderIndices(keys, host.appTheme.contextMenuMode, host.appTheme.disabledMenuItems || {});
        var out = [];
        for (var j = 0; j < indices.length; ++j)
            out.push(items[indices[j]]);
        return out;
    }

    function openContextMenu(items: var, mx: real, my: real): void {
        contextMenuLoader.cancelUnload();
        contextMenuLoader.active = true;
        var m = contextMenuLoader.item;
        if (!m)
            return;
        m.model = items;
        m.openAt(mx, my);
    }

    function closeContextMenu(): void {
        if (contextMenuLoader.item)
            contextMenuLoader.item.close();
    }

    function openItemMenu(pane: var, row: int, mx: real, my: real, actions: var): void {
        var built = fileMenuBuilder.buildItemMenu(pane, row, actions);
        if (!built.items || built.items.length === 0)
            return;
        openContextMenu(built.applyFilter ? filterAndOrderItems(built.items) : built.items, mx, my);
    }

    function openEmptyMenu(pane: var, hasMtpClipboard: bool, mx: real, my: real, actions: var): void {
        var built = fileMenuBuilder.buildEmptyMenu(pane, hasMtpClipboard, actions);
        if (!built.items || built.items.length === 0)
            return;
        openContextMenu(built.applyFilter ? filterAndOrderItems(built.items) : built.items, mx, my);
    }

    function openCrumbMenu(path: string, x: real, y: real): void {
        if (path.indexOf("/") !== 0)
            return;
        crumbMenuLoader.openWith("showFor", [path, x, y]);
    }

    function openSidebarMenu(x: real, y: real): void {
        sidebarMenuLoader.openWith("showAt", [x, y]);
    }

    function openPlaceMenu(place: var, x: real, y: real): void {
        placeMenuLoader.openWith("showFor", [place, x, y]);
    }

    function openRmbDropMenu(px: real, py: real, paths: var, dest: string, supported: var): void {
        rmbDropMenuLoader.openWith("showAt", [px, py, paths, dest, supported]);
    }

    function openDriveMenu(d: var, x: real, y: real): void {
        var items = driveMenuBuilder.buildModel(d);
        if (items.length === 0)
            return;
        placeMenuLoader.cancelUnload();
        placeMenuLoader.active = true;
        if (placeMenuLoader.item) {
            placeMenuLoader.item.model = items;
            placeMenuLoader.item.openAt(x, y);
        }
    }

    ContextMenuController {
        id: menuController
    }

    Menus.DriveMenu {
        id: driveMenuBuilder
        appTheme: host.appTheme
        coreBackend: host.coreBackend
        onOpenDriveRequested: function (drive, newTab) {
            host.openDriveRequested(drive, newTab);
        }
        onPropertiesRequested: function (paths, initialAnalysis) {
            host.propertiesRequested(paths, initialAnalysis);
        }
        onOpenUsbFlashRequested: function (imagePath, targetDisk) {
            host.openUsbFlashRequested(imagePath, targetDisk);
        }
        onOpenDiskFormatRequested: function (preferredDevice, preferredDisk) {
            host.openDiskFormatRequested(preferredDevice, preferredDisk);
        }
        onOpenDriveRenameRequested: function (drive) {
            host.openDriveRenameRequested(drive);
        }
    }

    Menus.FileContextMenuBuilder {
        id: fileMenuBuilder
        appTheme: host.appTheme
        coreBackend: host.coreBackend
    }

    LazyOverlayLoader {
        id: contextMenuLoader
        unloadDelayMs: 5000
        sourceComponent: Component {
            Loaf.Menu {
                menuMinWidth: 230
                menuMaxWidth: 340
            }
        }
    }

    LazyOverlayLoader {
        id: crumbMenuLoader
        sourceComponent: Component {
            Menus.CrumbMenu {
                coreBackend: host.coreBackend
                onNewTabRequested: function (path) {
                    host.newTabRequested(path);
                }
                onPasteIntoRequested: function (destPath) {
                    host.pasteIntoRequested(destPath);
                }
                onToastRequested: function (kind, message) {
                    host.toastRequested(kind, message);
                }
                onPropertiesRequested: function (paths, initialAnalysis) {
                    host.propertiesRequested(paths, initialAnalysis);
                }
            }
        }
    }

    LazyOverlayLoader {
        id: sidebarMenuLoader
        sourceComponent: Component {
            Menus.SidebarMenu {
                appTheme: host.appTheme
                coreBackend: host.coreBackend
                sidebarExpanded: host.sidebarExpanded
                onToggleSidebarRequested: host.toggleSidebarRequested()
                onCustomizeSidebarRequested: host.customizeSidebarRequested()
                onOpenNetworkEditorRequested: function (entry) {
                    host.openNetworkEditorRequested(entry);
                }
                onNewCustomTabRequested: host.newCustomTabRequested()
            }
        }
    }

    LazyOverlayLoader {
        id: placeMenuLoader
        sourceComponent: Component {
            Menus.PlaceMenu {
                appTheme: host.appTheme
                coreBackend: host.coreBackend
                onNewTabRequested: function (path) {
                    host.newTabRequested(path);
                }
                onOpenNetworkEditorRequested: function (entry) {
                    host.openNetworkEditorRequested(entry);
                }
                onOpenSmbEditorRequested: function (entry) {
                    host.openSmbEditorRequested(entry);
                }
                onRemoveNetworkDriveRequested: function (profileId, name) {
                    host.removeNetworkDriveRequested(profileId, name);
                }
                onOpenPcRenameRequested: function (currentName) {
                    host.openPcRenameRequested(currentName);
                }
                onOpenPlaceEditRequested: function (place) {
                    host.openPlaceEditRequested(place);
                }
                onCustomizeSidebarRequested: host.customizeSidebarRequested()
            }
        }
    }

    LazyOverlayLoader {
        id: rmbDropMenuLoader
        sourceComponent: Component {
            Menus.RmbDropMenu {
                coreBackend: host.coreBackend
                canLinkDropFn: host.canLinkDropFn
                onTransferRequested: function (paths, dest, mode) {
                    host.transferRequested(paths, dest, mode);
                }
            }
        }
    }
}
