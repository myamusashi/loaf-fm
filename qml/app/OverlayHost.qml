pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Dialogs
import Loaf.App.Search as Search
import Loaf.Dialogs.QuickLook as QuickLook
import Loaf.Dialogs.Properties as Properties
import Loaf.Dialogs.Customize as Customize
import Loaf.Dialogs.UsbFlash as UsbFlash
import Loaf.Dialogs.DiskFormat as DiskFormat

// Hosts all lazy dialogs, popups, operations panel, toast, and Quick Look z-order manager for main.qml.
Item {
    id: overlays

    required property Theme appTheme
    required property LoafCore coreBackend
    required property var engine
    required property var activePane
    required property var viewPrefs
    required property bool showHidden
    required property bool splitView
    required property string searchScope
    required property real hostWidth
    required property real hostHeight

    property var quickLooks: []
    property real quickLookZCounter: 0
    readonly property var quickLook: quickLooks.length > 0 ? quickLooks[quickLooks.length - 1] : null
    readonly property var propsDialog: propsDialogLoader.item
    readonly property var batchRename: batchRenameLoader.item
    readonly property var conflictDialog: conflictDialogLoader.item
    readonly property var inputModal: textPrompts.currentPrompt
    readonly property var passwordModal: passwordModalLoader.item
    readonly property var confirmDialog: confirmDialogLoader.item
    readonly property var viewMenu: viewMenuLoader.item
    readonly property bool viewMenuOpen: !!(viewMenuLoader.item && viewMenuLoader.item.visible)
    readonly property bool passwordModalVisible: !!(passwordModalLoader.item && passwordModalLoader.item.visible)
    readonly property bool shareDialogVisible: !!(shareDialogLoader.item && shareDialogLoader.item.visible)
    readonly property bool anyDialogOpen: textPrompts.anyPromptVisible || !!(propsDialog && propsDialog.visible) || !!(conflictDialog && conflictDialog.visible) || passwordModalVisible || shareDialogVisible || !!(batchRename && batchRename.visible) || !!(confirmDialogLoader.item && confirmDialogLoader.item.visible) || !!(placeEditLoader.item && placeEditLoader.item.visible) || !!(customizePlacesLoader.item && customizePlacesLoader.item.visible) || !!(networkDialogLoader.item && networkDialogLoader.item.visible) || !!(symlinkModalLoader.item && symlinkModalLoader.item.visible) || !!(customizeContextMenuDialogLoader.item && customizeContextMenuDialogLoader.item.visible) || !!(usbFlashDialogLoader.item && usbFlashDialogLoader.item.visible) || !!(diskFormatDialogLoader.item && diskFormatDialogLoader.item.visible)

    readonly property alias textPrompts: textPrompts
    readonly property alias viewMenuLoader: viewMenuLoader
    readonly property alias searchSettingsMenuLoader: searchSettingsMenuLoader
    readonly property alias symlinkModalLoader: symlinkModalLoader
    readonly property alias propsDialogLoader: propsDialogLoader
    readonly property alias batchRenameLoader: batchRenameLoader
    readonly property alias shareDialogLoader: shareDialogLoader
    readonly property alias conflictDialogLoader: conflictDialogLoader
    readonly property alias passwordModalLoader: passwordModalLoader
    readonly property alias networkDialogLoader: networkDialogLoader
    readonly property alias confirmDialogLoader: confirmDialogLoader
    readonly property alias placeEditLoader: placeEditLoader
    readonly property alias customizePlacesLoader: customizePlacesLoader
    readonly property alias customizeContextMenuDialogLoader: customizeContextMenuDialogLoader
    readonly property alias usbFlashDialogLoader: usbFlashDialogLoader
    readonly property alias diskFormatDialogLoader: diskFormatDialogLoader

    signal previewItemRequested(string path)
    signal toastRequested(string kind, string message)
    signal toggleSplitRequested
    signal filterFolderRequested
    signal searchSubfoldersRequested
    signal searchEverywhereRequested
    signal searchContentsToggled(bool enabled)
    signal itemCreated(string createdPath)
    signal selectPatternRequested(string pattern)
    signal removeNetworkDriveRequested(string profileId, string label)
    signal browseUsbFlashImageRequested(string startPath)
    signal openFormattedMountRequested(string mountPoint)

    anchors.fill: parent
    z: 50

    function showToast(kind: string, message: string): void {
        toastItem.show(kind, message);
    }

    function openQuickLook(path: string, anchor: var): void {
        var ax = anchor && anchor.x !== undefined ? anchor.x : -1;
        var ay = anchor && anchor.y !== undefined ? anchor.y : -1;
        var aw = anchor && anchor.w !== undefined ? anchor.w : 0;
        var ah = anchor && anchor.h !== undefined ? anchor.h : 0;
        if (appTheme.quickLookMode === "fixed") {
            var existing = quickLook;
            if (existing) {
                var keep = [existing];
                for (var i = 0; i < quickLooks.length; ++i) {
                    if (quickLooks[i] !== existing)
                        quickLooks[i].close();
                }
                quickLooks = keep;
                activateQuickLook(existing);
                existing.showFor(path, ax, ay, aw, ah, 0);
                return;
            }
        }
        var preview = quickLookComponent.createObject(Window.contentItem);
        if (!preview) {
            console.error("Could not create Quick Look preview");
            return;
        }
        var previews = quickLooks.slice();
        previews.push(preview);
        quickLooks = previews;
        activateQuickLook(preview);
        preview.showFor(path, ax, ay, aw, ah, previews.length - 1);
    }

    function activateQuickLook(preview: var): void {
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

    function removeQuickLook(preview: var): void {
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

    function cloneQuickLook(): void {
        if (appTheme.quickLookMode === "fixed")
            return;
        if (quickLook && quickLook.visible)
            overlays.previewItemRequested(quickLook.sourcePath);
    }

    function closeQuickLook(): void {
        if (quickLook && quickLook.visible)
            quickLook.close();
    }

    function openLazy(loader: var, fn: string, args: var): void {
        if (typeof loader.openWith === "function") {
            loader.openWith(fn, args);
            return;
        }
        loader.active = true;
        var it = loader.item;
        if (it)
            it[fn].apply(it, args);
    }

    function askConfirm(titleText: string, message: string, actionLabel: string, callback: var): void {
        openLazy(confirmDialogLoader, "ask", [titleText, message, actionLabel, callback]);
    }

    function openPassword(req: var): void {
        openLazy(passwordModalLoader, "openFor", [req]);
    }

    function openCustomizeSidebar(): void {
        openLazy(customizePlacesLoader, "open", []);
    }

    function openCustomizeContextMenu(): void {
        openLazy(customizeContextMenuDialogLoader, "open", []);
    }

    function openUsbFlash(imagePath: string, targetDisk: string): void {
        openLazy(usbFlashDialogLoader, "openFor", [imagePath || "", targetDisk || ""]);
    }

    function openDiskFormat(preferredDevice: string, preferredDisk: string): void {
        openLazy(diskFormatDialogLoader, "openFor", [preferredDevice || "", preferredDisk || ""]);
    }

    function setUsbFlashImage(path: string): void {
        if (usbFlashDialogLoader.item)
            usbFlashDialogLoader.item.setImagePath(path);
    }

    function openNetworkEditor(profile: var): void {
        openLazy(networkDialogLoader, "openFor", [profile]);
    }

    function openPlaceEdit(place: var): void {
        openLazy(placeEditLoader, "openFor", [place]);
    }

    function openSymlinkModal(dirPath: string): void {
        openLazy(symlinkModalLoader, "openFor", [dirPath]);
    }

    function openSearchSettings(sceneX: real, sceneY: real): void {
        openLazy(searchSettingsMenuLoader, "openAt", [sceneX, sceneY]);
    }

    function toggleViewMenu(anchorItem: Item): void {
        if (viewMenuLoader.item && viewMenuLoader.item.visible)
            viewMenuLoader.item.close();
        else
            openLazy(viewMenuLoader, "openViewMenu", [anchorItem]);
    }

    function openPropsDialog(paths: var, initialAnalysis: bool): void {
        propsDialogLoader.cancelUnload();
        propsDialogLoader.active = true;
        propsDialogLoader.item.showFor(paths, !!initialAnalysis);
    }

    function openBatchRename(items: var): void {
        batchRenameLoader.cancelUnload();
        batchRenameLoader.active = true;
        batchRenameLoader.item.showFor(items);
    }

    function openConflictDialog(conflicts: var, paths: var, dest: string, mode: string, fromCut: bool): void {
        conflictDialogLoader.cancelUnload();
        conflictDialogLoader.active = true;
        conflictDialogLoader.item.showFor(conflicts, paths, dest, mode, fromCut);
    }

    function showShareLoading(): void {
        shareDialogLoader.cancelUnload();
        shareDialogLoader.active = true;
        shareDialogLoader.item.showLoading();
    }

    function showShareReady(shareId: string): void {
        shareDialogLoader.cancelUnload();
        shareDialogLoader.active = true;
        shareDialogLoader.item.showReady(shareId);
    }

    function showShareError(text: string): bool {
        if (shareDialogLoader.item && shareDialogLoader.item.visible) {
            shareDialogLoader.item.showError(text);
            return true;
        }
        return false;
    }

    Loader {
        id: opsPanelLoader
        readonly property bool hasOps: overlays.coreBackend.busy || (overlays.coreBackend.operations_json || "[]").length > 2

        z: 50
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 34
        anchors.bottomMargin: 34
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
            onTriggered: {
                if (!opsPanelLoader.hasOps)
                    opsPanelLoader.active = false;
            }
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

    LazyOverlayLoader {
        id: searchSettingsMenuLoader
        sourceComponent: Component {
            Search.SettingsMenu {
                appTheme: overlays.appTheme
                engine: overlays.engine
                searchScope: overlays.searchScope
                onFilterFolderRequested: overlays.filterFolderRequested()
                onSearchSubfoldersRequested: overlays.searchSubfoldersRequested()
                onSearchEverywhereRequested: overlays.searchEverywhereRequested()
                onSearchContentsToggled: function (c) {
                    overlays.searchContentsToggled(c);
                }
            }
        }
    }

    LazyOverlayLoader {
        id: symlinkModalLoader
        sourceComponent: Component {
            SymlinkDialog {
                appTheme: overlays.appTheme
                coreBackend: overlays.coreBackend
                onSymlinkCreated: function (fullLink) {
                    overlays.activePane.pendingSelect = [fullLink];
                    overlays.activePane.engine.refresh();
                    overlays.toastRequested("info", qsTr("Symlink created"));
                }
                onSymlinkFailed: function (err) {
                    overlays.toastRequested("error", err && err.length > 0 ? err : qsTr("Could not create symlink"));
                }
            }
        }
    }

    LazyOverlayLoader {
        id: viewMenuLoader
        sourceComponent: Component {
            ViewOptionsMenu {
                appTheme: overlays.appTheme
                engine: overlays.engine
                viewPrefs: overlays.viewPrefs
                showHidden: overlays.showHidden
                splitView: overlays.splitView
                onToggleSplitRequested: overlays.toggleSplitRequested()
            }
        }
    }

    Connections {
        target: overlays.appTheme
        function onQuickLookModeChanged() {
            if (overlays.appTheme.quickLookMode !== "fixed")
                return;
            var keep = overlays.quickLook;
            var previews = overlays.quickLooks.slice();
            for (var i = 0; i < previews.length; ++i) {
                if (previews[i] && previews[i] !== keep)
                    previews[i].close();
            }
        }
    }

    Component {
        id: quickLookComponent
        QuickLook.Preview {}
    }

    // Rarely used dialogs: unloaded again a moment after they close so their
    // item trees (and bindings) don't stay alive for the rest of the session.
    LazyOverlayLoader {
        id: propsDialogLoader
        sourceComponent: Properties.Dialog {}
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
        appTheme: overlays.appTheme
        coreBackend: overlays.coreBackend
        currentDirectoryPath: overlays.engine.current_path
        onItemCreated: function (createdPath) {
            overlays.itemCreated(createdPath);
        }
        onSelectPatternRequested: function (pattern) {
            overlays.selectPatternRequested(pattern);
        }
        onToastRequested: function (kind, message) {
            overlays.toastRequested(kind, message);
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
            Customize.SidebarDialog {
                appTheme: overlays.appTheme
                coreBackend: overlays.coreBackend
                hostWidth: overlays.hostWidth
                hostHeight: overlays.hostHeight
                onAddPlaceRequested: textPrompts.openAddPlace()
                onNewCustomTabRequested: textPrompts.openNewCustomTab()
                onAddFolderToTabRequested: function (tabId) {
                    textPrompts.openAddFolderToTab(tabId);
                }
                onRenameCustomTabRequested: function (tabId) {
                    textPrompts.openRenameCustomTab(tabId);
                }
                onRemoveNetworkDriveRequested: function (profileId, name) {
                    overlays.removeNetworkDriveRequested(profileId, name);
                }
                onOpenNetworkEditorRequested: overlays.openNetworkEditor({})
            }
        }
    }
    LazyOverlayLoader {
        id: customizeContextMenuDialogLoader
        sourceComponent: Component {
            Customize.ContextMenuDialog {
                appTheme: overlays.appTheme
                coreBackend: overlays.coreBackend
            }
        }
    }
    LazyOverlayLoader {
        id: usbFlashDialogLoader
        sourceComponent: Component {
            UsbFlash.Dialog {
                appTheme: overlays.appTheme
                coreBackend: overlays.coreBackend
                onBrowseImageRequested: function (startPath) {
                    overlays.browseUsbFlashImageRequested(startPath);
                }
            }
        }
    }
    LazyOverlayLoader {
        id: diskFormatDialogLoader
        sourceComponent: Component {
            DiskFormat.Dialog {
                appTheme: overlays.appTheme
                coreBackend: overlays.coreBackend
                onOpenMountPointRequested: function (mountPoint) {
                    overlays.openFormattedMountRequested(mountPoint);
                }
            }
        }
    }
}
