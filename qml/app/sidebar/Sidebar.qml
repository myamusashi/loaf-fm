import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components

// Navigation rail: This PC, Recent, Starred, user folders, GTK bookmarks,
// drives, network places and Trash, driven incrementally by CSidebarModel.
Rectangle {
    id: rail

    property bool expanded: false
    property real expandedWidth: {
        var v = Number(theme.readSetting("sidebarWidth"));
        return (isFinite(v) && v >= 160 && v <= 420) ? v : 200;
    }
    property bool resizing: false
    // Portal picker: Settings, This PC, Recent, Starred and Trash have no
    // meaning there and are hidden.
    property bool pickerMode: false
    // Id of the highlighted entry ("pc", "settings", "home", "bookmark:/x", ...).
    property string activeId: ""
    property var focusedButton: null
    property bool pendingScrollToActive: false

    readonly property bool keyboardHasFocus: focusedButton !== null && focusedButton.activeFocus
    readonly property var places: sidebarModel.places
    readonly property var drives: sidebarModel.drives
    readonly property var entries: sidebarModel.entries
    readonly property var trashPlace: sidebarModel.trashPlace
    readonly property bool showTrash: !pickerMode && (!theme.hideTrashWhenEmpty || (typeof core !== "undefined" && core && !core.trash_empty) || (typeof dragManager !== "undefined" && dragManager && dragManager.active))

    signal placeClicked(var place, bool newTab)
    signal driveClicked(var drive, bool newTab)
    signal settingsClicked
    signal placeMenuRequested(var place, real x, real y)
    signal driveMenuRequested(var drive, real x, real y)
    signal sidebarMenuRequested(real x, real y)

    radius: theme.radiusXl
    color: theme.backdropSurface(theme.surfaceContainer)
    border.width: 1
    border.color: theme.outlineAlpha(theme.outlineVariant)
    clip: true
    implicitWidth: expanded ? expandedWidth : 68
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Sidebar")

    function rebuildEntries() {
        if (typeof core === "undefined" || !core)
            return;
        sidebarModel.rebuild(core.places_json || "[]", core.drives_json || "[]", rail.pickerMode, theme.sidebarShowInternalDrives, theme.sidebarHiddenDrives || {}, theme.sidebarCollapsedSections || {}, theme.sidebarCustomTabs || []);
    }

    function evaluateDrop(dropEvent) {
        var paths = window.urlsToPaths(dropEvent.urls);
        var asCopy = (dropEvent.source === dragProxy) ? dragManager.asCopy : (dropEvent.proposedAction === Qt.CopyAction);
        return {
            paths: paths,
            asCopy: asCopy
        };
    }

    function showTooltip(anchor, text) {
        if (typeof tooltip !== "undefined")
            tooltip.show(anchor, text);
    }

    function hideTooltip(anchor) {
        if (typeof tooltip !== "undefined")
            tooltip.hide(anchor);
    }

    function updateTooltip(anchor, text) {
        if (typeof tooltip !== "undefined" && tooltip.target === anchor && tooltip.tipText !== text)
            tooltip.show(anchor, text);
    }

    function isRowFullyVisible(rowIndex) {
        var it = placeList.itemAtIndex(rowIndex);
        if (!it)
            return false;
        var p = it.mapToItem(rail, 0, 0);
        var listTop = placeList.mapToItem(rail, 0, 0).y;
        var listBottom = listTop + placeList.height;
        return p.y >= listTop - 0.5 && p.y + it.height <= listBottom + 0.5;
    }

    function ensureActiveVisible() {
        if (!rail.activeId || rail.activeId.length === 0 || rail.activeId === "settings" || rail.activeId === "trash") {
            rail.pendingScrollToActive = false;
            rail.updateHighlight();
            return;
        }
        var rowIndex = sidebarModel.indexOfId(rail.activeId);
        if (rowIndex < 0 || placeList.height <= 0 || rowIndex >= placeList.count) {
            rail.updateHighlight();
            return;
        }
        rail.pendingScrollToActive = false;
        if (!rail.isRowFullyVisible(rowIndex)) {
            placeList.cancelFlick();
            placeList.positionViewAtIndex(rowIndex, ListView.Contain);
            placeList.forceLayout();
            if (!rail.isRowFullyVisible(rowIndex)) {
                placeList.positionViewAtIndex(rowIndex, ListView.Contain);
                placeList.forceLayout();
            }
        }
        rail.updateHighlight();
    }

    function updateHighlight() {
        if (!rail.activeId || rail.activeId.length === 0) {
            selectionHighlight.targetY = -100;
            selectionHighlight.targetHeight = 44;
            return;
        }
        if (rail.activeId === "settings") {
            var pt = settingsBtn.mapToItem(rail, 0, 0);
            selectionHighlight.targetY = pt.y;
            selectionHighlight.targetHeight = settingsBtn.height;
            return;
        }
        if (rail.activeId === "trash" && rail.showTrash) {
            var ptTrash = trashContainer.mapToItem(rail, 0, 0);
            selectionHighlight.targetY = ptTrash.y;
            selectionHighlight.targetHeight = trashContainer.height;
            return;
        }
        var rowIndex = sidebarModel.indexOfId(rail.activeId);
        if (rowIndex >= 0) {
            var it = placeList.itemAtIndex(rowIndex);
            if (it) {
                // Measure the unscaled delegate and clamp to the viewport so pressed scaling or edge scroll keeps the highlight.
                var p = it.mapToItem(rail, 0, 0);
                var listTop = placeList.mapToItem(rail, 0, 0).y;
                var listBottom = listTop + placeList.height;
                var visibleTop = Math.max(p.y, listTop);
                var visibleBottom = Math.min(p.y + it.height, listBottom);
                if (visibleBottom <= visibleTop) {
                    selectionHighlight.targetY = -100;
                    selectionHighlight.targetHeight = 44;
                } else {
                    selectionHighlight.targetY = visibleTop;
                    selectionHighlight.targetHeight = visibleBottom - visibleTop;
                }
                return;
            }
        }
        selectionHighlight.targetY = -100;
        selectionHighlight.targetHeight = 44;
    }

    onPickerModeChanged: {
        rail.pendingScrollToActive = true;
        rebuildEntries();
        Qt.callLater(rail.ensureActiveVisible);
    }
    onActiveIdChanged: {
        rail.pendingScrollToActive = true;
        Qt.callLater(rail.ensureActiveVisible);
    }
    onShowTrashChanged: Qt.callLater(updateHighlight)
    onExpandedChanged: {
        // Layout needs time to reflow after expand/collapse before mapToItem is accurate.
        Qt.callLater(updateHighlight);
        expandSettleTimer.restart();
    }
    // Re-run on every frame of the width animation so the highlight keeps up.
    onWidthChanged: Qt.callLater(updateHighlight)
    Component.onCompleted: {
        rail.pendingScrollToActive = true;
        rebuildEntries();
        Qt.callLater(rail.ensureActiveVisible);
    }

    Behavior on implicitWidth {
        enabled: theme.animate && !rail.resizing
        NumberAnimation {
            duration: 160
            easing.type: Easing.OutCubic
        }
    }

    SidebarModel {
        id: sidebarModel
        onEntriesChanged: {
            if (rail.pendingScrollToActive)
                Qt.callLater(rail.ensureActiveVisible);
            else
                Qt.callLater(rail.updateHighlight);
        }
    }

    // After the sidebar width animation settles, re-sync the highlight position.
    // The animation is 160 ms (OutCubic); firing at ~170 ms catches the final layout.
    Timer {
        id: expandSettleTimer
        interval: 170
        repeat: false
        onTriggered: rail.updateHighlight()
    }

    Connections {
        target: core
        function onPlaces_jsonChanged() {
            rail.rebuildEntries();
        }
        function onDrives_jsonChanged() {
            rail.rebuildEntries();
        }
    }

    Connections {
        target: theme
        function onSidebarShowInternalDrivesChanged() {
            rail.rebuildEntries();
        }
        function onSidebarHiddenDrivesChanged() {
            rail.rebuildEntries();
        }
        function onSidebarCollapsedSectionsChanged() {
            rail.rebuildEntries();
        }
        function onSidebarCustomTabsChanged() {
            rail.rebuildEntries();
        }
    }

    SidebarResizeHandle {
        id: resizeHandle
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        z: 50
        visible: rail.expanded
        appTheme: theme
        referenceParent: rail.parent
        currentWidth: rail.expandedWidth
        onResizingChanged: rail.resizing = resizing
        onWidthChangedByDrag: function (newWidth) {
            rail.expandedWidth = newWidth;
        }
        onResizeFinished: function (finalWidth) {
            theme.writeSetting("sidebarWidth", String(finalWidth));
        }
    }

    // Right-click empty area of the sidebar to expand/collapse or customize.
    MouseArea {
        anchors.fill: parent
        z: 0
        acceptedButtons: Qt.RightButton
        onClicked: function (mouse) {
            var p = mapToItem(Window.contentItem, mouse.x, mouse.y);
            rail.sidebarMenuRequested(p.x, p.y);
        }
    }

    // Selection highlight that slides between places, Trash and Settings.
    Rectangle {
        id: selectionHighlight
        property real targetHeight: 44
        property real targetY: -100

        z: 1
        x: 12
        width: rail.expanded ? (rail.width - 24) : 44
        height: targetHeight
        radius: theme.scaledRadius(22)
        color: theme.primaryContainer
        visible: opacity > 0.01
        opacity: targetY >= 0 ? 1.0 : 0.0
        y: targetY

        Behavior on y {
            enabled: theme.animate && !placeList.moving && !placeList.flicking
            // OutBack NumberAnimation paces with the display refresh while keeping the overshoot bounce.
            NumberAnimation {
                duration: theme.durationNormal
                easing.type: Easing.OutBack
                easing.overshoot: 1.4
            }
        }
        Behavior on height {
            enabled: theme.animate && !placeList.moving && !placeList.flicking
            // Track height at display refresh without overflowing viewport clip during scroll.
            NumberAnimation {
                duration: theme.durationFast
                easing.type: Easing.OutCubic
            }
        }
        Behavior on width {
            enabled: theme.animate
            // Match the sidebar width transition so expand and collapse move together.
            NumberAnimation {
                duration: 160
                easing.type: Easing.OutCubic
            }
        }
        Behavior on opacity {
            enabled: theme.animate
            NumberAnimation {
                duration: 100
                easing.type: Easing.OutCubic
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 14
        anchors.bottomMargin: 14
        spacing: 8
        z: 2

        SidebarHeaderToggle {
            id: headerToggleItem
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            appTheme: theme
            expanded: rail.expanded
            onToggleRequested: rail.expanded = !rail.expanded
            onContextMenuRequested: function (sourceItem, localX, localY) {
                var p = sourceItem.mapToItem(Window.contentItem, localX, localY);
                rail.sidebarMenuRequested(p.x, p.y);
            }
        }

        // No rule here: the first section's divider separates the header.
        ListView {
            id: placeList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            model: sidebarModel
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                width: 6
            }

            onContentYChanged: Qt.callLater(rail.updateHighlight)
            onCountChanged: {
                if (rail.pendingScrollToActive)
                    Qt.callLater(rail.ensureActiveVisible);
                else
                    Qt.callLater(rail.updateHighlight);
            }
            onHeightChanged: {
                if (rail.pendingScrollToActive && placeList.height > 0)
                    Qt.callLater(rail.ensureActiveVisible);
                else
                    Qt.callLater(rail.updateHighlight);
            }
            Component.onCompleted: {
                if (rail.pendingScrollToActive)
                    Qt.callLater(rail.ensureActiveVisible);
                else
                    Qt.callLater(rail.updateHighlight);
            }

            delegate: Item {
                id: entry
                required property var entryData
                required property int index
                readonly property var modelData: entry.entryData
                readonly property bool isSection: entry.entryData.kind === "section"
                readonly property bool isDevice: entry.entryData.kind === "device"
                readonly property bool isCustomPlace: entry.entryData.kind === "custom_place"
                readonly property Item button: entry.isSection ? null : rowLoader.item

                width: placeList.width
                height: entry.isSection ? 18 : 44

                Component.onCompleted: {
                    if (entry.entryData && entry.entryData.id === rail.activeId)
                        Qt.callLater(rail.updateHighlight);
                }

                Loader {
                    id: rowLoader
                    anchors.fill: parent
                    sourceComponent: entry.isSection ? sectionDividerComponent : railButtonComponent

                    Component {
                        id: sectionDividerComponent
                        SidebarSectionDivider {
                            appTheme: theme
                            title: entry.entryData.title || ""
                            collapsed: theme.isSectionCollapsed(entry.entryData.sectionKey)
                            customSection: entry.entryData.isCustom === true
                            onToggleCollapsedRequested: theme.toggleSectionCollapsed(entry.entryData.sectionKey)
                            onUrlsDropped: function (urls) {
                                var paths = window.urlsToPaths(urls);
                                for (var i = 0; i < paths.length; ++i) {
                                    theme.addCustomTabItem(entry.entryData.sectionKey, {
                                        path: paths[i]
                                    });
                                }
                            }
                            onTooltipShowRequested: function (anchor, text) {
                                rail.showTooltip(anchor, text);
                            }
                            onTooltipHideRequested: function (anchor) {
                                rail.hideTooltip(anchor);
                            }
                        }
                    }

                    Component {
                        id: railButtonComponent
                        SidebarRailButton {
                            readonly property bool isNetworkEntry: entry.entryData.kind === "smb" || entry.entryData.kind === "network"
                            readonly property bool isConnectedNetwork: isNetworkEntry && entry.entryData.connected === true

                            appTheme: theme
                            entryData: entry.entryData
                            iconName: entry.entryData.icon || "folder"
                            systemIcon: entry.entryData.system_icon || ""
                            label: theme.resolveRustMessage(entry.entryData.name)
                            showLabel: rail.expanded
                            selected: rail.activeId === entry.entryData.id
                            connected: isConnectedNetwork
                            dimmed: entry.isDevice ? (entry.entryData.drive.provider !== "mtp" && !entry.entryData.drive.is_mounted) : entry.entryData.missing === true || (isNetworkEntry && !isConnectedNetwork)
                            dropPath: entry.isDevice ? (entry.entryData.drive.is_mounted ? entry.entryData.path : "") : ((entry.entryData.kind === "place" || entry.entryData.kind === "bookmark" || entry.isCustomPlace || isConnectedNetwork) ? entry.entryData.path : "")
                            accessibleName: label + (entry.isDevice && entry.entryData.drive.provider !== "mtp" && !entry.entryData.drive.is_mounted ? " (" + qsTr("unmounted") + ")" : (isNetworkEntry ? " (" + (isConnectedNetwork ? qsTr("connected") : qsTr("disconnected")) + ")" : ""))
                            dropEvaluator: function (dropEvent) {
                                return rail.evaluateDrop(dropEvent);
                            }
                            onFocusEntered: function (button) {
                                rail.focusedButton = button;
                                placeList.positionViewAtIndex(entry.index, ListView.Contain);
                            }
                            onFocusExited: function (button) {
                                if (rail.focusedButton === button)
                                    rail.focusedButton = null;
                            }
                            onClicked: {
                                if (entry.isDevice)
                                    rail.driveClicked(entry.entryData.drive, false);
                                else
                                    rail.placeClicked(entry.entryData, false);
                            }
                            onMiddleClicked: {
                                if (entry.isDevice)
                                    rail.driveClicked(entry.entryData.drive, true);
                                else
                                    rail.placeClicked(entry.entryData, true);
                            }
                            onContextMenuRequested: function (sourceItem, localX, localY) {
                                var p = sourceItem.mapToItem(Window.contentItem, localX, localY);
                                if (entry.isDevice)
                                    rail.driveMenuRequested(entry.entryData.drive, p.x, p.y);
                                else
                                    rail.placeMenuRequested(entry.entryData, p.x, p.y);
                            }
                            onFilesDropped: function (paths, asCopy, d) {
                                if (dropPath.length > 0) {
                                    if (dragManager.isRmb) {
                                        var pt = mapToItem(Window.contentItem, d.x, d.y);
                                        window.showRmbDropMenu(pt.x, pt.y, paths, dropPath);
                                    } else {
                                        window.handleDrop(paths, dropPath, asCopy);
                                    }
                                }
                            }
                            onTooltipShowRequested: function (anchor, text) {
                                rail.showTooltip(anchor, text);
                            }
                            onTooltipHideRequested: function (anchor) {
                                rail.hideTooltip(anchor);
                            }
                            onTooltipUpdateRequested: function (anchor, text) {
                                rail.updateTooltip(anchor, text);
                            }
                        }
                    }
                }
            }

            // Drop a folder on the empty part of the rail to bookmark it.
            footer: Item {
                width: placeList.width
                height: 48
                DropArea {
                    anchors.fill: parent
                    keys: ["text/uri-list"]
                    onDropped: function (drop) {
                        var paths = window.urlsToPaths(drop.urls);
                        for (var i = 0; i < paths.length; ++i)
                            core.add_bookmark(paths[i]);
                        drop.accept(Qt.LinkAction);
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 8
                        radius: theme.radiusL
                        color: "transparent"
                        border.width: parent.containsDrag ? 2 : 0
                        border.color: theme.primary
                        Text {
                            visible: parent.parent.containsDrag && rail.expanded
                            anchors.centerIn: parent
                            text: qsTr("Add to sidebar")
                            color: theme.primary
                            font.pixelSize: theme.fs(11)
                        }
                    }
                }
            }
        }

        // Trash, pinned above Settings.
        Item {
            id: trashContainer
            Layout.fillWidth: true
            Layout.preferredHeight: rail.showTrash ? 44 : 0
            visible: Layout.preferredHeight > 0.01
            clip: true
            opacity: rail.showTrash ? 1.0 : 0.0

            Behavior on Layout.preferredHeight {
                enabled: theme.animate
                SpringAnimation {
                    spring: theme.springFast
                    damping: theme.springFastDamping
                }
            }
            Behavior on opacity {
                enabled: theme.animate
                NumberAnimation {
                    duration: 180
                    easing.type: Easing.OutCubic
                }
            }

            SidebarRailButton {
                id: trashButton
                anchors.fill: parent
                appTheme: theme
                iconName: "trash"
                systemIcon: "user-trash-symbolic"
                label: qsTr("Trash")
                showLabel: rail.expanded
                selected: rail.activeId === "trash"
                accessibleName: qsTr("Trash")
                acceptsTrashDrop: true
                emptyTrashAction: true
                trashEmpty: typeof core !== "undefined" && core ? core.trash_empty : true
                dropEvaluator: function (dropEvent) {
                    return rail.evaluateDrop(dropEvent);
                }
                onFocusEntered: function (button) {
                    rail.focusedButton = button;
                }
                onFocusExited: function (button) {
                    if (rail.focusedButton === button)
                        rail.focusedButton = null;
                }
                onClicked: rail.placeClicked(rail.trashPlace, false)
                onMiddleClicked: rail.placeClicked(rail.trashPlace, true)
                onEmptyTrashRequested: window.confirmEmptyTrash()
                onContextMenuRequested: function (sourceItem, localX, localY) {
                    var p = sourceItem.mapToItem(Window.contentItem, localX, localY);
                    rail.placeMenuRequested(rail.trashPlace, p.x, p.y);
                }
                onFilesDropped: function (paths, asCopy, d) {
                    if (dragManager.isRmb) {
                        var pt = mapToItem(Window.contentItem, d.x, d.y);
                        window.showRmbDropMenu(pt.x, pt.y, paths, "trash");
                    } else {
                        core.trash_items(JSON.stringify(paths));
                    }
                }
                onTooltipShowRequested: function (anchor, text) {
                    rail.showTooltip(anchor, text);
                }
                onTooltipHideRequested: function (anchor) {
                    rail.hideTooltip(anchor);
                }
                onTooltipUpdateRequested: function (anchor, text) {
                    rail.updateTooltip(anchor, text);
                }
            }
        }

        SidebarRailButton {
            id: settingsBtn
            visible: !rail.pickerMode
            Layout.fillWidth: true
            appTheme: theme
            iconName: "gear"
            systemIcon: "preferences-system-symbolic"
            label: qsTr("Settings")
            showLabel: rail.expanded
            selected: rail.activeId === "settings"
            accessibleName: qsTr("Settings")
            onFocusEntered: function (button) {
                rail.focusedButton = button;
            }
            onFocusExited: function (button) {
                if (rail.focusedButton === button)
                    rail.focusedButton = null;
            }
            onClicked: rail.settingsClicked()
            onTooltipShowRequested: function (anchor, text) {
                rail.showTooltip(anchor, text);
            }
            onTooltipHideRequested: function (anchor) {
                rail.hideTooltip(anchor);
            }
        }
    }
}
