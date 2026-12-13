pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Single list-view row delegate mirroring FileGridCard.qml.
Item {
    id: row

    required property Theme appTheme
    required property var viewPane
    required property var hostWindow
    required property LoafEngine engineModel
    required property ListColumnsController columnsController
    required property var fileDragManager

    required property int index
    required property string name
    required property string path
    required property bool is_dir
    required property bool is_symlink
    required property string icon
    required property string system_icon
    required property string category
    required property string size_str
    required property int modified
    required property bool thumbable
    required property string thumb_id
    required property string detail
    required property string display_name
    required property bool starred
    required property string custom_icon
    required property string custom_icon_kind
    required property string custom_icon_name
    required property string custom_icon_weight
    required property string custom_icon_color
    required property bool selected

    readonly property bool isSelected: row.selected
    readonly property bool isCut: !!(row.hostWindow && row.hostWindow.cutSet && row.hostWindow.cutSet[row.path])
    readonly property bool customGlyph: row.custom_icon_kind === "glyph" && !row.isCut
    readonly property bool customTheme: row.custom_icon_kind === "theme" && !row.isCut
    readonly property bool isDropTarget: listDrop.containsDrag
    readonly property bool wantThumb: row.appTheme.showThumbnails && row.thumbable && row.thumb_id.length > 0
    readonly property bool hasThumb: row.wantThumb && !!(listThumbLoader.item && listThumbLoader.item.thumbReady)
    readonly property bool isCursor: !!(row.hostWindow && row.hostWindow.keyboardNavActive && row.viewPane && row.viewPane.isActive && row.viewPane.cursorPath === row.path)

    ListView.onPooled: rowMouse.dragging = false

    Accessible.role: Accessible.ListItem
    Accessible.name: row.name
    Accessible.selected: row.isSelected
    opacity: row.isCut ? 0.5 : 1.0

    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: row.appTheme.radiusM
        color: row.isDropTarget ? row.appTheme.primaryContainer : (rowMouse.containsMouse ? row.appTheme.hoverOverlay : "transparent")
        visible: !row.isSelected && (rowMouse.containsMouse || row.isDropTarget)
        border.color: row.isCursor ? row.appTheme.primary : "transparent"
        border.width: row.isCursor ? 2 : 0
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            opacity: row.name.startsWith(".") && !row.isCut && (!row.viewPane || row.viewPane.renamingPath !== row.path) ? 0.75 : 1.0

            Item {
                width: 22
                height: 22
                Layout.alignment: Qt.AlignVCenter

                Loader {
                    anchors.centerIn: parent
                    active: !row.hasThumb && !row.customTheme && (row.appTheme.iconSource === "phosphor" || row.customGlyph)
                    sourceComponent: Loaf.Icon {
                        name: row.customGlyph ? row.custom_icon_name : (row.isCut ? (row.is_dir ? "folder-dashed" : "file-dashed") : (row.icon || "file"))
                        weight: row.customGlyph ? row.custom_icon_weight : ""
                        size: 18
                        color: row.customGlyph && row.custom_icon_color.length > 0 ? row.custom_icon_color : row.isSelected ? row.appTheme.secondaryContainerFg : (row.appTheme.tintIcon(row.is_dir) ? row.appTheme.iconColorValue : row.appTheme.textMain)
                    }
                }

                Loader {
                    anchors.centerIn: parent
                    active: !row.hasThumb && !row.customGlyph && (row.appTheme.iconSource !== "phosphor" || row.customTheme)
                    sourceComponent: Image {
                        source: !row.hostWindow ? "" : (row.customTheme ? row.hostWindow.systemIcon(row.custom_icon_name) : row.appTheme.iconSource !== "phosphor" ? row.hostWindow.systemIcon(row.system_icon) : "")
                        width: 18
                        height: 18
                        sourceSize.width: 36
                        sourceSize.height: 36
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                    }
                }

                Loader {
                    id: listThumbLoader
                    anchors.fill: parent
                    active: row.wantThumb
                    sourceComponent: Rectangle {
                        readonly property bool thumbReady: listThumb.status === Image.Ready && (listThumb.implicitWidth > 1 || listThumb.implicitHeight > 1)

                        visible: thumbReady
                        radius: row.appTheme.scaledRadius(6)
                        color: row.appTheme.surfaceContainerHigh
                        clip: true

                        Image {
                            id: listThumb
                            anchors.fill: parent
                            source: row.wantThumb ? ("image://thumb/" + row.thumb_id + "/cover/round") : ""
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.width: 24
                            sourceSize.height: 24
                            asynchronous: true
                            cache: false
                        }
                    }
                }

                Loader {
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    active: row.is_symlink
                    sourceComponent: Rectangle {
                        width: 10
                        height: 10
                        radius: row.appTheme.scaledRadius(5)
                        color: row.appTheme.surfaceContainer
                        border.color: row.appTheme.outlineAlpha(row.appTheme.outlineVariant)
                        border.width: 1
                        Loaf.Icon {
                            anchors.centerIn: parent
                            name: "arrow-square-out"
                            size: 7
                            color: row.appTheme.primary
                        }
                    }
                }
            }

            Loader {
                id: listNameLoader
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                Layout.preferredHeight: item ? item.implicitHeight : (row.detail.length > 0 ? 34 : 24)
                sourceComponent: (row.viewPane && row.viewPane.renamingPath === row.path) ? listRename : listName

                Component {
                    id: listName
                    ColumnLayout {
                        spacing: 2
                        Text {
                            id: nameText
                            readonly property string rawName: row.engineModel.is_searching_everywhere ? (row.display_name || row.name) : row.name
                            Layout.fillWidth: true
                            text: LoafFormat.elideFileName(nameText.rawName, nameText.font, listNameLoader.width, 1, row.is_dir)
                            color: row.isSelected ? row.appTheme.secondaryContainerFg : row.appTheme.textMain
                            font.pixelSize: row.appTheme.fs(13)
                            font.bold: row.is_dir || row.isSelected
                            font.weight: row.appTheme.fw(row.is_dir || row.isSelected)
                            font.family: row.appTheme.fontFamily
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                        Text {
                            // Where search / recent / trash items live.
                            visible: row.detail.length > 0
                            Layout.fillWidth: true
                            text: row.detail
                            color: row.isSelected ? row.appTheme.secondaryContainerFg : row.appTheme.textMuted
                            opacity: row.isSelected ? 0.8 : 1.0
                            font.pixelSize: row.appTheme.fs(10)
                            font.weight: row.appTheme.fontWeight
                            font.family: row.appTheme.fontFamily
                            elide: Text.ElideMiddle
                        }
                    }
                }

                Component {
                    id: listRename
                    InlineRename {
                        originalName: row.name
                        isDir: row.is_dir
                        horizontal: true
                        onCommit: function (text) {
                            if (row.viewPane)
                                row.viewPane.commitRename(row.path, text);
                        }
                        onCancel: {
                            if (row.viewPane)
                                row.viewPane.cancelRename();
                        }
                    }
                }
            }

            Loaf.Icon {
                visible: row.starred
                name: "star"
                size: 13
                color: row.appTheme.primary
            }
        }

        Repeater {
            model: row.columnsController.activeOptionalColumns
            delegate: Text {
                id: metaCell
                required property var modelData

                visible: row.viewPane ? row.viewPane.width >= 520 : true
                Layout.preferredWidth: modelData.width
                Layout.minimumWidth: 56
                text: {
                    void row.engineModel.meta_revision;
                    var key = modelData.key;
                    if (key === "modified")
                        return row.appTheme.relativeTime(row.modified);
                    if (key === "type")
                        return row.appTheme.categoryName(row.category);
                    if (key === "size")
                        return row.size_str;
                    return row.engineModel.entry_meta(row.path, key);
                }
                color: row.isSelected ? row.appTheme.secondaryContainerFg : row.appTheme.textMuted
                font.pixelSize: row.appTheme.fs(11)
                elide: Text.ElideRight
            }
        }
    }

    DropArea {
        id: listDrop
        anchors.fill: parent
        enabled: row.is_dir && !row.engineModel.read_only
        keys: ["text/uri-list"]
        onEntered: {
            if (row.fileDragManager)
                row.fileDragManager.hover(row.path, row.engineModel);
        }
        onExited: {
            if (row.fileDragManager && row.fileDragManager.hoverTarget === row.path)
                row.fileDragManager.hoverTarget = "";
        }
        onDropped: function (drop) {
            if (row.viewPane)
                row.viewPane.handleDropOn(drop, row.path, row);
        }
    }

    MouseArea {
        id: rowMouse
        property point pressPt
        property bool dragging: false

        anchors.fill: parent
        anchors.margins: 2
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        preventStealing: true

        onWheel: function (wheel) {
            wheel.accepted = false;
        }
        onPressed: function (mouse) {
            // Keep file dragging on the icon/name. Empty space
            // in a row belongs to the background (selection box or pan view).
            var nameWidth = listNameLoader.item ? Math.min(listNameLoader.width, listNameLoader.item.implicitWidth) : listNameLoader.width;
            var nameEnd = listNameLoader.mapToItem(rowMouse, nameWidth, 0).x;
            if (mouse.button === Qt.LeftButton && (!row.viewPane || row.viewPane.renamingPath !== row.path) && mouse.x > nameEnd + 8) {
                mouse.accepted = false;
                return;
            }
            if (row.viewPane)
                row.viewPane.activated();
            if (row.hostWindow)
                row.hostWindow.defocusInputs();
            pressPt = Qt.point(mouse.x, mouse.y);
            dragging = false;
            if (mouse.button === Qt.LeftButton && !row.isSelected && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) && row.viewPane)
                row.viewPane.selectRow(row.index, false, false);
        }
        onPositionChanged: function (mouse) {
            if (dragging || !(mouse.buttons & (Qt.LeftButton | Qt.RightButton)) || (row.viewPane && row.viewPane.renamingPath === row.path))
                return;
            // Archive members aren't real files; trashed
            // files must be restored, not dragged out.
            if (row.engineModel.location_kind === "archive" || row.engineModel.location_kind === "trash" || (row.engineModel.location_kind === "mtp" && row.engineModel.read_only))
                return;
            var dx = mouse.x - pressPt.x;
            var dy = mouse.y - pressPt.y;
            if (dx * dx + dy * dy >= 36) {
                dragging = true;
                if (!row.isSelected && row.viewPane)
                    row.viewPane.selectRow(row.index, false, false);
                if (row.fileDragManager) {
                    row.fileDragManager.isRmb = !!(mouse.buttons & Qt.RightButton);
                    row.fileDragManager.cursorPos = row.hostWindow ? mapToItem(row.hostWindow.contentItem, mouse.x, mouse.y) : Qt.point(mouse.x, mouse.y);
                    row.fileDragManager.begin(row.viewPane ? row.viewPane.selectedPaths() : [], mouse);
                }
            }
        }
        onReleased: {
            if (dragging) {
                if (row.fileDragManager)
                    row.fileDragManager.end();
                dragging = false;
            }
        }
        onCanceled: {
            if (dragging) {
                if (row.fileDragManager)
                    row.fileDragManager.end();
                dragging = false;
            }
        }
        onClicked: function (mouse) {
            if (mouse.button === Qt.MiddleButton) {
                if (row.hostWindow)
                    row.hostWindow.newTab(row.path);
                return;
            }
            if (mouse.button === Qt.RightButton) {
                if (!row.isSelected && row.viewPane)
                    row.viewPane.selectRow(row.index, false, false);
                if (row.hostWindow) {
                    var pt = mapToItem(row.hostWindow.contentItem, mouse.x, mouse.y);
                    row.hostWindow.openItemMenu(row.viewPane, row.index, pt.x, pt.y);
                }
            } else {
                if (row.hostWindow && row.hostWindow.closeContextMenu)
                    row.hostWindow.closeContextMenu();
                if (!(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) && row.appTheme.clickToOpen === "single") {
                    if (row.viewPane)
                        row.viewPane.openRow(row.index);
                    return;
                }
                if (row.viewPane)
                    row.viewPane.selectRow(row.index, !!(mouse.modifiers & Qt.ControlModifier), !!(mouse.modifiers & Qt.ShiftModifier));
            }
        }
        onDoubleClicked: function (mouse) {
            if (mouse.button === Qt.LeftButton && row.viewPane)
                row.viewPane.openRow(row.index);
        }
    }
}
