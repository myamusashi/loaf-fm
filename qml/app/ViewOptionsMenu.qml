pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Loaf.Menu {
    id: viewMenu

    required property Theme appTheme
    required property var engine
    required property var viewPrefs
    required property bool showHidden
    required property bool splitView

    signal toggleSplitRequested

    menuMinWidth: 240
    menuMaxWidth: 320
    model: []

    // Scope pill: which scope the active folder's edits land in, and
    // whether it inherits an ancestor's scope at all.
    headerBar: Loaf.Segmented {
        id: viewScopeToggle
        visible: true
        Accessible.name: qsTr("View options scope")
        options: [
            {
                value: "universal",
                label: qsTr("Universal")
            },
            {
                value: "dir",
                label: qsTr("This folder")
            },
            {
                value: "parent",
                label: qsTr("Parent")
            }
        ]
        value: viewMenu.viewPrefs.mode
        onSelected: function (v) {
            viewMenu.viewPrefs.setMode(v);
        }
    }

    // Rebuilt on every open so checkmarks track engine state exactly.
    function openViewMenu(anchorItem: Item): void {
        var sortKeys = ["name", "modified", "size", "type"];
        var sortLabels = [qsTr("Name"), qsTr("Date Modified"), qsTr("Size"), qsTr("Type")];
        var groupKeys = ["none", "name", "modified", "size", "type"];
        var groupLabels = [qsTr("None"), qsTr("Name"), qsTr("Date Modified"), qsTr("Size"), qsTr("Type")];
        var eng = viewMenu.engine;
        var vp = viewMenu.viewPrefs;

        var m = [];
        m.push({
            text: qsTr("Grid"),
            icon: "squares-four",
            checkable: true,
            checked: eng.view_mode === "grid",
            action: function () {
                vp.setView("grid");
            }
        });
        m.push({
            text: qsTr("List"),
            icon: "list",
            checkable: true,
            checked: eng.view_mode === "list",
            action: function () {
                vp.setView("list");
            }
        });
        var zoomItems = [];
        for (var zi = 0; zi < viewMenu.appTheme.zoomLevels.length; ++zi) {
            (function (idx, zVal) {
                    zoomItems.push({
                        text: Math.round(zVal * 100) + "%",
                        checkable: true,
                        checked: viewMenu.appTheme.zoomIndex === idx,
                        action: function () {
                            vp.setZoom(idx);
                        }
                    });
                })(zi, viewMenu.appTheme.zoomLevels[zi]);
        }
        m.push({
            text: qsTr("Icon Size"),
            icon: "magnifying-glass",
            separatorBefore: true,
            submenu: zoomItems
        });
        m.push({
            text: qsTr("Folders"),
            icon: "folder",
            separatorBefore: true,
            submenu: ["first", "last", "mixed"].map(function (v) {
                var label = v === "first" ? qsTr("Folders First") : (v === "last" ? qsTr("Folders Last") : qsTr("Mixed"));
                return {
                    text: label,
                    checkable: true,
                    checked: eng.folder_position === v,
                    action: function () {
                        vp.set("folders", v);
                    }
                };
            })
        });
        m.push({
            text: qsTr("Sort By"),
            icon: "arrow-down",
            separatorBefore: true,
            submenu: sortKeys.map(function (k, i) {
                return {
                    text: sortLabels[i],
                    checkable: true,
                    checked: eng.sort_by === k,
                    action: function () {
                        vp.set("sort", k);
                    }
                };
            })
        });
        m.push({
            text: qsTr("Reverse Order"),
            icon: "arrows-down-up",
            checkable: true,
            checked: !eng.sort_ascending,
            action: function () {
                vp.set("sortAsc", !eng.sort_ascending);
            }
        });
        m.push({
            text: qsTr("Group By"),
            icon: "rows",
            separatorBefore: true,
            submenu: groupKeys.map(function (k, i) {
                return {
                    text: groupLabels[i],
                    checkable: true,
                    checked: eng.group_by === k,
                    action: function () {
                        vp.set("group", k);
                    }
                };
            })
        });
        m.push({
            text: qsTr("Reverse Group Order"),
            icon: "arrows-down-up",
            checkable: true,
            enabled: eng.group_by !== "none",
            checked: !eng.group_ascending,
            action: function () {
                vp.set("groupAsc", !eng.group_ascending);
            }
        });
        m.push({
            text: qsTr("Show Hidden Files"),
            icon: "eye",
            separatorBefore: true,
            checkable: true,
            checked: viewMenu.showHidden,
            shortcut: viewMenu.appTheme.shortcutFor("toggleHidden"),
            action: function () {
                vp.setHidden(!viewMenu.showHidden);
            }
        });
        m.push({
            text: qsTr("Split View"),
            icon: "columns",
            checkable: true,
            checked: viewMenu.splitView,
            shortcut: viewMenu.appTheme.shortcutFor("toggleSplit"),
            action: function () {
                viewMenu.toggleSplitRequested();
            }
        });
        model = m;
        openBelowRight(anchorItem);
    }
}
