import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

Loaf.Menu {
    id: placeMenu

    required property Theme appTheme
    required property LoafCore coreBackend

    signal newTabRequested(string path)
    signal openNetworkEditorRequested(var entry)
    signal openSmbEditorRequested(var entry)
    signal removeNetworkDriveRequested(string profileId, string name)
    signal openPcRenameRequested(string currentName)
    signal openPlaceEditRequested(var place)
    signal customizeSidebarRequested

    menuMinWidth: 220

    function showFor(place: var, x: real, y: real): void {
        var all = JSON.parse(placeMenu.coreBackend.all_places_json() || "[]");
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
                        placeMenu.newTabRequested(place.path);
                    }
                });
            if (!place.connected)
                m.push({
                    text: qsTr("Connect"),
                    icon: "plug",
                    action: function () {
                        placeMenu.coreBackend.connect_network(place.profile_id, "", false);
                    }
                });
            if (place.connected)
                m.push({
                    text: qsTr("Disconnect"),
                    icon: "plug-slash",
                    action: function () {
                        placeMenu.coreBackend.disconnect_network(place.profile_id);
                    }
                });
            m.push({
                text: qsTr("Edit Drive…"),
                icon: "pencil-simple",
                separatorBefore: true,
                action: function () {
                    placeMenu.openNetworkEditorRequested(place);
                }
            });
            m.push({
                text: qsTr("Remove Drive"),
                icon: "x",
                danger: true,
                action: function () {
                    placeMenu.removeNetworkDriveRequested(place.profile_id, place.name);
                }
            });
            m.push({
                text: qsTr("Move Up"),
                icon: "arrow-up",
                separatorBefore: true,
                enabled: idx > 0,
                action: function () {
                    placeMenu.coreBackend.move_place(place.id, idx - 1);
                }
            });
            m.push({
                text: qsTr("Move Down"),
                icon: "arrow-down",
                enabled: idx >= 0 && idx < all.length - 1,
                action: function () {
                    placeMenu.coreBackend.move_place(place.id, idx + 1);
                }
            });
            m.push({
                text: qsTr("Add Network Share…"),
                icon: "plus",
                separatorBefore: true,
                action: function () {
                    placeMenu.openNetworkEditorRequested({});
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
                    placeMenu.coreBackend.add_smb_discovered(server, share);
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
                    placeMenu.openSmbEditorRequested({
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
                    placeMenu.coreBackend.refresh_smb_discovery();
                }
            });
            m.push({
                text: qsTr("Hide Server"),
                icon: "eye-slash",
                danger: true,
                separatorBefore: true,
                action: function () {
                    placeMenu.coreBackend.ignore_smb_server(place.server);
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
                    placeMenu.newTabRequested(place.path);
                }
            });
        if (place.kind === "pc")
            m.push({
                text: qsTr("Rename This PC…"),
                icon: "pencil-simple",
                action: function () {
                    placeMenu.openPcRenameRequested(placeMenu.coreBackend.pc_name || placeMenu.coreBackend.hostname || qsTr("This PC"));
                }
            });
        if (place.kind === "trash")
            m.push({
                text: qsTr("Empty Trash"),
                icon: "trash",
                danger: true,
                enabled: !placeMenu.coreBackend.trash_empty,
                action: function () {
                    placeMenu.coreBackend.empty_trash();
                }
            });
        if (place.kind === "place" || place.kind === "bookmark")
            m.push({
                text: qsTr("Rename / Change Folder…"),
                icon: "pencil-simple",
                action: function () {
                    placeMenu.openPlaceEditRequested(place);
                }
            });
        m.push({
            text: qsTr("Move Up"),
            icon: "arrow-up",
            separatorBefore: true,
            enabled: idx > 0,
            action: function () {
                placeMenu.coreBackend.move_place(place.id, idx - 1);
            }
        });
        m.push({
            text: qsTr("Move Down"),
            icon: "arrow-down",
            enabled: idx >= 0 && idx < all.length - 1,
            action: function () {
                placeMenu.coreBackend.move_place(place.id, idx + 1);
            }
        });
        if (place.kind === "custom_place") {
            m.push({
                text: qsTr("Remove from Tab"),
                icon: "trash",
                danger: true,
                separatorBefore: true,
                action: function () {
                    placeMenu.appTheme.removeCustomTabItem(place.customTabId, place.customItemId);
                }
            });
        } else if (place.kind === "bookmark") {
            m.push({
                text: qsTr("Remove from Sidebar"),
                icon: "x",
                danger: true,
                separatorBefore: true,
                action: function () {
                    placeMenu.coreBackend.remove_bookmark(place.path);
                }
            });
        } else {
            m.push({
                text: qsTr("Hide from Sidebar"),
                icon: "eye-slash",
                separatorBefore: true,
                action: function () {
                    placeMenu.coreBackend.set_place_hidden(place.id, true);
                }
            });
        }
        m.push({
            text: qsTr("Customize Sidebar…"),
            icon: "sliders-horizontal",
            action: function () {
                placeMenu.customizeSidebarRequested();
            }
        });
        model = m;
        openAt(x, y);
    }
}
