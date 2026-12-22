pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.App.Search as Search
import Loaf.App.Toolbar as Toolbar

// Main window top toolbar: Admin badge, navigation pill, tab/window pill, shared PathBar,
// SearchBar, View segmented button pair, and Trash empty chip.
RowLayout {
    id: toolbar

    required property Theme appTheme
    required property LoafCore coreBackend
    required property var engine
    required property string activeView
    required property bool isAuxView
    required property string searchScope
    required property real hostWidth
    required property string settingsUrlText
    required property string settingsTabLabel
    required property bool viewMenuOpen
    required property bool emptyTrashArmed
    property bool terminalVisible: false
    property alias isEditingPath: pathBar.editing

    readonly property alias pathBar: pathBar
    readonly property alias searchBar: searchBar
    readonly property alias searchInput: searchBar.searchInput
    readonly property alias viewAnchorItem: viewBtnGroup.viewAnchorItem
    readonly property bool toolbarButtonHasFocus: newTabToolbarButton.activeFocus || newWindowToolbarButton.activeFocus || refreshToolbarButton.activeFocus

    signal backRequested
    signal forwardRequested
    signal refreshRequested
    signal newTabRequested
    signal newWindowRequested
    signal startPathEditRequested
    signal commitPathEditRequested(string rawPath)
    signal cancelPathEditRequested
    signal defocusInputsRequested
    signal pathBarContextRequested(real sceneX, real sceneY)
    signal crumbClicked(string path)
    signal crumbMiddleClicked(string path)
    signal crumbContextRequested(string path, real sceneX, real sceneY)
    signal crumbDropped(var drop, string destPath, Item dropAreaItem)
    signal showFilesRequested
    signal escapeSearchRequested
    signal searchDownRequested
    signal searchActivateRequested
    signal searchSettingsRequested(real sceneX, real sceneY)
    signal toggleViewModeRequested
    signal toggleViewMenuRequested
    signal toggleTerminalRequested
    signal emptyTrashRequested
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)

    spacing: toolbar.hostWidth < 760 ? 8 : 10

    Rectangle {
        id: adminBadge
        visible: NativeBridge.isAdmin
        Layout.preferredWidth: adminRow.implicitWidth + 24
        Layout.preferredHeight: 42
        radius: toolbar.appTheme.pillRadius(width, height)
        color: toolbar.appTheme.dangerContainer
        RowLayout {
            id: adminRow
            anchors.centerIn: parent
            spacing: 8
            Loaf.Icon {
                name: "shield-check"
                size: 18
                color: toolbar.appTheme.danger
            }
            Text {
                text: qsTr("Admin")
                color: toolbar.appTheme.danger
                font.pixelSize: toolbar.appTheme.fs(14)
                font.bold: true
            }
        }
    }

    Rectangle {
        id: navChip
        readonly property bool canBack: toolbar.engine.can_go_back || toolbar.isAuxView || toolbar.engine.is_searching_everywhere
        readonly property bool canForward: toolbar.engine.can_go_forward && !toolbar.isAuxView && !toolbar.engine.is_searching_everywhere
        readonly property bool showBack: toolbar.appTheme.toolbarOperations !== "hidden"
        readonly property bool showForward: toolbar.appTheme.toolbarOperations === "always" || (toolbar.appTheme.toolbarOperations === "auto" && canForward)
        readonly property bool showRefresh: toolbar.activeView === "files" || toolbar.activeView === "pc"
        readonly property int actionCount: (showBack ? 1 : 0) + (showForward ? 1 : 0) + (showRefresh ? 1 : 0)

        visible: actionCount > 0
        Layout.preferredHeight: 42
        Layout.preferredWidth: actionCount === 1 ? 44 : (36 * actionCount + 10)
        Layout.minimumWidth: Layout.preferredWidth
        radius: toolbar.appTheme.pillRadius(width, height)
        color: toolbar.appTheme.backdropSurface(toolbar.appTheme.surfaceContainer)
        border.width: 1
        border.color: toolbar.appTheme.outlineAlpha(toolbar.appTheme.outlineVariant)
        opacity: (canBack || canForward || showRefresh) ? 1.0 : 0.45

        Behavior on border.color {
            enabled: toolbar.appTheme.animate
            ColorAnimation {
                duration: toolbar.appTheme.durationFast
            }
        }

        RowLayout {
            anchors.centerIn: parent
            spacing: 2
            TopIconButton {
                visible: navChip.showBack
                iconName: "caret-left"
                systemIcon: "go-previous-symbolic"
                enabled: navChip.canBack
                accessibleName: qsTr("Back")
                onClicked: toolbar.backRequested()
            }
            TopIconButton {
                visible: navChip.showForward
                enabled: navChip.canForward
                iconName: "caret-right"
                systemIcon: "go-next-symbolic"
                accessibleName: qsTr("Forward")
                onClicked: toolbar.forwardRequested()
            }
            TopIconButton {
                id: refreshToolbarButton
                visible: navChip.showRefresh
                iconName: "arrow-clockwise"
                systemIcon: "view-refresh-symbolic"
                accessibleName: qsTr("Refresh")
                activeFocusOnTab: true
                Keys.onSpacePressed: clicked()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: toolbar.refreshRequested()
            }
        }
    }

    Rectangle {
        id: windowTabsChip
        visible: toolbar.appTheme.showNewTabButton || toolbar.appTheme.showNewWindowButton
        Layout.preferredHeight: 42
        Layout.preferredWidth: (toolbar.appTheme.showNewTabButton && toolbar.appTheme.showNewWindowButton) ? 82 : 44
        Layout.minimumWidth: Layout.preferredWidth
        radius: toolbar.appTheme.pillRadius(width, height)
        color: toolbar.appTheme.backdropSurface(toolbar.appTheme.surfaceContainer)
        border.width: 1
        border.color: toolbar.appTheme.outlineAlpha(toolbar.appTheme.outlineVariant)

        Behavior on border.color {
            enabled: toolbar.appTheme.animate
            ColorAnimation {
                duration: toolbar.appTheme.durationFast
            }
        }

        RowLayout {
            anchors.centerIn: parent
            spacing: 2
            TopIconButton {
                id: newTabToolbarButton
                visible: toolbar.appTheme.showNewTabButton
                iconName: "tabs"
                systemIcon: "tab-new-symbolic"
                accessibleName: qsTr("New tab (Ctrl+T)")
                activeFocusOnTab: true
                Keys.onSpacePressed: clicked()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: toolbar.newTabRequested()
            }
            TopIconButton {
                id: newWindowToolbarButton
                visible: toolbar.appTheme.showNewWindowButton
                iconName: "app-window"
                systemIcon: "window-new-symbolic"
                accessibleName: qsTr("New window (Ctrl+N)")
                activeFocusOnTab: true
                Keys.onSpacePressed: clicked()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()
                onClicked: toolbar.newWindowRequested()
            }
        }
    }

    PathBar {
        id: pathBar
        Layout.fillWidth: true
        Layout.minimumWidth: 140
        Layout.preferredHeight: 42
        appTheme: toolbar.appTheme
        editIconName: toolbar.activeView === "pc" ? (toolbar.coreBackend.device_type === "laptop" ? "laptop" : "desktop") : (toolbar.activeView === "settings" ? "gear" : (toolbar.engine.location_kind === "search" ? "magnifying-glass" : "folder"))
        readOnlyText: toolbar.activeView === "pc" ? "pc://" : (toolbar.activeView === "settings" ? toolbar.settingsUrlText : ((toolbar.engine.location_kind === "dir" || toolbar.engine.location_kind === "archive" || toolbar.engine.location_kind === "mtp") ? toolbar.engine.current_path : toolbar.engine.location_kind + "://"))
        breadcrumbsJson: toolbar.engine.breadcrumbs_json
        showFileBreadcrumbs: toolbar.activeView === "files"
        nonFileView: toolbar.activeView !== "files" ? toolbar.activeView : ""
        nonFileIconName: toolbar.coreBackend.device_type === "laptop" ? "laptop" : "desktop"
        nonFileLabel: toolbar.activeView === "pc" ? (toolbar.coreBackend.pc_name || toolbar.coreBackend.hostname || qsTr("This PC")) : toolbar.settingsTabLabel
        acceptRightClick: true
        acceptMiddleClick: true
        acceptDrop: true
        allowForwardCrumbClick: true
        completionHandler: function (text) {
            return toolbar.coreBackend.complete_path(text, toolbar.engine.show_hidden);
        }
        onStartEditRequested: toolbar.startPathEditRequested()
        onCommitEditRequested: function (rawPath) {
            toolbar.commitPathEditRequested(rawPath);
        }
        onCancelEditRequested: toolbar.cancelPathEditRequested()
        onBarClicked: toolbar.defocusInputsRequested()
        onBarContextRequested: function (sceneX, sceneY) {
            toolbar.pathBarContextRequested(sceneX, sceneY);
        }
        onCrumbClicked: function (path) {
            toolbar.crumbClicked(path);
        }
        onCrumbMiddleClicked: function (path) {
            toolbar.crumbMiddleClicked(path);
        }
        onCrumbContextRequested: function (path, sceneX, sceneY) {
            toolbar.crumbContextRequested(path, sceneX, sceneY);
        }
        onCrumbDropped: function (drop, destPath, dropAreaItem) {
            toolbar.crumbDropped(drop, destPath, dropAreaItem);
        }
    }

    Search.Bar {
        id: searchBar
        appTheme: toolbar.appTheme
        engine: toolbar.engine
        activeView: toolbar.activeView
        searchScope: toolbar.searchScope
        hostWidth: toolbar.hostWidth
        onShowFilesRequested: toolbar.showFilesRequested()
        onEscapeToViewRequested: toolbar.escapeSearchRequested()
        onDownToListRequested: toolbar.searchDownRequested()
        onActivateSelectionRequested: toolbar.searchActivateRequested()
        onSearchSettingsRequested: function (sceneX, sceneY) {
            toolbar.searchSettingsRequested(sceneX, sceneY);
        }
    }

    Toolbar.ViewModeGroup {
        id: viewBtnGroup
        visible: toolbar.activeView === "files"
        appTheme: toolbar.appTheme
        viewMode: toolbar.engine.view_mode
        viewMenuOpen: toolbar.viewMenuOpen
        hostWidth: toolbar.hostWidth
        onToggleViewModeRequested: toolbar.toggleViewModeRequested()
        onToggleViewMenuRequested: toolbar.toggleViewMenuRequested()
        onTooltipShowRequested: function (anchor, text) {
            toolbar.tooltipShowRequested(anchor, text);
        }
        onTooltipHideRequested: function (anchor) {
            toolbar.tooltipHideRequested(anchor);
        }
    }

    Rectangle {
        id: terminalToggleChip
        visible: toolbar.activeView === "files"
        Layout.preferredHeight: 42
        Layout.preferredWidth: 42
        Layout.minimumWidth: 42
        radius: toolbar.appTheme.pillRadius(width, height)
        color: toolbar.terminalVisible ? toolbar.appTheme.secondaryContainer : (termChipMouse.containsMouse ? toolbar.appTheme.hoverOverlay : toolbar.appTheme.backdropSurface(toolbar.appTheme.surfaceContainer))
        border.width: 1
        border.color: toolbar.terminalVisible ? toolbar.appTheme.primary : toolbar.appTheme.outlineAlpha(toolbar.appTheme.outlineVariant)

        Behavior on color {
            enabled: toolbar.appTheme.animate
            ColorAnimation {
                duration: toolbar.appTheme.durationFast
            }
        }
        Behavior on border.color {
            enabled: toolbar.appTheme.animate
            ColorAnimation {
                duration: toolbar.appTheme.durationFast
            }
        }

        Loaf.Icon {
            anchors.centerIn: parent
            name: "terminal-window"
            size: 18
            color: toolbar.terminalVisible ? toolbar.appTheme.secondaryContainerFg : toolbar.appTheme.textMain
        }

        MouseArea {
            id: termChipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onEntered: toolbar.tooltipShowRequested(terminalToggleChip, qsTr("Integrated terminal (%1)").arg(toolbar.appTheme.shortcutFor("toggleTerminal")))
            onExited: toolbar.tooltipHideRequested(terminalToggleChip)
            onClicked: toolbar.toggleTerminalRequested()
        }
    }

    Toolbar.TrashActionChip {
        visible: toolbar.activeView === "files" && toolbar.engine.location_kind === "trash" && toolbar.engine.item_count > 0
        appTheme: toolbar.appTheme
        hostWidth: toolbar.hostWidth
        emptyTrashArmed: toolbar.emptyTrashArmed
        onEmptyTrashRequested: toolbar.emptyTrashRequested()
    }
}
