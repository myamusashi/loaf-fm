pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Shaders
import Loaf.Components
import Loaf.FilePane as FilePane
import Loaf.Dialogs
import Loaf.Settings as Settings
import Loaf.App
import Loaf.App.Picker as Picker
import Loaf.App.Sidebar as Sidebar
import Loaf.App.Terminal as Terminal
import Loaf.Components.Loaf as Loaf

ApplicationWindow {
    id: window
    width: 1080
    height: 720
    minimumWidth: 640
    minimumHeight: 420
    background: null
    title: (NativeBridge.isAdmin ? qsTr("[Administrator] ") : "") + "Loaf - " + (activeView === "settings" ? qsTr("Settings") : activeView === "pc" ? (core.pc_name || core.hostname || qsTr("This PC")) : (engine.is_searching_everywhere ? qsTr("Search") : engine.current_dir_name))
    color: theme.windowBackground
    font.family: theme.defaultFontFamily

    // Portal activation (--portal) starts without a main window; it shows
    // up when a normal open request arrives.
    readonly property bool portalOnly: NativeBridge.portalOnly
    visible: !portalOnly
    onVisibilityChanged: function (vis) {
        if (vis === Window.Hidden || vis === Window.Minimized)
            core.release_heap();
    }

    // Mirror the whole layout for right-to-left languages.
    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    property string activeView: "files" // "files", "settings", "pc"
    property bool settingsOpened: false
    property bool pcOpened: false
    property int settingsTab: 0
    property bool keyboardNavActive: false
    property bool splitView: false
    property var activePane: pane0
    property string searchScope: "folder"
    property bool spaceHeldForQuickLook: false
    property bool mainWindowInitialized: false

    readonly property var engine: activePane ? activePane.engine : pane0.engine
    readonly property var pcView: pcLoader.item
    readonly property bool showHidden: activePane ? activePane.engine.show_hidden : false
    readonly property bool isAuxView: activeView === "settings" || activeView === "pc"
    readonly property bool anyModalOpen: overlayHost.anyDialogOpen || window.isEditingPath
    readonly property bool gridKeyboardReady: activeView === "files" && !searchInput.activeFocus && !sidebar.keyboardHasFocus && !topToolbar.toolbarButtonHasFocus && !topToolbar.pathBar.inputActiveFocus && !anyModalOpen && !terminalHasFocus && !!activePane && activePane.renamingPath === ""

    property alias isEditingPath: topToolbar.isEditingPath
    readonly property alias searchInput: topToolbar.searchInput
    readonly property alias viewPrefs: viewPrefsManager
    property alias tabs: tabSession.tabs
    property alias currentTab: tabSession.currentTab
    property alias movingTab: tabSession.movingTab
    property alias splitSeedPath: tabSession.splitSeedPath
    property alias splitSeedState: tabSession.splitSeedState
    property alias splitSeedFocusRight: tabSession.splitSeedFocusRight
    property alias cutSet: fileActions.cutSet
    property alias mtpClipboardPaths: fileActions.mtpClipboardPaths
    property alias mtpClipboardCut: fileActions.mtpClipboardCut
    property alias emptyTrashArmed: fileActions.emptyTrashArmed
    property alias pendingMountDevice: driveCoordinator.pendingMountDevice
    property alias pendingMountImagePath: driveCoordinator.pendingMountImagePath
    property alias pendingMountInNewTab: driveCoordinator.pendingMountInNewTab
    property alias pendingMountView: driveCoordinator.pendingMountView
    property alias terminalOpened: terminalDock.terminalOpened
    property alias terminalVisible: terminalDock.terminalVisible
    property alias terminalInitialDir: terminalDock.terminalInitialDir
    readonly property bool terminalHasFocus: terminalDock.terminalHasFocus
    property alias pickerWindows: pickerHost.pickerWindows

    readonly property alias pane0: workspaceStage.pane0
    readonly property alias pane1Loader: workspaceStage.pane1Loader
    readonly property alias settingsLoader: workspaceStage.settingsLoader
    readonly property alias pcLoader: workspaceStage.pcLoader
    readonly property alias globalKeyHandler: globalShortcuts.keyHandler
    readonly property alias dragManager: dragCoordinator.dragManager
    readonly property alias dragProxy: dragCoordinator.dragProxy
    readonly property alias textPrompts: overlayHost.textPrompts
    readonly property alias quickLooks: overlayHost.quickLooks
    readonly property var quickLook: overlayHost.quickLook
    readonly property var propsDialog: overlayHost.propsDialog
    readonly property var batchRename: overlayHost.batchRename
    readonly property var conflictDialog: overlayHost.conflictDialog
    readonly property var inputModal: overlayHost.inputModal
    readonly property var passwordModal: overlayHost.passwordModal
    readonly property var confirmDialog: overlayHost.confirmDialog
    readonly property var rmbDropMenu: contextMenuHost.rmbDropMenu
    readonly property var viewMenu: overlayHost.viewMenu

    // The settings tab is part of the URL: settings://behavior and friends.
    // Order matches the `index` ids in SettingsView.mainTabsModel.
    readonly property var settingsSlugs: ["appearance", "text", "files", "behavior", "apps", "accessibility", "network", "share", "shortcuts", "experimental", "about"]

    // Forwarding helpers preserved on window for child views and QML probes.
    function toggleShowHidden() {
        viewPrefs.setHidden(!window.engine.show_hidden);
    }
    function isVirtualPhoneKind(kind) {
        return kind === "mtp" || kind === "adb";
    }
    function cancelDriveOpen() {
        driveCoordinator.cancelDriveOpen();
    }
    function openDrive(d, inNewTab) {
        driveCoordinator.openDrive(d, !!inNewTab);
    }
    function mountDrive(d) {
        driveCoordinator.mountDrive(d);
    }
    function unmountDrive(d) {
        driveCoordinator.unmountDrive(d);
    }
    function mountImage(path) {
        driveCoordinator.mountImage(path || "");
    }
    function currentPreviewAnchor() {
        if (activePane && typeof activePane.previewAnchor === "function")
            return activePane.previewAnchor();
        return null;
    }
    function openQuickLook(path, anchor) {
        overlayHost.openQuickLook(path, anchor !== undefined ? anchor : currentPreviewAnchor());
    }
    function activateQuickLook(preview) {
        overlayHost.activateQuickLook(preview);
    }
    function removeQuickLook(preview) {
        overlayHost.removeQuickLook(preview);
    }
    function cloneQuickLook() {
        overlayHost.cloneQuickLook();
    }
    function closeQuickLook() {
        overlayHost.closeQuickLook();
    }
    function openLazy(loader, fn, args) {
        overlayHost.openLazy(loader, fn, args);
    }
    function lazyVisible(loader) {
        return !!(loader && loader.item && loader.item.visible);
    }
    function askConfirm(t, msg, action, fn) {
        overlayHost.askConfirm(t, msg, action, fn);
    }
    function openPassword(req) {
        overlayHost.openPassword(req);
    }
    function openCustomizeSidebar() {
        overlayHost.openCustomizeSidebar();
    }
    function openCustomizeContextMenu() {
        overlayHost.openCustomizeContextMenu();
    }
    function openContextMenu(items, mx, my) {
        contextMenuHost.openContextMenu(items, mx, my);
    }
    function closeContextMenu() {
        contextMenuHost.closeContextMenu();
    }
    function showRmbDropMenu(px, py, paths, dest, supported) {
        contextMenuHost.openRmbDropMenu(px, py, paths, dest, supported);
    }
    function openDriveContextMenu(d, x, y) {
        contextMenuHost.openDriveMenu(d, x, y);
    }
    function sortMenuItems(items) {
        return contextMenuHost.filterAndOrderItems(items);
    }
    function openPropsDialog(paths, initialAnalysis) {
        overlayHost.openPropsDialog(paths, !!initialAnalysis);
    }
    function openBatchRename(items) {
        overlayHost.openBatchRename(items);
    }
    function openConflictDialog(conflicts, paths, dest, mode, fromCut) {
        overlayHost.openConflictDialog(conflicts, paths, dest, mode, fromCut);
    }
    function toggleTerminal() {
        terminalDock.toggleTerminal();
    }
    function openBuiltinTerminalIn(dir) {
        terminalDock.openBuiltinTerminalIn(dir || "");
    }
    function closeTerminal() {
        terminalDock.closeTerminal();
    }
    function openPicker(handle, specJson) {
        pickerHost.openPicker(handle, specJson);
    }
    function closePicker(handle) {
        pickerHost.closePicker(handle);
    }
    function openUsbFlash(imagePath, targetDisk) {
        overlayHost.openUsbFlash(imagePath || "", targetDisk || "");
    }
    function openDiskFormat(preferredDevice, preferredDisk) {
        overlayHost.openDiskFormat(preferredDevice || "", preferredDisk || "");
    }
    function browseUsbFlashImage(startPath) {
        pickerHost.browseUsbFlashImage(startPath || "");
    }
    function refreshPanes() {
        pane0.engine.refresh_with_reset();
        if (pane1Loader.item)
            pane1Loader.item.engine.refresh_with_reset();
    }
    function toast(kind, text) {
        overlayHost.showToast(kind, text);
    }
    function openNetworkEditor(profile) {
        overlayHost.openNetworkEditor(profile);
    }
    function openSmbEditor(profile) {
        openNetworkEditor(profile);
    }
    function removeNetworkDrive(id, label) {
        window.askConfirm(qsTr("Remove “%1”?").arg(theme.resolveRustMessage(label) || qsTr("this drive")), qsTr("Any password Loaf saved will also be removed from the keyring."), qsTr("Remove"), function () {
            core.remove_network_profile(id);
        });
    }
    function removeSmbShare(id, label) {
        removeNetworkDrive(id, label);
    }
    function systemIcon(name) {
        void core.icon_theme;
        var source = theme.iconSource === "adwaita" ? "adwaita" : theme.iconSource === "custom" ? theme.customIconTheme : "system";
        return core.resolve_icon(source, name);
    }
    function urlsToPaths(urls) {
        return NativeBridge.urlsToPaths(urls);
    }
    function fileUri(path) {
        return NativeBridge.fileUri(path);
    }
    function defocusInputs() {
        if (searchInput.activeFocus)
            searchInput.focus = false;
        if (isEditingPath)
            isEditingPath = false;
        globalKeyHandler.forceActiveFocus();
    }
    function openItem(pane, item) {
        fileActions.openItem(pane, item);
    }
    function selectedPaths() {
        return activePane.selectedPaths();
    }
    function copySelection(cut) {
        fileActions.copySelection(!!cut);
    }
    function copyPathOfSelection() {
        fileActions.copyPathOfSelection();
    }
    function pasteInto(dest) {
        fileActions.pasteInto(dest || "");
    }
    function afterCutPaste() {
        fileActions.afterCutPaste();
    }
    function transfer(paths, dest, mode, fromCut) {
        fileActions.transfer(paths, dest, mode, !!fromCut);
    }
    function handleDrop(paths, destDir, asCopy) {
        fileActions.handleDrop(paths, destDir, !!asCopy);
    }
    function canLinkDrop(paths, destDir) {
        return fileActions.canLinkDrop(paths, destDir);
    }
    function handleTabDrop(drop, paths, destDir, px, py) {
        return fileActions.handleTabDrop(drop, paths, destDir, px, py);
    }
    function trashSelection() {
        fileActions.trashSelection();
    }
    function deleteSelection() {
        fileActions.deleteSelection();
    }
    function confirmEmptyTrash(inButtonLabel) {
        fileActions.confirmEmptyTrash(!!inButtonLabel);
    }
    function refreshCutSet() {
        fileActions.refreshCutSet();
    }
    function saveCurrentTab() {
        tabSession.saveCurrentTab();
    }
    function restoreTab(i) {
        tabSession.restoreTab(i);
    }
    function switchTab(i) {
        tabSession.switchTab(i);
    }
    function moveTab(from, to) {
        tabSession.moveTab(from, to);
    }
    function titleFromState(stateJson) {
        return tabSession.titleFromState(stateJson || "");
    }
    function resolveTabDestination(tabIndex, splitRight) {
        return tabSession.resolveTabDestination(tabIndex, !!splitRight);
    }
    function newTab(path) {
        tabSession.newTab(path || "");
    }
    function markCurrentTab(view, title) {
        tabSession.markCurrentTab(view, title);
    }
    function openPc() {
        tabSession.openPc();
    }
    function openSettings() {
        tabSession.openSettings();
    }
    function openInNewTab(path) {
        tabSession.newTab(path || "");
    }
    function closeTab(i) {
        tabSession.closeTab(i);
    }
    function scheduleSessionSave() {
        tabSession.scheduleSessionSave();
    }
    function seedSplit() {
        tabSession.seedSplit();
    }
    function toggleSplit(seedPath) {
        tabSession.toggleSplit(typeof seedPath === "string" ? seedPath : "");
    }
    function saveSession() {
        tabSession.saveSession();
    }
    function sanitizeSessionState(stateStr) {
        return tabSession.sanitizeSessionState(stateStr || "");
    }
    function restoreSession(geometryOnly) {
        return tabSession.restoreSession(!!geometryOnly);
    }

    function navigateMountedPath(path, inNewTab) {
        if (inNewTab) {
            window.newTab(path);
            return;
        }
        window.showFiles();
        searchInput.text = "";
        engine.set_path(path);
    }

    function showFiles() {
        if (activeView === "files")
            return;
        activeView = "files";
        var t = tabs[currentTab];
        if (t && t.view !== "files") {
            t.view = "files";
            tabsChanged();
        }
        if (pane0.engine.item_count === 0 && !pane0.engine.loading) {
            var restored = false;
            if (t && t.states && t.states[0]) {
                try {
                    if (JSON.parse(t.states[0]).location) {
                        pane0.engine.restore_state(t.states[0]);
                        restored = true;
                    }
                } catch (e) {}
            }
            if (!restored)
                pane0.engine.set_path(core.user_dir("HOME"));
        }
    }

    function setActivePane(p) {
        if (activePane !== p) {
            activePane = p;
            tabs[currentTab].active = (p === pane0) ? 0 : 1;
        }
    }

    function refreshCurrentView() {
        if (window.activeView === "pc") {
            core.load_places();
            core.load_drives();
            core.refresh_frequent_dirs();
            core.refresh_smb_discovery();
            return;
        }
        if (window.activeView !== "files") {
            engine.refresh();
            return;
        }
        pane0.engine.refresh_with_reset();
        if (window.splitView && pane1Loader.item)
            pane1Loader.item.engine.refresh_with_reset();
    }

    function showProperties(paths, initialAnalysis) {
        if (paths.some(function (path) {
            return path.indexOf("mtp:") === 0 || path.indexOf("adb:") === 0;
        }))
            return;
        if (paths.length > 0)
            openPropsDialog(paths, !!initialAnalysis);
    }

    function startNewFolder() {
        if (engine.location_kind !== "dir" && !(window.isVirtualPhoneKind(engine.location_kind) && !engine.read_only))
            return;
        textPrompts.openNewFolder();
    }

    function previewItem(path) {
        var anchor = window.currentPreviewAnchor();
        if (path.indexOf("mtp:") === 0)
            core.preview_mtp(path);
        else if (path.indexOf("adb:") === 0)
            core.preview_adb(path);
        else
            openQuickLook(path, anchor);
    }

    function toggleQuickLook() {
        var paths = selectedPaths();
        var path = paths.length > 0 ? (activePane.cursorPath || paths[paths.length - 1]) : "";
        if (quickLook && quickLook.visible) {
            if (path.length > 0 && quickLook.sourcePath !== path) {
                window.previewItem(path);
                return;
            }
            quickLook.close();
            return;
        }
        if (path.length === 0)
            return;
        window.previewItem(path);
    }

    function settingsUrl() {
        return "settings://" + (settingsSlugs[window.settingsTab] || settingsSlugs[0]);
    }

    function settingsTabName() {
        var names = [qsTr("Appearance"), qsTr("Text & Language"), qsTr("Files & Views"), qsTr("Behavior"), qsTr("Default Apps"), qsTr("Accessibility"), qsTr("Network"), qsTr("Share"), qsTr("Shortcuts"), qsTr("Experimental"), qsTr("About Loaf")];
        return names[window.settingsTab] || names[0];
    }

    function startEditingPath() {
        var initialText = window.activeView === "pc" ? "pc://" : (window.activeView === "settings" ? window.settingsUrl() : ((engine.location_kind === "dir" || window.isVirtualPhoneKind(engine.location_kind) || engine.location_kind === "archive") ? engine.current_path : ""));
        topToolbar.pathBar.beginEdit(initialText);
    }

    function commitPathEdit(rawOverride) {
        var raw = (typeof rawOverride === "string" ? rawOverride : topToolbar.pathBar.inputText).trim();
        isEditingPath = false;
        var parsed = tabSession.parseLocationInput(raw, window.settingsSlugs);
        if (parsed.kind === "pc") {
            window.activeView = "pc";
            window.markCurrentTab("pc", core.pc_name || core.hostname || qsTr("This PC"));
        } else if (parsed.kind === "settings") {
            window.activeView = "settings";
            window.markCurrentTab("settings", qsTr("Settings"));
            window.settingsTab = parsed.tabIndex;
            if (settingsLoader.item)
                settingsLoader.item.activeTab = window.settingsTab;
        } else if (parsed.kind === "path") {
            showFiles();
            if (!engine.set_path(parsed.path))
                window.toast("error", qsTr("Cannot navigate to “%1”").arg(parsed.path));
        }
        globalKeyHandler.forceActiveFocus();
    }

    function fileMenuActions() {
        return {
            newTab: function (path) {
                window.newTab(path);
            },
            previewItem: function (path) {
                window.previewItem(path);
            },
            openQuickLook: function (path) {
                window.openQuickLook(path);
            },
            copySelection: function (cut) {
                window.copySelection(cut);
            },
            deleteSelection: function () {
                window.deleteSelection();
            },
            trashSelection: function () {
                window.trashSelection();
            },
            showProperties: function (paths, initialAnalysis) {
                window.showProperties(paths, !!initialAnalysis);
            },
            openContainingFolder: function (pane, parentPath, targetPath) {
                searchInput.text = "";
                pane.engine.set_path(parentPath);
                pane.pendingSelect = [targetPath];
            },
            openCustomCommand: function (path) {
                textPrompts.openCustomCommand(path);
            },
            mountImage: function (path) {
                window.mountImage(path);
            },
            openUsbFlash: function (imagePath, targetDisk) {
                window.openUsbFlash(imagePath, targetDisk);
            },
            openBuiltinTerminalIn: function (dir) {
                window.openBuiltinTerminalIn(dir);
            },
            pasteInto: function (dest) {
                window.pasteInto(dest);
            },
            copyPathOfSelection: function () {
                window.copyPathOfSelection();
            },
            openBatchRename: function (items) {
                window.openBatchRename(items);
            },
            shareViaLink: function (paths) {
                if (!core.is_cloudflared_installed()) {
                    window.toast("info", qsTr("Installing Cloudflare Tunnel agent..."));
                    core.install_cloudflared();
                }
                overlayHost.showShareLoading();
                core.start_share(JSON.stringify(paths));
            },
            openPassword: function (req) {
                window.openPassword(req);
            },
            refreshCurrentView: function () {
                window.refreshCurrentView();
            },
            openNewFolder: function () {
                textPrompts.openNewFolder();
            },
            openNewFile: function () {
                textPrompts.openNewFile();
            },
            openSymlinkModal: function (dir) {
                overlayHost.openSymlinkModal(dir);
            },
            openSelectPattern: function () {
                textPrompts.openSelectPattern();
            }
        };
    }

    function openItemMenu(pane, row, mx, my) {
        setActivePane(pane);
        contextMenuHost.openItemMenu(pane, row, mx, my, fileMenuActions());
    }

    function openEmptyMenu(pane, mx, my) {
        setActivePane(pane);
        contextMenuHost.openEmptyMenu(pane, fileActions.mtpClipboardPaths.length > 0, mx, my, fileMenuActions());
    }

    function handleOpenRequest(paths, mode) {
        if (mode === "portal")
            return;
        if (!visible && (mode === "window" || paths.length > 0))
            visible = true;
        if (mode === "window" || paths.length === 0) {
            if (visible) {
                window.raise();
                window.requestActivate();
            }
            if (mode === "window")
                newTab(core.user_dir("HOME"));
            return;
        }
        var dirs = [];
        var picks = {};
        var props = [];
        for (var i = 0; i < paths.length; ++i) {
            var p = paths[i];
            if (p.indexOf("mtp://") === 0 || p.indexOf("adb://") === 0) {
                if (mode !== "properties" && mode !== "select")
                    newTab(p);
                continue;
            }
            var info = core.probe_path(p);
            if (!info.exists)
                continue;
            if (mode === "properties") {
                props.push(p);
                continue;
            }
            var dir = (info.is_dir && mode !== "select") ? p : (info.parent || "/");
            if (!picks[dir]) {
                picks[dir] = [];
                dirs.push(dir);
            }
            if (dir !== p)
                picks[dir].push(p);
        }
        if (props.length > 0)
            showProperties(props);
        for (var j = 0; j < dirs.length; ++j) {
            var d = dirs[j];
            if (activeView === "files" && engine.current_path === d) {
                if (picks[d].length > 0)
                    activePane.selectPaths(picks[d]);
            } else {
                newTab(d);
                if (picks[d].length > 0)
                    activePane.pendingSelect = picks[d];
            }
        }
        window.raise();
        window.requestActivate();
    }

    function initializeMainWindow() {
        if (mainWindowInitialized)
            return;
        mainWindowInitialized = true;
        viewPrefs.load();
        refreshCutSet();
        var pending = NativeBridge.takePendingOpen();
        var restored = restoreSession(pending.length > 0);
        if (NativeBridge.startupMode === "mini") {
            sidebar.expanded = false;
            viewPrefs.setZoom(1);
        }
        var first = !restored;
        for (var i = 0; i < pending.length; ++i) {
            var p = pending[i];
            if (p.indexOf("mtp://") === 0 || p.indexOf("adb://") === 0) {
                if (first) {
                    pane0.engine.set_path(p);
                    first = false;
                } else
                    newTab(p);
                continue;
            }
            var info = core.probe_path(p);
            if (!info.exists)
                continue;
            var dir = info.is_dir ? p : info.parent;
            if (first) {
                pane0.engine.set_path(dir);
                first = false;
            } else {
                newTab(dir);
            }
            if (!info.is_dir)
                activePane.pendingSelect = [p];
        }
        globalKeyHandler.forceActiveFocus();
    }

    onActiveViewChanged: {
        searchInput.text = "";
        if (activeView === "settings") {
            settingsUnloadTimer.stop();
            settingsOpened = true;
        } else if (settingsOpened)
            settingsUnloadTimer.restart();
        if (activeView === "pc") {
            pcUnloadTimer.stop();
            pcOpened = true;
        } else {
            if (pcOpened)
                pcUnloadTimer.restart();
            if (activeView === "files")
                topToolbar.searchBar.syncSearchBox();
        }
        driveCoordinator.handleActiveViewChanged(activeView);
    }

    onActivePaneChanged: {
        topToolbar.searchBar.syncSearchBox();
        viewPrefs.refreshMode();
        if (window.engine)
            viewPrefs.syncPane(window.engine);
        cancelDriveOpen();
    }

    onClosing: saveSession()

    onVisibleChanged: {
        if (visible && !mainWindowInitialized)
            initializeMainWindow();
    }

    Component.onCompleted: {
        if (window.portalOnly) {
            pane0.engine.clear_entries();
            return;
        }
        initializeMainWindow();
    }

    // Settings and This PC are rebuilt on demand, so drop each view once hidden.
    Timer {
        id: settingsUnloadTimer
        interval: 60000
        onTriggered: if (window.activeView !== "settings")
            window.settingsOpened = false
    }
    Timer {
        id: pcUnloadTimer
        interval: 45000
        onTriggered: if (window.activeView !== "pc")
            window.pcOpened = false
    }

    // Re-scan the LAN periodically while visible so a NAS that was asleep at startup shows up.
    Timer {
        interval: 300000
        repeat: true
        triggeredOnStart: true
        running: window.visible && !window.portalOnly && theme.preferences.loaded && theme.smbAutoDiscovery
        onTriggered: core.refresh_smb_discovery()
    }

    ViewPrefsCoordinator {
        id: viewPrefsManager
        appTheme: theme
        activeEngine: window.engine
        pane0Engine: window.pane0.engine
        pane1Engine: window.pane1Loader.item ? window.pane1Loader.item.engine : null
    }

    DriveCoordinator {
        id: driveCoordinator
        coreBackend: core
        activeView: window.activeView
        onNavigatePathRequested: function (path, inNewTab) {
            window.navigateMountedPath(path, inNewTab);
        }
        onToastRequested: function (kind, message) {
            window.toast(kind, message);
        }
    }

    Picker.Host {
        id: pickerHost
        coreBackend: core
        onUsbFlashImageSelected: function (path) {
            overlayHost.setUsbFlashImage(path);
        }
    }

    FileActionCoordinator {
        id: fileActions
        appTheme: theme
        browseArchives: theme.browseArchives
        coreBackend: core
        activePane: window.activePane
        engine: window.engine
        splitView: window.splitView
        hostWidth: window.width
        dragManager: window.dragManager
        dragProxy: window.dragProxy
        onNewTabRequested: function (path) {
            window.newTab(path);
        }
        onToggleSplitRequested: function (seedPath) {
            window.toggleSplit(seedPath);
        }
        onShowFilesRequested: window.showFiles()
        onOpenQuickLookRequested: function (path) {
            window.openQuickLook(path);
        }
        onMountImageRequested: function (path) {
            window.mountImage(path);
        }
        onToastRequested: function (kind, message) {
            window.toast(kind, message);
        }
        onOpenConflictRequested: function (conflicts, paths, dest, mode, fromCut) {
            window.openConflictDialog(conflicts, paths, dest, mode, fromCut);
        }
        onShowRmbDropMenuRequested: function (px, py, paths, dest, supported) {
            window.showRmbDropMenu(px, py, paths, dest, supported);
        }
        onAskConfirmRequested: function (title, message, actionText, callback) {
            window.askConfirm(title, message, actionText, callback);
        }
    }

    TabSessionCoordinator {
        id: tabSession
        coreBackend: core
        hostWindow: window
        pane0: window.pane0
        pane1Loader: window.pane1Loader
        sidebarItem: sidebar
        portalOnly: window.portalOnly
        hostVisible: window.visible
        onCurrentTabChanged: if (!movingTab)
            window.cancelDriveOpen()
        onCancelDriveOpenRequested: window.cancelDriveOpen()
        onShowFilesRequested: window.showFiles()
        onCloseWindowRequested: window.close()
    }

    Connections {
        target: window.engine
        function onCurrent_pathChanged() {
            window.cancelDriveOpen();
        }
        function onLocation_kindChanged() {
            window.cancelDriveOpen();
        }
    }

    Connections {
        target: pane0.engine
        function onCurrent_pathChanged() {
            viewPrefs.syncPane(pane0.engine);
        }
    }

    Connections {
        target: pane1Loader.item ? pane1Loader.item.engine : null
        function onCurrent_pathChanged() {
            viewPrefs.syncPane(pane1Loader.item.engine);
        }
    }

    Connections {
        target: NativeBridge
        function onClipboardChanged() {
            fileActions.handleClipboardChanged();
        }
        function onMtpDevicesChanged() {
            core.load_drives();
            if (window.isVirtualPhoneKind(pane0.engine.location_kind))
                pane0.engine.refresh();
            if (pane1Loader.item && window.isVirtualPhoneKind(pane1Loader.item.engine.location_kind))
                pane1Loader.item.engine.refresh();
        }
        function onOpenRequested(paths, mode) {
            window.handleOpenRequest(paths, mode);
        }
        function onPickerRequested(handle, spec) {
            window.openPicker(handle, spec);
        }
        function onPickerDismissed(handle) {
            window.closePicker(handle);
        }
        function onCtrlScroll(delta) {
            if (window.activeView === "files")
                viewPrefs.zoom(delta);
        }
        function onSpacePressed() {
            if (theme.shortcutFor("quickLook") !== "Space")
                return;
            if (searchInput.activeFocus || window.isEditingPath)
                return;
            if (window.gridKeyboardReady) {
                window.spaceHeldForQuickLook = true;
                window.toggleQuickLook();
            } else if (quickLook && quickLook.visible) {
                window.spaceHeldForQuickLook = false;
                quickLook.close();
            }
        }
        function onSpaceReleased(heldDuration) {
            if (theme.shortcutFor("quickLook") !== "Space")
                return;
            if (!(quickLook && quickLook.visible) || !window.spaceHeldForQuickLook)
                return;
            if (heldDuration >= 400) {
                window.spaceHeldForQuickLook = false;
                quickLook.close();
            }
        }
    }

    GlobalShortcuts {
        id: globalShortcuts
        appTheme: theme
        coreBackend: core
        engine: window.engine
        activePane: window.activePane
        activeView: window.activeView
        isAuxView: window.isAuxView
        anyModalOpen: window.anyModalOpen
        gridKeyboardReady: window.gridKeyboardReady
        searchActiveFocus: window.searchInput.activeFocus
        hasQuickLook: window.quickLooks.length > 0
        quickLookVisible: !!(window.quickLook && window.quickLook.visible)
        propsDialogVisible: !!(window.propsDialog && window.propsDialog.visible)
        terminalHasFocus: window.terminalHasFocus
        onCopyRequested: function (cut) {
            window.copySelection(cut);
        }
        onPasteRequested: window.pasteInto(window.engine.current_path)
        onSelectPatternRequested: textPrompts.openSelectPattern()
        onToggleHiddenRequested: window.toggleShowHidden()
        onEditPathRequested: window.startEditingPath()
        onFocusSearchRequested: {
            window.showFiles();
            window.searchInput.forceActiveFocus();
            window.searchInput.selectAll();
        }
        onRenameRequested: {
            if (window.selectedPaths().length > 1)
                window.openBatchRename(window.activePane.selectedItems());
            else
                window.activePane.startRename();
        }
        onToggleQuickLookRequested: window.toggleQuickLook()
        onCloneQuickLookRequested: window.cloneQuickLook()
        onCloseQuickLookRequested: window.closeQuickLook()
        onTrashRequested: window.trashSelection()
        onDeletePermanentRequested: window.deleteSelection()
        onBackRequested: {
            if (window.engine.is_searching_everywhere) {
                window.engine.clear_search();
                window.searchInput.text = "";
            } else if (window.isAuxView) {
                window.showFiles();
            } else {
                window.engine.go_back();
            }
        }
        onForwardRequested: window.engine.go_forward()
        onHomeRequested: {
            window.showFiles();
            window.engine.set_path(core.user_dir("HOME"));
        }
        onRefreshRequested: window.refreshCurrentView()
        onNewTabRequested: window.newTab((window.engine.location_kind === "dir" || window.isVirtualPhoneKind(window.engine.location_kind)) ? window.engine.current_path : "")
        onCloseTabRequested: window.closeTab(window.currentTab)
        onNextTabRequested: window.switchTab((window.currentTab + 1) % window.tabs.length)
        onPrevTabRequested: window.switchTab((window.currentTab + window.tabs.length - 1) % window.tabs.length)
        onNewWindowRequested: core.open_new_window((window.engine.location_kind === "dir" || window.isVirtualPhoneKind(window.engine.location_kind)) ? window.engine.current_path : "")
        onNewFolderRequested: window.startNewFolder()
        onToggleSplitRequested: window.toggleSplit()
        onToggleTerminalRequested: window.toggleTerminal()
        onToggleSidebarRequested: sidebar.expanded = !sidebar.expanded
        onZoomRequested: function (delta) {
            viewPrefs.zoom(delta);
        }
        onZoomResetRequested: viewPrefs.setZoom(2)
        onSetViewModeRequested: function (mode) {
            viewPrefs.setView(mode);
        }
        onCopyPathRequested: window.copyPathOfSelection()
        onTogglePropertiesRequested: {
            if (window.propsDialog && window.propsDialog.visible) {
                window.propsDialog.close();
                return;
            }
            var p = window.selectedPaths();
            window.showProperties(p.length > 0 ? p : [window.engine.current_path]);
        }
        onQuitRequested: window.close()
        onKeyboardNavRequested: function (active) {
            window.keyboardNavActive = active;
        }
        onClearSearchTextRequested: window.searchInput.text = ""
        onShowFilesRequested: window.showFiles()
        onTypeToFilterRequested: function (typedText) {
            window.searchInput.forceActiveFocus();
            window.searchInput.text = typedText;
            window.searchInput.cursorPosition = window.searchInput.text.length;
        }
    }

    LoafCore {
        id: core
        onDrives_jsonChanged: driveCoordinator.handleDrivesJsonChanged()
        onNotify: function (kind, text) {
            window.toast(kind, text);
        }
        onMtp_preview_ready: function (path) {
            openQuickLook(path);
        }
        onTemplate_created: function (destDir, createdPath, err) {
            if (err && err.length > 0) {
                window.toast("error", err);
                return;
            }
            if (createdPath && createdPath.length > 0 && activePane && activePane.engine.current_path === destDir) {
                activePane.pendingSelect = [createdPath];
                activePane.pendingRename = true;
            }
        }
        onOperation_finished: function (kind, ok, resultJson) {
            var r = null;
            try {
                r = JSON.parse(resultJson);
            } catch (e) {
                r = null;
            }
            if (kind === "trash" && r && r.failed && r.failed.length > 0) {
                var failed = r.failed;
                window.askConfirm(qsTr("Can't move to the trash"), qsTr("%n item(s) can't be put in the trash on this drive. Delete it permanently instead?", "", failed.length), qsTr("Delete Permanently"), function () {
                    core.delete_items(JSON.stringify(failed));
                });
            }
            if (r && r.reload_drives)
                core.load_drives();
            if (r && (r.mtp || r.adb)) {
                pane0.engine.refresh();
                if (pane1Loader.item)
                    pane1Loader.item.engine.refresh();
                if (ok && r.mode === "move") {
                    var clip = NativeBridge.clipboardFiles();
                    if (clip.cut && JSON.stringify(clip.paths) === JSON.stringify(r.sources))
                        NativeBridge.clearClipboardIfOurs();
                    fileActions.clearMtpMoveIfMatched(r.sources);
                }
            }
            if (kind === "drive" && r) {
                var retrying = !ok && r.action === "unlock" && overlayHost.passwordModalVisible && overlayHost.passwordModal.request.device === r.device;
                driveCoordinator.handleDriveOperationFinished(ok, r, retrying);
            }
            if (r && r.created && r.created.length > 0) {
                var parent = r.created[0].substring(0, r.created[0].lastIndexOf("/"));
                if (window.activePane.engine.current_path === parent)
                    window.activePane.pendingSelect = r.created;
            }
            var kinds = pane1Loader.item ? [pane0, pane1Loader.item] : [pane0];
            for (var i = 0; i < kinds.length; ++i) {
                var lk = kinds[i].engine.location_kind;
                if (lk !== "dir" && lk !== "search")
                    kinds[i].engine.refresh();
            }
        }
        onPassword_required: function (json) {
            window.openPassword(JSON.parse(json));
        }
        onHost_key_confirm_required: function (json) {
            var req = JSON.parse(json);
            var hostLabel = req.server || req.label || qsTr("remote server");
            var details = req.message && req.message.length > 0 ? req.message : qsTr("The SSH host key for %1 is unknown. Do you want to trust this host and continue connecting?").arg(hostLabel);
            window.askConfirm(qsTr("Trust SSH Host Key?"), details, qsTr("Trust & Connect"), function () {
                core.connect_network_trust_host_key(req.id, req.password || "", !!req.remember);
            });
        }
        onSmb_mounted: function (profileId, path) {
            window.navigateMountedPath(path, false);
        }
        onShare_link_ready: function (shareId, url) {
            overlayHost.showShareReady(shareId);
        }
        onShare_link_error: function (message) {
            var text = theme.resolveRustMessage(message);
            if (!overlayHost.showShareError(text))
                window.toast("error", qsTr("Could not share via link: %1").arg(text));
        }
        onStarred_changed: {
            pane0.engine.reload_starred();
            if (pane1Loader.item)
                pane1Loader.item.engine.reload_starred();
        }
    }

    Theme {
        id: theme
        coreBackend: core
        property bool browseArchives: true
    }

    // Decorative background blobs (skipped in low-power mode, when background is translucent, or when disabled).
    Item {
        anchors.fill: parent
        visible: !theme.lowPower && theme.showBackgroundShapes && theme.effectiveBackgroundOpacity >= 0.98
        Rectangle {
            width: 420
            height: 220
            radius: theme.pillRadius(width, height)
            x: -40
            y: -50
            color: theme.primaryContainer
            opacity: theme.isDark ? 0.22 : 0.35
        }
        Rectangle {
            width: 380
            height: 380
            radius: theme.scaledRadius(190)
            x: parent.width - 280
            y: parent.height - 300
            color: theme.secondaryContainer
            opacity: theme.isDark ? 0.18 : 0.28
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10
        z: 1

        TopToolbar {
            id: topToolbar
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.topMargin: 14
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            appTheme: theme
            coreBackend: core
            engine: window.engine
            activeView: window.activeView
            isAuxView: window.isAuxView
            searchScope: window.searchScope
            hostWidth: window.width
            settingsUrlText: window.settingsUrl()
            settingsTabLabel: window.settingsTabName()
            viewMenuOpen: overlayHost.viewMenuOpen
            emptyTrashArmed: window.emptyTrashArmed
            terminalVisible: window.terminalVisible && window.activeView === "files"
            onBackRequested: {
                if (engine.is_searching_everywhere) {
                    engine.clear_search();
                    searchInput.text = "";
                } else if (window.isAuxView) {
                    window.showFiles();
                } else {
                    engine.go_back();
                }
            }
            onForwardRequested: engine.go_forward()
            onRefreshRequested: window.refreshCurrentView()
            onNewTabRequested: window.newTab((engine.location_kind === "dir" || window.isVirtualPhoneKind(engine.location_kind)) ? engine.current_path : "")
            onNewWindowRequested: core.open_new_window((engine.location_kind === "dir" || window.isVirtualPhoneKind(engine.location_kind)) ? engine.current_path : "")
            onStartPathEditRequested: window.startEditingPath()
            onCommitPathEditRequested: function (rawPath) {
                window.commitPathEdit(rawPath);
            }
            onCancelPathEditRequested: globalKeyHandler.forceActiveFocus()
            onDefocusInputsRequested: window.defocusInputs()
            onPathBarContextRequested: function (sceneX, sceneY) {
                if (engine.location_kind === "dir")
                    contextMenuHost.openCrumbMenu(engine.current_path, sceneX, sceneY);
            }
            onCrumbClicked: function (path) {
                engine.set_path(path);
            }
            onCrumbMiddleClicked: function (path) {
                window.newTab(path);
            }
            onCrumbContextRequested: function (path, sceneX, sceneY) {
                contextMenuHost.openCrumbMenu(path, sceneX, sceneY);
            }
            onCrumbDropped: function (drop, destPath, dropAreaItem) {
                var paths = window.urlsToPaths(drop.urls).filter(function (p) {
                    return p !== destPath;
                });
                if (paths.length === 0)
                    return;
                var asCopy = (drop.source === dragProxy) ? dragManager.asCopy : (drop.proposedAction === Qt.CopyAction);
                drop.accept(asCopy ? Qt.CopyAction : Qt.MoveAction);
                if (dragManager.isRmb) {
                    var pt = dropAreaItem.mapToItem(window.contentItem, drop.x, drop.y);
                    window.showRmbDropMenu(pt.x, pt.y, paths, destPath);
                } else {
                    window.handleDrop(paths, destPath, asCopy);
                }
            }
            onShowFilesRequested: window.showFiles()
            onEscapeSearchRequested: globalKeyHandler.forceActiveFocus()
            onSearchDownRequested: {
                window.keyboardNavActive = true;
                window.activePane.moveSelection(0, 1, false);
                globalKeyHandler.forceActiveFocus();
            }
            onSearchActivateRequested: {
                if (window.activePane.selectedCount === 0 && engine.item_count > 0)
                    window.activePane.selectRow(0, false, false);
                window.activePane.openSelected();
            }
            onSearchSettingsRequested: function (sceneX, sceneY) {
                overlayHost.openSearchSettings(sceneX, sceneY);
            }
            onToggleViewModeRequested: viewPrefs.toggleView()
            onToggleViewMenuRequested: overlayHost.toggleViewMenu(topToolbar.viewAnchorItem)
            onToggleTerminalRequested: window.toggleTerminal()
            onEmptyTrashRequested: window.confirmEmptyTrash(true)
            onTooltipShowRequested: function (anchor, text) {
                tooltip.show(anchor, text);
            }
            onTooltipHideRequested: function (anchor) {
                tooltip.hide(anchor);
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.bottomMargin: 20
            spacing: 16

            Sidebar.Rail {
                id: sidebar
                Layout.fillHeight: true
                Layout.preferredWidth: implicitWidth
                Behavior on Layout.preferredWidth {
                    enabled: theme.animate && !sidebar.resizing
                    SpringAnimation {
                        spring: theme.springFast
                        damping: theme.springFastDamping
                    }
                }
                activeId: {
                    if (window.activeView === "settings")
                        return "settings";
                    if (window.activeView === "pc")
                        return "pc";
                    var kind = window.engine.location_kind;
                    if (kind === "trash" || kind === "recent" || kind === "starred")
                        return kind;
                    for (var i = 0; i < places.length; ++i) {
                        if (places[i].path && places[i].path === window.engine.current_path)
                            return places[i].id;
                    }
                    var drives = sidebar.drives || [];
                    for (var d = 0; d < drives.length; ++d) {
                        if (kind === "mtp" && drives[d].provider === "mtp" && window.engine.current_path.indexOf(drives[d].device) === 0)
                            return "device:" + drives[d].device;
                        if (kind === "adb" && drives[d].provider === "adb" && window.engine.current_path.indexOf(drives[d].device.replace(/\/sdcard$/, "")) === 0)
                            return "device:" + drives[d].device;
                        if (drives[d].is_mounted && drives[d].mount_point && drives[d].mount_point === window.engine.current_path)
                            return "device:" + drives[d].device;
                    }
                    return "";
                }
                onPlaceClicked: function (place, inNewTab) {
                    window.cancelDriveOpen();
                    if (place.kind === "pc") {
                        if (inNewTab) {
                            window.newTab("pc://");
                            return;
                        }
                        window.openPc();
                        return;
                    }
                    if (place.kind === "network" || place.kind === "smb") {
                        if (inNewTab && place.connected && place.path) {
                            window.newTab(place.path);
                            return;
                        }
                        window.showFiles();
                        window.searchInput.text = "";
                        if (place.connected && place.path)
                            window.engine.set_path(place.path);
                        else
                            core.connect_network(place.profile_id, "", false);
                        return;
                    }
                    if (place.kind === "smb-discovery") {
                        var shares = place.shares || [];
                        window.openSmbEditor({
                            server: place.server,
                            name: place.name,
                            share: shares.length > 0 ? shares[0] : ""
                        });
                        return;
                    }
                    if (inNewTab && place.path) {
                        window.newTab(place.path);
                        return;
                    }
                    window.showFiles();
                    window.searchInput.text = "";
                    if (place.kind === "trash")
                        window.engine.open_trash();
                    else if (place.kind === "recent")
                        window.engine.open_recent();
                    else if (place.kind === "starred")
                        window.engine.open_starred();
                    else if (place.missing)
                        window.toast("error", qsTr("“%1” no longer exists").arg(place.path));
                    else
                        window.engine.set_path(place.path);
                }
                onDriveClicked: function (drive, inNewTab) {
                    window.openDrive(drive, inNewTab);
                }
                onDriveMenuRequested: function (drive, x, y) {
                    window.openDriveContextMenu(drive, x, y);
                }
                onSettingsClicked: window.openSettings()
                onPlaceMenuRequested: function (place, x, y) {
                    contextMenuHost.openPlaceMenu(place, x, y);
                }
                onSidebarMenuRequested: function (x, y) {
                    contextMenuHost.openSidebarMenu(x, y);
                }
                Component.onCompleted: Qt.callLater(sidebar.updateHighlight)
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                TabStrip {
                    id: tabStrip
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? 36 : 0
                    appTheme: theme
                    coreBackend: core
                    tabs: window.tabs
                    currentTab: window.currentTab
                    activeView: window.activeView
                    splitView: window.splitView
                    pane0DirName: window.pane0.engine.current_dir_name
                    pane1DirName: window.pane1Loader.item ? window.pane1Loader.item.engine.current_dir_name : ""
                    pane0Active: window.activePane === window.pane0
                    pane1Active: !!(window.pane1Loader.item && window.activePane === window.pane1Loader.item)
                    resolveTabDestinationFn: window.resolveTabDestination
                    handleTabDropFn: window.handleTabDrop
                    onTabActivated: function (index, focusRightPane) {
                        window.switchTab(index);
                        if (focusRightPane && window.pane1Loader.item)
                            window.setActivePane(window.pane1Loader.item);
                        else
                            window.setActivePane(window.pane0);
                    }
                    onTabCloseRequested: function (index) {
                        window.closeTab(index);
                    }
                    onTabMoved: function (fromIndex, toIndex) {
                        window.moveTab(fromIndex, toIndex);
                    }
                    onNewTabRequested: window.newTab((window.engine.location_kind === "dir" || window.isVirtualPhoneKind(window.engine.location_kind)) ? window.engine.current_path : "")
                }

                Item {
                    id: stageHost
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    WorkspaceStage {
                        id: workspaceStage
                        x: 0
                        y: 0
                        width: terminalDock.dockRight && terminalDock.dockSize > 0 ? Math.max(0, stageHost.width - terminalDock.dockSize - terminalDock.dockGap) : stageHost.width
                        height: !terminalDock.dockRight && terminalDock.dockSize > 0 ? Math.max(0, stageHost.height - terminalDock.dockSize - terminalDock.dockGap) : stageHost.height
                        appTheme: theme
                        activeView: window.activeView
                        splitView: window.splitView
                        activePane: window.activePane
                        keyboardNavActive: window.keyboardNavActive
                        keyForwardTarget: window.globalKeyHandler
                        settingsOpened: window.settingsOpened
                        settingsTab: window.settingsTab
                        settingsSearchQuery: window.activeView === "settings" ? window.searchInput.text : ""
                        pcOpened: window.pcOpened
                        onActivePaneRequested: function (p) {
                            window.setActivePane(p);
                        }
                        onSplitLoaded: window.seedSplit()
                        onSettingsTabSelected: function (tabIndex) {
                            window.settingsTab = tabIndex;
                        }
                        onSettingsSearchCleared: window.searchInput.text = ""
                        onOpenNetworkEditorRequested: function (p) {
                            window.openNetworkEditor(p);
                        }
                        onRemoveNetworkDriveRequested: function (id, l) {
                            window.removeNetworkDrive(id, l);
                        }
                    }

                    Terminal.DockHost {
                        id: terminalDock
                        anchors.fill: parent
                        appTheme: theme
                        activeView: window.activeView
                        currentPath: window.engine ? window.engine.current_path : ""
                        locationKind: window.engine ? window.engine.location_kind : ""
                        onRestoreFocusRequested: globalKeyHandler.forceActiveFocus()
                        onNavigateLoafRequested: function (localDir) {
                            if (window.activeView === "files" && window.engine)
                                window.engine.set_path(localDir);
                        }
                        onToastRequested: function (kind, text) {
                            window.toast(kind, text);
                        }
                    }
                }
            }
        }
    }

    DragCoordinator {
        id: dragCoordinator
        appTheme: theme
        activePane: window.activePane
    }

    ContextMenuHost {
        id: contextMenuHost
        appTheme: theme
        coreBackend: core
        sidebarExpanded: sidebar.expanded
        canLinkDropFn: function (paths, dest) {
            return window.canLinkDrop(paths, dest);
        }
        onNewTabRequested: function (path) {
            window.newTab(path);
        }
        onPasteIntoRequested: function (destPath) {
            window.pasteInto(destPath);
        }
        onToastRequested: function (kind, message) {
            window.toast(kind, message);
        }
        onPropertiesRequested: function (paths, initialAnalysis) {
            window.showProperties(paths, !!initialAnalysis);
        }
        onToggleSidebarRequested: sidebar.expanded = !sidebar.expanded
        onCustomizeSidebarRequested: window.openCustomizeSidebar()
        onOpenNetworkEditorRequested: function (entry) {
            window.openNetworkEditor(entry);
        }
        onOpenSmbEditorRequested: function (entry) {
            window.openSmbEditor(entry);
        }
        onRemoveNetworkDriveRequested: function (profileId, name) {
            window.removeNetworkDrive(profileId, name);
        }
        onNewCustomTabRequested: window.textPrompts.openNewCustomTab()
        onOpenPcRenameRequested: function (currentName) {
            window.textPrompts.openPcRename(currentName);
        }
        onOpenDriveRenameRequested: function (drive) {
            window.textPrompts.openDriveRename(drive);
        }
        onOpenUsbFlashRequested: function (imagePath, targetDisk) {
            window.openUsbFlash(imagePath, targetDisk);
        }
        onOpenDiskFormatRequested: function (preferredDevice, preferredDisk) {
            window.openDiskFormat(preferredDevice, preferredDisk);
        }
        onOpenPlaceEditRequested: function (place) {
            overlayHost.openPlaceEdit(place);
        }
        onOpenDriveRequested: function (drive, newTab) {
            window.openDrive(drive, newTab);
        }
        onTransferRequested: function (paths, dest, mode) {
            window.transfer(paths, dest, mode);
        }
    }

    Loaf.Tooltip {
        id: tooltip
    }

    OverlayHost {
        id: overlayHost
        appTheme: theme
        coreBackend: core
        engine: window.engine
        activePane: window.activePane
        viewPrefs: window.viewPrefs
        showHidden: window.showHidden
        splitView: window.splitView
        searchScope: window.searchScope
        hostWidth: window.width
        hostHeight: window.height
        onPreviewItemRequested: function (path) {
            window.previewItem(path);
        }
        onToastRequested: function (kind, message) {
            window.toast(kind, message);
        }
        onToggleSplitRequested: window.toggleSplit()
        onFilterFolderRequested: {
            if (window.engine.is_searching_everywhere) {
                window.engine.clear_search();
                if (window.searchInput.text.trim().length > 0)
                    window.engine.set_filter(window.searchInput.text.trim());
            }
        }
        onSearchSubfoldersRequested: {
            if (window.engine.is_searching_everywhere && window.searchScope === "folder") {
                window.engine.clear_search();
                if (window.searchInput.text.trim().length > 0)
                    window.engine.set_filter(window.searchInput.text.trim());
                return;
            }
            window.searchScope = "folder";
            var q = window.searchInput.text.trim();
            if (q.length > 0) {
                window.engine.set_filter("");
                window.engine.search(q, "folder", theme.searchContents);
            } else {
                window.searchInput.forceActiveFocus();
            }
        }
        onSearchEverywhereRequested: {
            if (window.engine.is_searching_everywhere && window.searchScope === "home") {
                window.engine.clear_search();
                if (window.searchInput.text.trim().length > 0)
                    window.engine.set_filter(window.searchInput.text.trim());
                return;
            }
            window.searchScope = "home";
            var q = window.searchInput.text.trim();
            if (q.length > 0) {
                window.engine.set_filter("");
                window.engine.search(q, "home", theme.searchContents);
            } else {
                window.searchInput.forceActiveFocus();
            }
        }
        onSearchContentsToggled: function (c) {
            theme.searchContents = c;
            if (window.engine.is_searching_everywhere && window.searchInput.text.trim().length > 0)
                window.engine.search(window.searchInput.text.trim(), window.searchScope, theme.searchContents);
        }
        onItemCreated: function (createdPath) {
            window.activePane.pendingSelect = [createdPath];
        }
        onSelectPatternRequested: function (pattern) {
            window.activePane.selectPattern(pattern);
        }
        onRemoveNetworkDriveRequested: function (profileId, label) {
            window.removeNetworkDrive(profileId, label);
        }
        onBrowseUsbFlashImageRequested: function (startPath) {
            window.browseUsbFlashImage(startPath);
        }
        onOpenFormattedMountRequested: function (mountPoint) {
            if (!mountPoint || mountPoint.length === 0)
                return;
            window.navigateMountedPath(mountPoint, false);
        }
    }
}
