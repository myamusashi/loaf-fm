pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Flat grid renderer for FilePane.
GridView {
    id: gridView

    required property Theme appTheme
    required property var viewPane
    required property var hostWindow
    required property LoafEngine engineModel
    required property var fileDragManager
    required property bool wantModel
    required property int cellW
    required property int cellH

    readonly property alias bgMouse: bgMouse

    anchors.fill: parent
    clip: true
    cellWidth: gridView.cellW
    cellHeight: gridView.cellH
    cacheBuffer: gridView.appTheme.lowPower ? 0 : cellHeight
    // Recycle cells that scroll out instead of destroying and rebuilding them.
    reuseItems: true
    boundsBehavior: Flickable.StopAtBounds
    interactive: true
    model: gridView.wantModel ? gridView.engineModel : null
    focus: false
    Accessible.role: Accessible.List
    Accessible.name: gridView.engineModel.current_dir_name

    add: Transition {
        enabled: gridView.appTheme.animate
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: 200
            }
            NumberAnimation {
                property: "scale"
                from: 0.75
                to: 1.0
                duration: 240
                easing.type: Easing.OutBack
            }
        }
    }
    displaced: Transition {
        enabled: gridView.appTheme.animate
        NumberAnimation {
            properties: "x,y"
            duration: 240
            easing.type: Easing.OutCubic
        }
    }

    ScrollBar.vertical: Loaf.ScrollBar {
        id: gridScroll
        policy: ScrollBar.AsNeeded
    }

    WheelHandler {
        target: null
        acceptedModifiers: Qt.ControlModifier
        onWheel: function (event) {
            if (gridView.hostWindow && gridView.hostWindow.viewPrefs)
                gridView.hostWindow.viewPrefs.zoom(event.angleDelta.y > 0 ? 1 : -1);
        }
    }

    RubberBandArea {
        id: bgMouse
        appTheme: gridView.appTheme
        engineModel: gridView.engineModel
        flickable: gridView
        onBackgroundPressed: {
            if (gridView.viewPane)
                gridView.viewPane.activated();
            if (gridView.hostWindow)
                gridView.hostWindow.defocusInputs();
        }
        onBandRectChanged: function (x, y, w, h) {
            var cols = gridView.viewPane ? gridView.viewPane.cols() : 1;
            var hits = gridView.engineModel.gridBandHits(x, y, w, h, gridView.cellWidth, gridView.cellHeight, cols);
            gridView.engineModel.update_band_rows(hits);
        }
        onEmptyRightClicked: function (sceneX, sceneY) {
            if (gridView.hostWindow)
                gridView.hostWindow.openEmptyMenu(gridView.viewPane, sceneX, sceneY);
        }
        onEmptyLeftClicked: {
            if (gridView.viewPane)
                gridView.viewPane.clearSelection();
        }
    }

    delegate: Card {
        required property int index
        required property string name
        required property string path
        required property bool is_dir
        required property bool is_symlink
        required property string icon
        required property string system_icon
        required property bool thumbable
        required property string thumb_id
        required property string display_name
        required property bool starred
        required property string custom_icon
        required property string custom_icon_kind
        required property string custom_icon_name
        required property string custom_icon_weight
        required property string custom_icon_color
        required property bool selected

        viewPane: gridView.viewPane
        hostWindow: gridView.hostWindow
        engineModel: gridView.engineModel
        fileDragManager: gridView.fileDragManager

        itemIndex: index
        itemName: name
        itemPath: path
        itemIsDir: is_dir
        itemIsSymlink: is_symlink
        itemIcon: icon
        itemSystemIcon: system_icon
        itemCustomIcon: custom_icon
        itemCustomIconKind: custom_icon_kind
        itemCustomIconName: custom_icon_name
        itemCustomIconWeight: custom_icon_weight
        itemCustomIconColor: custom_icon_color
        useModelSelected: true
        itemSelected: selected
        itemThumbable: thumbable
        itemThumbId: thumb_id
        itemDisplayName: display_name
        itemStarred: starred
    }
}
