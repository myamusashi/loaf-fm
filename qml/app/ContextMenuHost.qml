pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components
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
        if (!d)
            return;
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
                host.openDriveRequested(d, false);
            }
        });
        if (!mounted) {
            items.push({
                text: isVirtual ? (isAdb && d.is_locked ? qsTr("Authorize USB Debugging") : qsTr("Browse")) : qsTr("Mount"),
                icon: isVirtual ? "plugs-connected" : "download",
                separatorBefore: true,
                action: function () {
                    if (isVirtual)
                        host.openDriveRequested(d, false);
                    else if (d.is_locked && d.crypt_device)
                        host.coreBackend.unlock_drive(d.crypt_device, "", false);
                    else if (d.device)
                        host.coreBackend.mount_drive(d.device);
                }
            });
        }
        if (mounted && !isVirtual && !isGvfsMtp && d.mount_point && d.mount_point.indexOf("/") === 0 && host.coreBackend.is_disk_usage_supported(d.mount_point)) {
            items.push({
                text: qsTr("Analyze Disk Usage"),
                icon: "chart-donut",
                action: function () {
                    host.propertiesRequested([d.mount_point], true);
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
                        host.coreBackend.unmount_drive(d.device);
                }
            });
        }
        if (isLoop && d.disk) {
            items.push({
                text: qsTr("Detach Image"),
                icon: "eject",
                separatorBefore: !mounted,
                action: function () {
                    host.coreBackend.eject_drive(d.disk);
                }
            });
        } else if (external && d.disk && !isVirtual && !isGvfsMtp) {
            if (d.disk.indexOf("/dev/") === 0) {
                items.push({
                    text: qsTr("Flash Image to Drive…"),
                    icon: "usb",
                    separatorBefore: !mounted,
                    action: function () {
                        host.openUsbFlashRequested("", d.disk);
                    }
                });
                items.push({
                    text: qsTr("Format…"),
                    icon: "eraser",
                    action: function () {
                        host.openDiskFormatRequested(d.crypt_device || d.device || "", d.disk);
                    }
                });
            }
            items.push({
                text: qsTr("Eject (Safely Remove)"),
                icon: "eject",
                separatorBefore: !mounted && d.disk.indexOf("/dev/") !== 0,
                action: function () {
                    host.coreBackend.eject_drive(d.disk);
                }
            });
        }
        if (d.is_encrypted && d.crypt_device && !isVirtual && !isGvfsMtp && !isLoop) {
            items.push({
                text: qsTr("Lock Encrypted Drive"),
                icon: "lock",
                enabled: !mounted,
                action: function () {
                    host.coreBackend.lock_drive(d.crypt_device);
                }
            });
        }
        if (!isVirtual && !isGvfsMtp && !isLoop && d.device) {
            items.push({
                text: qsTr("Rename"),
                icon: "pencil-simple",
                separatorBefore: true,
                action: function () {
                    host.openDriveRenameRequested(d);
                }
            });
        }
        var driveId = d.device || d.name || "";
        if (driveId.length > 0) {
            var isHidden = host.appTheme.isDriveHiddenInSidebar(driveId);
            items.push({
                text: isHidden ? qsTr("Show in Sidebar") : qsTr("Hide from Sidebar"),
                icon: isHidden ? "eye" : "eye-slash",
                separatorBefore: true,
                action: function () {
                    host.appTheme.setDriveHiddenInSidebar(driveId, !isHidden);
                }
            });
        }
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
            Loaf.Menu {
                menuMinWidth: 200
                function showFor(path: string, x: real, y: real): void {
                    if (path.indexOf("/") !== 0)
                        return;
                    model = [
                        {
                            text: qsTr("Open in New Tab"),
                            icon: "tabs",
                            action: function () {
                                host.newTabRequested(path);
                            }
                        },
                        {
                            text: qsTr("Paste Into Folder"),
                            icon: "clipboard",
                            enabled: NativeBridge.clipboardHasFiles(),
                            action: function () {
                                host.pasteIntoRequested(path);
                            }
                        },
                        {
                            text: qsTr("Copy Path"),
                            icon: "copy-simple",
                            action: function () {
                                NativeBridge.setClipboardText(path);
                                host.toastRequested("info", qsTr("Path copied"));
                            }
                        },
                        {
                            text: qsTr("Add to Sidebar"),
                            icon: "push-pin",
                            action: function () {
                                host.coreBackend.add_bookmark(path);
                            }
                        },
                        {
                            text: qsTr("Properties"),
                            icon: "info",
                            separatorBefore: true,
                            action: function () {
                                host.propertiesRequested([path], false);
                            }
                        }
                    ];
                    openAt(x, y);
                }
            }
        }
    }

    LazyOverlayLoader {
        id: sidebarMenuLoader
        sourceComponent: Component {
            Loaf.Menu {
                menuMinWidth: 210
                function showAt(px: real, py: real): void {
                    model = [
                        {
                            text: host.sidebarExpanded ? qsTr("Collapse Sidebar") : qsTr("Expand Sidebar"),
                            icon: host.sidebarExpanded ? "sidebar-simple" : "sidebar",
                            action: function () {
                                host.toggleSidebarRequested();
                            }
                        },
                        {
                            text: qsTr("Customize Sidebar…"),
                            icon: "sliders-horizontal",
                            separatorBefore: true,
                            action: function () {
                                host.customizeSidebarRequested();
                            }
                        },
                        {
                            text: qsTr("Add Network Share…"),
                            icon: "network",
                            action: function () {
                                host.openNetworkEditorRequested({});
                            }
                        },
                        {
                            text: qsTr("Scan for Network Shares"),
                            icon: "arrows-clockwise",
                            enabled: host.appTheme.smbAutoDiscovery,
                            action: function () {
                                host.coreBackend.refresh_smb_discovery();
                            }
                        },
                        {
                            text: qsTr("New Custom Tab…"),
                            icon: "plus",
                            separatorBefore: true,
                            action: function () {
                                host.newCustomTabRequested();
                            }
                        },
                        {
                            text: qsTr("Expand All Sections"),
                            icon: "arrows-out-line-vertical",
                            action: function () {
                                host.appTheme.sidebarCollapsedSections = {};
                            }
                        }
                    ];
                    openAt(px, py);
                }
            }
        }
    }

    LazyOverlayLoader {
        id: placeMenuLoader
        sourceComponent: Component {
            Loaf.Menu {
                menuMinWidth: 220
                function showFor(place: var, x: real, y: real): void {
                    var all = JSON.parse(host.coreBackend.all_places_json() || "[]");
                    var idx = all.findIndex(function (p) {
                        return p.id === place.id;
                    });
                    var m = [];
                    if (place.kind === "network" || place.kind === "smb") {
                        if (place.path && place.connected)
                            m.push({
                                text: qsTr("Open in New Tab"),
                                icon: "tabs",
                                action: function () {
                                    host.newTabRequested(place.path);
                                }
                            });
                        if (!place.connected)
                            m.push({
                                text: qsTr("Connect"),
                                icon: "plug",
                                action: function () {
                                    host.coreBackend.connect_network(place.profile_id, "", false);
                                }
                            });
                        if (place.connected)
                            m.push({
                                text: qsTr("Disconnect"),
                                icon: "plug-slash",
                                action: function () {
                                    host.coreBackend.disconnect_network(place.profile_id);
                                }
                            });
                        m.push({
                            text: qsTr("Edit Drive…"),
                            icon: "pencil-simple",
                            separatorBefore: true,
                            action: function () {
                                host.openNetworkEditorRequested(place);
                            }
                        });
                        m.push({
                            text: qsTr("Remove Drive"),
                            icon: "x",
                            danger: true,
                            action: function () {
                                host.removeNetworkDriveRequested(place.profile_id, place.name);
                            }
                        });
                        m.push({
                            text: qsTr("Move Up"),
                            icon: "arrow-up",
                            separatorBefore: true,
                            enabled: idx > 0,
                            action: function () {
                                host.coreBackend.move_place(place.id, idx - 1);
                            }
                        });
                        m.push({
                            text: qsTr("Move Down"),
                            icon: "arrow-down",
                            enabled: idx >= 0 && idx < all.length - 1,
                            action: function () {
                                host.coreBackend.move_place(place.id, idx + 1);
                            }
                        });
                        m.push({
                            text: qsTr("Add Network Share…"),
                            icon: "plus",
                            separatorBefore: true,
                            action: function () {
                                host.openNetworkEditorRequested({});
                            }
                        });
                        model = m;
                        openAt(x, y);
                        return;
                    }
                    if (place.kind === "smb-discovery") {
                        var shares = place.shares || [];
                        var connectTo = function (server, share) {
                            return function () {
                                host.coreBackend.add_smb_discovered(server, share);
                            };
                        };
                        for (var si = 0; si < shares.length; ++si) {
                            m.push({
                                text: qsTr("Connect to %1").arg(shares[si]),
                                icon: "plug",
                                separatorBefore: si === 0,
                                action: connectTo(place.server, shares[si])
                            });
                        }
                        m.push({
                            text: qsTr("Add Share…"),
                            icon: "plus",
                            separatorBefore: shares.length === 0,
                            action: function () {
                                host.openSmbEditorRequested({
                                    server: place.server,
                                    name: place.name,
                                    share: ""
                                });
                            }
                        });
                        m.push({
                            text: qsTr("Scan Again"),
                            icon: "arrows-clockwise",
                            action: function () {
                                host.coreBackend.refresh_smb_discovery();
                            }
                        });
                        m.push({
                            text: qsTr("Hide Server"),
                            icon: "eye-slash",
                            danger: true,
                            separatorBefore: true,
                            action: function () {
                                host.coreBackend.ignore_smb_server(place.server);
                            }
                        });
                        model = m;
                        openAt(x, y);
                        return;
                    }
                    if (place.path && place.path.indexOf("/") === 0)
                        m.push({
                            text: qsTr("Open in New Tab"),
                            icon: "tabs",
                            action: function () {
                                host.newTabRequested(place.path);
                            }
                        });
                    if (place.kind === "pc")
                        m.push({
                            text: qsTr("Rename This PC…"),
                            icon: "pencil-simple",
                            action: function () {
                                host.openPcRenameRequested(host.coreBackend.pc_name || host.coreBackend.hostname || qsTr("This PC"));
                            }
                        });
                    if (place.kind === "trash")
                        m.push({
                            text: qsTr("Empty Trash"),
                            icon: "trash",
                            danger: true,
                            enabled: !host.coreBackend.trash_empty,
                            action: function () {
                                host.coreBackend.empty_trash();
                            }
                        });
                    if (place.kind === "place" || place.kind === "bookmark")
                        m.push({
                            text: qsTr("Rename / Change Folder…"),
                            icon: "pencil-simple",
                            action: function () {
                                host.openPlaceEditRequested(place);
                            }
                        });
                    m.push({
                        text: qsTr("Move Up"),
                        icon: "arrow-up",
                        separatorBefore: true,
                        enabled: idx > 0,
                        action: function () {
                            host.coreBackend.move_place(place.id, idx - 1);
                        }
                    });
                    m.push({
                        text: qsTr("Move Down"),
                        icon: "arrow-down",
                        enabled: idx >= 0 && idx < all.length - 1,
                        action: function () {
                            host.coreBackend.move_place(place.id, idx + 1);
                        }
                    });
                    if (place.kind === "custom_place") {
                        m.push({
                            text: qsTr("Remove from Tab"),
                            icon: "trash",
                            danger: true,
                            separatorBefore: true,
                            action: function () {
                                host.appTheme.removeCustomTabItem(place.customTabId, place.customItemId);
                            }
                        });
                    } else if (place.kind === "bookmark") {
                        m.push({
                            text: qsTr("Remove from Sidebar"),
                            icon: "x",
                            danger: true,
                            separatorBefore: true,
                            action: function () {
                                host.coreBackend.remove_bookmark(place.path);
                            }
                        });
                    } else {
                        m.push({
                            text: qsTr("Hide from Sidebar"),
                            icon: "eye-slash",
                            separatorBefore: true,
                            action: function () {
                                host.coreBackend.set_place_hidden(place.id, true);
                            }
                        });
                    }
                    m.push({
                        text: qsTr("Customize Sidebar…"),
                        icon: "sliders-horizontal",
                        action: function () {
                            host.customizeSidebarRequested();
                        }
                    });
                    model = m;
                    openAt(x, y);
                }
            }
        }
    }

    LazyOverlayLoader {
        id: rmbDropMenuLoader
        sourceComponent: Component {
            Loaf.Menu {
                id: rmbDropMenu
                property var dropPaths: []
                property string dropDest: ""
                property int dropSupported: Qt.CopyAction | Qt.MoveAction | Qt.LinkAction

                menuMinWidth: 200

                function showAt(px: real, py: real, paths: var, dest: string, supported: var): void {
                    dropPaths = paths.slice ? paths.slice() : paths;
                    dropDest = dest;
                    dropSupported = (supported !== undefined) ? supported : (Qt.CopyAction | Qt.MoveAction | Qt.LinkAction);
                    if (dest === "trash") {
                        model = [
                            {
                                text: qsTr("Move to Trash"),
                                icon: "trash",
                                danger: true,
                                action: function () {
                                    host.coreBackend.trash_items(JSON.stringify(rmbDropMenu.dropPaths));
                                }
                            },
                            {
                                text: qsTr("Cancel"),
                                icon: "x",
                                separatorBefore: true,
                                action: function () {}
                            }
                        ];
                    } else {
                        var canLink = typeof host.canLinkDropFn === "function" ? host.canLinkDropFn(rmbDropMenu.dropPaths, dest) : false;
                        var items = [];
                        if (dropSupported & Qt.CopyAction) {
                            items.push({
                                text: qsTr("Copy Here"),
                                icon: "copy",
                                action: function () {
                                    host.transferRequested(rmbDropMenu.dropPaths, rmbDropMenu.dropDest, "copy");
                                }
                            });
                        }
                        if (dropSupported & Qt.MoveAction) {
                            items.push({
                                text: qsTr("Move Here"),
                                icon: "arrows-out-cardinal",
                                action: function () {
                                    host.transferRequested(rmbDropMenu.dropPaths, rmbDropMenu.dropDest, "move");
                                }
                            });
                        }
                        if (canLink) {
                            items.push({
                                text: qsTr("Link Here"),
                                icon: "link",
                                action: function () {
                                    host.coreBackend.transfer(JSON.stringify(rmbDropMenu.dropPaths), rmbDropMenu.dropDest, "link", "rename");
                                }
                            });
                        }
                        items.push({
                            text: qsTr("Cancel"),
                            icon: "x",
                            danger: true,
                            separatorBefore: true,
                            action: function () {}
                        });
                        model = items;
                    }
                    openAt(px, py);
                }
            }
        }
    }
}
