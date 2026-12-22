pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.App.Search as Search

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
    readonly property alias viewAnchorItem: viewTextView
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

    // M3E segmented pair: one pill silhouette, two independent buttons.
    Rectangle {
        id: viewBtnGroup
        visible: toolbar.activeView === "files"
        Layout.preferredHeight: 42
        Layout.preferredWidth: 42 + 1 + viewTextRow.implicitWidth + 20
        Layout.minimumWidth: 42 + 1 + viewTextRow.implicitWidth + 20
        radius: toolbar.appTheme.pillRadius(width, height)
        color: toolbar.appTheme.backdropSurface(toolbar.appTheme.surfaceContainer)
        border.width: viewIconBtn.activeFocus || viewTextView.activeFocus ? 2 : 1
        border.color: viewIconBtn.activeFocus || viewTextView.activeFocus ? toolbar.appTheme.primary : toolbar.appTheme.outlineAlpha(toolbar.appTheme.outlineVariant)
        clip: true

        RowLayout {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 0

            Rectangle {
                id: viewIconBtn
                Layout.fillHeight: true
                Layout.preferredWidth: 42
                Layout.minimumWidth: 42
                color: "transparent"
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Toggle view mode")
                Accessible.onPressAction: toolbar.toggleViewModeRequested()
                Keys.onReturnPressed: toolbar.toggleViewModeRequested()
                Keys.onEnterPressed: toolbar.toggleViewModeRequested()
                Keys.onSpacePressed: function (event) {
                    toolbar.toggleViewModeRequested();
                    event.accepted = true;
                }

                Rectangle {
                    x: 0
                    y: 0
                    width: viewIconBtn.height
                    height: viewIconBtn.height
                    radius: toolbar.appTheme.pillRadius(width, height)
                    color: viewIconArea.containsMouse || viewIconArea.pressed ? toolbar.appTheme.secondaryContainer : "transparent"
                }
                Rectangle {
                    x: viewIconBtn.height / 2
                    y: 0
                    width: viewIconBtn.width - viewIconBtn.height / 2
                    height: viewIconBtn.height
                    radius: toolbar.appTheme.radiusS
                    color: viewIconArea.containsMouse || viewIconArea.pressed ? toolbar.appTheme.secondaryContainer : "transparent"
                }

                Loaf.Icon {
                    anchors.centerIn: parent
                    name: toolbar.engine.view_mode === "list" ? "list" : "squares-four"
                    size: 16
                    color: viewIconArea.containsMouse || viewIconArea.pressed ? toolbar.appTheme.secondaryContainerFg : toolbar.appTheme.primary
                }

                MouseArea {
                    id: viewIconArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: toolbar.tooltipShowRequested(viewIconBtn, viewIconBtn.Accessible.name)
                    onExited: toolbar.tooltipHideRequested(viewIconBtn)
                    onClicked: toolbar.toggleViewModeRequested()
                }
            }

            Rectangle {
                id: viewSeam
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                color: toolbar.appTheme.outlineAlpha(toolbar.appTheme.outlineVariant)
            }

            Rectangle {
                id: viewTextView
                Layout.fillHeight: true
                Layout.preferredWidth: viewTextRow.implicitWidth + 20
                Layout.minimumWidth: viewTextRow.implicitWidth + 20
                color: "transparent"
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("View options")
                Accessible.onPressAction: toolbar.toggleViewMenuRequested()
                Keys.onReturnPressed: toolbar.toggleViewMenuRequested()
                Keys.onEnterPressed: toolbar.toggleViewMenuRequested()
                Keys.onSpacePressed: function (event) {
                    toolbar.toggleViewMenuRequested();
                    event.accepted = true;
                }

                Rectangle {
                    x: viewTextView.width - viewTextView.height
                    y: 0
                    width: viewTextView.height
                    height: viewTextView.height
                    radius: toolbar.appTheme.pillRadius(width, height)
                    color: viewTextArea.containsMouse || viewTextArea.pressed || toolbar.viewMenuOpen ? toolbar.appTheme.secondaryContainer : "transparent"
                }
                Rectangle {
                    x: 0
                    y: 0
                    width: viewTextView.width - viewTextView.height / 2
                    height: viewTextView.height
                    radius: toolbar.appTheme.radiusS
                    color: viewTextArea.containsMouse || viewTextArea.pressed || toolbar.viewMenuOpen ? toolbar.appTheme.secondaryContainer : "transparent"
                }

                RowLayout {
                    id: viewTextRow
                    anchors.centerIn: parent
                    spacing: 6
                    Text {
                        visible: toolbar.hostWidth >= 900
                        text: qsTr("View")
                        font.pixelSize: toolbar.appTheme.fs(12)
                        font.bold: true
                        color: viewTextArea.containsMouse || viewTextArea.pressed || toolbar.viewMenuOpen ? toolbar.appTheme.secondaryContainerFg : toolbar.appTheme.textMain
                    }
                    Loaf.Icon {
                        name: "caret-down"
                        size: 11
                        color: viewTextArea.containsMouse || viewTextArea.pressed || toolbar.viewMenuOpen ? toolbar.appTheme.secondaryContainerFg : toolbar.appTheme.outline
                        rotation: toolbar.viewMenuOpen ? 180 : 0
                        Behavior on rotation {
                            enabled: toolbar.appTheme.animate
                            NumberAnimation {
                                duration: 160
                            }
                        }
                    }
                }

                MouseArea {
                    id: viewTextArea
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: toolbar.tooltipShowRequested(viewTextView, viewTextView.Accessible.name)
                    onExited: toolbar.tooltipHideRequested(viewTextView)
                    onClicked: toolbar.toggleViewMenuRequested()
                }
            }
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

    Rectangle {
        id: mainEmptyTrashChip
        visible: toolbar.activeView === "files" && toolbar.engine.location_kind === "trash" && toolbar.engine.item_count > 0
        Layout.preferredHeight: 42
        Layout.preferredWidth: emptyTrashRow.implicitWidth + 24
        Layout.minimumWidth: Layout.preferredWidth
        radius: toolbar.appTheme.pillRadius(width, height)
        color: emptyTrashMouse.containsMouse ? toolbar.appTheme.hoverOverlay : toolbar.appTheme.backdropSurface(toolbar.appTheme.surfaceContainer)
        border.width: 1
        border.color: emptyTrashMouse.containsMouse || toolbar.emptyTrashArmed ? toolbar.appTheme.danger : toolbar.appTheme.outlineAlpha(toolbar.appTheme.outlineVariant)
        clip: true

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

        RowLayout {
            id: emptyTrashRow
            anchors.centerIn: parent
            spacing: 8

            Loaf.Icon {
                name: "broom"
                size: 16
                color: emptyTrashMouse.containsMouse || toolbar.emptyTrashArmed ? toolbar.appTheme.danger : toolbar.appTheme.textMuted
                Behavior on color {
                    enabled: toolbar.appTheme.animate
                    ColorAnimation {
                        duration: toolbar.appTheme.durationFast
                    }
                }
            }

            Text {
                visible: toolbar.hostWidth >= 900
                text: toolbar.emptyTrashArmed ? qsTr("Click again to confirm") : qsTr("Empty Trash")
                color: emptyTrashMouse.containsMouse || toolbar.emptyTrashArmed ? toolbar.appTheme.danger : toolbar.appTheme.textMain
                font.pixelSize: toolbar.appTheme.fs(13)
                font.bold: true
                Behavior on color {
                    enabled: toolbar.appTheme.animate
                    ColorAnimation {
                        duration: toolbar.appTheme.durationFast
                    }
                }
            }
        }

        MouseArea {
            id: emptyTrashMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: toolbar.emptyTrashRequested()
        }
    }
}
