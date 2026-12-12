pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.FilePane.List as FileList

// Tabular list view with sortable/resizable header, section headers, and rubber-band marquee selection.
Item {
    id: listContainer

    required property Theme appTheme
    required property var viewPane
    required property var hostWindow
    required property LoafEngine engineModel
    required property ListColumnsController columnsController
    required property var fileDragManager
    required property bool wantModel
    required property bool isListActive
    required property real paneWidth
    required property int listRowH
    required property int sectionHeaderH

    readonly property alias listView: listView
    readonly property alias bgMouse: listBgMouse

    signal columnMenuRequested(real sceneX, real sceneY)

    anchors.fill: parent

    Header {
        id: listHeader
        visible: listContainer.isListActive
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        appTheme: listContainer.appTheme
        engineModel: listContainer.engineModel
        columnsController: listContainer.columnsController
        paneWidth: listContainer.paneWidth
        onSortRequested: function (columnKey, defaultAsc) {
            if (listContainer.hostWindow && listContainer.hostWindow.viewPrefs)
                listContainer.hostWindow.viewPrefs.sortBy(columnKey, defaultAsc);
        }
        onColumnMenuRequested: function (sceneX, sceneY) {
            listContainer.columnMenuRequested(sceneX, sceneY);
        }
    }

    ListView {
        id: listView
        z: 1
        anchors.top: listHeader.bottom
        anchors.topMargin: 8
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        spacing: 4
        clip: true
        cacheBuffer: listContainer.appTheme.lowPower ? 0 : 200
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        model: listContainer.wantModel ? listContainer.engineModel : null
        section.property: listContainer.engineModel.group_by !== "none" ? "group_label" : ""
        section.criteria: ViewSection.FullString
        Accessible.role: Accessible.List
        Accessible.name: listContainer.engineModel.current_dir_name

        section.delegate: Item {
            id: sectionDelegate
            required property string section
            width: listView.width
            height: listContainer.sectionHeaderH
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 6
                anchors.bottomMargin: 4
                spacing: 8
                Text {
                    text: sectionDelegate.section
                    font.pixelSize: listContainer.appTheme.fs(12)
                    font.bold: true
                    color: listContainer.appTheme.textMuted
                }
                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: listContainer.appTheme.outlineAlpha(listContainer.appTheme.outlineVariant)
                    opacity: 0.5
                }
            }
        }

        add: Transition {
            enabled: listContainer.appTheme.animate
            NumberAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: 180
                easing.type: Easing.OutCubic
            }
        }
        displaced: Transition {
            enabled: listContainer.appTheme.animate
            NumberAnimation {
                property: "y"
                duration: 200
                easing.type: Easing.OutCubic
            }
        }

        ScrollBar.vertical: Loaf.ScrollBar {
            id: listScroll
            policy: ScrollBar.AsNeeded
        }

        WheelHandler {
            target: null
            acceptedModifiers: Qt.ControlModifier
            onWheel: function (event) {
                if (listContainer.hostWindow && listContainer.hostWindow.viewPrefs)
                    listContainer.hostWindow.viewPrefs.zoom(event.angleDelta.y > 0 ? 1 : -1);
            }
        }

        RubberBandArea {
            id: listBgMouse
            appTheme: listContainer.appTheme
            engineModel: listContainer.engineModel
            flickable: listView
            bandColor: Qt.rgba(listContainer.appTheme.primary.r, listContainer.appTheme.primary.g, listContainer.appTheme.primary.b, listContainer.appTheme.isDark ? 0.22 : 0.16)
            respectOriginY: true
            onBackgroundPressed: {
                if (listContainer.viewPane)
                    listContainer.viewPane.activated();
                if (listContainer.hostWindow)
                    listContainer.hostWindow.defocusInputs();
            }
            onBandRectChanged: function (x, y, w, h) {
                if (listContainer.engineModel.item_count <= 0 || x >= listView.width || x + w < 0) {
                    listContainer.engineModel.update_band_rows([]);
                    return;
                }
                var materializedYs = {};
                var rowH = listContainer.listRowH;
                var step = Math.max(8, Math.min(20, Math.floor(rowH / 2)));
                var probeX = Math.min(10, listView.width / 2);
                var scanTop = Math.max(y, listView.contentY);
                var scanBot = Math.min(y + h, listView.contentY + listView.height);
                var hitFirst = -1;
                var hitLast = -1;
                for (var py = scanTop; py <= scanBot; py += step) {
                    var idx = listView.indexAt(probeX, py);
                    if (idx >= 0) {
                        if (hitFirst < 0)
                            hitFirst = idx;
                        hitLast = idx;
                    }
                }
                if (scanBot >= scanTop) {
                    var endIdx = listView.indexAt(probeX, scanBot);
                    if (endIdx >= 0) {
                        if (hitFirst < 0)
                            hitFirst = endIdx;
                        hitLast = Math.max(hitLast, endIdx);
                    }
                }
                if (hitFirst >= 0) {
                    for (var m = hitFirst; m <= hitLast; ++m) {
                        var del = listView.itemAtIndex(m);
                        if (del)
                            materializedYs[String(m)] = del.y;
                    }
                }
                var hits = listContainer.engineModel.listBandHits(y, h, rowH, listView.spacing, listContainer.sectionHeaderH, listView.originY, materializedYs);
                listContainer.engineModel.update_band_rows(hits);
            }
            onEmptyRightClicked: function (sceneX, sceneY) {
                if (listContainer.hostWindow)
                    listContainer.hostWindow.openEmptyMenu(listContainer.viewPane, sceneX, sceneY);
            }
            onEmptyLeftClicked: function (mouseX, mouseY, modifiers) {
                if (!listContainer.viewPane)
                    return;
                var index = listView.indexAt(mouseX, mouseY);
                if (index >= 0)
                    listContainer.viewPane.selectRow(index, !!(modifiers & Qt.ControlModifier), !!(modifiers & Qt.ShiftModifier));
                else
                    listContainer.viewPane.clearSelection();
            }
            onEmptyDoubleClicked: function (mouseX, mouseY, button) {
                var index = listView.indexAt(mouseX, mouseY);
                if (button === Qt.LeftButton && index >= 0 && listContainer.viewPane)
                    listContainer.viewPane.openRow(index);
            }
        }

        footer: Item {
            width: listView.width
            height: 80
        }

        delegate: FileList.Row {
            width: listView.width
            height: listContainer.listRowH
            appTheme: listContainer.appTheme
            viewPane: listContainer.viewPane
            hostWindow: listContainer.hostWindow
            engineModel: listContainer.engineModel
            columnsController: listContainer.columnsController
            fileDragManager: listContainer.fileDragManager
        }
    }
}
