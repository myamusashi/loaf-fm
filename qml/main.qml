pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Shaders
import Loaf.Components
import Loaf.FilePane
import Loaf.Dialogs
import Loaf.Settings
import Loaf.App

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
    readonly property var pcView: pcLoader.item
    property int settingsTab: 0
    property alias isEditingPath: topToolbar.isEditingPath
    readonly property alias searchInput: topToolbar.searchInput
    property bool keyboardNavActive: false
    property bool splitView: false
    readonly property bool showHidden: activePane ? activePane.engine.show_hidden : false

    function toggleShowHidden() {
        viewPrefs.setHidden(!pane0.engine.show_hidden);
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
    property bool pendingMountInNewTab: false
    property string pendingMountView: ""

    function cancelDriveOpen() {
        pendingMountDevice = "";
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
        if (pendingMountDevice.length > 0 && activeView !== pendingMountView)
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

    function openDrive(d, inNewTab) {
        if (!d || !d.device)
            return;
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
        if (d.provider === "mtp") {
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

    // Paths currently cut to the clipboard (dimmed in the views).
    property var cutSet: ({})

    property var quickLooks: []
    property real quickLookZCounter: 0
    readonly property var quickLook: quickLooks.length > 0 ? quickLooks[quickLooks.length - 1] : null
    readonly property var propsDialog: propsDialogLoader.item
    readonly property var batchRename: batchRenameLoader.item
    readonly property var conflictDialog: conflictDialogLoader.item
    readonly property var inputModal: textPrompts.currentPrompt
    readonly property var passwordModal: passwordModalLoader.item
    readonly property var confirmDialog: confirmDialogLoader.item
    readonly property var rmbDropMenu: contextMenuHost.rmbDropMenu
    readonly property var viewMenu: viewMenuLoader.item

    function openQuickLook(path) {
        var preview = quickLookComponent.createObject(window.contentItem);
        if (!preview) {
            console.error("Could not create Quick Look preview");
            return;
        }
        var previews = quickLooks.slice();
        previews.push(preview);
        quickLooks = previews;
        window.activateQuickLook(preview);
        preview.showFor(path, previews.length - 1);
    }
    function activateQuickLook(preview) {
        var previews = quickLooks.slice();
        var index = previews.indexOf(preview);
        if (index < 0)
            return;
        previews.splice(index, 1);
        previews.push(preview);
        quickLooks = previews;
        quickLookZCounter += 1;
        preview.z = quickLookZCounter;
    }
    function removeQuickLook(preview) {
        var previews = quickLooks.slice();
        var index = previews.indexOf(preview);
        if (index < 0)
            return;
        previews.splice(index, 1);
        quickLooks = previews;
        if (previews.length === 0)
            quickLookZCounter = 0;
        preview.destroy();
    }
    function cloneQuickLook() {
        if (quickLook && quickLook.visible)
            window.previewItem(quickLook.sourcePath);
    }
    function closeQuickLook() {
        if (quickLook && quickLook.visible)
            quickLook.close();
    }
    // Opens a lazily loaded dialog or menu: creates it on first use, then calls fn(args).
    function openLazy(loader, fn, args) {
        if (typeof loader.openWith === "function") {
            loader.openWith(fn, args);
            return;
        }
        loader.active = true;
        var it = loader.item;
        if (it)
            it[fn].apply(it, args);
    }
    function lazyVisible(loader) {
        return !!(loader.item && loader.item.visible);
    }
    function askConfirm(t, msg, action, fn) {
        openLazy(confirmDialogLoader, "ask", [t, msg, action, fn]);
    }
    function openPassword(req) {
        openLazy(passwordModalLoader, "openFor", [req]);
    }
    function openCustomizeSidebar() {
        openLazy(customizePlacesLoader, "open", []);
    }
    function openCustomizeContextMenu() {
        openLazy(customizeContextMenuDialogLoader, "open", []);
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
    function openPropsDialog(paths) {
        propsDialogLoader.cancelUnload();
        propsDialogLoader.active = true;
        propsDialogLoader.item.showFor(paths);
    }
    function openBatchRename(items) {
        batchRenameLoader.cancelUnload();
        batchRenameLoader.active = true;
        batchRenameLoader.item.showFor(items);
    }
    function openConflictDialog(conflicts, paths, dest, mode, fromCut) {
        conflictDialogLoader.cancelUnload();
        conflictDialogLoader.active = true;
        conflictDialogLoader.item.showFor(conflicts, paths, dest, mode, fromCut);
    }

    readonly property bool isAuxView: activeView === "settings" || activeView === "pc"
    readonly property bool anyModalOpen: textPrompts.standardPromptVisible || !!(propsDialog && propsDialog.visible) || !!(conflictDialog && conflictDialog.visible) || !!(passwordModalLoader.item && passwordModalLoader.item.visible) || !!(batchRename && batchRename.visible) || !!(confirmDialogLoader.item && confirmDialogLoader.item.visible) || !!(placeEditLoader.item && placeEditLoader.item.visible) || !!(customizePlacesLoader.item && customizePlacesLoader.item.visible) || !!(networkDialogLoader.item && networkDialogLoader.item.visible) || !!(symlinkModalLoader.item && symlinkModalLoader.item.visible) || !!(customizeContextMenuDialogLoader.item && customizeContextMenuDialogLoader.item.visible) || window.isEditingPath
    readonly property bool gridKeyboardReady: activeView === "files" && !searchInput.activeFocus && !sidebar.keyboardHasFocus && !topToolbar.toolbarButtonHasFocus && !topToolbar.pathBar.inputActiveFocus && !anyModalOpen && !!activePane && activePane.renamingPath === ""
    // helpers used by the panes and dialogs

    // Reloads the visible panes from scratch, for changes a listing diff
    // can't see (a custom icon keeps the same path and mtime).
    function refreshPanes() {
        pane0.engine.refresh_with_reset();
        if (pane1Loader.item)
            pane1Loader.item.engine.refresh_with_reset();
    }

    function toast(kind, text) {
        toastItem.show(kind, text);
    }

    function openNetworkEditor(profile) {
        openLazy(networkDialogLoader, "openFor", [profile]);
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
            if (pane0.engine.location_kind === "mtp")
                pane0.engine.refresh();
            if (pane1Loader.item && pane1Loader.item.engine.location_kind === "mtp")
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
        PickerWindow {}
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
        } else if (pane.engine.location_kind === "mtp") {
            core.open_item(item.path);
        } else if (pane.engine.location_kind === "trash") {
            openQuickLook(item.path);
        } else if (core.is_archive_file(item.path) && theme.archiveOpenAction === "extract") {
            core.extract(item.path, true, "");
        } else if (theme.browseArchives && theme.archiveOpenAction === "browse" && core.is_archive_file(item.path)) {
            pane.engine.set_path("archive://" + item.path + "#");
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
        if (engine.location_kind === "mtp") {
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
        if (dest.indexOf("mtp:") === 0 || paths.some(function (path) {
            return path.indexOf("mtp:") === 0;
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
        if (engine.location_kind === "mtp") {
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
        if (paths.length === 0 || engine.location_kind === "archive" || (engine.location_kind === "mtp" && engine.read_only))
            return;
        var pane = activePane;
        window.askConfirm(paths.length === 1 ? qsTr("Permanently delete “%1”?").arg(paths[0].split("/").pop()) : qsTr("Permanently delete %n item(s)?", "", paths.length), qsTr("Deleted items can't be restored."), qsTr("Delete"), function () {
            core.delete_items(JSON.stringify(paths));
            pane.clearSelection();
        });
    }

    function showProperties(paths) {
        if (paths.some(function (path) {
            return path.indexOf("mtp:") === 0;
        }))
            return;
        if (paths.length > 0)
            openPropsDialog(paths);
    }

    function startNewFolder() {
        if (engine.location_kind !== "dir" && !(engine.location_kind === "mtp" && !engine.read_only))
            return;
        textPrompts.openNewFolder();
    }

    function previewItem(path) {
        if (path.indexOf("mtp:") === 0)
            core.preview_mtp(path);
        else
            openQuickLook(path);
    }

    property bool spaceHeldForQuickLook: false

    function toggleQuickLook() {
        var paths = selectedPaths();
        if (paths.length === 0) {
            if (quickLook && quickLook.visible)
                quickLook.close();
            return;
        }
        var path = activePane.cursorPath || paths[paths.length - 1];
        if (quickLook && quickLook.visible && quickLook.sourcePath === path)
            quickLook.close();
        else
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
            if (p.indexOf("mtp://") === 0) {
                if (mode !== "properties" && mode !== "select")
                    newTab(p);
                continue;
            }
            var info = JSON.parse(core.get_item_info(p) || "{}");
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
            if (p.indexOf("mtp://") === 0) {
                if (first) {
                    pane0.engine.set_path(p);
                    first = false;
                } else
                    newTab(p);
                continue;
            }
            var info = JSON.parse(core.get_item_info(p) || "{}");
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
    Shortcut {
        sequence: theme.shortcutFor("undo")
        enabled: core.can_undo && !window.anyModalOpen && !searchInput.activeFocus
        onActivated: core.undo()
    }
    Shortcut {
        sequences: [theme.shortcutFor("redo"), "Ctrl+Y"]
        enabled: core.can_redo && !window.anyModalOpen && !searchInput.activeFocus
        onActivated: core.redo()
    }
    Shortcut {
        sequence: theme.shortcutFor("copy")
        enabled: window.gridKeyboardReady
        onActivated: window.copySelection(false)
    }
    Shortcut {
        sequence: theme.shortcutFor("cut")
        enabled: window.gridKeyboardReady
        onActivated: window.copySelection(true)
    }
    Shortcut {
        sequence: theme.shortcutFor("paste")
        enabled: window.gridKeyboardReady && (engine.location_kind === "dir" || (engine.location_kind === "mtp" && !engine.read_only))
        onActivated: window.pasteInto(engine.current_path)
    }
    Shortcut {
        sequence: theme.shortcutFor("selectAll")
        enabled: window.gridKeyboardReady
        onActivated: window.activePane.selectAll()
    }
    Shortcut {
        sequence: theme.shortcutFor("invertSelection")
        enabled: window.gridKeyboardReady
        onActivated: window.activePane.invertSelection()
    }
    Shortcut {
        sequence: theme.shortcutFor("selectPattern")
        enabled: window.gridKeyboardReady
        onActivated: textPrompts.openSelectPattern()
    }
    Shortcut {
        sequence: theme.shortcutFor("toggleHidden")
        onActivated: engine.toggle_show_hidden()
    }
    Shortcut {
        sequences: [theme.shortcutFor("editPath"), "Alt+D"]
        onActivated: window.startEditingPath()
    }
    Shortcut {
        sequence: theme.shortcutFor("search")
        onActivated: {
            window.showFiles();
            searchInput.forceActiveFocus();
            searchInput.selectAll();
        }
    }
    Shortcut {
        sequence: theme.shortcutFor("rename")
        enabled: window.gridKeyboardReady && (engine.location_kind !== "mtp" || (!engine.read_only && window.selectedPaths().length === 1))
        onActivated: {
            if (window.selectedPaths().length > 1)
                openBatchRename(window.activePane.selectedItems());
            else
                window.activePane.startRename();
        }
    }
    Shortcut {
        sequence: theme.shortcutFor("quickLook")
        enabled: theme.shortcutFor("quickLook") !== "Space" && ((quickLook && quickLook.visible) || window.gridKeyboardReady)
        onActivated: window.toggleQuickLook()
    }
    Shortcut {
        sequence: theme.shortcutFor("cloneQuickLook")
        enabled: quickLooks.length > 0 && !window.anyModalOpen
        onActivated: window.cloneQuickLook()
    }
    Shortcut {
        sequence: theme.shortcutFor("closeQuickLook")
        enabled: quickLooks.length > 0 && !window.anyModalOpen
        onActivated: window.closeQuickLook()
    }
    Shortcut {
        sequence: theme.shortcutFor("trash")
        enabled: window.gridKeyboardReady
        onActivated: window.trashSelection()
    }
    Shortcut {
        sequence: theme.shortcutFor("deletePermanent")
        enabled: window.gridKeyboardReady
        onActivated: window.deleteSelection()
    }
    Shortcut {
        sequences: [theme.shortcutFor("back"), StandardKey.Back]
        enabled: !window.anyModalOpen && (engine.can_go_back || window.isAuxView || engine.is_searching_everywhere)
        onActivated: {
            if (engine.is_searching_everywhere) {
                engine.clear_search();
                searchInput.text = "";
            } else if (window.isAuxView) {
                window.showFiles();
            } else {
                engine.go_back();
            }
        }
    }
    Shortcut {
        sequences: [theme.shortcutFor("forward"), StandardKey.Forward]
        enabled: !window.anyModalOpen && engine.can_go_forward && !window.isAuxView && !engine.is_searching_everywhere
        onActivated: engine.go_forward()
    }
    Shortcut {
        sequence: theme.shortcutFor("up")
        onActivated: engine.navigate_up()
    }
    Shortcut {
        sequence: theme.shortcutFor("home")
        onActivated: {
            window.showFiles();
            engine.set_path(core.user_dir("HOME"));
        }
    }
    Shortcut {
        sequence: theme.shortcutFor("backAlt")
        enabled: window.gridKeyboardReady && engine.can_go_back
        onActivated: engine.go_back()
    }
    Shortcut {
        sequences: [theme.shortcutFor("refresh"), "Ctrl+R"]
        onActivated: window.refreshCurrentView()
    }
    Shortcut {
        sequence: theme.shortcutFor("newTab")
        onActivated: window.newTab((engine.location_kind === "dir" || engine.location_kind === "mtp") ? engine.current_path : "")
    }
    Shortcut {
        sequence: theme.shortcutFor("closeTab")
        onActivated: window.closeTab(window.currentTab)
    }
    Shortcut {
        sequences: [theme.shortcutFor("nextTab"), "Ctrl+PgDown"]
        onActivated: window.switchTab((window.currentTab + 1) % window.tabs.length)
    }
    Shortcut {
        sequences: [theme.shortcutFor("prevTab"), "Ctrl+PgUp"]
        onActivated: window.switchTab((window.currentTab + window.tabs.length - 1) % window.tabs.length)
    }
    Shortcut {
        sequence: theme.shortcutFor("newWindow")
        onActivated: core.open_new_window((engine.location_kind === "dir" || engine.location_kind === "mtp") ? engine.current_path : "")
    }
    Shortcut {
        sequence: theme.shortcutFor("newFolder")
        enabled: !window.anyModalOpen
        onActivated: window.startNewFolder()
    }
    Shortcut {
        sequence: theme.shortcutFor("toggleSplit")
        onActivated: window.toggleSplit()
    }
    Shortcut {
        sequence: theme.shortcutFor("toggleSidebar")
        onActivated: sidebar.expanded = !sidebar.expanded
    }
    Shortcut {
        sequences: [theme.shortcutFor("zoomIn"), "Ctrl++", StandardKey.ZoomIn]
        onActivated: viewPrefs.zoom(1)
    }
    Shortcut {
        sequences: [theme.shortcutFor("zoomOut"), StandardKey.ZoomOut]
        onActivated: viewPrefs.zoom(-1)
    }
    Shortcut {
        sequence: theme.shortcutFor("zoomReset")
        onActivated: viewPrefs.setZoom(2)
    }
    Shortcut {
        sequence: theme.shortcutFor("viewGrid")
        onActivated: viewPrefs.setView("grid")
    }
    Shortcut {
        sequence: theme.shortcutFor("viewList")
        onActivated: viewPrefs.setView("list")
    }
    Shortcut {
        sequence: theme.shortcutFor("bookmark")
        enabled: engine.location_kind === "dir"
        onActivated: core.add_bookmark(engine.current_path)
    }
    Shortcut {
        sequence: theme.shortcutFor("copyPath")
        enabled: window.gridKeyboardReady
        onActivated: window.copyPathOfSelection()
    }
    Shortcut {
        sequences: [theme.shortcutFor("properties"), "Alt+Enter"]
        enabled: window.gridKeyboardReady || !!(window.propsDialog && window.propsDialog.visible)
        onActivated: {
            if (window.propsDialog && window.propsDialog.visible) {
                window.propsDialog.close();
                return;
            }
            var p = window.selectedPaths();
            window.showProperties(p.length > 0 ? p : [engine.current_path]);
        }
    }
    Shortcut {
        sequence: theme.shortcutFor("quit")
        onActivated: window.close()
    }

    Shortcut {
        sequence: "Shift+Up"
        enabled: window.gridKeyboardReady
        onActivated: {
            window.keyboardNavActive = true;
            window.activePane.moveSelection(0, -1, true);
        }
    }
    Shortcut {
        sequence: "Shift+Down"
        enabled: window.gridKeyboardReady
        onActivated: {
            window.keyboardNavActive = true;
            window.activePane.moveSelection(0, 1, true);
        }
    }
    Shortcut {
        sequence: "Shift+Left"
        enabled: window.gridKeyboardReady && !window.activePane.isList()
        onActivated: {
            window.keyboardNavActive = true;
            window.activePane.moveSelection(-1, 0, true);
        }
    }
    Shortcut {
        sequence: "Shift+Right"
        enabled: window.gridKeyboardReady && !window.activePane.isList()
        onActivated: {
            window.keyboardNavActive = true;
            window.activePane.moveSelection(1, 0, true);
        }
    }
    Shortcut {
        sequence: "Shift+Home"
        enabled: window.gridKeyboardReady
        onActivated: {
            window.keyboardNavActive = true;
            window.activePane.selectRow(0, false, true);
            window.activePane.ensureVisible(0);
        }
    }
    Shortcut {
        sequence: "Shift+End"
        enabled: window.gridKeyboardReady
        onActivated: {
            window.keyboardNavActive = true;
            window.activePane.selectRow(engine.item_count - 1, false, true);
            window.activePane.ensureVisible(engine.item_count - 1);
        }
    }

    // Mouse back / forward buttons.
    MouseArea {
        anchors.fill: parent
        z: 0
        acceptedButtons: Qt.BackButton | Qt.ForwardButton
        onPressed: function (mouse) {
            if (mouse.button === Qt.BackButton && engine.can_go_back)
                engine.go_back();
            else if (mouse.button === Qt.ForwardButton && engine.can_go_forward)
                engine.go_forward();
        }
    }

    Item {
        id: globalKeyHandler
        anchors.fill: parent
        focus: true
        z: -100

        Keys.onPressed: function (event) {
            if (window.anyModalOpen)
                return;
            if (event.key === Qt.Key_Escape) {
                if (window.activePane.selectedCount > 0) {
                    window.activePane.clearSelection();
                } else if (engine.is_searching_everywhere) {
                    engine.clear_search();
                    searchInput.text = "";
                } else if (window.isAuxView) {
                    window.showFiles();
                }
                window.keyboardNavActive = false;
                event.accepted = true;
                return;
            }
            if (window.gridKeyboardReady) {
                var shift = !!(event.modifiers & Qt.ShiftModifier);
                var pane = window.activePane;
                switch (event.key) {
                case Qt.Key_Up:
                    window.keyboardNavActive = true;
                    pane.moveSelection(0, -1, shift);
                    event.accepted = true;
                    return;
                case Qt.Key_Down:
                    window.keyboardNavActive = true;
                    pane.moveSelection(0, 1, shift);
                    event.accepted = true;
                    return;
                case Qt.Key_Left:
                    if (!pane.isList()) {
                        window.keyboardNavActive = true;
                        pane.moveSelection(-1, 0, shift);
                        event.accepted = true;
                        return;
                    }
                    break;
                case Qt.Key_Right:
                    if (!pane.isList()) {
                        window.keyboardNavActive = true;
                        pane.moveSelection(1, 0, shift);
                        event.accepted = true;
                        return;
                    }
                    break;
                case Qt.Key_Home:
                    window.keyboardNavActive = true;
                    pane.selectRow(0, false, shift);
                    pane.ensureVisible(0);
                    event.accepted = true;
                    return;
                case Qt.Key_End:
                    window.keyboardNavActive = true;
                    pane.selectRow(engine.item_count - 1, false, shift);
                    pane.ensureVisible(engine.item_count - 1);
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
            if (!searchInput.activeFocus && window.activeView === "files" && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) && event.text.length > 0 && event.text.charCodeAt(0) > 32 && event.key !== Qt.Key_Delete) {
                searchInput.forceActiveFocus();
                searchInput.text = event.text;
                searchInput.cursorPosition = searchInput.text.length;
                event.accepted = true;
            }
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
            if (r && r.mtp) {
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
                if (r && (r.action === "mount" || r.action === "unlock") && window.pendingMountDevice.length > 0 && r.device === window.pendingMountDevice) {
                    // A wrong password reopens the existing prompt; retain the
                    // user's navigation request for the authenticated retry.
                    var retrying = !ok && r.action === "unlock" && window.lazyVisible(passwordModalLoader) && passwordModalLoader.item.request.device === r.device;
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
        onSmb_mounted: function (profileId, path) {
            window.showFiles();
            searchInput.text = "";
            engine.set_path(path);
        }
        onShare_link_ready: function (shareId, url) {
            shareDialogLoader.cancelUnload();
            shareDialogLoader.active = true;
            shareDialogLoader.item.showReady(shareId);
        }
        onShare_link_error: function (message) {
            var text = theme.resolveRustMessage(message);
            if (shareDialogLoader.item && shareDialogLoader.item.visible)
                shareDialogLoader.item.showError(text);
            else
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
        running: window.visible && !window.portalOnly && theme.smbAutoDiscovery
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
        var initialText = window.activeView === "pc" ? "pc://" : (window.activeView === "settings" ? window.settingsUrl() : ((engine.location_kind === "dir" || engine.location_kind === "mtp" || engine.location_kind === "archive") ? engine.current_path : ""));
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
            viewMenuOpen: !!(viewMenuLoader.item && viewMenuLoader.item.visible)
            emptyTrashArmed: window.emptyTrashArmed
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
            onNewTabRequested: window.newTab((engine.location_kind === "dir" || engine.location_kind === "mtp") ? engine.current_path : "")
            onNewWindowRequested: core.open_new_window((engine.location_kind === "dir" || engine.location_kind === "mtp") ? engine.current_path : "")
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
                window.openLazy(searchSettingsMenuLoader, "openAt", [sceneX, sceneY]);
            }
            onToggleViewModeRequested: viewPrefs.toggleView()
            onToggleViewMenuRequested: {
                if (viewMenuLoader.item && viewMenuLoader.item.visible)
                    viewMenuLoader.item.close();
                else
                    window.openLazy(viewMenuLoader, "openViewMenu", [topToolbar.viewAnchorItem]);
            }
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

            Sidebar {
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
                    // Network bookmarks (remote URIs): Loaf can't
                    // browse them internally, so hand them to the system handler.
                    if (place.kind === "network") {
                        if (place.path)
                            core.open_uri(place.path);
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
                    pane0DirName: pane0.engine.current_dir_name
                    pane1DirName: pane1Loader.item ? pane1Loader.item.engine.current_dir_name : ""
                    pane0Active: window.activePane === pane0
                    pane1Active: !!(pane1Loader.item && window.activePane === pane1Loader.item)
                    resolveTabDestinationFn: window.resolveTabDestination
                    handleTabDropFn: window.handleTabDrop
                    onTabActivated: function (index, focusRightPane) {
                        window.switchTab(index);
                        if (focusRightPane && pane1Loader.item)
                            window.setActivePane(pane1Loader.item);
                        else
                            window.setActivePane(pane0);
                    }
                    onTabCloseRequested: function (index) {
                        window.closeTab(index);
                    }
                    onTabMoved: function (fromIndex, toIndex) {
                        window.moveTab(fromIndex, toIndex);
                    }
                    onNewTabRequested: window.newTab((window.engine.location_kind === "dir" || window.engine.location_kind === "mtp") ? window.engine.current_path : "")
                }

                Item {
                    id: mainStage
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Item {
                        id: paneRow
                        anchors.fill: parent
                        visible: window.activeView === "files"
                        readonly property real gap: 14
                        // 0 = single pane, 1 = two equal panes
                        property real split: window.splitView ? 1 : 0
                        Behavior on split {
                            enabled: theme.animate
                            SpringAnimation {
                                spring: theme.springFast
                                damping: theme.springFastDamping
                                epsilon: 0.002
                            }
                        }
                        readonly property real rightWidth: Math.max(0, Math.round((width - gap) / 2 * split))
                        readonly property real leftWidth: width - (rightWidth > 0 ? rightWidth + gap * Math.min(1, split) : 0)

                        Rectangle {
                            id: pane0Container
                            x: 0
                            width: paneRow.leftWidth
                            height: parent.height
                            radius: theme.radiusXl
                            color: theme.backdropSurface(theme.surfaceContainerLow)
                            clip: true
                            border.width: (window.splitView && window.activePane === pane0) ? 2 : (window.keyboardNavActive ? 2 : 1)
                            border.color: (window.splitView && window.activePane === pane0) ? theme.primary : (window.keyboardNavActive ? theme.primary : theme.outlineAlpha(theme.outlineVariant))
                            Behavior on border.color {
                                enabled: theme.animate
                                ColorAnimation {
                                    duration: theme.durationFast
                                }
                            }
                            Behavior on border.width {
                                enabled: theme.animate
                                NumberAnimation {
                                    duration: theme.durationFast
                                }
                            }

                            FilePane {
                                id: pane0
                                anchors.fill: parent
                                anchors.margins: 14
                                isActive: window.activePane === pane0
                                Keys.forwardTo: [globalKeyHandler]
                                onActivated: window.setActivePane(pane0)
                                opacity: window.splitView && !isActive ? 0.90 : 1.0
                            }
                        }

                        Rectangle {
                            id: pane1Container
                            x: paneRow.width - width
                            width: paneRow.rightWidth
                            height: parent.height
                            visible: width > 2
                            opacity: Math.min(1, paneRow.split * 1.6)
                            radius: theme.radiusXl
                            color: theme.backdropSurface(theme.surfaceContainerLow)
                            clip: true
                            border.width: (window.splitView && pane1Loader.item && window.activePane === pane1Loader.item) ? 2 : 1
                            border.color: (window.splitView && pane1Loader.item && window.activePane === pane1Loader.item) ? theme.primary : theme.outlineAlpha(theme.outlineVariant)
                            Behavior on border.color {
                                enabled: theme.animate
                                ColorAnimation {
                                    duration: theme.durationFast
                                }
                            }
                            Behavior on border.width {
                                enabled: theme.animate
                                NumberAnimation {
                                    duration: theme.durationFast
                                }
                            }

                            Loader {
                                id: pane1Loader
                                // Keep the pane at its full width while the container animates, so
                                // the contents slide in rather than reflow.
                                x: 14
                                y: 14
                                width: Math.max(0, Math.round((paneRow.width - paneRow.gap) / 2) - 28)
                                height: parent.height - 28
                                readonly property bool wantPane: window.splitView || pane1Container.visible
                                active: false
                                Component.onCompleted: if (wantPane)
                                    active = true
                                onWantPaneChanged: {
                                    if (wantPane) {
                                        pane1Unload.stop();
                                        active = true;
                                    } else if (active) {
                                        pane1Unload.restart();
                                    }
                                }
                                Timer {
                                    id: pane1Unload
                                    interval: 80
                                    onTriggered: if (!pane1Loader.wantPane)
                                        pane1Loader.active = false
                                }
                                onLoaded: window.seedSplit()
                                sourceComponent: FilePane {
                                    id: pane1
                                    closing: !pane1Loader.wantPane
                                    isActive: window.activePane === pane1
                                    Keys.forwardTo: [globalKeyHandler]
                                    onActivated: window.setActivePane(pane1)
                                    opacity: !isActive ? 0.90 : 1.0
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: settingsContainer
                        anchors.fill: parent
                        radius: theme.radiusXl
                        color: theme.backdropSurface(theme.surfaceContainerLow)
                        clip: true
                        visible: opacity > 0.01
                        opacity: window.activeView === "settings" ? 1.0 : 0.0
                        Behavior on opacity {
                            enabled: theme.animate
                            NumberAnimation {
                                duration: 200
                                easing.type: Easing.OutCubic
                            }
                        }

                        // Built on first open: keeps startup and memory light.
                        Loader {
                            id: settingsLoader
                            anchors.fill: parent
                            anchors.margins: 22
                            active: window.settingsOpened
                            sourceComponent: SettingsView {
                                id: settingsView
                                searchQuery: window.activeView === "settings" ? window.searchInput.text : ""
                                Component.onCompleted: activeTab = window.settingsTab
                                onActiveTabChanged: window.settingsTab = activeTab
                                onSearchCleared: window.searchInput.text = ""
                                onOpenNetworkEditorRequested: function (p) {
                                    window.openNetworkEditor(p);
                                }
                                onRemoveNetworkDriveRequested: function (id, l) {
                                    window.removeNetworkDrive(id, l);
                                }
                            }
                        }
                    }

                    Rectangle {
                        id: pcContainer
                        anchors.fill: parent
                        radius: theme.radiusXl
                        color: theme.backdropSurface(theme.surfaceContainerLow)
                        clip: true
                        visible: opacity > 0.01
                        opacity: window.activeView === "pc" ? 1.0 : 0.0
                        Behavior on opacity {
                            enabled: theme.animate
                            NumberAnimation {
                                duration: 200
                                easing.type: Easing.OutCubic
                            }
                        }

                        Loader {
                            id: pcLoader
                            anchors.fill: parent
                            anchors.margins: 22
                            active: window.pcOpened
                            sourceComponent: PCView {
                                id: pcView
                            }
                        }
                    }
                }
            }
        }
    }

    Loader {
        id: opsPanelLoader
        z: 50
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 34
        anchors.bottomMargin: 34
        readonly property bool hasOps: core.busy || (core.operations_json || "[]").length > 2
        active: false
        onHasOpsChanged: {
            if (hasOps) {
                opsPanelUnload.stop();
                active = true;
            } else if (active) {
                opsPanelUnload.restart();
            }
        }
        Timer {
            id: opsPanelUnload
            interval: 1500
            onTriggered: if (!opsPanelLoader.hasOps)
                opsPanelLoader.active = false
        }
        sourceComponent: OperationsPanel {}
    }

    Toast {
        id: toastItem
        z: 60
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 34
    }
    QtObject {
        id: dragManager
        property bool active: false
        property bool asCopy: false
        property bool isRmb: false
        property var paths: []
        property string hoverTarget: ""
        // Engine of the pane the hovered folder is in (split view).
        property var hoverEngine: null
        property point cursorPos: Qt.point(0, 0)

        // Never spring-open a folder that is itself being dragged.
        function hover(path, eng) {
            if (paths.indexOf(path) >= 0)
                return;
            hoverTarget = path;
            hoverEngine = eng;
        }

        function begin(list, mouse) {
            if (!list || list.length === 0)
                return;
            paths = list;
            isRmb = (mouse.button === Qt.RightButton || !!(mouse.buttons & Qt.RightButton));
            asCopy = !!(mouse.modifiers & Qt.ControlModifier);
            active = true;
            hoverTarget = "";
            dragProxy.x = cursorPos.x;
            dragProxy.y = cursorPos.y;
            dragGhost.visible = true;
            dragGhost.grabToImage(function (result) {
                dragProxy.ghostImageSource = result.url;
                dragGhost.visible = false;
                if (dragManager.active)
                    dragProxy.Drag.active = true;
            });
        }

        function end() {
            active = false;
            hoverTarget = "";
            dragProxy.Drag.active = false;
        }
    }

    // Percent-encodes each path segment so names with spaces, '#' or '%'
    // survive as URIs in other applications.
    function fileUri(path) {
        if (path.indexOf("mtp://") === 0)
            return path;
        return "file://" + path.split("/").map(encodeURIComponent).join("/");
    }

    Item {
        id: dragProxy
        visible: false
        width: 1
        height: 1
        Drag.active: false
        Drag.dragType: Drag.Automatic
        Drag.keys: ["text/uri-list"]
        Drag.source: dragProxy
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction | Qt.LinkAction
        Drag.proposedAction: dragManager.asCopy ? Qt.CopyAction : Qt.MoveAction
        Drag.hotSpot.x: dragGhost.width / 2
        Drag.hotSpot.y: dragGhost.height / 2
        Drag.imageSource: ghostImageSource
        property url ghostImageSource: ""
        Drag.mimeData: ({
                "text/uri-list": dragManager.paths.map(window.fileUri).join("\r\n"),
                "text/plain": dragManager.paths.join("\n")
            })
        Drag.onDragFinished: dragManager.end()
    }

    Rectangle {
        id: dragGhost
        visible: false
        z: 9999
        width: Math.max(120, ghostRow.implicitWidth + 28)
        height: 52
        radius: theme.radiusL
        color: theme.surfaceContainerHighest
        border.color: theme.primary
        border.width: 1.5
        Row {
            id: ghostRow
            anchors.centerIn: parent
            spacing: 10
            LoafIcon {
                anchors.verticalCenter: parent.verticalCenter
                name: dragManager.paths.length > 1 ? "files" : "file"
                size: 22
                color: theme.primary
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: dragManager.paths.length > 1 ? qsTr("%n file(s)", "", dragManager.paths.length) : (dragManager.paths.length === 1 ? dragManager.paths[0].split("/").pop() : "")
                color: theme.textMain
                font.pixelSize: theme.fs(12)
                font.bold: true
                elide: Text.ElideRight
                width: Math.min(implicitWidth, 180)
            }
        }
    }

    // Hovering a folder during a drag opens it.
    Timer {
        interval: 750
        running: dragManager.active && dragManager.hoverTarget.length > 0
        onTriggered: {
            if (dragManager.active && dragManager.hoverTarget.length > 0) {
                var t = dragManager.hoverTarget;
                var eng = dragManager.hoverEngine || window.activePane.engine;
                dragManager.hoverTarget = "";
                eng.set_path(t);
            }
        }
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
                    core.open_terminal(termDir);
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
                        shareDialogLoader.cancelUnload();
                        shareDialogLoader.active = true;
                        shareDialogLoader.item.showLoading();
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
                        window.openLazy(symlinkModalLoader, "openFor", [e.current_path]);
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
                    core.open_terminal(e.current_path);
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
        onPropertiesRequested: function (paths) {
            window.showProperties(paths);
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
        onNewCustomTabRequested: textPrompts.openNewCustomTab()
        onOpenPcRenameRequested: function (currentName) {
            textPrompts.openPcRename(currentName);
        }
        onOpenDriveRenameRequested: function (drive) {
            textPrompts.openDriveRename(drive);
        }
        onOpenPlaceEditRequested: function (place) {
            window.openLazy(placeEditLoader, "openFor", [place]);
        }
        onOpenDriveRequested: function (drive, newTab) {
            window.openDrive(drive, newTab);
        }
        onTransferRequested: function (paths, dest, mode) {
            window.transfer(paths, dest, mode);
        }
    }

    LazyOverlayLoader {
        id: searchSettingsMenuLoader
        sourceComponent: Component {
            SearchSettingsMenu {
                appTheme: theme
                engine: window.engine
                searchScope: window.searchScope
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
            }
        }
    }

    LazyOverlayLoader {
        id: symlinkModalLoader
        sourceComponent: Component {
            SymlinkDialog {
                appTheme: theme
                coreBackend: core
                onSymlinkCreated: function (fullLink) {
                    window.activePane.pendingSelect = [fullLink];
                    window.activePane.engine.refresh();
                    window.toast("info", qsTr("Symlink created"));
                }
                onSymlinkFailed: window.toast("error", qsTr("Could not create symlink"))
            }
        }
    }
    function openDriveContextMenu(d, x, y) {
        contextMenuHost.openDriveMenu(d, x, y);
    }
    LazyOverlayLoader {
        id: viewMenuLoader
        sourceComponent: Component {
            ViewOptionsMenu {
                appTheme: theme
                engine: window.engine
                viewPrefs: window.viewPrefs
                showHidden: window.showHidden
                splitView: window.splitView
                onToggleSplitRequested: window.toggleSplit()
            }
        }
    }
    // One shared hover tooltip for the whole app (see components/LoafTooltip.qml).
    LoafTooltip {
        id: tooltip
    }
    Component {
        id: quickLookComponent
        QuickLook {}
    }
    // Rarely used dialogs: unloaded again a moment after they close so their
    // item trees (and bindings) don't stay alive for the rest of the session.
    LazyOverlayLoader {
        id: propsDialogLoader
        sourceComponent: PropertiesDialog {}
    }
    LazyOverlayLoader {
        id: batchRenameLoader
        sourceComponent: BatchRenameDialog {}
    }
    LazyOverlayLoader {
        id: shareDialogLoader
        sourceComponent: ShareLinkDialog {}
    }
    LazyOverlayLoader {
        id: conflictDialogLoader
        sourceComponent: ConflictDialog {}
    }

    MainTextPrompts {
        id: textPrompts
        appTheme: theme
        coreBackend: core
        currentDirectoryPath: window.engine.current_path
        onItemCreated: function (createdPath) {
            window.activePane.pendingSelect = [createdPath];
        }
        onSelectPatternRequested: function (pattern) {
            window.activePane.selectPattern(pattern);
        }
    }

    LazyOverlayLoader {
        id: passwordModalLoader
        sourceComponent: Component {
            PasswordDialog {}
        }
    }
    LazyOverlayLoader {
        id: networkDialogLoader
        sourceComponent: Component {
            NetworkDriveDialog {}
        }
    }
    LazyOverlayLoader {
        id: confirmDialogLoader
        canUnload: !item || item.queue.length === 0
        sourceComponent: Component {
            ConfirmDialog {}
        }
    }
    LazyOverlayLoader {
        id: placeEditLoader
        sourceComponent: Component {
            PlaceEditDialog {}
        }
    }
    LazyOverlayLoader {
        id: customizePlacesLoader
        sourceComponent: Component {
            CustomizeSidebarDialog {
                appTheme: theme
                coreBackend: core
                hostWidth: window.width
                hostHeight: window.height
                onAddPlaceRequested: textPrompts.openAddPlace()
                onNewCustomTabRequested: textPrompts.openNewCustomTab()
                onAddFolderToTabRequested: function (tabId) {
                    textPrompts.openAddFolderToTab(tabId);
                }
                onRenameCustomTabRequested: function (tabId) {
                    textPrompts.openRenameCustomTab(tabId);
                }
                onRemoveNetworkDriveRequested: function (profileId, name) {
                    window.removeNetworkDrive(profileId, name);
                }
                onOpenNetworkEditorRequested: window.openNetworkEditor({})
            }
        }
    }

    LazyOverlayLoader {
        id: customizeContextMenuDialogLoader
        sourceComponent: Component {
            CustomizeContextMenuDialog {
                appTheme: theme
                coreBackend: core
            }
        }
    }
}
