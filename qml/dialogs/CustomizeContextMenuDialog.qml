pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components

LoafDialog {
    id: customizeContextMenuDialog

    required property Theme appTheme
    required property LoafCore coreBackend

    readonly property var baseActions: [
        {
            id: "open",
            name: qsTr("Open"),
            icon: "arrow-square-out",
            shortcut: "Enter"
        },
        {
            id: "new_tab",
            name: qsTr("Open in New Tab"),
            icon: "tabs",
            shortcut: ""
        },
        {
            id: "open_with",
            name: qsTr("Open With"),
            icon: "app-window",
            shortcut: ""
        },
        {
            id: "open_containing",
            name: qsTr("Open Containing Folder"),
            icon: "folder-open",
            shortcut: ""
        },
        {
            id: "quick_look",
            name: qsTr("Quick Look"),
            icon: "eye",
            shortcut: "Space"
        },
        {
            id: "terminal",
            name: qsTr("Open in Terminal"),
            icon: "terminal",
            shortcut: ""
        },
        {
            id: "run",
            name: qsTr("Run Executable"),
            icon: "play",
            shortcut: ""
        },
        {
            id: "cut",
            name: qsTr("Cut"),
            icon: "scissors",
            shortcut: "Ctrl+X"
        },
        {
            id: "copy",
            name: qsTr("Copy"),
            icon: "copy",
            shortcut: "Ctrl+C"
        },
        {
            id: "copy_path",
            name: qsTr("Copy Path"),
            icon: "copy-simple",
            shortcut: customizeContextMenuDialog.appTheme.shortcutFor("copyPath")
        },
        {
            id: "paste",
            name: qsTr("Paste"),
            icon: "clipboard",
            shortcut: "Ctrl+V"
        },
        {
            id: "rename",
            name: qsTr("Rename"),
            icon: "pencil-simple",
            shortcut: "F2"
        },
        {
            id: "duplicate",
            name: qsTr("Duplicate"),
            icon: "copy-simple",
            shortcut: ""
        },
        {
            id: "make_link",
            name: qsTr("Make Link"),
            icon: "link",
            shortcut: ""
        },
        {
            id: "share",
            name: qsTr("Share…"),
            icon: "share-network",
            shortcut: ""
        },
        {
            id: "compress",
            name: qsTr("Compress"),
            icon: "file-archive",
            shortcut: ""
        },
        {
            id: "extract",
            name: qsTr("Extract"),
            icon: "archive",
            shortcut: ""
        },
        {
            id: "browse_archive",
            name: qsTr("Browse Archive"),
            icon: "folder-open",
            shortcut: ""
        },
        {
            id: "star",
            name: qsTr("Star / Unstar"),
            icon: "star",
            shortcut: ""
        },
        {
            id: "pin",
            name: qsTr("Add / Remove from Sidebar"),
            icon: "push-pin",
            shortcut: "Ctrl+D"
        },
        {
            id: "scripts",
            name: qsTr("Scripts"),
            icon: "scroll",
            shortcut: ""
        },
        {
            id: "admin",
            name: qsTr("Open as Administrator"),
            icon: "shield-check",
            shortcut: ""
        },
        {
            id: "delete",
            name: qsTr("Move to Trash"),
            icon: "trash",
            shortcut: "Del"
        },
        {
            id: "permanent_delete",
            name: qsTr("Delete Permanently"),
            icon: "x-circle",
            shortcut: "Shift+Del"
        },
        {
            id: "properties",
            name: qsTr("Properties"),
            icon: "info",
            shortcut: "Alt+Enter"
        },
        {
            id: "new",
            name: qsTr("New…"),
            icon: "plus-circle",
            shortcut: ""
        },
        {
            id: "select_all",
            name: qsTr("Select All"),
            icon: "selection-all",
            shortcut: "Ctrl+A"
        },
        {
            id: "select_pattern",
            name: qsTr("Select by Pattern…"),
            icon: "selection",
            shortcut: "Ctrl+S"
        }
    ]
    property var orderedActions: []

    title: qsTr("Customize Context Menu Actions")
    dialogWidth: 440

    function refreshActions(): void {
        var savedOrder = [];
        try {
            var raw = customizeContextMenuDialog.coreBackend.get_setting("contextMenuOrder");
            if (raw && raw.length > 0)
                savedOrder = JSON.parse(raw);
        } catch (e) {}

        var list = baseActions.slice();
        if (savedOrder.length > 0) {
            list.sort(function (a, b) {
                var ia = savedOrder.indexOf(a.id);
                var ib = savedOrder.indexOf(b.id);
                if (ia === -1 && ib === -1)
                    return 0;
                if (ia === -1)
                    return 1;
                if (ib === -1)
                    return -1;
                return ia - ib;
            });
        }
        orderedActions = list;
    }

    function moveAction(fromIdx: int, toIdx: int): void {
        if (fromIdx === toIdx || fromIdx < 0 || toIdx < 0 || fromIdx >= orderedActions.length || toIdx >= orderedActions.length)
            return;
        var list = orderedActions.slice();
        var item = list.splice(fromIdx, 1)[0];
        list.splice(toIdx, 0, item);
        orderedActions = list;
        var orderIds = list.map(function (x) {
            return x.id;
        });
        customizeContextMenuDialog.coreBackend.set_setting("contextMenuOrder", JSON.stringify(orderIds));
    }

    onOpened: refreshActions()

    ListView {
        id: customizeContextMenuList
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(380, contentHeight)
        clip: true
        model: customizeContextMenuDialog.orderedActions
        ScrollBar.vertical: ScrollBar {}
        spacing: 4

        delegate: Rectangle {
            id: actionRow
            required property var modelData
            required property int index
            readonly property bool isHidden: !!(customizeContextMenuDialog.appTheme.disabledMenuItems && customizeContextMenuDialog.appTheme.disabledMenuItems[modelData.id])

            width: ListView.view.width
            height: 40
            radius: customizeContextMenuDialog.appTheme.radiusM
            color: actionDragHandle.containsMouse ? customizeContextMenuDialog.appTheme.hoverOverlay : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 10
                Item {
                    width: 20
                    height: 32
                    LoafIcon {
                        anchors.centerIn: parent
                        name: "dots-six-vertical"
                        size: 16
                        color: actionDragHandle.containsMouse ? customizeContextMenuDialog.appTheme.primary : customizeContextMenuDialog.appTheme.outline
                    }
                    MouseArea {
                        id: actionDragHandle
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.SizeVerCursor
                        onPositionChanged: function (mouse) {
                            if (pressed) {
                                var pt = mapToItem(customizeContextMenuList.contentItem, mouse.x, mouse.y);
                                var targetIdx = Math.max(0, Math.min(customizeContextMenuDialog.orderedActions.length - 1, Math.floor(pt.y / 44)));
                                if (targetIdx !== actionRow.index)
                                    customizeContextMenuDialog.moveAction(actionRow.index, targetIdx);
                            }
                        }
                    }
                }

                LoafIcon {
                    name: actionRow.modelData.icon || "circle"
                    size: 16
                    color: actionRow.isHidden ? customizeContextMenuDialog.appTheme.outline : customizeContextMenuDialog.appTheme.primary
                }

                Text {
                    text: actionRow.modelData.name || ""
                    color: actionRow.isHidden ? customizeContextMenuDialog.appTheme.textMuted : customizeContextMenuDialog.appTheme.textMain
                    font.pixelSize: customizeContextMenuDialog.appTheme.fs(13)
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    opacity: actionRow.isHidden ? 0.55 : 1.0
                }

                Text {
                    visible: actionRow.modelData.shortcut && actionRow.modelData.shortcut.length > 0
                    text: actionRow.modelData.shortcut || ""
                    color: customizeContextMenuDialog.appTheme.textMuted
                    font.pixelSize: customizeContextMenuDialog.appTheme.fs(11)
                }
                LoafButton {
                    icon: actionRow.isHidden ? "eye-slash" : "eye"
                    variant: "text"
                    Accessible.name: actionRow.isHidden ? qsTr("Show in context menu") : qsTr("Hide from context menu")
                    onClicked: {
                        var map = Object.assign({}, customizeContextMenuDialog.appTheme.disabledMenuItems || {});
                        if (actionRow.isHidden)
                            delete map[actionRow.modelData.id];
                        else
                            map[actionRow.modelData.id] = true;
                        customizeContextMenuDialog.appTheme.disabledMenuItems = map;
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        LoafButton {
            text: qsTr("Reset to Default")
            variant: "text"
            onClicked: {
                customizeContextMenuDialog.appTheme.disabledMenuItems = {};
                customizeContextMenuDialog.appTheme.contextMenuMode = "full";
                customizeContextMenuDialog.coreBackend.set_setting("contextMenuOrder", "[]");
                customizeContextMenuDialog.refreshActions();
            }
        }
        Item {
            Layout.fillWidth: true
        }
        LoafButton {
            text: qsTr("Done")
            variant: "filled"
            onClicked: customizeContextMenuDialog.close()
        }
    }
}
