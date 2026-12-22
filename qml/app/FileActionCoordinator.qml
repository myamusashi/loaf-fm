import QtQuick
import Loaf.Core
import Loaf.Theme

// Coordinates file open, clipboard/cut state, transfers, drag-drops, trash/delete, and empty-trash arming.
Item {
    id: actions

    required property Theme appTheme
    required property bool browseArchives
    required property LoafCore coreBackend
    required property var activePane
    required property var engine
    required property bool splitView
    required property real hostWidth
    required property var dragManager
    required property var dragProxy

    property var cutSet: ({})
    property var mtpClipboardPaths: []
    property bool mtpClipboardCut: false
    property bool emptyTrashArmed: false

    signal newTabRequested(string path)
    signal toggleSplitRequested(string seedPath)
    signal showFilesRequested
    signal openQuickLookRequested(string path)
    signal mountImageRequested(string path)
    signal toastRequested(string kind, string message)
    signal openConflictRequested(var conflicts, var paths, string dest, string mode, bool fromCut)
    signal showRmbDropMenuRequested(real px, real py, var paths, string dest, var supported)
    signal askConfirmRequested(string title, string message, string actionText, var callback)

    visible: false

    Timer {
        id: emptyTrashHintTimer
        interval: 500
        onTriggered: if (actions.emptyTrashArmed)
            actions.toastRequested("info", qsTr("Click again to confirm"))
    }

    Timer {
        id: emptyTrashDisarmTimer
        interval: 4000
        onTriggered: actions.emptyTrashArmed = false
    }

    function isVirtualPhoneKind(kind: string): bool {
        return kind === "mtp" || kind === "adb";
    }

    function refreshCutSet(): void {
        var c = NativeBridge.clipboardFiles();
        var s = {};
        if (c.cut) {
            for (var i = 0; i < c.paths.length; ++i)
                s[c.paths[i]] = true;
        }
        cutSet = s;
    }

    function handleClipboardChanged(): void {
        mtpClipboardPaths = [];
        mtpClipboardCut = false;
        refreshCutSet();
    }

    function clearMtpMoveIfMatched(sources: var): void {
        if (JSON.stringify(sources) === JSON.stringify(mtpClipboardPaths)) {
            mtpClipboardPaths = [];
            mtpClipboardCut = false;
            cutSet = {};
        }
    }

    function openItem(pane: var, item: var): void {
        if (!item || !item.path)
            return;
        if (item.is_dir) {
            var openMode = appTheme.openFolderMode || "current";
            if (openMode === "tab") {
                newTabRequested(item.path);
            } else if (openMode === "split") {
                if (!splitView)
                    toggleSplitRequested(item.path);
                else
                    pane.engine.set_path(item.path);
            } else {
                pane.engine.set_path(item.path);
            }
            showFilesRequested();
        } else if (isVirtualPhoneKind(pane.engine.location_kind)) {
            coreBackend.open_item(item.path);
        } else if (pane.engine.location_kind === "trash") {
            openQuickLookRequested(item.path);
        } else if (coreBackend.is_archive_file(item.path) && appTheme.archiveOpenAction === "extract") {
            coreBackend.extract(item.path, true, "");
        } else if (browseArchives && appTheme.archiveOpenAction === "browse" && coreBackend.is_archive_file(item.path)) {
            pane.engine.set_path("archive://" + item.path + "#");
        } else if (coreBackend.is_direct_mount_image_file(item.path)) {
            mountImageRequested(item.path);
        } else {
            coreBackend.open_item(item.path);
        }
    }

    function copySelection(cut: bool): void {
        var paths = activePane.selectedPaths();
        if (paths.length === 0 || engine.location_kind === "archive" || engine.location_kind === "trash")
            return;
        if (isVirtualPhoneKind(engine.location_kind)) {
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
            toastRequested("info", qsTr("%n phone item(s) copied to Loaf's clipboard", "", paths.length));
            return;
        }
        NativeBridge.setClipboardFiles(paths, cut);
        toastRequested("info", cut ? qsTr("%n item(s) cut", "", paths.length) : qsTr("%n item(s) copied", "", paths.length));
    }

    function copyPathOfSelection(): void {
        var paths = activePane.selectedPaths();
        if (paths.length === 0)
            paths = [engine.current_path];
        NativeBridge.setClipboardText(paths.join("\n"));
        toastRequested("info", qsTr("Path copied"));
    }

    function pasteInto(dest: string): void {
        if (mtpClipboardPaths.length > 0) {
            transfer(mtpClipboardPaths.slice(), dest, mtpClipboardCut ? "move" : "copy", mtpClipboardCut);
            return;
        }
        var c = NativeBridge.clipboardFiles();
        if (!c.paths || c.paths.length === 0 || !dest)
            return;
        transfer(c.paths, dest, c.cut ? "move" : "copy", c.cut);
    }

    function afterCutPaste(): void {
        NativeBridge.clearClipboardIfOurs();
    }

    function transfer(paths: var, dest: string, mode: string, fromCut: bool): void {
        if (dest.indexOf("mtp:") === 0 || dest.indexOf("adb:") === 0 || paths.some(function (path) {
            return path.indexOf("mtp:") === 0 || path.indexOf("adb:") === 0;
        })) {
            coreBackend.transfer(JSON.stringify(paths), dest, mode, "rename");
            return;
        }
        var conflicts = JSON.parse(coreBackend.check_conflicts(JSON.stringify(paths), dest) || "[]");
        if (conflicts.length > 0) {
            openConflictRequested(conflicts, paths, dest, mode, !!fromCut);
            return;
        }
        coreBackend.transfer(JSON.stringify(paths), dest, mode, "rename");
        if (fromCut)
            afterCutPaste();
    }

    function handleDrop(paths: var, destDir: string, asCopy: bool): void {
        if (!destDir || paths.length === 0)
            return;
        transfer(paths, destDir, asCopy ? "copy" : "move", false);
    }

    function canLinkDrop(paths: var, destDir: string): bool {
        return !!(paths && paths.length > 0 && destDir && destDir.indexOf("/") === 0 && NativeBridge.isDirectory(destDir) && NativeBridge.isWritable(destDir) && paths.every(function (path) {
                return path.indexOf("/") === 0;
            }));
    }

    function handleTabDrop(drop: var, paths: var, destDir: string, px: real, py: real): bool {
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
        var canLink = canLinkDrop(paths, destDir);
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
            showRmbDropMenuRequested(px, py, paths, destDir, supported);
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
        transfer(paths, destDir, mode, false);
        return true;
    }

    function trashSelection(): void {
        var paths = activePane.selectedPaths();
        if (paths.length === 0)
            return;
        if (engine.location_kind === "trash" || isVirtualPhoneKind(engine.location_kind)) {
            deleteSelection();
            return;
        }
        if (engine.location_kind === "archive")
            return;
        coreBackend.trash_items(JSON.stringify(paths));
        activePane.clearSelection();
    }

    function deleteSelection(): void {
        var paths = activePane.selectedPaths();
        if (paths.length === 0 || engine.location_kind === "archive" || (isVirtualPhoneKind(engine.location_kind) && engine.read_only))
            return;
        var pane = activePane;
        askConfirmRequested(paths.length === 1 ? qsTr("Permanently delete “%1”?").arg(paths[0].split("/").pop()) : qsTr("Permanently delete %n item(s)?", "", paths.length), qsTr("Deleted items can't be restored."), qsTr("Delete"), function () {
            coreBackend.delete_items(JSON.stringify(paths));
            pane.clearSelection();
        });
    }

    function confirmEmptyTrash(inButtonLabel: bool): void {
        if (emptyTrashArmed) {
            emptyTrashArmed = false;
            emptyTrashHintTimer.stop();
            emptyTrashDisarmTimer.stop();
            coreBackend.empty_trash();
            return;
        }
        if (inButtonLabel && hostWidth < 900) {
            askConfirmRequested(qsTr("Empty the trash?"), qsTr("All items in the trash will be permanently deleted."), qsTr("Empty Trash"), function () {
                coreBackend.empty_trash();
            });
            return;
        }
        emptyTrashArmed = true;
        emptyTrashDisarmTimer.restart();
        if (!inButtonLabel)
            emptyTrashHintTimer.restart();
    }
}
