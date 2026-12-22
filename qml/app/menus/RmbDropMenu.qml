import QtQuick
import Loaf.Core
import Loaf.Components.Loaf as Loaf

Loaf.Menu {
    id: rmbDropMenu

    required property LoafCore coreBackend
    property var canLinkDropFn: null
    property var dropPaths: []
    property string dropDest: ""
    property int dropSupported: Qt.CopyAction | Qt.MoveAction | Qt.LinkAction

    signal transferRequested(var paths, string dest, string mode)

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
                        rmbDropMenu.coreBackend.trash_items(JSON.stringify(rmbDropMenu.dropPaths));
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
            var canLink = typeof canLinkDropFn === "function" ? canLinkDropFn(rmbDropMenu.dropPaths, dest) : false;
            var items = [];
            if (dropSupported & Qt.CopyAction) {
                items.push({
                    text: qsTr("Copy Here"),
                    icon: "copy",
                    action: function () {
                        rmbDropMenu.transferRequested(rmbDropMenu.dropPaths, rmbDropMenu.dropDest, "copy");
                    }
                });
            }
            if (dropSupported & Qt.MoveAction) {
                items.push({
                    text: qsTr("Move Here"),
                    icon: "arrows-out-cardinal",
                    action: function () {
                        rmbDropMenu.transferRequested(rmbDropMenu.dropPaths, rmbDropMenu.dropDest, "move");
                    }
                });
            }
            if (canLink) {
                items.push({
                    text: qsTr("Link Here"),
                    icon: "link",
                    action: function () {
                        rmbDropMenu.coreBackend.transfer(JSON.stringify(rmbDropMenu.dropPaths), rmbDropMenu.dropDest, "link", "rename");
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
