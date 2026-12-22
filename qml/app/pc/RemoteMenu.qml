import QtQuick
import Loaf.Core

// Builds context-menu items for remote network profiles and bookmarks in This PC.
QtObject {
    id: remoteMenu

    required property LoafCore coreBackend

    signal openRemoteRequested(var remote)
    signal editRemoteRequested(var remote)
    signal removeRemoteRequested(string profileId, string name)

    function buildModel(r: var): var {
        var items = [];
        if (!r)
            return items;
        if (r.kind === "bookmark") {
            items.push({
                text: qsTr("Open"),
                icon: "folder-open",
                action: function () {
                    remoteMenu.openRemoteRequested(r);
                }
            });
            return items;
        }
        items.push({
            text: qsTr("Open"),
            icon: "folder-open",
            enabled: r.connected === true,
            action: function () {
                remoteMenu.openRemoteRequested(r);
            }
        });
        if (!r.connected) {
            items.push({
                text: qsTr("Connect"),
                icon: "plug",
                separatorBefore: true,
                action: function () {
                    remoteMenu.coreBackend.connect_network(r.id, "", false);
                }
            });
        } else {
            items.push({
                text: qsTr("Disconnect"),
                icon: "plug-slash",
                separatorBefore: true,
                action: function () {
                    remoteMenu.coreBackend.disconnect_network(r.id);
                }
            });
        }
        items.push({
            text: qsTr("Edit Remote…"),
            icon: "pencil-simple",
            separatorBefore: true,
            action: function () {
                remoteMenu.editRemoteRequested(r);
            }
        });
        items.push({
            text: qsTr("Remove Remote"),
            icon: "x",
            danger: true,
            action: function () {
                remoteMenu.removeRemoteRequested(r.id, r.name);
            }
        });
        return items;
    }
}
