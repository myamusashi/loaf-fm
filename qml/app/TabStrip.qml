pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Reorderable, drop-accepting tab strip for main.qml.
ListView {
    id: tabStrip

    required property Theme appTheme
    required property LoafCore coreBackend
    required property var tabs
    required property int currentTab
    required property string activeView
    required property bool splitView
    required property string pane0DirName
    required property string pane1DirName
    required property bool pane0Active
    required property bool pane1Active
    property var resolveTabDestinationFn: null
    property var handleTabDropFn: null

    property int pressedTab: -1
    property int insertionIndex: -1
    property bool reordering: false
    readonly property bool visualReorder: tabStrip.reordering && !tabStrip.appTheme.lowPower
    property real pressX: 0
    property real grabOffset: 0
    property real pointerX: 0
    property real pointerY: 0

    signal tabActivated(int index, bool focusRightPane)
    signal tabCloseRequested(int index)
    signal tabMoved(int fromIndex, int toIndex)
    signal newTabRequested

    visible: tabStrip.tabs.length > 1
    orientation: ListView.Horizontal
    spacing: 8
    clip: true
    model: tabStrip.tabs.length
    Accessible.role: Accessible.PageTabList
    // The native wheel filter scrolls this strip; pointer drags reorder tabs.
    interactive: false
    boundsBehavior: Flickable.StopAtBounds
    // Keep the mouse grabber alive while edge scrolling virtualizes other tabs.
    currentIndex: pressedTab

    function cancelReorder(): void {
        reordering = false;
        pressedTab = -1;
        insertionIndex = -1;
    }

    function beginReorder(index: int, x: real, y: real): void {
        NativeBridge.cancelScrollAnimation();
        var item = itemAtIndex(index);
        grabOffset = item ? x + contentX - item.x : 0;
        pressedTab = index;
        pressX = pointerX = x;
        pointerY = y;
    }

    function updateInsertion(): void {
        var pos = Math.max(0, Math.min(width, pointerX)) + contentX;
        insertionIndex = tabStrip.tabs.length;
        for (var i = 0; i < count; ++i) {
            var item = itemAtIndex(i);
            if (item && pos < item.x + item.width / 2) {
                insertionIndex = i;
                break;
            }
        }
    }

    function updateReorder(x: real, y: real, threshold: real): void {
        if (pressedTab < 0)
            return;
        pointerX = x;
        pointerY = y;
        if (!reordering && Math.abs(x - pressX) > threshold)
            reordering = true;
        if (reordering)
            updateInsertion();
    }

    function dragOffset(index: int, itemX: real, itemWidth: real): real {
        if (!visualReorder)
            return 0;
        if (index === pressedTab) {
            var left = Math.max(0, Math.min(Math.max(0, width - itemWidth), pointerX - grabOffset));
            return left + contentX - itemX;
        }
        var dragged = itemAtIndex(pressedTab);
        var gap = dragged ? dragged.width + spacing : 0;
        var to = insertionIndex > pressedTab ? insertionIndex - 1 : insertionIndex;
        if (index > pressedTab && index <= to)
            return -gap;
        if (index >= to && index < pressedTab)
            return gap;
        return 0;
    }

    function finishReorder(): void {
        if (reordering && pointerY >= -12 && pointerY <= height + 12) {
            var to = insertionIndex > pressedTab ? insertionIndex - 1 : insertionIndex;
            tabStrip.tabMoved(pressedTab, to);
        }
        cancelReorder();
    }

    // Keep itemAtIndex lookups in JS; qmlcachegen miscompiles QQuickItem* QVariant bindings.
    function insertionEdge(): real {
        var next = itemAtIndex(insertionIndex);
        var last = itemAtIndex(count - 1);
        return next ? next.x - spacing / 2 : (last ? last.x + last.width + spacing / 2 : 0);
    }

    onCountChanged: cancelReorder()
    onVisibleChanged: {
        if (!visible)
            cancelReorder();
    }

    Shortcut {
        sequence: "Escape"
        enabled: tabStrip.reordering
        onActivated: tabStrip.cancelReorder()
    }

    Timer {
        interval: 16
        repeat: true
        running: tabStrip.reordering && tabStrip.pointerY >= -12 && tabStrip.pointerY <= tabStrip.height + 12 && (tabStrip.pointerX < 28 || tabStrip.pointerX > tabStrip.width - 28)
        onTriggered: {
            var step = tabStrip.pointerX < 28 ? -12 : 12;
            var limit = Math.max(tabStrip.originX, tabStrip.originX + tabStrip.contentWidth - tabStrip.width);
            tabStrip.contentX = Math.max(tabStrip.originX, Math.min(limit, tabStrip.contentX + step));
            tabStrip.updateInsertion();
        }
    }

    Rectangle {
        id: tabInsertionMarker
        parent: tabStrip
        visible: tabStrip.reordering && !tabStrip.visualReorder
        width: 3
        height: tabStrip.height - 4
        y: 2
        radius: tabStrip.appTheme.pillRadius(width, height)
        color: tabStrip.appTheme.primary
        z: 1
        x: visible ? Math.max(0, Math.min(tabStrip.width - width, tabStrip.insertionEdge() - tabStrip.contentX)) : 0
    }

    add: Transition {
        enabled: tabStrip.appTheme.animate
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 0.0
                to: 1.0
                duration: 200
            }
            NumberAnimation {
                property: "scale"
                from: 0.7
                to: 1.0
                duration: 220
                easing.type: Easing.OutBack
            }
        }
    }
    displaced: Transition {
        enabled: tabStrip.appTheme.animate
        NumberAnimation {
            properties: "x,y"
            duration: 200
            easing.type: Easing.OutCubic
        }
    }

    delegate: Rectangle {
        id: tabDelegate
        required property int index
        readonly property bool visualDragSource: tabStrip.visualReorder && tabStrip.pressedTab === index
        readonly property bool current: index === tabStrip.currentTab
        readonly property bool isSplit: current ? tabStrip.splitView : !!(tabStrip.tabs[index] && tabStrip.tabs[index].split)
        readonly property string pcLabel: tabStrip.coreBackend.pc_name || tabStrip.coreBackend.hostname || qsTr("This PC")
        readonly property string leftName: current ? (tabStrip.activeView === "settings" ? qsTr("Settings") : (tabStrip.activeView === "pc" ? pcLabel : tabStrip.pane0DirName)) : (tabStrip.tabs[index] && tabStrip.tabs[index].view === "pc" ? pcLabel : (tabStrip.tabs[index] ? (tabStrip.tabs[index].title || qsTr("Tab")) : ""))
        readonly property string rightName: current ? (tabStrip.pane1DirName.length > 0 ? tabStrip.pane1DirName : (tabStrip.tabs[index] ? tabStrip.tabs[index].rightTitle || qsTr("Split") : qsTr("Split"))) : (tabStrip.tabs[index] ? (tabStrip.tabs[index].rightTitle || qsTr("Split")) : qsTr("Split"))

        opacity: tabStrip.reordering && !tabStrip.visualReorder && tabStrip.pressedTab === index ? 0.55 : 1
        z: visualDragSource ? 2 : 0
        width: isSplit ? Math.min(380, Math.max(220, tabLeftMetrics.advanceWidth + tabRightMetrics.advanceWidth + 88)) : Math.min(240, Math.max(120, tabLeftMetrics.advanceWidth + 84))
        height: 34
        radius: tabStrip.appTheme.pillRadius(width, height)
        border.width: 1
        border.color: (current || visualDragSource) ? tabStrip.appTheme.primary : tabStrip.appTheme.outlineAlpha(tabStrip.appTheme.outlineVariant)
        color: visualDragSource ? (current ? tabStrip.appTheme.secondaryContainer : tabStrip.appTheme.surfaceContainerHigh) : (current ? tabStrip.appTheme.backdropSurface(tabStrip.appTheme.secondaryContainer) : (tabMouse.containsMouse ? tabStrip.appTheme.hoverOverlay : tabStrip.appTheme.backdropSurface(tabStrip.appTheme.surfaceContainer)))

        transform: Translate {
            x: tabStrip.dragOffset(tabDelegate.index, tabDelegate.x, tabDelegate.width)
            Behavior on x {
                enabled: tabStrip.appTheme.animate && tabStrip.visualReorder && !tabDelegate.visualDragSource
                NumberAnimation {
                    duration: tabStrip.appTheme.durationFast
                    easing.type: Easing.OutCubic
                }
            }
        }

        Behavior on border.width {
            enabled: tabStrip.appTheme.animate
            NumberAnimation {
                duration: tabStrip.appTheme.durationFast
            }
        }
        Behavior on width {
            enabled: tabStrip.appTheme.animate && !tabStrip.reordering
            NumberAnimation {
                duration: 160
                easing.type: Easing.OutCubic
            }
        }
        Behavior on color {
            enabled: tabStrip.appTheme.animate && !tabStrip.reordering
            ColorAnimation {
                duration: tabStrip.appTheme.durationFast
            }
        }

        TextMetrics {
            id: tabLeftMetrics
            text: tabDelegate.leftName
            font: tabLeftLabel.font
        }
        TextMetrics {
            id: tabRightMetrics
            text: tabDelegate.rightName
            font: tabRightLabel.font
        }

        MouseArea {
            id: tabMouse
            property bool suppressClick: false

            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton
            preventStealing: true
            cursorShape: tabStrip.reordering ? Qt.ClosedHandCursor : Qt.PointingHandCursor
            onPressed: function (m) {
                suppressClick = false;
                if (m.button === Qt.LeftButton) {
                    var point = mapToItem(tabStrip, m.x, m.y);
                    tabStrip.beginReorder(tabDelegate.index, point.x, point.y);
                }
            }
            onPositionChanged: function (m) {
                if (pressed && (pressedButtons & Qt.LeftButton)) {
                    var point = mapToItem(tabStrip, m.x, m.y);
                    tabStrip.updateReorder(point.x, point.y, drag.threshold);
                    if (tabStrip.reordering)
                        suppressClick = true;
                }
            }
            onReleased: function (m) {
                if (m.button === Qt.LeftButton)
                    tabStrip.finishReorder();
            }
            onCanceled: {
                suppressClick = true;
                tabStrip.cancelReorder();
            }
            onClicked: function (m) {
                if (suppressClick)
                    return;
                if (m.button === Qt.MiddleButton) {
                    tabStrip.tabCloseRequested(tabDelegate.index);
                    return;
                }
                var right = tabDelegate.isSplit && mapToItem(tabDelegate, m.x, m.y).x > tabRightLabel.mapToItem(tabDelegate, 0, 0).x;
                tabStrip.tabActivated(tabDelegate.index, right);
            }
        }

        DropArea {
            id: tabDrop
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: function (drop) {
                if (typeof tabStrip.resolveTabDestinationFn !== "function" || typeof tabStrip.handleTabDropFn !== "function") {
                    drop.accept(Qt.IgnoreAction);
                    return;
                }
                var isRight = tabDelegate.isSplit && mapToItem(tabDelegate, drop.x, drop.y).x > tabRightLabel.mapToItem(tabDelegate, 0, 0).x;
                var dest = tabStrip.resolveTabDestinationFn(tabDelegate.index, isRight);
                if (!dest) {
                    drop.accept(Qt.IgnoreAction);
                    return;
                }
                var paths = NativeBridge.urlsToPaths(drop.urls).filter(function (p) {
                    return p !== dest;
                });
                if (paths.length === 0) {
                    drop.accept(Qt.IgnoreAction);
                    return;
                }
                var pt = tabDrop.mapToItem(Window.contentItem, drop.x, drop.y);
                tabStrip.handleTabDropFn(drop, paths, dest, pt.x, pt.y);
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 6
            spacing: 6

            Loaf.Icon {
                name: tabDelegate.current ? (tabStrip.activeView === "settings" ? "gear" : (tabStrip.activeView === "pc" ? "desktop" : (tabDelegate.isSplit ? "columns" : "folder"))) : (tabStrip.tabs[tabDelegate.index] && tabStrip.tabs[tabDelegate.index].view === "settings" ? "gear" : (tabStrip.tabs[tabDelegate.index] && tabStrip.tabs[tabDelegate.index].view === "pc" ? "desktop" : (tabDelegate.isSplit ? "columns" : "folder")))
                size: 14
                color: tabDelegate.current ? tabStrip.appTheme.secondaryContainerFg : tabStrip.appTheme.textMuted
            }
            Item {
                Layout.fillWidth: true
                height: parent.height
                Text {
                    id: tabLeftLabel
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    text: tabDelegate.leftName
                    color: tabDelegate.current ? tabStrip.appTheme.secondaryContainerFg : tabStrip.appTheme.textMain
                    font.pixelSize: tabStrip.appTheme.fs(12)
                    font.bold: tabDelegate.current && (!tabDelegate.isSplit || tabStrip.pane0Active)
                    font.weight: tabStrip.appTheme.fw(tabDelegate.current && (!tabDelegate.isSplit || tabStrip.pane0Active))
                    font.family: tabStrip.appTheme.fontFamily
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                visible: tabDelegate.isSplit
                width: 1
                height: 16
                color: tabDelegate.current ? tabStrip.appTheme.secondaryContainerFg : tabStrip.appTheme.outlineAlpha(tabStrip.appTheme.outlineVariant)
                opacity: 0.35
            }
            Item {
                visible: tabDelegate.isSplit
                Layout.fillWidth: true
                height: parent.height
                Text {
                    id: tabRightLabel
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    text: tabDelegate.rightName
                    color: tabDelegate.current ? tabStrip.appTheme.secondaryContainerFg : tabStrip.appTheme.textMain
                    font.pixelSize: tabStrip.appTheme.fs(12)
                    font.bold: tabDelegate.current && tabDelegate.isSplit && tabStrip.pane1Active
                    font.weight: tabStrip.appTheme.fw(tabDelegate.current && tabDelegate.isSplit && tabStrip.pane1Active)
                    font.family: tabStrip.appTheme.fontFamily
                    elide: Text.ElideRight
                }
            }

            TopIconButton {
                iconName: "x"
                small: true
                accessibleName: qsTr("Close tab")
                onClicked: tabStrip.tabCloseRequested(tabDelegate.index)
            }
        }
    }

    footer: Item {
        width: 40
        height: 34
        TopIconButton {
            anchors.centerIn: parent
            iconName: "plus"
            accessibleName: qsTr("New tab")
            onClicked: tabStrip.newTabRequested()
        }
    }
}
