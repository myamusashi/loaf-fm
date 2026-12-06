pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme

// Connects FilePane scroll/layout/selection signals to CSelectionOverlayItem's C++ geometry computation.
SelectionOverlay {
    id: selectionCanvas

    required property Theme appTheme
    required property var viewPane
    required property LoafEngine engineModel
    required property var gridView
    required property var groupedListView
    required property var listView
    required property int selectedCount
    required property bool isListMode
    required property bool isGroupedGridMode
    required property int cellW
    required property int cellH
    required property int listRowH
    required property int sectionHeaderH

    anchors.fill: parent
    z: 0
    fillColor: selectionCanvas.appTheme.secondaryContainer
    cornerRadius: selectionCanvas.appTheme.scaledRadius(selectionCanvas.isListMode ? 11 : 18)

    function requestPaint(): void {
        paintSelection();
    }

    function scheduleRepaint(): void {
        repaintTimer.restart();
    }

    // Canvas styles need CSS strings; preserved for dead-code cleanup in 6.7e.
    function cssColor(c: color): string {
        return "rgba(" + Math.round(c.r * 255) + "," + Math.round(c.g * 255) + "," + Math.round(c.b * 255) + "," + c.a + ")";
    }

    function paintSelection(): void {
        if (selectionCanvas.selectedCount <= 0) {
            selectionCanvas.clearRectangles();
            return;
        }
        if (selectionCanvas.isListMode) {
            var lv = selectionCanvas.listView;
            if (!lv) {
                selectionCanvas.clearRectangles();
                return;
            }
            var rowH = selectionCanvas.listRowH;
            var topY = lv.contentY;
            var bottomY = topY + lv.height;
            var first = -1;
            var last = -1;
            if (lv.height > 0 && lv.width > 0) {
                var step = Math.max(8, Math.min(20, Math.floor(rowH / 2)));
                var probeX = Math.min(10, lv.width / 2);
                var maxScanY = Math.min(bottomY, lv.originY + lv.contentHeight);
                for (var py = topY; py <= maxScanY; py += step) {
                    var hit = lv.indexAt(probeX, py);
                    if (hit >= 0) {
                        first = hit;
                        break;
                    }
                }
                if (first >= 0) {
                    for (var py2 = Math.max(topY, maxScanY - 1); py2 >= topY; py2 -= step) {
                        var hit2 = lv.indexAt(probeX, py2);
                        if (hit2 >= 0) {
                            last = hit2;
                            break;
                        }
                    }
                    if (last < first)
                        last = first;
                }
            }
            var materializedYs = {};
            if (first >= 0 && last >= first) {
                var lo = Math.max(0, first - 1);
                var hi = Math.min(selectionCanvas.engineModel.item_count - 1, last + 1);
                for (var i = lo; i <= hi; ++i) {
                    var del = lv.itemAtIndex(i);
                    if (del)
                        materializedYs[String(i)] = del.y;
                }
            }
            selectionCanvas.updateListSelection(selectionCanvas.engineModel, rowH, lv.spacing, selectionCanvas.sectionHeaderH, lv.y, lv.width, lv.contentY, lv.originY, lv.height, first, last, materializedYs);
            return;
        }
        if (selectionCanvas.isGroupedGridMode) {
            var glv = selectionCanvas.groupedListView;
            if (!glv) {
                selectionCanvas.clearRectangles();
                return;
            }
            selectionCanvas.updateGroupedGridSelection(selectionCanvas.engineModel, selectionCanvas.cellW, selectionCanvas.cellH, glv.contentY, selectionCanvas.height);
            return;
        }
        var gv = selectionCanvas.gridView;
        if (!gv) {
            selectionCanvas.clearRectangles();
            return;
        }
        var cols = selectionCanvas.viewPane ? selectionCanvas.viewPane.cols() : 1;
        selectionCanvas.updateGridSelection(selectionCanvas.engineModel, cols, gv.cellWidth, gv.cellHeight, gv.contentX, gv.contentY, selectionCanvas.height);
    }

    onListRowHChanged: {
        if (selectionCanvas.isListMode && selectionCanvas.selectedCount > 0)
            selectionCanvas.requestPaint();
    }

    Component.onCompleted: requestPaint()

    Connections {
        target: selectionCanvas.appTheme
        function onCornerRadiusChanged() {
            selectionCanvas.requestPaint();
        }
    }

    Connections {
        target: selectionCanvas.engineModel
        function onSelection_changed() {
            // Always repaint here: it is the only way the overlay learns selection became empty.
            selectionCanvas.requestPaint();
        }
        function onView_modeChanged() {
            if (selectionCanvas.selectedCount > 0) {
                selectionCanvas.requestPaint();
                repaintTimer.restart();
            }
        }
        function onCurrent_pathChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onGroup_byChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onGroup_ascendingChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onFilter_textChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onModelReset() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onItem_countChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onLayoutChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
    }

    // Scrolling and resizing repaint only when something is selected.
    Connections {
        target: selectionCanvas.gridView
        enabled: selectionCanvas.selectedCount > 0 && target !== null
        function onContentYChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onContentXChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onWidthChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onCountChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onCellWidthChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
        function onCellHeightChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
    }

    Connections {
        target: selectionCanvas.groupedListView
        enabled: selectionCanvas.selectedCount > 0 && target !== null
        function onContentYChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onWidthChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onCountChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
    }

    Connections {
        target: selectionCanvas.listView
        enabled: selectionCanvas.selectedCount > 0 && target !== null
        function onContentYChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onOriginYChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onYChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onWidthChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onHeightChanged() {
            if (selectionCanvas.selectedCount > 0)
                selectionCanvas.requestPaint();
        }
        function onCountChanged() {
            if (selectionCanvas.selectedCount > 0)
                repaintTimer.restart();
        }
    }

    // Rows settle a frame or two after the model changes, so paint once delegates settle.
    Timer {
        id: repaintTimer
        interval: 40
        repeat: false
        onTriggered: selectionCanvas.requestPaint()
    }
}
