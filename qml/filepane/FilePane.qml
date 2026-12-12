import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.FilePane.Grid as FileGrid
import Loaf.FilePane.List as FileList
import Loaf.Components.Loaf as Loaf

// One file view (grid + list) bound to its own LoafEngine model. Used for
// every tab and for both sides of the split view.
//
// Selection is kept by *path* (not row number) so it survives rows being
// inserted or removed while the folder changes on disk.
Item {
    id: pane

    property alias engine: paneEngine
    readonly property var gridView: gridViewLoader.item
    readonly property var groupedListView: groupedListViewLoader.item
    readonly property var listView: listViewLoader.item ? listViewLoader.item.listView : null
    readonly property var groupedBgMouse: groupedListViewLoader.item ? groupedListViewLoader.item.bgMouse : null
    readonly property var listBgMouse: listViewLoader.item ? listViewLoader.item.bgMouse : null
    property bool isActive: true
    property bool closing: false
    property bool showHeader: true
    // Portal picker behavior: folders navigate, files are handed to the
    // picker through filePicked, and selection stays single when the
    // requesting app did not ask for multiple files.
    property bool pickerMode: false
    property bool pickerMultiple: false

    readonly property int selectedCount: paneEngine.selected_count
    readonly property bool compactHeader: width < 500
    readonly property real badgeWidthLimit: compactHeader ? width : Math.max(0, (width - 90) / 2)

    property string anchorPath: ""
    property string cursorPath: ""
    // Path whose name is being edited inline ("" = none).
    property string renamingPath: ""
    // Selected after the next load (new folder, pasted items, ...).
    property var pendingSelect: []
    property bool pendingRename: false

    readonly property var columnWidths: columnsController.columnWidths
    readonly property var visibleColumnKeys: columnsController.visibleColumnKeys
    readonly property var activeHeaderColumns: columnsController.activeHeaderColumns
    readonly property var allOptionalColumns: columnsController.allOptionalColumns

    property real animZoom: theme.zoom
    readonly property real zoom: animZoom
    // Only the icon follows the zoom: the padding and the two-line name keep
    // their size, so a bigger zoom makes the icons fill the cells.
    readonly property real chromeScale: Math.min(1, zoom)
    readonly property int iconBox: Math.round(46 * zoom)
    readonly property int cellW: Math.round(Math.max(124 * chromeScale, iconBox + 48))
    readonly property int cellH: Math.round(iconBox + 68 * chromeScale * theme.densityFactor)
    readonly property int sectionHeaderH: 36
    readonly property bool listHasDetail: paneEngine.location_kind === "recent" || paneEngine.location_kind === "starred" || paneEngine.location_kind === "trash" || paneEngine.location_kind === "search"
    readonly property int listRowH: Math.max(Math.round((listHasDetail ? 50 : 38) * Math.max(0.85, Math.min(1.3, zoom)) * theme.densityFactor), Math.ceil(theme.fs(13) + (listHasDetail ? theme.fs(10) + 20 : 18)))
    readonly property int iconSize: Math.round(42 * zoom)
    // Thumbnails are requested for the zoom being animated to, not every
    // step of the spring, so a zoom change loads each one once.
    readonly property int thumbBox: Math.round(46 * theme.zoom)

    signal activated
    signal filePicked(string path)

    Behavior on animZoom {
        enabled: theme.animate
        SpringAnimation {
            spring: theme.springFast
            damping: theme.springFastDamping
        }
    }

    function isSelected(path) {
        return paneEngine.selection_revision >= 0 && paneEngine.is_selected(path);
    }

    function formatCountWithSize(countText, sizeText, sizeState) {
        return LoafFormat.formatCountWithSize(countText, sizeText, sizeState);
    }

    function defaultColumnWidth(key) {
        return columnsController.defaultColumnWidth(key);
    }

    function colWidth(key) {
        return columnsController.colWidth(key);
    }

    function setColWidth(key, w, persist) {
        columnsController.setColWidth(key, w, persist);
    }

    function resetColWidth(key) {
        columnsController.resetColWidth(key);
    }

    function findColumnDef(key) {
        var def = columnsController.findColumnDef(key);
        return def && def.key !== undefined ? def : null;
    }

    function syncExtraColumns() {
        paneEngine.set_extra_columns(columnsController.extraColumnsJson);
    }

    function toggleColumn(key) {
        columnsController.toggleColumn(key);
    }

    function resetColumns() {
        columnsController.resetColumns();
    }

    function openHeaderColumnMenu(mx, my) {
        var items = [];
        var allCols = columnsController.allOptionalColumns;
        var visKeys = columnsController.visibleColumnKeys;
        for (var i = 0; i < allCols.length; ++i) {
            var c = allCols[i];
            if (!c.quick && visKeys.indexOf(c.key) === -1)
                continue;
            (function (col) {
                    var on = visKeys.indexOf(col.key) !== -1;
                    items.push({
                        text: col.label,
                        icon: on ? "check" : "",
                        checked: on,
                        action: function () {
                            pane.toggleColumn(col.key);
                        }
                    });
                })(c);
        }
        items.push({
            text: qsTr("More…"),
            icon: "sliders-horizontal",
            separatorBefore: true,
            action: function () {
                columnPickerDialogLoader.openWith("open", []);
            }
        });
        items.push({
            text: qsTr("Reset Default Columns"),
            icon: "arrow-counter-clockwise",
            action: function () {
                pane.resetColumns();
            }
        });
        headerColumnMenuLoader.cancelUnload();
        headerColumnMenuLoader.active = true;
        if (headerColumnMenuLoader.item) {
            headerColumnMenuLoader.item.model = items;
            headerColumnMenuLoader.item.openAt(mx, my);
        }
    }

    function isGroupedGrid() {
        return !isList() && paneEngine.group_by !== "none";
    }

    function updateVisualRows() {
        var gridCols = Math.max(1, Math.floor(stage.width / pane.cellW));
        paneEngine.set_grouped_layout_metrics(gridCols, cellH, pane.sectionHeaderH);
    }

    function trimSelection() {
        if (selectedCount === 0)
            return;
        paneEngine.trim_selection();
        if (cursorPath && !paneEngine.is_selected(cursorPath)) {
            var remaining = paneEngine.selected_paths();
            cursorPath = remaining.length > 0 ? remaining[remaining.length - 1] : "";
        }
        if (anchorPath && !paneEngine.is_selected(anchorPath)) {
            var remainingAnchor = paneEngine.selected_paths();
            anchorPath = remainingAnchor.length > 0 ? remainingAnchor[0] : "";
        }
    }

    function afterLoad() {
        if (pendingSelect.length > 0) {
            var found = [];
            for (var i = 0; i < pendingSelect.length; ++i) {
                if (paneEngine.row_of(pendingSelect[i]) >= 0)
                    found.push(pendingSelect[i]);
            }
            if (found.length > 0) {
                var first = found[0];
                paneEngine.select_paths(found);
                anchorPath = first;
                cursorPath = first;
                ensureVisible(paneEngine.row_of(first));
                if (pendingRename) {
                    var target = first;
                    Qt.callLater(function () {
                        pane.renamingPath = target;
                    });
                }
                pendingSelect = [];
                pendingRename = false;
            }
        } else {
            // Drop paths that vanished (deleted / renamed elsewhere).
            trimSelection();
        }
    }

    function selectedPaths() {
        return paneEngine.selected_paths();
    }

    function selectedItems() {
        return paneEngine.selected_items();
    }

    function clearSelection() {
        paneEngine.clear_selection();
        anchorPath = "";
        cursorPath = "";
    }

    function selectPaths(paths) {
        paneEngine.select_paths(paths || []);
        if (paths && paths.length > 0) {
            anchorPath = paths[0];
            cursorPath = paths[paths.length - 1];
        }
    }

    function selectAll() {
        paneEngine.select_all();
        if (paneEngine.item_count > 0) {
            anchorPath = paneEngine.path_at(0);
            cursorPath = paneEngine.path_at(paneEngine.item_count - 1);
        }
    }

    function invertSelection() {
        paneEngine.invert_selection();
    }

    function selectPattern(pattern) {
        paneEngine.select_pattern(pattern);
    }

    function cols() {
        return isList() ? 1 : Math.max(1, Math.floor(stage.width / pane.cellW));
    }

    function isList() {
        return paneEngine.view_mode === "list";
    }

    function previewAnchor() {
        var target = Overlay.overlay || window.contentItem;
        var idx = pane.cursorPath ? paneEngine.row_of(pane.cursorPath) : -1;
        if (idx < 0 && paneEngine.item_count > 0)
            idx = 0;
        if (idx < 0) {
            var center = pane.mapToItem(target, pane.width / 2, pane.height / 2);
            return {
                x: center.x - 60,
                y: center.y - 40,
                w: 120,
                h: 80
            };
        }

        if (isList() && listView) {
            var rowH = pane.listRowH;
            var ly = idx * (rowH + listView.spacing) - listView.contentY;
            var pt = listView.mapToItem(target, 40, ly);
            return {
                x: pt.x,
                y: pt.y,
                w: Math.min(listView.width - 80, 480),
                h: rowH
            };
        }

        if (isGroupedGrid() && groupedListView) {
            var m = paneEngine.grouped_rows_model.mapFile(idx);
            if (m && m.valid) {
                var cw = pane.cellW;
                var ch = pane.cellH;
                var gx = m.col * cw + 4;
                var gy = m.y + 4 - groupedListView.contentY;
                var gpt = groupedListView.mapToItem(target, gx, gy);
                return {
                    x: gpt.x,
                    y: gpt.y,
                    w: Math.max(40, cw - 8),
                    h: Math.max(40, ch - 8)
                };
            }
        }

        if (gridView) {
            var c = cols();
            var row = Math.floor(idx / c);
            var col = idx % c;
            var gridX = col * gridView.cellWidth - gridView.contentX;
            var gridY = row * gridView.cellHeight - gridView.contentY;
            var gridPt = gridView.mapToItem(target, gridX, gridY);
            return {
                x: gridPt.x,
                y: gridPt.y,
                w: gridView.cellWidth,
                h: gridView.cellHeight
            };
        }

        var fallback = pane.mapToItem(target, pane.width / 2, pane.height / 2);
        return {
            x: fallback.x - 60,
            y: fallback.y - 40,
            w: 120,
            h: 80
        };
    }

    function selectRow(row, ctrl, shift) {
        var p = paneEngine.path_at(row);
        if (!p)
            return;
        if (pickerMode && !pickerMultiple) {
            ctrl = false;
            shift = false;
        }
        if (shift) {
            var a = anchorPath ? paneEngine.row_of(anchorPath) : -1;
            if (a < 0)
                a = row;
            if (isList())
                paneEngine.select_range(a, row);
            else
                paneEngine.select_grid_rect(a, row, cols(), isGroupedGrid());
        } else if (ctrl) {
            paneEngine.toggle_selection(p);
            anchorPath = p;
        } else {
            paneEngine.select_single(p);
            anchorPath = p;
        }
        cursorPath = p;
    }

    function moveSelection(dx, dy, shift) {
        var n = paneEngine.item_count;
        if (n === 0)
            return;
        var c = cols();
        var cur = cursorPath ? paneEngine.row_of(cursorPath) : -1;
        var target;
        if (cur < 0) {
            target = 0;
        } else if (isList()) {
            target = cur + (dy !== 0 ? dy : dx);
        } else if (isGroupedGrid()) {
            target = paneEngine.grouped_rows_model.moveFile(cur, dx, dy, c);
        } else {
            target = cur + dx + dy * c;
        }
        target = Math.max(0, Math.min(n - 1, target));
        selectRow(target, false, shift);
        ensureVisible(target);
    }

    function ensureVisible(row) {
        if (row < 0)
            return;
        if (isList()) {
            if (listView)
                listView.positionViewAtIndex(row, ListView.Contain);
        } else if (isGroupedGrid()) {
            var m = paneEngine.grouped_rows_model.mapFile(row);
            if (m && m.valid && groupedListView)
                groupedListView.positionViewAtIndex(m.visualRow, ListView.Contain);
        } else if (gridView) {
            gridView.positionViewAtIndex(row, GridView.Contain);
        }
    }

    function selectFirstMatch(prefix) {
        var rows = paneEngine.rows_matching_list(prefix + "*");
        if (rows.length > 0) {
            selectRow(rows[0], false, false);
            ensureVisible(rows[0]);
        }
    }

    function startRename() {
        var paths = selectedPaths();
        if (paths.length === 1 && !paneEngine.read_only && paneEngine.location_kind !== "trash")
            renamingPath = paths[0];
    }

    function cancelRename() {
        renamingPath = "";
        window.defocusInputs();
    }

    function commitRename(path, newName) {
        renamingPath = "";
        // The editor took keyboard focus; give it back to the window's key
        // handler so arrows and type-to-filter keep working.
        window.defocusInputs();
        var oldName = path.substring(path.lastIndexOf("/") + 1);
        if (newName.trim().length === 0 || newName === oldName)
            return;
        var err = core.rename_item(path, newName);
        if (err.length > 0) {
            window.toast("error", err);
        } else if (paneEngine.location_kind !== "mtp") {
            var parent = path.substring(0, path.lastIndexOf("/"));
            pendingSelect = [parent + "/" + newName.trim()];
        }
    }

    function openRow(row) {
        var p = paneEngine.path_at(row);
        if (!p)
            return;
        var item = JSON.parse(paneEngine.item_json(row));
        if (pickerMode) {
            if (item.is_dir)
                paneEngine.set_path(item.path);
            else
                filePicked(item.path);
            return;
        }
        window.openItem(pane, item);
    }

    function openSelected() {
        var items = selectedItems();
        if (items.length === 1) {
            window.openItem(pane, items[0]);
        } else if (items.length > 1) {
            // Several files: open each (folders open as new tabs).
            for (var i = 0; i < items.length; ++i) {
                if (items[i].is_dir)
                    window.openInNewTab(items[i].path);
                else
                    window.openItem(pane, items[i]);
            }
        }
    }

    // Converts drop URLs to local paths (percent-decoded).
    function urlsToPaths(urls) {
        return NativeBridge.urlsToPaths(urls);
    }

    function handleDropOn(drop, destPath, mouseItem) {
        dragManager.hoverTarget = "";
        if (!drop.hasUrls || paneEngine.read_only)
            return;
        var paths = urlsToPaths(drop.urls).filter(function (p) {
            return p !== destPath;
        });
        if (paths.length === 0)
            return;
        var asCopy = (drop.source === dragProxy) ? dragManager.asCopy : ((drop.proposedAction === Qt.CopyAction) || !(drop.supportedActions & Qt.MoveAction));
        drop.accept(asCopy ? Qt.CopyAction : Qt.MoveAction);
        if (dragManager.isRmb) {
            var pt = mouseItem ? mouseItem.mapToItem(window.contentItem, drop.x, drop.y) : Qt.point(drop.x, drop.y);
            window.showRmbDropMenu(pt.x, pt.y, paths, destPath);
        } else {
            window.handleDrop(paths, destPath, asCopy);
        }
    }

    function dropTargetDir() {
        return paneEngine.location_kind === "dir" || (paneEngine.location_kind === "mtp" && !paneEngine.read_only) ? paneEngine.current_path : "";
    }

    onWidthChanged: updateVisualRows()
    onCellWChanged: updateVisualRows()
    onCellHChanged: updateVisualRows()
    // Apply right away when the items are already listed (the watcher may
    // have reloaded before the operation reported back).
    onPendingSelectChanged: {
        if (pendingSelect.length > 0 && !paneEngine.loading)
            Qt.callLater(afterLoad);
    }

    Component.onCompleted: {
        columnsController.initialize(paneEngine.all_columns_json());
        pane.syncExtraColumns();
        pane.updateVisualRows();
    }

    LoafEngine {
        id: paneEngine
        onCurrent_pathChanged: {
            if (typeof NativeBridge !== "undefined" && NativeBridge && "cancelScrollAnimation" in NativeBridge)
                NativeBridge.cancelScrollAnimation();
            pane.clearSelection();
            pane.renamingPath = "";
            // Pending selections belong to the folder they were made for.
            pane.pendingSelect = [];
            pane.pendingRename = false;
            if (theme.animate)
                enterAnim.restart();
        }
        onLoaded: pane.afterLoad()
        // Filtering and hidden-file toggles hide rows without a reload:
        // hidden items must not stay selected (Delete would hit them).
        onFilter_textChanged: Qt.callLater(pane.trimSelection)
        onShow_hiddenChanged: Qt.callLater(pane.trimSelection)
    }

    ListColumnsController {
        id: columnsController
        onColumnsChanged: pane.syncExtraColumns()
    }

    // Preserved as direct child of FilePane for tests/check-date-groups.py.
    Timer {
        id: midnightTimer
        property string lastDateKey: Qt.formatDate(new Date(), "yyyy-MM-dd")

        interval: 15000
        repeat: true
        running: pane.visible
        onTriggered: {
            var key = Qt.formatDate(new Date(), "yyyy-MM-dd");
            if (key !== lastDateKey) {
                if (paneEngine.group_by === "modified" || paneEngine.sort_by === "modified")
                    paneEngine.set_sort(paneEngine.sort_by, paneEngine.sort_ascending);
            }
            lastDateKey = key;
        }
    }

    ParallelAnimation {
        id: enterAnim
        NumberAnimation {
            target: stage
            property: "opacity"
            from: 0.25
            to: 1.0
            duration: 170
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: stageShift
            property: "y"
            from: 10
            to: 0
            duration: 190
            easing.type: Easing.OutCubic
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 12

        // Title, item count and selection count.
        FilePaneHeader {
            visible: pane.showHeader
            Layout.fillWidth: true
            appTheme: theme
            engineModel: paneEngine
            compactHeader: pane.compactHeader
            badgeWidthLimit: pane.badgeWidthLimit
            selectedCount: pane.selectedCount
        }

        Item {
            id: stage
            Layout.fillWidth: true
            Layout.fillHeight: true
            onWidthChanged: pane.updateVisualRows()
            transform: Translate {
                id: stageShift
                y: 0
            }

            FilePaneSelectionOverlay {
                id: selectionCanvas
                appTheme: theme
                viewPane: pane
                engineModel: paneEngine
                gridView: pane.gridView
                groupedListView: pane.groupedListView
                listView: pane.listView
                selectedCount: pane.selectedCount
                isListMode: pane.isList()
                isGroupedGridMode: pane.isGroupedGrid()
                cellW: pane.cellW
                cellH: pane.cellH
                listRowH: pane.listRowH
                sectionHeaderH: pane.sectionHeaderH
            }

            FilePaneEmptyState {
                appTheme: theme
                engineModel: paneEngine
            }

            DropArea {
                id: emptyDrop
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: function (drop) {
                    if (dragManager.hoverTarget.length > 0 || pane.dropTargetDir().length === 0)
                        return;
                    pane.handleDropOn(drop, pane.dropTargetDir(), emptyDrop);
                }
            }

            Loader {
                id: gridViewLoader
                readonly property bool wantActive: !pane.isList() && !pane.isGroupedGrid()
                readonly property bool wantModel: !pane.closing && (wantActive || visible)

                anchors.fill: parent
                z: 1
                visible: opacity > 0.01
                opacity: wantActive ? 1.0 : 0.0
                scale: wantActive ? 1.0 : 0.97
                enabled: visible
                active: false

                Component.onCompleted: {
                    if (wantModel)
                        active = true;
                }
                onWantModelChanged: {
                    if (wantModel) {
                        gridViewUnload.stop();
                        active = true;
                    } else if (active) {
                        gridViewUnload.restart();
                    }
                }
                onLoaded: {
                    if (pane.selectedCount > 0)
                        selectionCanvas.scheduleRepaint();
                }

                Behavior on opacity {
                    enabled: theme.animate
                    NumberAnimation {
                        duration: 190
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on scale {
                    enabled: theme.animate
                    SpringAnimation {
                        spring: theme.springFast
                        damping: theme.springFastDamping
                    }
                }

                Timer {
                    id: gridViewUnload
                    interval: 80
                    onTriggered: {
                        if (!gridViewLoader.wantModel)
                            gridViewLoader.active = false;
                    }
                }

                sourceComponent: Component {
                    FileGrid.View {
                        appTheme: theme
                        viewPane: pane
                        hostWindow: window
                        engineModel: paneEngine
                        fileDragManager: dragManager
                        wantModel: gridViewLoader.wantModel
                        cellW: pane.cellW
                        cellH: pane.cellH
                    }
                }
            }

            Loader {
                id: groupedListViewLoader
                readonly property bool wantActive: pane.isGroupedGrid()
                readonly property bool wantModel: !pane.closing && (wantActive || visible)

                anchors.fill: parent
                z: 1
                visible: opacity > 0.01
                opacity: wantActive ? 1.0 : 0.0
                scale: wantActive ? 1.0 : 0.97
                enabled: visible
                active: false

                Component.onCompleted: {
                    if (wantModel)
                        active = true;
                }
                onWantModelChanged: {
                    if (wantModel) {
                        groupedListViewUnload.stop();
                        active = true;
                    } else if (active) {
                        groupedListViewUnload.restart();
                    }
                }
                onLoaded: {
                    if (pane.selectedCount > 0)
                        selectionCanvas.scheduleRepaint();
                }

                Timer {
                    id: groupedListViewUnload
                    interval: 80
                    onTriggered: {
                        if (!groupedListViewLoader.wantModel)
                            groupedListViewLoader.active = false;
                    }
                }

                sourceComponent: Component {
                    FileGroupedGridView {
                        appTheme: theme
                        viewPane: pane
                        hostWindow: window
                        engineModel: paneEngine
                        fileDragManager: dragManager
                        wantModel: groupedListViewLoader.wantModel
                        cellW: pane.cellW
                        cellH: pane.cellH
                        sectionHeaderH: pane.sectionHeaderH
                        zoom: pane.zoom
                    }
                }
            }

            Loader {
                id: listViewLoader
                readonly property bool wantActive: pane.isList()
                readonly property bool wantModel: !pane.closing && (wantActive || visible)

                anchors.fill: parent
                z: 1
                visible: opacity > 0.01
                opacity: wantActive ? 1.0 : 0.0
                scale: wantActive ? 1.0 : 0.97
                enabled: visible
                active: false

                Component.onCompleted: {
                    if (wantModel)
                        active = true;
                }
                onWantModelChanged: {
                    if (wantModel) {
                        listViewUnload.stop();
                        active = true;
                    } else if (active) {
                        listViewUnload.restart();
                    }
                }
                onLoaded: {
                    if (pane.selectedCount > 0)
                        selectionCanvas.scheduleRepaint();
                }

                Behavior on opacity {
                    enabled: theme.animate
                    NumberAnimation {
                        duration: 190
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on scale {
                    enabled: theme.animate
                    SpringAnimation {
                        spring: theme.springFast
                        damping: theme.springFastDamping
                    }
                }

                Timer {
                    id: listViewUnload
                    interval: 80
                    onTriggered: {
                        if (!listViewLoader.wantModel)
                            listViewLoader.active = false;
                    }
                }

                sourceComponent: Component {
                    FileList.View {
                        appTheme: theme
                        viewPane: pane
                        hostWindow: window
                        engineModel: paneEngine
                        columnsController: columnsController
                        fileDragManager: dragManager
                        wantModel: listViewLoader.wantModel
                        isListActive: pane.isList()
                        paneWidth: pane.width
                        listRowH: pane.listRowH
                        sectionHeaderH: pane.sectionHeaderH
                        onColumnMenuRequested: function (sceneX, sceneY) {
                            pane.openHeaderColumnMenu(sceneX, sceneY);
                        }
                    }
                }
            }
        }
    }

    LazyOverlayLoader {
        id: headerColumnMenuLoader
        sourceComponent: Component {
            Loaf.Menu {
                id: headerColumnMenu
                parent: Overlay.overlay
                model: []
                menuMinWidth: 210
            }
        }
    }

    LazyOverlayLoader {
        id: columnPickerDialogLoader
        sourceComponent: Component {
            ColumnPickerDialog {
                appTheme: theme
                columnsController: columnsController
            }
        }
    }
}
