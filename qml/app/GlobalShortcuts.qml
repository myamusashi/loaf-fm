pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme

// Global keyboard shortcuts, mouse Back/Forward buttons, and fallback grid navigation / type-to-filter handler.
Item {
    id: shortcuts

    required property Theme appTheme
    required property LoafCore coreBackend
    required property var engine
    required property var activePane
    required property string activeView
    required property bool isAuxView
    required property bool anyModalOpen
    required property bool gridKeyboardReady
    required property bool searchActiveFocus
    required property bool hasQuickLook
    required property bool quickLookVisible
    required property bool propsDialogVisible
    property bool terminalHasFocus: false

    readonly property alias keyHandler: globalKeyHandler

    signal copyRequested(bool cut)
    signal pasteRequested
    signal selectPatternRequested
    signal toggleHiddenRequested
    signal editPathRequested
    signal focusSearchRequested
    signal renameRequested
    signal toggleQuickLookRequested
    signal cloneQuickLookRequested
    signal closeQuickLookRequested
    signal trashRequested
    signal deletePermanentRequested
    signal backRequested
    signal forwardRequested
    signal homeRequested
    signal refreshRequested
    signal newTabRequested
    signal closeTabRequested
    signal nextTabRequested
    signal prevTabRequested
    signal newWindowRequested
    signal newFolderRequested
    signal toggleSplitRequested
    signal toggleTerminalRequested
    signal toggleSidebarRequested
    signal zoomRequested(int delta)
    signal zoomResetRequested
    signal setViewModeRequested(string mode)
    signal copyPathRequested
    signal togglePropertiesRequested
    signal quitRequested
    signal keyboardNavRequested(bool active)
    signal clearSearchTextRequested
    signal showFilesRequested
    signal typeToFilterRequested(string typedText)

    anchors.fill: parent
    z: 0

    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("undo")
        enabled: shortcuts.coreBackend.can_undo && !shortcuts.anyModalOpen && !shortcuts.searchActiveFocus && !shortcuts.terminalHasFocus
        onActivated: shortcuts.coreBackend.undo()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("redo"), "Ctrl+Y"]
        enabled: shortcuts.coreBackend.can_redo && !shortcuts.anyModalOpen && !shortcuts.searchActiveFocus && !shortcuts.terminalHasFocus
        onActivated: shortcuts.coreBackend.redo()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("copy")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.copyRequested(false)
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("cut")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.copyRequested(true)
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("paste")
        enabled: shortcuts.gridKeyboardReady && (shortcuts.engine.location_kind === "dir" || (shortcuts.engine.location_kind === "mtp" && !shortcuts.engine.read_only))
        onActivated: shortcuts.pasteRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("selectAll")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.activePane.selectAll()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("invertSelection")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.activePane.invertSelection()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("selectPattern")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.selectPatternRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("toggleHidden")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.toggleHiddenRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("editPath"), "Alt+D"]
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.editPathRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("search")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.focusSearchRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("rename")
        enabled: shortcuts.gridKeyboardReady && (shortcuts.engine.location_kind !== "mtp" || (!shortcuts.engine.read_only && shortcuts.activePane.selectedCount === 1))
        onActivated: shortcuts.renameRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("quickLook")
        enabled: shortcuts.appTheme.shortcutFor("quickLook") !== "Space" && (shortcuts.quickLookVisible || shortcuts.gridKeyboardReady)
        onActivated: shortcuts.toggleQuickLookRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("cloneQuickLook")
        enabled: shortcuts.hasQuickLook && !shortcuts.anyModalOpen && shortcuts.appTheme.quickLookMode !== "fixed"
        onActivated: shortcuts.cloneQuickLookRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("closeQuickLook")
        enabled: shortcuts.hasQuickLook && !shortcuts.anyModalOpen
        onActivated: shortcuts.closeQuickLookRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("trash")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.trashRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("deletePermanent")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.deletePermanentRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("back"), StandardKey.Back]
        enabled: !shortcuts.anyModalOpen && !shortcuts.terminalHasFocus && (shortcuts.engine.can_go_back || shortcuts.isAuxView || shortcuts.engine.is_searching_everywhere)
        onActivated: shortcuts.backRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("forward"), StandardKey.Forward]
        enabled: !shortcuts.anyModalOpen && !shortcuts.terminalHasFocus && shortcuts.engine.can_go_forward && !shortcuts.isAuxView && !shortcuts.engine.is_searching_everywhere
        onActivated: shortcuts.forwardRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("up")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.engine.navigate_up()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("home")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.homeRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("backAlt")
        enabled: shortcuts.gridKeyboardReady && shortcuts.engine.can_go_back
        onActivated: shortcuts.engine.go_back()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("refresh"), "Ctrl+R"]
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.refreshRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("newTab")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.newTabRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("closeTab")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.closeTabRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("nextTab"), "Ctrl+PgDown"]
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.nextTabRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("prevTab"), "Ctrl+PgUp"]
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.prevTabRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("newWindow")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.newWindowRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("newFolder")
        enabled: !shortcuts.anyModalOpen && !shortcuts.terminalHasFocus
        onActivated: shortcuts.newFolderRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("toggleSplit")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.toggleSplitRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("toggleTerminal"), "Ctrl+`"]
        enabled: !shortcuts.anyModalOpen
        onActivated: shortcuts.toggleTerminalRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("toggleSidebar")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.toggleSidebarRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("zoomIn"), "Ctrl++", StandardKey.ZoomIn]
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.zoomRequested(1)
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("zoomOut"), StandardKey.ZoomOut]
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.zoomRequested(-1)
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("zoomReset")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.zoomResetRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("viewGrid")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.setViewModeRequested("grid")
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("viewList")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.setViewModeRequested("list")
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("bookmark")
        enabled: !shortcuts.terminalHasFocus && shortcuts.engine.location_kind === "dir"
        onActivated: shortcuts.coreBackend.add_bookmark(shortcuts.engine.current_path)
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("copyPath")
        enabled: shortcuts.gridKeyboardReady
        onActivated: shortcuts.copyPathRequested()
    }
    Shortcut {
        sequences: [shortcuts.appTheme.shortcutFor("properties"), "Alt+Enter"]
        enabled: shortcuts.gridKeyboardReady || shortcuts.propsDialogVisible
        onActivated: shortcuts.togglePropertiesRequested()
    }
    Shortcut {
        sequence: shortcuts.appTheme.shortcutFor("quit")
        enabled: !shortcuts.terminalHasFocus
        onActivated: shortcuts.quitRequested()
    }

    Shortcut {
        sequence: "Shift+Up"
        enabled: shortcuts.gridKeyboardReady
        onActivated: {
            shortcuts.keyboardNavRequested(true);
            shortcuts.activePane.moveSelection(0, -1, true);
        }
    }
    Shortcut {
        sequence: "Shift+Down"
        enabled: shortcuts.gridKeyboardReady
        onActivated: {
            shortcuts.keyboardNavRequested(true);
            shortcuts.activePane.moveSelection(0, 1, true);
        }
    }
    Shortcut {
        sequence: "Shift+Left"
        enabled: shortcuts.gridKeyboardReady && !shortcuts.activePane.isList()
        onActivated: {
            shortcuts.keyboardNavRequested(true);
            shortcuts.activePane.moveSelection(-1, 0, true);
        }
    }
    Shortcut {
        sequence: "Shift+Right"
        enabled: shortcuts.gridKeyboardReady && !shortcuts.activePane.isList()
        onActivated: {
            shortcuts.keyboardNavRequested(true);
            shortcuts.activePane.moveSelection(1, 0, true);
        }
    }
    Shortcut {
        sequence: "Shift+Home"
        enabled: shortcuts.gridKeyboardReady
        onActivated: {
            shortcuts.keyboardNavRequested(true);
            shortcuts.activePane.selectRow(0, false, true);
            shortcuts.activePane.ensureVisible(0);
        }
    }
    Shortcut {
        sequence: "Shift+End"
        enabled: shortcuts.gridKeyboardReady
        onActivated: {
            shortcuts.keyboardNavRequested(true);
            shortcuts.activePane.selectRow(shortcuts.engine.item_count - 1, false, true);
            shortcuts.activePane.ensureVisible(shortcuts.engine.item_count - 1);
        }
    }

    // Mouse back / forward buttons.
    MouseArea {
        anchors.fill: parent
        z: 0
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        onPressed: function (mouse) {
            if (mouse.button === Qt.BackButton && shortcuts.engine.can_go_back)
                shortcuts.engine.go_back();
            else if (mouse.button === Qt.ForwardButton && shortcuts.engine.can_go_forward)
                shortcuts.engine.go_forward();
        }
    }

    Item {
        id: globalKeyHandler
        anchors.fill: parent
        focus: true
        z: -100

        Keys.onPressed: function (event) {
            if (shortcuts.anyModalOpen || shortcuts.terminalHasFocus)
                return;
            if (event.key === Qt.Key_Escape) {
                if (shortcuts.activePane.selectedCount > 0) {
                    shortcuts.activePane.clearSelection();
                } else if (shortcuts.engine.is_searching_everywhere) {
                    shortcuts.engine.clear_search();
                    shortcuts.clearSearchTextRequested();
                } else if (shortcuts.isAuxView) {
                    shortcuts.showFilesRequested();
                }
                shortcuts.keyboardNavRequested(false);
                event.accepted = true;
                return;
            }
            if (shortcuts.gridKeyboardReady) {
                var shift = !!(event.modifiers & Qt.ShiftModifier);
                var pane = shortcuts.activePane;
                switch (event.key) {
                case Qt.Key_Up:
                    shortcuts.keyboardNavRequested(true);
                    pane.moveSelection(0, -1, shift);
                    event.accepted = true;
                    return;
                case Qt.Key_Down:
                    shortcuts.keyboardNavRequested(true);
                    pane.moveSelection(0, 1, shift);
                    event.accepted = true;
                    return;
                case Qt.Key_Left:
                    if (!pane.isList()) {
                        shortcuts.keyboardNavRequested(true);
                        pane.moveSelection(-1, 0, shift);
                        event.accepted = true;
                        return;
                    }
                    break;
                case Qt.Key_Right:
                    if (!pane.isList()) {
                        shortcuts.keyboardNavRequested(true);
                        pane.moveSelection(1, 0, shift);
                        event.accepted = true;
                        return;
                    }
                    break;
                case Qt.Key_Home:
                    shortcuts.keyboardNavRequested(true);
                    pane.selectRow(0, false, shift);
                    pane.ensureVisible(0);
                    event.accepted = true;
                    return;
                case Qt.Key_End:
                    shortcuts.keyboardNavRequested(true);
                    pane.selectRow(shortcuts.engine.item_count - 1, false, shift);
                    pane.ensureVisible(shortcuts.engine.item_count - 1);
                    event.accepted = true;
                    return;
                case Qt.Key_Return:
                case Qt.Key_Enter:
                    pane.openSelected();
                    event.accepted = true;
                    return;
                }
            }
            // Type to filter: printable keys go to the search box.
            if (!shortcuts.searchActiveFocus && shortcuts.activeView === "files" && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) && event.text.length > 0 && event.text.charCodeAt(0) > 32 && event.key !== Qt.Key_Delete) {
                shortcuts.typeToFilterRequested(event.text);
                event.accepted = true;
            }
        }
    }
}
