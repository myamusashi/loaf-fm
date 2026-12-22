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
    // Settings and This PC are created the first time they're shown.
    property bool settingsOpened: false
    property bool pcOpened: false
    property bool terminalOpened: false
    property bool terminalVisible: false
    property string terminalInitialDir: ""
    readonly property bool terminalHasFocus: !!(terminalLoader.item && terminalLoader.item.terminalHasFocus)
    readonly property var pcView: pcLoader.item
    property int settingsTab: 0
    property alias isEditingPath: topToolbar.isEditingPath
    readonly property alias searchInput: topToolbar.searchInput
    property bool keyboardNavActive: false
    property bool splitView: false
    readonly property bool showHidden: activePane ? activePane.engine.show_hidden : false

    function toggleShowHidden() {
        viewPrefs.setHidden(!window.engine.show_hidden);
    }

    // View preferences resolve by scope: a folder with its own entry uses it,
    // otherwise it inherits the nearest ancestor's entry, falling back to the
    // shared universal set at the filesystem root. Entry modes are "dir"
    // (own set), "universal" (pinned to the universal set) and "parent"
    // (keep climbing, the default). The scope pill at the top of the View
    // menu picks the active folder's mode. Exposed as a property so other
    // components (FilePane, settings tabs) can reach the manager; ids alone
    // are file-scoped.
    readonly property alias viewPrefs: viewPrefsManager

    ViewPrefsController {
        id: viewPrefsBackend
    }

    SessionController {
        id: sessionController
    }

    QtObject {
        id: viewPrefsManager

        readonly property alias mode: viewPrefsBackend.mode

        function liveSnapshot(eng) {
            return {
                view: eng.view_mode,
                zoom: theme.zoomIndex,
                sort: eng.sort_by,
                sortAsc: eng.sort_ascending,
                group: eng.group_by,
                groupAsc: eng.group_ascending,
                folders: eng.folder_position,
                hidden: eng.show_hidden
            };
        }

        function load() {
            viewPrefsBackend.load(liveSnapshot(pane0.engine));
            refreshMode();
        }

        function applyTo(eng, p, withZoom) {
            if (!eng || !p)
                return;
            eng.apply_view_prefs(p.view || "", p.sort || "", !!p.sortAsc, p.group || "", !!p.groupAsc, p.folders || "", !!p.hidden, false);
            if (withZoom && theme.zoomIndex !== p.zoom)
                theme.zoomIndex = p.zoom;
        }

        function syncPane(eng) {
            if (!eng)
                return;
            var p = viewPrefsBackend.scopeFor(eng.current_path, eng.location_kind);
            if (!p)
                return;
            applyTo(eng, p, eng === window.engine);
            if (eng === window.engine)
                refreshMode();
        }

        function syncAll() {
            syncPane(pane0.engine);
            if (pane1Loader.item)
                syncPane(pane1Loader.item.engine);
            refreshMode();
        }

        function refreshMode() {
            var eng = window.engine;
            viewPrefsBackend.refreshMode(eng ? eng.current_path : "", eng ? eng.location_kind : "");
        }

        function set(key, value) {
            var eng = window.engine;
            if (!eng)
                return;
            viewPrefsBackend.setPreference(eng.location_kind, eng.current_path, liveSnapshot(eng), key, value);
            syncAll();
        }

        function setMode(m) {
            var eng = window.engine;
            if (!eng)
                return;
            viewPrefsBackend.setMode(eng.location_kind, eng.current_path, liveSnapshot(eng), m);
            syncAll();
        }

        function setView(v) {
            set("view", v);
        }
        function setZoom(i) {
            set("zoom", Math.max(0, Math.min(theme.zoomLevels.length - 1, Math.round(i))));
        }
        function zoom(dir) {
            setZoom(theme.zoomIndex + dir);
        }
        function toggleView() {
            var cur = window.engine.view_mode;
            set("view", cur === "grid" ? "list" : "grid");
        }
        function setHidden(v) {
            set("hidden", v);
        }
        function sortBy(key, defaultAsc) {
            var eng = window.engine;
            var asc = (eng.sort_by === key) ? !eng.sort_ascending : defaultAsc;
            set("sort", key);
            set("sortAsc", asc);
        }
    }
    property var activePane: pane0
    // The engine (model) of the pane the user is working in.
    readonly property var engine: activePane ? activePane.engine : pane0.engine
    property string searchScope: "folder"

    // Tabs: [{ states: [json, json], split: bool, active: 0|1, title }]
    property var tabs: [
        {
            states: ["", ""],
            split: false,
            active: 0,
            title: ""
        }
    ]
    property int currentTab: 0
    property bool movingTab: false

    // Async drive mount auto-open tracking
    property var mtpClipboardPaths: []
    property bool mtpClipboardCut: false
    property string pendingMountDevice: ""
    property string pendingMountImagePath: ""
    property bool pendingMountInNewTab: false
    property string pendingMountView: ""

    function cancelDriveOpen() {
        pendingMountDevice = "";
        pendingMountImagePath = "";
        pendingMountInNewTab = false;
        pendingMountView = "";
    }

    // Settings and This PC are rebuilt on demand, so drop each view once it
    // has been hidden for a while to reclaim QObjects and GPU resources.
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
        if ((pendingMountDevice.length > 0 || pendingMountImagePath.length > 0) && activeView !== pendingMountView)
            cancelDriveOpen();
    }

    onCurrentTabChanged: if (!movingTab)
        cancelDriveOpen()
    onActivePaneChanged: {
        topToolbar.searchBar.syncSearchBox();
        viewPrefs.refreshMode();
        if (window.engine)
            viewPrefs.syncPane(window.engine);
        cancelDriveOpen();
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

    function isVirtualPhoneKind(kind) {
        return kind === "mtp" || kind === "adb";
    }

    function openDrive(d, inNewTab) {
        if (!d || !d.device)
            return;
        if (d.provider === "adb") {
            window.cancelDriveOpen();
            if (d.is_locked) {
                window.toast("info", qsTr("Unlock your Android device and tap “Allow USB debugging”, then try again."));
                core.load_drives();
                return;
            }
            if (inNewTab)
                window.newTab(d.device);
            else {
                window.showFiles();
                searchInput.text = "";
                engine.set_path(d.device);
            }
            return;
        }
        if (d.provider === "mtp") {
            window.cancelDriveOpen();
            if (inNewTab)
                window.newTab(d.device);
            else {
                window.showFiles();
                searchInput.text = "";
                engine.set_path(d.device);
            }
            return;
        }
        if (d.is_mounted && d.mount_point) {
            window.cancelDriveOpen();
            if (inNewTab) {
                window.newTab(d.mount_point);
                return;
            }
            window.showFiles();
            searchInput.text = "";
            engine.set_path(d.mount_point);
            return;
        }
        if (core.busy)
            return;
        if (window.pendingMountDevice.length > 0)
            return;

        window.pendingMountDevice = d.device || "";
        window.pendingMountInNewTab = !!inNewTab;
        window.pendingMountView = window.activeView;
        window.mountDrive(d);
    }

    function mountDrive(d) {
        if (!d)
            return;
        if (d.provider === "mtp" || d.provider === "adb") {
            window.openDrive(d, false);
            return;
        }
        if (core.busy)
            return;
        if (d.is_locked)
            core.unlock_drive(d.device, "", false);
        else
            core.mount_drive(d.device);
    }

    function unmountDrive(d) {
        if (!d)
            return;
        if (core.busy)
            return;
        core.unmount_drive(d.device);
    }

    function mountImage(path) {
        if (!path || path.length === 0)
            return;
        if (core.busy || window.pendingMountImagePath.length > 0)
            return;
        window.pendingMountDevice = "";
        window.pendingMountImagePath = path;
        window.pendingMountInNewTab = false;
        window.pendingMountView = window.activeView;
        core.mount_image(path);
    }

    // Paths currently cut to the clipboard (dimmed in the views).
    property var cutSet: ({})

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
    // Opens a lazily loaded dialog or menu: creates it on first use, then calls fn(args).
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
    function openPropsDialog(paths, initialAnalysis) {
        overlayHost.openPropsDialog(paths, !!initialAnalysis);
    }
    function openBatchRename(items) {
        overlayHost.openBatchRename(items);
    }
    function openConflictDialog(conflicts, paths, dest, mode, fromCut) {
        overlayHost.openConflictDialog(conflicts, paths, dest, mode, fromCut);
    }

    readonly property bool isAuxView: activeView === "settings" || activeView === "pc"
    readonly property bool anyModalOpen: overlayHost.anyDialogOpen || window.isEditingPath
    readonly property bool gridKeyboardReady: activeView === "files" && !searchInput.activeFocus && !sidebar.keyboardHasFocus && !topToolbar.toolbarButtonHasFocus && !topToolbar.pathBar.inputActiveFocus && !anyModalOpen && !terminalHasFocus && !!activePane && activePane.renamingPath === ""

    function toggleTerminal() {
        if (!terminalOpened) {
            terminalInitialDir = "";
            terminalOpened = true;
            terminalVisible = true;
            return;
        }
        terminalVisible = !terminalVisible;
        if (terminalVisible) {
            if (terminalLoader.item)
                Qt.callLater(terminalLoader.item.focusTerminal);
        } else {
            globalKeyHandler.forceActiveFocus();
        }
    }

    function openBuiltinTerminalIn(dir) {
        var target = (typeof dir === "string" && dir.length > 0) ? dir : (window.engine ? window.engine.current_path : "");
        if (!terminalOpened) {
            terminalInitialDir = target;
            terminalOpened = true;
            terminalVisible = true;
            return;
        }
        terminalVisible = true;
        if (terminalLoader.item)
            terminalLoader.item.openDirectory(target);
    }

    function closeTerminal() {
        terminalVisible = false;
        terminalOpened = false;
        terminalInitialDir = "";
        globalKeyHandler.forceActiveFocus();
    }
    // helpers used by the panes and dialogs

    // Reloads the visible panes from scratch, for changes a listing diff
    // can't see (a custom icon keeps the same path and mtime).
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
        // Read here so every icon binding re-resolves once the real system
        // theme is known (it is detected off the UI thread at startup).
        void core.icon_theme;
        var source = theme.iconSource === "adwaita" ? "adwaita" : theme.iconSource === "custom" ? theme.customIconTheme : "system";
        return core.resolve_icon(source, name);
    }

    function urlsToPaths(urls) {
        return NativeBridge.urlsToPaths(urls);
    }

    function defocusInputs() {
        if (searchInput.activeFocus)
            searchInput.focus = false;
        if (isEditingPath)
            isEditingPath = false;
        globalKeyHandler.forceActiveFocus();
    }

    function showFiles() {
        if (activeView === "files")
            return;
        activeView = "files";
        // The tab has to forget it was a PC / Settings tab, otherwise the
        // sidebar keeps finding "the tab that shows This PC" and switching to
        // it does nothing once you have navigated away from it.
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

    function refreshCutSet() {
        var c = NativeBridge.clipboardFiles();
        var s = {};
        if (c.cut) {
            for (var i = 0; i < c.paths.length; ++i)
                s[c.paths[i]] = true;
        }
        cutSet = s;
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

    Connections {
        target: NativeBridge
        function onClipboardChanged() {
            window.mtpClipboardPaths = [];
            window.mtpClipboardCut = false;
            window.refreshCutSet();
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
        // Tap (short press): opens and stays. Hold: closes on release.
        // A press shorter than the hold threshold is a toggle, not a hold.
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

    // Active portal picker windows keyed by D-Bus handle.
    property var pickerWindows: ({})

    Component {
        id: pickerComponent
        Picker.Window {}
    }

    function openPicker(handle, specJson) {
        var win = pickerComponent.createObject(null, {
            "request": JSON.parse(specJson)
        });
        if (!win)
            return;
        pickerWindows[handle] = win;
        win.finished.connect(window.pickerFinished);
    }

    function pickerFinished(handle) {
        delete pickerWindows[handle];
    }

    function closePicker(handle) {
        var win = pickerWindows[handle];
        if (!win)
            return;
        delete pickerWindows[handle];
        win.dismiss();
    }

    function openUsbFlash(imagePath, targetDisk) {
        overlayHost.openUsbFlash(imagePath || "", targetDisk || "");
    }

    function openDiskFormat(preferredDevice, preferredDisk) {
        overlayHost.openDiskFormat(preferredDevice || "", preferredDisk || "");
    }

    function browseUsbFlashImage(startPath) {
        var startDir = "";
        if (startPath && startPath.length > 0) {
            var slash = startPath.lastIndexOf("/");
            if (slash > 0)
                startDir = startPath.substring(0, slash);
        }
        if (startDir.length === 0)
            startDir = core.user_dir("DOWNLOAD") || core.user_dir("HOME") || "";
        var win = pickerComponent.createObject(null, {
            "request": {
                "local": true,
                "handle": "local-usb-flash-picker",
                "kind": "open",
                "title": qsTr("Select Disk Image"),
                "accept_label": qsTr("Select"),
                "multiple": false,
                "directory": false,
                "modal": true,
                "current_folder": startDir,
                "filters": [
                    {
                        "name": qsTr("Disk images"),
                        "patterns": [[0, "*.iso"], [0, "*.img"], [0, "*.raw"], [0, "*.wic"], [0, "*.hddimg"], [0, "*.bin"], [0, "*.iso.gz"], [0, "*.iso.xz"], [0, "*.iso.zst"], [0, "*.iso.bz2"], [0, "*.img.gz"], [0, "*.img.xz"], [0, "*.img.zst"], [0, "*.img.bz2"], [0, "*.raw.gz"], [0, "*.raw.xz"], [0, "*.raw.zst"], [0, "*.raw.bz2"], [0, "*.wic.gz"], [0, "*.wic.xz"], [0, "*.wic.zst"], [0, "*.wic.bz2"]]
                    }
                ],
                "current_filter": {
                    "name": qsTr("Disk images")
                }
            }
        });
        if (!win)
            return;
        win.localCompleted.connect(function (code, uris) {
            if (code === 0 && uris && uris.length > 0) {
                var paths = NativeBridge.urlsToPaths(uris);
                if (paths.length > 0)
                    overlayHost.setUsbFlashImage(paths[0]);
            }
        });
    }

    // Opens an item from a view: folders navigate, archives open as
    // folders when browsing is enabled, files launch their app.
    function openItem(pane, item) {
        if (!item || !item.path)
            return;
        if (item.is_dir) {
            var openMode = theme.openFolderMode || "current";
            if (openMode === "tab") {
                window.newTab(item.path);
            } else if (openMode === "split") {
                if (!window.splitView) {
                    // Keep the folder the user is browsing on the left and show
                    // the new directory in the freshly created right pane.
                    window.toggleSplit(item.path);
                } else {
                    pane.engine.set_path(item.path);
                }
            } else {
                pane.engine.set_path(item.path);
            }
            showFiles();
        } else if (window.isVirtualPhoneKind(pane.engine.location_kind)) {
            core.open_item(item.path);
        } else if (pane.engine.location_kind === "trash") {
            openQuickLook(item.path);
        } else if (core.is_archive_file(item.path) && theme.archiveOpenAction === "extract") {
            core.extract(item.path, true, "");
        } else if (theme.browseArchives && theme.archiveOpenAction === "browse" && core.is_archive_file(item.path)) {
            pane.engine.set_path("archive://" + item.path + "#");
        } else if (core.is_direct_mount_image_file(item.path)) {
            window.mountImage(item.path);
        } else {
            core.open_item(item.path);
        }
    }

    function selectedPaths() {
        return activePane.selectedPaths();
    }

    function copySelection(cut) {
        var paths = selectedPaths();
        if (paths.length === 0 || engine.location_kind === "archive" || engine.location_kind === "trash")
            return;
        if (window.isVirtualPhoneKind(engine.location_kind)) {
            if (cut && engine.read_only)
                return;
            NativeBridge.setClipboardFiles(paths, cut);
            mtpClipboardPaths = paths.slice();
            mtpClipboardCut = cut;
            var selected = {};
            if (cut)
                paths.forEach(function (path) {
                    selected[path] = true;
                });
            cutSet = selected;
            toast("info", qsTr("%n phone item(s) copied to Loaf's clipboard", "", paths.length));
            return;
        }
        NativeBridge.setClipboardFiles(paths, cut);
        toast("info", cut ? qsTr("%n item(s) cut", "", paths.length) : qsTr("%n item(s) copied", "", paths.length));
    }

    function copyPathOfSelection() {
        var paths = selectedPaths();
        if (paths.length === 0)
            paths = [engine.current_path];
        NativeBridge.setClipboardText(paths.join("\n"));
        toast("info", qsTr("Path copied"));
    }

    function pasteInto(dest) {
        if (mtpClipboardPaths.length > 0) {
            transfer(mtpClipboardPaths.slice(), dest, mtpClipboardCut ? "move" : "copy", mtpClipboardCut);
            return;
        }
        var c = NativeBridge.clipboardFiles();
        if (!c.paths || c.paths.length === 0 || !dest)
            return;
        transfer(c.paths, dest, c.cut ? "move" : "copy", c.cut);
    }

    function afterCutPaste() {
        NativeBridge.clearClipboardIfOurs();
    }

    // Starts a copy/move, asking first when names clash. `fromCut` is set
    // only when pasting a cut, which is when the clipboard gets used up.
    function transfer(paths, dest, mode, fromCut) {
        if (dest.indexOf("mtp:") === 0 || dest.indexOf("adb:") === 0 || paths.some(function (path) {
            return path.indexOf("mtp:") === 0 || path.indexOf("adb:") === 0;
        })) {
            core.transfer(JSON.stringify(paths), dest, mode, "rename");
            return;
        }
        var conflicts = JSON.parse(core.check_conflicts(JSON.stringify(paths), dest) || "[]");
        if (conflicts.length > 0) {
            openConflictDialog(conflicts, paths, dest, mode, !!fromCut);
            return;
        }
        core.transfer(JSON.stringify(paths), dest, mode, "rename");
        if (fromCut)
            afterCutPaste();
    }

    function handleDrop(paths, destDir, asCopy) {
        if (!destDir || paths.length === 0)
            return;
        transfer(paths, destDir, asCopy ? "copy" : "move");
    }

    function canLinkDrop(paths, destDir) {
        return paths && paths.length > 0 && destDir && destDir.indexOf("/") === 0 && NativeBridge.isDirectory(destDir) && NativeBridge.isWritable(destDir) && paths.every(function (path) {
            return path.indexOf("/") === 0;
        });
    }

    function handleTabDrop(drop, paths, destDir, px, py) {
        if (!destDir || !paths || paths.length === 0) {
            if (drop)
                drop.accept(Qt.IgnoreAction);
            return false;
        }
        if (destDir.indexOf("/") === 0) {
            if (!NativeBridge.isWritable(destDir) || !NativeBridge.isDirectory(destDir)) {
                if (drop)
                    drop.accept(Qt.IgnoreAction);
                return false;
            }
        }
        var isInternal = drop && drop.source === dragProxy;
        var supported = ((drop && drop.supportedActions !== undefined) ? drop.supportedActions : (Qt.CopyAction | Qt.MoveAction)) & (Qt.CopyAction | Qt.MoveAction | Qt.LinkAction);
        var canLink = window.canLinkDrop(paths, destDir);
        // Loaf owns the asynchronous transfer; external Move acknowledgements can delete the source prematurely.
        var acknowledgement = (supported & Qt.CopyAction) ? Qt.CopyAction : ((supported & Qt.LinkAction) && canLink ? Qt.LinkAction : (isInternal && (supported & Qt.MoveAction) ? Qt.MoveAction : Qt.IgnoreAction));
        if (acknowledgement === Qt.IgnoreAction) {
            if (drop)
                drop.accept(Qt.IgnoreAction);
            return false;
        }
        var rightButton = isInternal ? dragManager.isRmb : !!(NativeBridge.dropButtons() & Qt.RightButton);
        if (rightButton) {
            if (drop)
                drop.accept(acknowledgement);
            window.showRmbDropMenu(px, py, paths, destDir, supported);
            return true;
        }
        var asCopy = isInternal ? dragManager.asCopy : !!(NativeBridge.dropModifiers() & Qt.ControlModifier);
        var mode = asCopy ? ((supported & Qt.CopyAction) ? "copy" : "") : ((supported & Qt.MoveAction) ? "move" : ((supported & Qt.CopyAction) ? "copy" : (canLink ? "link" : "")));
        if (!mode) {
            if (drop)
                drop.accept(Qt.IgnoreAction);
            return false;
        }
        if (drop)
            drop.accept(acknowledgement);
        window.transfer(paths, destDir, mode);
        return true;
    }

    function trashSelection() {
        var paths = selectedPaths();
        if (paths.length === 0)
            return;
        if (engine.location_kind === "trash") {
            deleteSelection();
            return;
        }
        if (window.isVirtualPhoneKind(engine.location_kind)) {
            window.deleteSelection();
            return;
        }
        if (engine.location_kind === "archive")
            return;
        core.trash_items(JSON.stringify(paths));
        activePane.clearSelection();
    }

    function deleteSelection() {
        var paths = selectedPaths();
        if (paths.length === 0 || engine.location_kind === "archive" || (window.isVirtualPhoneKind(engine.location_kind) && engine.read_only))
            return;
        var pane = activePane;
        window.askConfirm(paths.length === 1 ? qsTr("Permanently delete “%1”?").arg(paths[0].split("/").pop()) : qsTr("Permanently delete %n item(s)?", "", paths.length), qsTr("Deleted items can't be restored."), qsTr("Delete"), function () {
            core.delete_items(JSON.stringify(paths));
            pane.clearSelection();
        });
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

    property bool spaceHeldForQuickLook: false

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
    function saveCurrentTab() {
        var t = tabs[currentTab];
        if (!t)
            return;
        t.view = window.activeView;
        if (window.activeView !== "settings" && window.activeView !== "pc") {
            t.states = [pane0.engine.get_state(), splitView && pane1Loader.item ? pane1Loader.item.engine.get_state() : (t.states[1] || "")];
        }
        t.split = splitView;
        t.active = activePane === pane0 ? 0 : 1;
        if (window.activeView === "settings")
            t.title = qsTr("Settings");
        else if (window.activeView === "pc")
            t.title = core.pc_name || core.hostname || qsTr("This PC");
        else
            t.title = engine.current_dir_name;
    }

    function restoreTab(i) {
        window.cancelDriveOpen();
        var t = tabs[i];
        if (!t)
            return;
        currentTab = i;
        activePane = pane0;
        pane0.clearSelection();
        pane0.renamingPath = "";
        if (pane1Loader.item) {
            pane1Loader.item.clearSelection();
            pane1Loader.item.renamingPath = "";
        }
        splitView = !!t.split;
        if (t.view === "settings" || t.view === "pc") {
            pane0.engine.clear_entries();
            if (pane1Loader.item)
                pane1Loader.item.engine.clear_entries();
        } else {
            if (t.states && t.states[0])
                pane0.engine.restore_state(t.states[0]);
            if (t.split && t.states && t.states[1]) {
                if (pane1Loader.item)
                    pane1Loader.item.engine.restore_state(t.states[1]);
                else
                    splitSeedState = t.states[1];
            }
        }
        splitSeedFocusRight = !!(t.split && t.active === 1 && !pane1Loader.item);
        activePane = (t.split && t.active === 1 && pane1Loader.item) ? pane1Loader.item : pane0;
        if (t.view === "settings")
            window.activeView = "settings";
        else if (t.view === "pc")
            window.activeView = "pc";
        else
            showFiles();
        scheduleSessionSave();
    }

    function switchTab(i) {
        if (i === currentTab || i < 0 || i >= tabs.length)
            return;
        saveCurrentTab();
        restoreTab(i);
        tabsChanged();
    }

    function moveTab(from, to) {
        if (from < 0 || to < 0 || from >= tabs.length || to >= tabs.length || from === to)
            return;
        saveCurrentTab();
        var active = tabs[currentTab];
        var list = tabs.slice();
        list.splice(to, 0, list.splice(from, 1)[0]);
        // Reindex the active record without restoring panes or cancelling its pending mount.
        movingTab = true;
        try {
            tabs = list;
            currentTab = list.indexOf(active);
        } finally {
            movingTab = false;
        }
    }

    // "Downloads" from a saved pane state (for tabs not shown yet).
    function titleFromState(stateJson) {
        return sessionController.titleFromState(stateJson, core.user_dir("HOME"));
    }

    // Resolves current folder destination for active or inactive tab, targeting
    // left or right pane if split. Virtual non-folder targets return empty string.
    function resolveTabDestination(tabIndex, splitRight) {
        if (tabIndex < 0 || tabIndex >= tabs.length)
            return "";
        if (tabIndex === currentTab) {
            if (activeView === "settings" || activeView === "pc")
                return "";
            if (splitRight && splitView && pane1Loader.item) {
                var rEngine = pane1Loader.item.engine;
                var rk = rEngine.location_kind;
                if (rEngine.read_only)
                    return "";
                return (rk === "dir" || rk === "mtp") ? rEngine.current_path : "";
            }
            var lEngine = pane0.engine;
            var lk = lEngine.location_kind;
            if (lEngine.read_only)
                return "";
            return (lk === "dir" || lk === "mtp") ? lEngine.current_path : "";
        }
        var t = tabs[tabIndex];
        if (!t || t.view === "settings" || t.view === "pc")
            return "";
        var paneIdx = (splitRight && t.split) ? 1 : 0;
        var stateStr = (t.states && t.states.length > paneIdx) ? t.states[paneIdx] : "";
        if (!stateStr)
            return "";
        try {
            var loc = JSON.parse(stateStr).location || "";
            if (!loc || typeof loc !== "string")
                return "";
            if (loc.indexOf("mtp:") === 0) {
                var rest = loc.substring(4);
                if (rest.indexOf("//loaf/") === 0)
                    rest = rest.substring(7);
                else if (rest.indexOf("//") === 0) {
                    rest = rest.substring(2);
                    if (rest.indexOf("loaf/") === 0)
                        rest = rest.substring(5);
                } else if (rest.indexOf("/") === 0) {
                    rest = rest.substring(1);
                }
                var mtpParts = rest.split("/").filter(function (p) {
                    return p.length > 0;
                });
                return mtpParts.length >= 2 ? loc : "";
            }
            if (loc.indexOf("file://") === 0) {
                var rawFile = loc.substring(7);
                try {
                    loc = decodeURIComponent(rawFile);
                } catch (e) {
                    loc = rawFile;
                }
            } else if (loc === "~")
                loc = core.user_dir("HOME");
            else if (loc.indexOf("~/") === 0)
                loc = core.user_dir("HOME") + loc.substring(1);
            if (loc.indexOf("/") === 0 && loc.indexOf("trash:") !== 0 && loc.indexOf("recent:") !== 0 && loc.indexOf("starred:") !== 0 && loc.indexOf("archive://") !== 0) {
                if (!NativeBridge.isDirectory(loc))
                    return "";
                return loc;
            }
            return "";
        } catch (e) {
            return "";
        }
    }

    function newTab(path) {
        saveCurrentTab();
        var isSettings = path === "settings://";
        var isPc = path === "pc://";
        var target = (isSettings || isPc) ? "" : (path || core.user_dir("HOME"));
        var list = tabs.slice();
        var state = JSON.stringify({
            location: target,
            back: [],
            forward: []
        });
        var title = isSettings ? qsTr("Settings") : (isPc ? (core.pc_name || core.hostname || qsTr("This PC")) : titleFromState(state));
        list.splice(currentTab + 1, 0, {
            states: [state, ""],
            split: false,
            active: 0,
            title: title,
            view: isSettings ? "settings" : (isPc ? "pc" : "files")
        });
        tabs = list;
        restoreTab(currentTab + 1);
    }

    // Records what the tab on screen is showing. Without this the strip (and a
    // later switch back) thinks a tab still shows whatever it showed first.
    function markCurrentTab(view, title) {
        var t = tabs[currentTab];
        if (!t)
            return;
        if (t.view === view && t.title === title)
            return;
        t.view = view;
        t.title = title;
        tabsChanged();
    }

    // This PC and Settings take over the current tab instead of stacking a new
    // one on every click. If one of them is already open in another tab, jump
    // there instead.
    function openPc() {
        if (activeView === "pc")
            return;
        for (var p = 0; p < tabs.length; ++p) {
            if (p !== currentTab && tabs[p] && tabs[p].view === "pc") {
                switchTab(p);
                return;
            }
        }
        activeView = "pc";
        markCurrentTab("pc", core.pc_name || core.hostname || qsTr("This PC"));
    }

    function openSettings() {
        if (activeView === "settings") {
            showFiles();
            return;
        }
        for (var p = 0; p < tabs.length; ++p) {
            if (p !== currentTab && tabs[p] && tabs[p].view === "settings") {
                switchTab(p);
                return;
            }
        }
        activeView = "settings";
        markCurrentTab("settings", qsTr("Settings"));
    }

    function openInNewTab(path) {
        newTab(path);
    }

    function closeTab(i) {
        if (tabs.length <= 1) {
            window.close();
            return;
        }
        if (i === currentTab) {
            var list = tabs.slice();
            list.splice(i, 1);
            tabs = list;
            restoreTab(Math.min(i, tabs.length - 1));
        } else {
            saveCurrentTab();
            var l2 = tabs.slice();
            l2.splice(i, 1);
            tabs = l2;
            if (i < currentTab)
                currentTab -= 1;
        }
    }

    property string splitSeedPath: ""
    // Saved state for the right pane, applied when its Loader creates the item.
    property string splitSeedState: ""
    property bool splitSeedFocusRight: false

    Timer {
        id: sessionSaveTimer
        interval: 800
        repeat: false
        onTriggered: {
            if (window.visible && !window.portalOnly && !NativeBridge.isAdmin)
                window.saveSession();
        }
    }

    function scheduleSessionSave() {
        if (window.visible && !window.portalOnly && !NativeBridge.isAdmin)
            sessionSaveTimer.restart();
    }

    function seedSplit() {
        if (!pane1Loader.item)
            return;
        if (splitSeedState !== "") {
            var st = splitSeedState;
            splitSeedState = "";
            pane1Loader.item.engine.restore_state(st);
            if (splitSeedFocusRight) {
                splitSeedFocusRight = false;
                activePane = pane1Loader.item;
            }
            return;
        }
        if (splitSeedPath === "")
            return;
        var p = splitSeedPath;
        splitSeedPath = "";
        pane1Loader.item.engine.set_path(p);
        activePane = pane1Loader.item;
    }

    function toggleSplit(seedPath) {
        if (window.activeView !== "files")
            return;
        if (splitView) {
            activePane = pane0;
            splitView = false;
            splitSeedPath = "";
            splitSeedFocusRight = false;
            scheduleSessionSave();
            return;
        }
        splitSeedPath = (typeof seedPath === "string" && seedPath.length > 0) ? seedPath : (engine.location_kind === "dir" ? engine.current_path : core.user_dir("HOME"));
        splitView = true;
        seedSplit();
        scheduleSessionSave();
    }

    function saveSession() {
        if (tabs.length === 0)
            return;
        saveCurrentTab();
        sessionController.saveSession(tabs, currentTab, window.width, window.height, window.visibility === Window.Maximized, sidebar.expanded);
    }

    function sanitizeSessionState(stateStr) {
        return sessionController.sanitizeState(stateStr, core.user_dir("HOME"));
    }

    // geometryOnly: started with explicit paths, so open just those.
    function restoreSession(geometryOnly) {
        var s = sessionController.loadSession(core.user_dir("HOME"), core.pc_name || core.hostname || qsTr("This PC"), qsTr("Settings"), NativeBridge.isAdmin);
        if (!s || !s.valid)
            return false;
        if (s.hasGeometry) {
            window.width = s.width;
            window.height = s.height;
        }
        if (!portalOnly && s.maximized === true)
            window.showMaximized();
        sidebar.expanded = s.sidebar === true;
        if (!geometryOnly && s.tabs && s.tabs.length > 0) {
            tabs = s.tabs;
            restoreTab(s.current);
            return true;
        }
        return false;
    }

    // Paths from the command line or D-Bus (another `loaf`, a browser's
    // "Show in folder", ...). The empty start-up emission from queueOpen
    // must not un-hide a portal-only window.
    function handleOpenRequest(paths, mode) {
        // A second `loaf --portal` only checks that we serve the portal.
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
        // Group by folder so several files in one folder end up selected
        // together in a single view.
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
                // Already showing that folder: just select the items.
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

    onClosing: saveSession()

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

    property bool mainWindowInitialized: false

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
        onDrives_jsonChanged: {
            if (window.pendingMountDevice.length > 0) {
                var drives = JSON.parse(core.drives_json || "[]");
                var present = drives.some(function (d) {
                    return d.device === window.pendingMountDevice || d.crypt_device === window.pendingMountDevice;
                });
                if (!present)
                    window.cancelDriveOpen();
            }
        }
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
                }
                if (ok && r.mode === "move" && JSON.stringify(r.sources) === JSON.stringify(window.mtpClipboardPaths)) {
                    window.mtpClipboardPaths = [];
                    window.mtpClipboardCut = false;
                    window.cutSet = {};
                }
            }
            if (kind === "drive") {
                if (r && r.action === "mount_image" && window.pendingMountImagePath.length > 0 && r.device === window.pendingMountImagePath) {
                    var imgNewTab = window.pendingMountInNewTab;
                    window.cancelDriveOpen();
                    if (ok && r.mount_point) {
                        if (imgNewTab)
                            window.newTab(r.mount_point);
                        else {
                            window.showFiles();
                            searchInput.text = "";
                            engine.set_path(r.mount_point);
                        }
                    }
                } else if (r && (r.action === "mount" || r.action === "unlock") && window.pendingMountDevice.length > 0 && r.device === window.pendingMountDevice) {
                    // A wrong password reopens the existing prompt; retain the
                    // user's navigation request for the authenticated retry.
                    var retrying = !ok && r.action === "unlock" && overlayHost.passwordModalVisible && overlayHost.passwordModal.request.device === r.device;
                    if (!retrying) {
                        var inNewTab = window.pendingMountInNewTab;
                        window.cancelDriveOpen();
                        if (ok && r.mount_point) {
                            if (inNewTab)
                                window.newTab(r.mount_point);
                            else {
                                window.showFiles();
                                searchInput.text = "";
                                engine.set_path(r.mount_point);
                            }
                        }
                    }
                }
            }
            if (r && r.created && r.created.length > 0) {
                // Select what was just created in the pane showing its folder.
                var parent = r.created[0].substring(0, r.created[0].lastIndexOf("/"));
                if (window.activePane.engine.current_path === parent)
                    window.activePane.pendingSelect = r.created;
            }
            // Views that aren't watched directly (trash on other drives,
            // recent, starred) refresh after operations.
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
            window.showFiles();
            searchInput.text = "";
            engine.set_path(path);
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

    // Re-scan the LAN periodically while visible so a NAS that was asleep at
    // startup still shows up without the user opening Settings.
    Timer {
        interval: 300000
        repeat: true
        triggeredOnStart: true
        running: window.visible && !window.portalOnly && theme.preferences.loaded && theme.smbAutoDiscovery
        onTriggered: core.refresh_smb_discovery()
    }

    Theme {
        id: theme
        coreBackend: core
        // Archives open like folders on double click.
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

    // The settings tab is part of the URL: settings://behavior and friends.
    // Order matches the `index` ids in SettingsView.mainTabsModel.
    readonly property var settingsSlugs: ["appearance", "text", "files", "behavior", "apps", "accessibility", "network", "share", "shortcuts", "experimental", "about"]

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
        var parsed = sessionController.parseLocationInput(raw, window.settingsSlugs);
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
                        // Discovered entries are not saved profiles yet: open the
                        // editor prefilled so the user can pick a share and name.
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
                onSettingsClicked: {
                    window.openSettings();
                }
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

                // Tab strip sits to the right of the sidebar, moving only mainStage down!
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

                    readonly property bool showTerminalDock: window.terminalVisible && window.activeView === "files"
                    readonly property bool dockRight: theme.terminalDockPosition === "right"
                    readonly property real dockGap: 12
                    readonly property real maxDockSize: dockRight ? Math.max(220, Math.round(width * 0.62)) : Math.max(160, Math.round(height * 0.65))
                    readonly property real dockSize: showTerminalDock ? Math.max(160, Math.min(maxDockSize, theme.terminalPanelSize)) : 0

                    WorkspaceStage {
                        id: workspaceStage
                        x: 0
                        y: 0
                        width: stageHost.dockRight && stageHost.dockSize > 0 ? Math.max(0, stageHost.width - stageHost.dockSize - stageHost.dockGap) : stageHost.width
                        height: !stageHost.dockRight && stageHost.dockSize > 0 ? Math.max(0, stageHost.height - stageHost.dockSize - stageHost.dockGap) : stageHost.height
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

                    // Draggable resize handle between file panes and docked terminal
                    Item {
                        id: terminalResizeHandle
                        visible: stageHost.showTerminalDock
                        x: stageHost.dockRight ? (stageHost.width - stageHost.dockSize - stageHost.dockGap) : 0
                        y: stageHost.dockRight ? 0 : (stageHost.height - stageHost.dockSize - stageHost.dockGap)
                        width: stageHost.dockRight ? stageHost.dockGap : stageHost.width
                        height: stageHost.dockRight ? stageHost.height : stageHost.dockGap

                        Rectangle {
                            anchors.centerIn: parent
                            width: stageHost.dockRight ? 4 : 44
                            height: stageHost.dockRight ? 44 : 4
                            radius: 2
                            color: resizeDrag.containsMouse || resizeDrag.pressed ? theme.primary : theme.outlineVariant
                            opacity: resizeDrag.containsMouse || resizeDrag.pressed ? 0.95 : 0.45
                        }

                        MouseArea {
                            id: resizeDrag
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: stageHost.dockRight ? Qt.SplitHCursor : Qt.SplitVCursor
                            property real startPos: 0
                            property real startSize: 0
                            onPressed: function (ev) {
                                var p = mapToItem(stageHost, ev.x, ev.y);
                                startPos = stageHost.dockRight ? p.x : p.y;
                                startSize = theme.terminalPanelSize;
                            }
                            onPositionChanged: function (ev) {
                                if (!pressed)
                                    return;
                                var p = mapToItem(stageHost, ev.x, ev.y);
                                var delta = startPos - (stageHost.dockRight ? p.x : p.y);
                                theme.terminalPanelSize = Math.round(Math.max(160, Math.min(stageHost.maxDockSize, startSize + delta)));
                            }
                        }
                    }

                    Item {
                        id: terminalDockContainer
                        visible: stageHost.showTerminalDock
                        x: stageHost.dockRight ? (stageHost.width - stageHost.dockSize) : 0
                        y: stageHost.dockRight ? 0 : (stageHost.height - stageHost.dockSize)
                        width: stageHost.dockRight ? stageHost.dockSize : stageHost.width
                        height: stageHost.dockRight ? stageHost.height : stageHost.dockSize

                        Loader {
                            id: terminalLoader
                            anchors.fill: parent
                            active: window.terminalOpened
                            sourceComponent: Terminal.Panel {
                                appTheme: theme
                                loafPath: window.engine ? window.engine.current_path : ""
                                loafLocationKind: window.engine ? window.engine.location_kind : ""
                                initialDirOverride: window.terminalInitialDir
                                panelShown: stageHost.showTerminalDock
                                onHideRequested: window.toggleTerminal()
                                onCloseRequested: window.closeTerminal()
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
        }
    }

    DragCoordinator {
        id: dragCoordinator
        appTheme: theme
        activePane: window.activePane
    }

    // Percent-encodes each path segment so names with spaces, '#' or '%'
    // survive as URIs in other applications.
    function fileUri(path) {
        return NativeBridge.fileUri(path);
    }
    // Two-step empty trash: first click arms, a hint toast follows half a
    // second later if no second click comes, second click empties. The
    // blocking "Empty the trash?" dialog is gone.
    property bool emptyTrashArmed: false
    Timer {
        id: emptyTrashHintTimer
        interval: 500
        onTriggered: if (window.emptyTrashArmed)
            window.toast("info", qsTr("Click again to confirm"))
    }
    Timer {
        id: emptyTrashDisarmTimer
        interval: 4000
        onTriggered: window.emptyTrashArmed = false
    }
    // Two-step empty trash: first click arms, second click empties. Full-size
    // header chip shows the hint on its own label; the mini (icon-only) chip
    // falls back to the confirm dialog; the rail broom gets a toast hint.
    function confirmEmptyTrash(inButtonLabel) {
        if (window.emptyTrashArmed) {
            window.emptyTrashArmed = false;
            emptyTrashHintTimer.stop();
            emptyTrashDisarmTimer.stop();
            core.empty_trash();
            return;
        }
        if (inButtonLabel && window.width < 900) {
            window.askConfirm(qsTr("Empty the trash?"), qsTr("All items in the trash will be permanently deleted."), qsTr("Empty Trash"), function () {
                core.empty_trash();
            });
            return;
        }
        window.emptyTrashArmed = true;
        emptyTrashDisarmTimer.restart();
        if (!inButtonLabel)
            emptyTrashHintTimer.restart();
    }

    function menuFromTree(tree, onPick) {
        var out = [];
        for (var i = 0; i < tree.length; ++i) {
            (function (node) {
                    if (node.children && node.children.length > 0)
                        out.push({
                            text: node.name,
                            icon: "folder",
                            submenu: window.menuFromTree(node.children, onPick)
                        });
                    else
                        out.push({
                            text: node.name,
                            icon: "file",
                            action: function () {
                                onPick(node.path);
                            }
                        });
                })(tree[i]);
        }
        return out;
    }

    function openWithData(paths) {
        try {
            return JSON.parse(core.open_with_data(paths[0]) || "{}");
        } catch (e) {
            return {};
        }
    }

    function appRow(app, paths, defaultId, icon) {
        return {
            text: app.name,
            icon: icon || "",
            iconUrl: icon ? "" : (app.icon || ""),
            checkable: app.id === defaultId,
            checked: app.id === defaultId,
            action: function () {
                core.open_with_app(JSON.stringify(paths), app.id);
            }
        };
    }

    function openWithMenu(paths, data) {
        var recommended = data.recommended || [];
        var recent = data.recent || [];
        var defaultId = data.defaultId || "";
        var used = {};
        var sub = [];
        for (var r = 0; r < recent.length; ++r) {
            used[recent[r].id] = true;
            sub.push(appRow(recent[r], paths, defaultId, "clock-counter-clockwise"));
        }
        var suggested = [];
        for (var i = 0; i < recommended.length; ++i) {
            if (used[recommended[i].id])
                continue;
            used[recommended[i].id] = true;
            suggested.push(recommended[i]);
        }
        if (suggested.length > 0) {
            if (sub.length > 0)
                sub.push({
                    text: qsTr("Suggested for this file"),
                    icon: "sparkle",
                    separatorBefore: true,
                    enabled: false
                });
            for (var s = 0; s < suggested.length; ++s)
                sub.push(appRow(suggested[s], paths, defaultId));
        }
        if (data.hasOthers) {
            sub.push({
                text: qsTr("Other Applications…"),
                icon: "list",
                separatorBefore: sub.length > 0,
                submenu: function () {
                    var others = JSON.parse(core.all_open_with_apps() || "[]");
                    var out = [];
                    for (var o = 0; o < others.length; ++o) {
                        if (!used[others[o].id])
                            out.push(appRow(others[o], paths, defaultId));
                    }
                    return out;
                }
            });
        }
        sub.push({
            text: qsTr("Run Custom Command…"),
            icon: "terminal",
            separatorBefore: sub.length > 0,
            action: function () {
                textPrompts.openCustomCommand(paths[0]);
            }
        });
        return sub;
    }

    function defaultAppRow(app, paths, defaultId, icon) {
        return {
            text: app.name,
            icon: icon || "",
            iconUrl: icon ? "" : (app.icon || ""),
            checkable: true,
            checked: app.id === defaultId,
            action: function () {
                core.set_default_app(paths[0], app.id);
            }
        };
    }

    function setDefaultMenu(paths, data) {
        var recommended = data.recommended || [];
        var recent = data.recent || [];
        var defaultId = data.defaultId || "";
        var used = {};
        var sub = [];
        for (var r = 0; r < recent.length; ++r) {
            used[recent[r].id] = true;
            sub.push(defaultAppRow(recent[r], paths, defaultId, "clock-counter-clockwise"));
        }
        for (var i = 0; i < recommended.length; ++i) {
            if (used[recommended[i].id])
                continue;
            used[recommended[i].id] = true;
            sub.push(defaultAppRow(recommended[i], paths, defaultId));
        }
        return sub;
    }

    function compressSubmenu(paths) {
        function go(fmt) {
            core.compress(JSON.stringify(paths), fmt, "");
        }
        var sub = [
            {
                text: qsTr(".zip Archive"),
                icon: "file-zip",
                action: function () {
                    go("zip");
                }
            },
            {
                text: qsTr("Encrypted .zip…"),
                icon: "lock",
                action: function () {
                    window.openPassword({
                        kind: "compress",
                        paths: paths,
                        format: "zip_encrypted"
                    });
                }
            },
            {
                text: qsTr(".tar.gz Archive"),
                icon: "archive",
                separatorBefore: true,
                action: function () {
                    go("tar.gz");
                }
            },
            {
                text: qsTr(".7z Archive"),
                icon: "file-archive",
                action: function () {
                    go("7z");
                }
            },
            {
                text: qsTr("Encrypted .7z…"),
                icon: "lock",
                action: function () {
                    window.openPassword({
                        kind: "compress",
                        paths: paths,
                        format: "7z"
                    });
                }
            }
        ];
        if (theme.showAdvancedArchives) {
            sub.push({
                text: ".tar.xz",
                icon: "archive",
                separatorBefore: true,
                action: function () {
                    go("tar.xz");
                }
            });
            sub.push({
                text: ".tar.zst",
                icon: "archive",
                action: function () {
                    go("tar.zst");
                }
            });
            sub.push({
                text: ".tar.bz2",
                icon: "archive",
                action: function () {
                    go("tar.bz2");
                }
            });
            sub.push({
                text: ".cpio",
                icon: "package",
                action: function () {
                    go("cpio");
                }
            });
        }
        return sub;
    }

    function sortMenuItems(items) {
        return contextMenuHost.filterAndOrderItems(items);
    }

    function openItemMenu(pane, row, mx, my) {
        setActivePane(pane);
        var paths = pane.selectedPaths();
        var item = JSON.parse(pane.engine.item_json(row));
        if (paths.length === 0)
            paths = [item.path];
        var kind = pane.engine.location_kind;
        var single = paths.length === 1;
        var m = [];

        if (kind === "mtp") {
            m.push({
                text: qsTr("Open"),
                icon: "folder-open",
                action: function () {
                    pane.openSelected();
                }
            });
            if (item.is_dir)
                m.push({
                    text: qsTr("Open in New Tab"),
                    icon: "tabs",
                    action: function () {
                        pane.selectedItems().filter(function (entry) {
                            return entry.is_dir;
                        }).forEach(function (entry) {
                            window.newTab(entry.path);
                        });
                    }
                });
            if (!item.is_dir)
                m.push({
                    text: qsTr("Quick Look"),
                    icon: "eye",
                    action: function () {
                        window.previewItem(item.path);
                    }
                });
            m.push({
                text: qsTr("Copy"),
                icon: "copy",
                shortcut: "Ctrl+C",
                action: function () {
                    window.copySelection(false);
                }
            });
            if (!pane.engine.read_only) {
                m.push({
                    text: qsTr("Cut"),
                    icon: "scissors",
                    shortcut: "Ctrl+X",
                    action: function () {
                        window.copySelection(true);
                    }
                });
                if (single)
                    m.push({
                        text: qsTr("Rename…"),
                        icon: "pencil-simple",
                        shortcut: "F2",
                        action: function () {
                            pane.startRename();
                        }
                    });
                m.push({
                    text: qsTr("Delete Permanently"),
                    icon: "trash",
                    danger: true,
                    action: function () {
                        window.deleteSelection();
                    }
                });
            }
            m.push({
                text: qsTr("Copy Location"),
                icon: "link",
                action: function () {
                    NativeBridge.setClipboardText(paths.join("\n"));
                }
            });
            window.openContextMenu(m, mx, my);
            return;
        }
        if (kind === "trash") {
            m.push({
                text: qsTr("Restore"),
                icon: "arrow-counter-clockwise",
                action: function () {
                    core.restore_items(JSON.stringify(paths));
                    pane.clearSelection();
                }
            });
            m.push({
                text: qsTr("Preview"),
                icon: "eye",
                shortcut: "Space",
                action: function () {
                    openQuickLook(item.path);
                }
            });
            m.push({
                text: qsTr("Delete Permanently"),
                icon: "trash",
                danger: true,
                separatorBefore: true,
                shortcut: "Del",
                action: function () {
                    window.deleteSelection();
                }
            });
            m.push({
                text: qsTr("Properties"),
                icon: "info",
                separatorBefore: true,
                action: function () {
                    window.showProperties(paths);
                }
            });
            if (m.length === 0)
                return;
            window.openContextMenu(m, mx, my);
            return;
        }

        var inArchive = kind === "archive";
        var preloadedOpenData = null;
        if (!item.is_dir && !inArchive) {
            Qt.callLater(function () {
                preloadedOpenData = openWithData(paths);
            });
        }
        m.push({
            text: qsTr("Open"),
            icon: "arrow-square-out",
            itemKey: "open",
            action: function () {
                pane.openSelected();
            }
        });
        if (item.is_dir && !inArchive)
            m.push({
                text: qsTr("Open in New Tab"),
                icon: "tabs",
                itemKey: "new_tab",
                action: function () {
                    for (var i = 0; i < paths.length; ++i)
                        window.newTab(paths[i]);
                }
            });
        if ((kind === "search" || kind === "recent" || kind === "starred") && item.parent_path)
            m.push({
                text: qsTr("Open Containing Folder"),
                icon: "folder-open",
                itemKey: "open_containing",
                action: function () {
                    var target = item.path;
                    searchInput.text = "";
                    pane.engine.set_path(item.parent_path);
                    pane.pendingSelect = [target];
                }
            });
        if (!item.is_dir && !inArchive) {
            m.push({
                text: qsTr("Open With"),
                icon: "app-window",
                itemKey: "open_with",
                submenu: function () {
                    var openData = preloadedOpenData || openWithData(paths);
                    return openWithMenu(paths, openData);
                }
            });
            m.push({
                text: qsTr("Set Default Application"),
                icon: "check-square",
                itemKey: "set_default",
                submenu: function () {
                    var openData = preloadedOpenData || openWithData(paths);
                    return setDefaultMenu(paths, openData);
                }
            });
            if (single && kind !== "mtp" && core.is_disk_image_file(item.path)) {
                m.push({
                    text: qsTr("Mount Disk Image"),
                    icon: "disc",
                    itemKey: "mount_image",
                    action: function () {
                        window.mountImage(item.path);
                    }
                });
            }
            if (single && kind !== "mtp" && core.is_flashable_image_file(item.path)) {
                m.push({
                    text: qsTr("Flash to USB…"),
                    icon: "usb",
                    itemKey: "flash_usb",
                    action: function () {
                        window.openUsbFlash(item.path, "");
                    }
                });
            }
            if (core.is_archive_file(item.path)) {
                m.push({
                    text: qsTr("Browse Archive"),
                    icon: "folder-open",
                    itemKey: "browse_archive",
                    action: function () {
                        pane.engine.set_path("archive://" + item.path + "#");
                    }
                });
                m.push({
                    text: qsTr("Extract Here"),
                    icon: "archive",
                    itemKey: "extract",
                    action: function () {
                        core.extract(item.path, false, "");
                    }
                });
                m.push({
                    text: qsTr("Extract to Folder"),
                    icon: "folder-plus",
                    itemKey: "extract",
                    action: function () {
                        core.extract(item.path, true, "");
                    }
                });
            }
        }
        m.push({
            text: qsTr("Quick Look"),
            icon: "eye",
            shortcut: "Space",
            itemKey: "quick_look",
            action: function () {
                openQuickLook(item.path);
            }
        });
        if (!inArchive) {
            var termDir = item.is_dir ? item.path : (item.parent_path || pane.engine.current_path);
            m.push({
                text: qsTr("Open in Terminal"),
                icon: "terminal",
                itemKey: "terminal",
                action: function () {
                    window.openBuiltinTerminalIn(termDir);
                }
            });
            if (single && !item.is_dir && core.is_runnable(item.path))
                m.push({
                    text: qsTr("Run Executable"),
                    icon: "play",
                    itemKey: "run",
                    action: function () {
                        core.run_executable(item.path);
                    }
                });

            m.push({
                text: qsTr("Cut"),
                icon: "scissors",
                shortcut: "Ctrl+X",
                itemKey: "cut",
                separatorBefore: true,
                action: function () {
                    window.copySelection(true);
                }
            });
            m.push({
                text: qsTr("Copy"),
                icon: "copy",
                shortcut: "Ctrl+C",
                itemKey: "copy",
                action: function () {
                    window.copySelection(false);
                }
            });
            if (item.is_dir && single && NativeBridge.clipboardHasFiles())
                m.push({
                    text: qsTr("Paste Into Folder"),
                    icon: "clipboard",
                    itemKey: "paste",
                    action: function () {
                        window.pasteInto(item.path);
                    }
                });
            m.push({
                text: qsTr("Copy Path"),
                icon: "copy-simple",
                shortcut: theme.shortcutFor("copyPath"),
                itemKey: "copy_path",
                action: function () {
                    window.copyPathOfSelection();
                }
            });
            if (single)
                m.push({
                    text: qsTr("Rename…"),
                    icon: "pencil-simple",
                    shortcut: "F2",
                    itemKey: "rename",
                    action: function () {
                        pane.startRename();
                    }
                });
            else
                m.push({
                    text: qsTr("Rename %n item(s)…", "", paths.length),
                    icon: "pencil-simple",
                    shortcut: "F2",
                    itemKey: "rename",
                    action: function () {
                        openBatchRename(pane.selectedItems());
                    }
                });
            if (kind === "dir") {
                m.push({
                    text: qsTr("Duplicate"),
                    icon: "copy-simple",
                    itemKey: "duplicate",
                    action: function () {
                        core.transfer(JSON.stringify(paths), pane.engine.current_path, "copy", "rename");
                    }
                });
                m.push({
                    text: qsTr("Make Link"),
                    icon: "link",
                    itemKey: "make_link",
                    action: function () {
                        core.transfer(JSON.stringify(paths), pane.engine.current_path, "link", "rename");
                    }
                });
            }
            if (theme.shareViaLinkEnabled) {
                m.push({
                    text: qsTr("Share via Link"),
                    icon: "share-network",
                    itemKey: "share",
                    action: function () {
                        if (!core.is_cloudflared_installed()) {
                            window.toast("info", qsTr("Installing Cloudflare Tunnel agent..."));
                            core.install_cloudflared();
                        }
                        overlayHost.showShareLoading();
                        core.start_share(JSON.stringify(paths));
                    }
                });
            }
            m.push({
                text: qsTr("Compress"),
                icon: "file-archive",
                itemKey: "compress",
                submenu: compressSubmenu(paths)
            });

            var starred = item.starred === true;
            m.push({
                text: starred ? qsTr("Unstar") : qsTr("Star"),
                icon: "star",
                itemKey: "star",
                separatorBefore: true,
                action: function () {
                    core.set_starred(JSON.stringify(paths), !starred);
                }
            });
            if (item.is_dir && single) {
                var marked = core.is_bookmarked(item.path);
                m.push({
                    text: marked ? qsTr("Remove from Sidebar") : qsTr("Add to Sidebar"),
                    icon: "push-pin",
                    itemKey: "pin",
                    action: function () {
                        if (marked)
                            core.remove_bookmark(item.path);
                        else
                            core.add_bookmark(item.path);
                    }
                });
            }
            var scripts = JSON.parse(core.scripts_json() || "[]");
            if (scripts.length > 0)
                m.push({
                    text: qsTr("Scripts"),
                    icon: "scroll",
                    itemKey: "scripts",
                    submenu: menuFromTree(scripts, function (script) {
                        core.run_script(script, kind === "dir" ? pane.engine.current_path : item.parent_path, JSON.stringify(paths));
                    })
                });
            if (!NativeBridge.isAdmin && item.is_dir && single)
                m.push({
                    text: qsTr("Open as Administrator"),
                    icon: "shield-check",
                    itemKey: "admin",
                    action: function () {
                        core.open_as_admin(item.path, theme.fontFamily, theme.systemFontFactor);
                    }
                });

            m.push({
                text: qsTr("Move to Trash"),
                icon: "trash",
                shortcut: "Del",
                danger: true,
                itemKey: "delete",
                separatorBefore: true,
                action: function () {
                    window.trashSelection();
                }
            });
            m.push({
                text: qsTr("Delete Permanently"),
                icon: "x-circle",
                shortcut: "Shift+Del",
                itemKey: "permanent_delete",
                danger: true,
                action: function () {
                    window.deleteSelection();
                }
            });
        }
        m.push({
            text: qsTr("Properties"),
            icon: "info",
            shortcut: "Alt+Enter",
            itemKey: "properties",
            separatorBefore: true,
            enabled: !inArchive,
            action: function () {
                window.showProperties(paths);
            }
        });
        if (single && item.is_dir && !item.is_symlink && !inArchive && core.is_disk_usage_supported(item.path)) {
            m.push({
                text: qsTr("Analyze Disk Usage"),
                icon: "chart-donut",
                itemKey: "disk_usage",
                action: function () {
                    window.showProperties(paths, true);
                }
            });
        }

        window.openContextMenu(contextMenuHost.filterAndOrderItems(m), mx, my);
    }

    function openEmptyMenu(pane, mx, my) {
        setActivePane(pane);
        var e = pane.engine;
        var kind = e.location_kind;
        var m = [];
        m.push({
            text: qsTr("Refresh"),
            icon: "arrow-clockwise",
            shortcut: "Ctrl+R",
            itemKey: "refresh",
            action: function () {
                window.refreshCurrentView();
            }
        });
        if (kind === "trash") {
            if (e.item_count > 0) {
                m.push({
                    text: qsTr("Empty Trash"),
                    icon: "trash",
                    danger: true,
                    itemKey: "empty_trash",
                    action: function () {
                        core.empty_trash();
                    }
                });
                m.push({
                    text: qsTr("Select All"),
                    icon: "selection-all",
                    shortcut: "Ctrl+A",
                    itemKey: "select_all",
                    separatorBefore: true,
                    action: function () {
                        pane.selectAll();
                    }
                });
            }
            if (m.length === 0)
                return;
            window.openContextMenu(m, mx, my);
            return;
        }
        if (kind === "dir" || (kind === "mtp" && !e.read_only)) {
            var newSub = [
                {
                    text: qsTr("Folder"),
                    icon: "folder-plus",
                    shortcut: "Ctrl+Shift+N",
                    action: function () {
                        textPrompts.openNewFolder();
                    }
                },
                {
                    text: qsTr("Empty File"),
                    icon: "file-plus",
                    action: function () {
                        textPrompts.openNewFile();
                    }
                },
                {
                    text: qsTr("Symlink…"),
                    icon: "link",
                    action: function () {
                        overlayHost.openSymlinkModal(e.current_path);
                    }
                }
            ];
            if (kind === "mtp")
                newSub = newSub.filter(function (row) {
                    return row.icon !== "link";
                });
            var templates = kind === "dir" ? JSON.parse(core.templates_json() || "[]") : [];
            if (templates.length > 0) {
                newSub.push({
                    text: qsTr("From Template"),
                    icon: "file-doc",
                    submenu: menuFromTree(templates, function (tpl) {
                        core.start_create_from_template(tpl, e.current_path);
                    })
                });
            }
            m.push({
                text: qsTr("New…"),
                icon: "plus-circle",
                itemKey: "new",
                submenu: newSub
            });
            if (NativeBridge.clipboardHasFiles() || window.mtpClipboardPaths.length > 0)
                m.push({
                    text: qsTr("Paste"),
                    icon: "clipboard",
                    shortcut: "Ctrl+V",
                    itemKey: "paste",
                    separatorBefore: true,
                    action: function () {
                        window.pasteInto(e.current_path);
                    }
                });
        }
        if (e.item_count > 0) {
            m.push({
                text: qsTr("Select All"),
                icon: "selection-all",
                shortcut: "Ctrl+A",
                itemKey: "select_all",
                separatorBefore: kind !== "dir",
                action: function () {
                    pane.selectAll();
                }
            });
            m.push({
                text: qsTr("Select by Pattern…"),
                icon: "selection",
                shortcut: "Ctrl+S",
                itemKey: "select_pattern",
                action: function () {
                    textPrompts.openSelectPattern();
                }
            });
        }
        if (kind === "dir") {
            m.push({
                text: qsTr("Open Terminal Here"),
                icon: "terminal",
                itemKey: "terminal",
                separatorBefore: true,
                action: function () {
                    window.openBuiltinTerminalIn(e.current_path);
                }
            });
            var marked = core.is_bookmarked(e.current_path);
            m.push({
                text: marked ? qsTr("Remove from Sidebar") : qsTr("Add to Sidebar"),
                icon: "push-pin",
                shortcut: "Ctrl+D",
                itemKey: "pin",
                action: function () {
                    if (marked)
                        core.remove_bookmark(e.current_path);
                    else
                        core.add_bookmark(e.current_path);
                }
            });
            var scripts = JSON.parse(core.scripts_json() || "[]");
            if (scripts.length > 0)
                m.push({
                    text: qsTr("Scripts"),
                    icon: "scroll",
                    itemKey: "scripts",
                    submenu: menuFromTree(scripts, function (script) {
                        core.run_script(script, e.current_path, "[]");
                    })
                });
            if (!NativeBridge.isAdmin)
                m.push({
                    text: qsTr("Open as Administrator"),
                    icon: "shield-check",
                    itemKey: "admin",
                    action: function () {
                        core.open_as_admin(e.current_path, theme.fontFamily, theme.systemFontFactor);
                    }
                });
            m.push({
                text: qsTr("Properties"),
                icon: "info",
                itemKey: "properties",
                separatorBefore: true,
                action: function () {
                    window.showProperties([e.current_path]);
                }
            });
            if (core.is_disk_usage_supported(e.current_path)) {
                m.push({
                    text: qsTr("Analyze Disk Usage"),
                    icon: "chart-donut",
                    itemKey: "disk_usage",
                    action: function () {
                        window.showProperties([e.current_path], true);
                    }
                });
            }
        }

        window.openContextMenu(contextMenuHost.filterAndOrderItems(m), mx, my);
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

    function openDriveContextMenu(d, x, y) {
        contextMenuHost.openDriveMenu(d, x, y);
    }

    // One shared hover tooltip for the whole app (see components/LoafTooltip.qml).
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
            window.showFiles();
            searchInput.text = "";
            engine.set_path(mountPoint);
        }
    }
}
