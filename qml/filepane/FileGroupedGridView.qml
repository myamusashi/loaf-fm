pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components

// Virtualized grouped grid view rendering section headers and horizontal rows of FileGridCards.
ListView {
    id: groupedListView

    required property Theme appTheme
    required property var viewPane
    required property var hostWindow
    required property LoafEngine engineModel
    required property var fileDragManager
    required property bool wantModel
    required property int cellW
    required property int cellH
    required property int sectionHeaderH
    required property real zoom

    readonly property alias bgMouse: groupedBgMouse

    anchors.fill: parent
    clip: true
    cacheBuffer: groupedListView.appTheme.lowPower ? 0 : groupedListView.cellH
    reuseItems: true
    boundsBehavior: Flickable.StopAtBounds
    interactive: true
    model: groupedListView.wantModel ? groupedListView.engineModel.grouped_rows_model : null
    focus: false
    Accessible.role: Accessible.List
    Accessible.name: groupedListView.engineModel.current_dir_name

    ScrollBar.vertical: LoafScrollBar {
        id: groupedGridScroll
        policy: ScrollBar.AsNeeded
    }

    WheelHandler {
        target: null
        acceptedModifiers: Qt.NoModifier
        onWheel: function (event) {
            var step = 80 * groupedListView.zoom;
            var maxY = Math.max(0, groupedListView.contentHeight - groupedListView.height);
            groupedListView.contentY = Math.max(0, Math.min(maxY, groupedListView.contentY - (event.angleDelta.y > 0 ? step : -step)));
        }
    }

    WheelHandler {
        target: null
        acceptedModifiers: Qt.ControlModifier
        onWheel: function (event) {
            if (groupedListView.hostWindow && groupedListView.hostWindow.viewPrefs)
                groupedListView.hostWindow.viewPrefs.zoom(event.angleDelta.y > 0 ? 1 : -1);
        }
    }

    RubberBandArea {
        id: groupedBgMouse
        appTheme: groupedListView.appTheme
        engineModel: groupedListView.engineModel
        flickable: groupedListView
        onBackgroundPressed: {
            if (groupedListView.viewPane)
                groupedListView.viewPane.activated();
            if (groupedListView.hostWindow)
                groupedListView.hostWindow.defocusInputs();
        }
        onBandRectChanged: function (x, y, w, h) {
            var hits = groupedListView.engineModel.grouped_rows_model.filesInRect(x, y, w, h, groupedListView.cellW, groupedListView.cellH);
            groupedListView.engineModel.update_band_rows(hits);
        }
        onEmptyRightClicked: function (sceneX, sceneY) {
            if (groupedListView.hostWindow)
                groupedListView.hostWindow.openEmptyMenu(groupedListView.viewPane, sceneX, sceneY);
        }
        onEmptyLeftClicked: {
            if (groupedListView.viewPane)
                groupedListView.viewPane.clearSelection();
        }
    }

    delegate: Item {
        id: visualRowItem
        required property bool isHeader
        required property string title
        required property int startIndex
        required property int count

        width: groupedListView.width
        height: isHeader ? groupedListView.sectionHeaderH : groupedListView.cellH

        // Header row
        Item {
            visible: visualRowItem.isHeader
            anchors.fill: parent
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 6
                anchors.bottomMargin: 4
                spacing: 8
                Text {
                    text: visualRowItem.title
                    font.pixelSize: groupedListView.appTheme.fs(12)
                    font.bold: true
                    color: groupedListView.appTheme.textMuted
                }
                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: groupedListView.appTheme.outlineAlpha(groupedListView.appTheme.outlineVariant)
                    opacity: 0.5
                }
            }
        }

        // Card row
        Item {
            id: cardRowItem
            readonly property var rowItems: (groupedListView.engineModel.grouped_rows_model.revision >= 0 && !visualRowItem.isHeader) ? groupedListView.engineModel.items_slice(visualRowItem.startIndex, visualRowItem.count) : []

            visible: !visualRowItem.isHeader
            anchors.fill: parent

            Row {
                anchors.left: parent.left
                anchors.top: parent.top
                spacing: 0
                Repeater {
                    model: cardRowItem.rowItems
                    delegate: FileGridCard {
                        required property var modelData
                        viewPane: groupedListView.viewPane
                        hostWindow: groupedListView.hostWindow
                        engineModel: groupedListView.engineModel
                        fileDragManager: groupedListView.fileDragManager

                        itemIndex: modelData.index
                        itemName: modelData.name
                        itemPath: modelData.path
                        itemIsDir: modelData.is_dir
                        itemIsSymlink: modelData.is_symlink
                        itemIcon: modelData.icon
                        itemSystemIcon: modelData.system_icon
                        itemCustomIcon: modelData.custom_icon || ""
                        itemCustomIconKind: modelData.custom_icon_kind || ""
                        itemCustomIconName: modelData.custom_icon_name || ""
                        itemCustomIconWeight: modelData.custom_icon_weight || ""
                        itemCustomIconColor: modelData.custom_icon_color || ""
                        itemThumbable: modelData.thumbable
                        itemThumbId: modelData.thumb_id
                        itemDisplayName: modelData.display_name
                        itemStarred: modelData.starred
                    }
                }
            }
        }
    }
}
