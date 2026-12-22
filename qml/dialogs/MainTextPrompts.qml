pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Consolidates all nine single-input text prompts of the main window behind one LazyOverlayLoader.
Item {
    id: root

    required property Theme appTheme
    required property LoafCore coreBackend
    required property string currentDirectoryPath

    property string activeKind: ""
    property string targetContext: ""

    readonly property var currentPrompt: promptLoader.item
    readonly property bool anyPromptVisible: !!(promptLoader.item && promptLoader.item.visible)
    readonly property bool standardPromptVisible: root.anyPromptVisible && root.activeKind !== "pc_rename" && root.activeKind !== "drive_rename"
    readonly property bool renamePromptVisible: root.anyPromptVisible && (root.activeKind === "pc_rename" || root.activeKind === "drive_rename")

    signal itemCreated(string createdPath)
    signal selectPatternRequested(string pattern)
    signal toastRequested(string kind, string message)

    visible: false

    function openPrompt(kind: string, titleText: string, labelText: string, placeholderText: string, initialValue: string, confirmLabel: string, selectBase: bool, contextValue: string): void {
        root.activeKind = kind;
        root.targetContext = contextValue;
        promptLoader.cancelUnload();
        promptLoader.active = true;
        var dialog = promptLoader.item;
        if (!dialog)
            return;
        dialog.title = titleText;
        dialog.label = labelText;
        dialog.placeholder = placeholderText;
        dialog.initialText = initialValue;
        dialog.confirmText = confirmLabel;
        dialog.selectBasename = selectBase;
        dialog.open();
    }

    function openNewFolder(): void {
        openPrompt("new_folder", qsTr("New Folder"), qsTr("Enter a name for the new folder"), qsTr("Folder name"), qsTr("New Folder"), qsTr("Create"), false, "");
    }

    function openNewFile(): void {
        openPrompt("new_file", qsTr("New File"), qsTr("Enter a name for the new file"), qsTr("File name"), qsTr("Untitled.txt"), qsTr("Create"), false, "");
    }

    function openCustomCommand(path: string): void {
        var fileName = path.split("/").pop();
        openPrompt("custom_command", qsTr("Run Custom Command"), qsTr("Command to open “%1”. Use %f where the file should go (it is appended if omitted).").arg(fileName), "mpv %f", root.coreBackend.get_setting("openWithCustomCommand") || "", qsTr("Run"), false, path);
    }

    function openSelectPattern(): void {
        openPrompt("select_pattern", qsTr("Select by Pattern"), qsTr("Wildcards: * matches anything, ? one character (e.g. *.jpg)"), "*.jpg", "*", qsTr("Select"), false, "");
    }

    function openPcRename(current: string): void {
        openPrompt("pc_rename", qsTr("Rename This PC"), qsTr("Enter a custom name (leave empty to reset to hostname)"), root.coreBackend.hostname || qsTr("This PC"), current || "", qsTr("Save"), false, "");
    }

    function openDriveRename(drive: var): void {
        if (!drive)
            return;
        openPrompt("drive_rename", qsTr("Rename Drive"), qsTr("Enter a new label for this drive"), qsTr("Drive label"), drive.name || "", qsTr("Rename"), false, drive.device || "");
    }

    function openNewCustomTab(): void {
        openPrompt("new_custom_tab", qsTr("New Sidebar Tab"), qsTr("Enter the name for your custom sidebar tab:"), qsTr("e.g. Work, Projects, Media"), "", qsTr("Create Tab"), false, "");
    }

    function openRenameCustomTab(tabId: string): void {
        openPrompt("rename_custom_tab", qsTr("Rename Sidebar Tab"), qsTr("Enter the new name for this tab:"), "", "", qsTr("Rename"), false, tabId);
    }

    function openAddFolderToTab(tabId: string): void {
        openPrompt("add_folder_to_tab", qsTr("Add Folder to Tab"), qsTr("Enter the full path of the folder to add:"), "/home/user/folder", "", qsTr("Add"), false, tabId);
    }

    function openAddPlace(): void {
        openPrompt("add_place", qsTr("Add Place to Sidebar"), qsTr("Enter the full path of the folder to add:"), "/home/user/my-folder", "", qsTr("Add"), false, "");
    }

    function handleAccepted(rawText: string): void {
        var text = (rawText || "").trim();
        var kind = root.activeKind;
        if (kind === "new_folder" || kind === "new_file") {
            if (text.length === 0)
                return;
            var err = kind === "new_folder" ? root.coreBackend.create_folder(root.currentDirectoryPath, text) : root.coreBackend.create_file(root.currentDirectoryPath, text);
            if (err.length > 0) {
                root.toastRequested("error", err);
            } else if (root.currentDirectoryPath.indexOf("adb://") !== 0) {
                var dir = root.currentDirectoryPath;
                var sep = dir.endsWith("/") ? "" : "/";
                root.itemCreated(dir + sep + text);
            }
        } else if (kind === "custom_command") {
            if (text.length === 0)
                return;
            root.coreBackend.set_setting("openWithCustomCommand", text);
            root.coreBackend.run_custom_command(text, root.targetContext);
        } else if (kind === "select_pattern") {
            if (text.length > 0)
                root.selectPatternRequested(text);
        } else if (kind === "pc_rename") {
            root.coreBackend.set_pc_custom_name(text);
        } else if (kind === "drive_rename") {
            if (root.targetContext.length > 0)
                root.coreBackend.rename_drive(root.targetContext, text);
        } else if (kind === "new_custom_tab") {
            if (text.length > 0)
                root.appTheme.addCustomTab(text);
        } else if (kind === "rename_custom_tab") {
            if (text.length > 0 && root.targetContext.length > 0)
                root.appTheme.renameCustomTab(root.targetContext, text);
        } else if (kind === "add_folder_to_tab") {
            if (text.length > 0 && root.targetContext.length > 0)
                root.appTheme.addCustomTabItem(root.targetContext, {
                    path: text
                });
        } else if (kind === "add_place") {
            if (text.length > 0)
                root.coreBackend.add_bookmark(text);
        }
    }

    LazyOverlayLoader {
        id: promptLoader
        sourceComponent: Component {
            Loaf.TextPrompt {
                onAccepted: function (text) {
                    root.handleAccepted(text);
                }
            }
        }
    }
}
