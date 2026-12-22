import QtQuick
import Loaf.Core
import Loaf.Theme

// Builds file-item and folder-background context menu models for FilePane views.
QtObject {
    id: builder

    required property Theme appTheme
    required property LoafCore coreBackend

    function menuFromTree(tree: var, onPick: var): var {
        var out = [];
        for (var i = 0; i < tree.length; ++i) {
            (function (node) {
                    if (node.children && node.children.length > 0)
                        out.push({
                            text: node.name,
                            icon: "folder",
                            submenu: builder.menuFromTree(node.children, onPick)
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

    function openWithData(paths: var): var {
        try {
            return JSON.parse(builder.coreBackend.open_with_data(paths[0]) || "{}");
        } catch (e) {
            return {};
        }
    }

    function appRow(app: var, paths: var, defaultId: string, icon: string): var {
        return {
            text: app.name,
            icon: icon || "",
            iconUrl: icon ? "" : (app.icon || ""),
            checkable: app.id === defaultId,
            checked: app.id === defaultId,
            action: function () {
                builder.coreBackend.open_with_app(JSON.stringify(paths), app.id);
            }
        };
    }

    function openWithMenu(paths: var, data: var, onCustomCommand: var): var {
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
                sub.push(appRow(suggested[s], paths, defaultId, ""));
        }
        if (data.hasOthers) {
            sub.push({
                text: qsTr("Other Applications…"),
                icon: "list",
                separatorBefore: sub.length > 0,
                submenu: function () {
                    var others = JSON.parse(builder.coreBackend.all_open_with_apps() || "[]");
                    var out = [];
                    for (var o = 0; o < others.length; ++o) {
                        if (!used[others[o].id])
                            out.push(appRow(others[o], paths, defaultId, ""));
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
                onCustomCommand(paths[0]);
            }
        });
        return sub;
    }

    function defaultAppRow(app: var, paths: var, defaultId: string, icon: string): var {
        return {
            text: app.name,
            icon: icon || "",
            iconUrl: icon ? "" : (app.icon || ""),
            checkable: true,
            checked: app.id === defaultId,
            action: function () {
                builder.coreBackend.set_default_app(paths[0], app.id);
            }
        };
    }

    function setDefaultMenu(paths: var, data: var): var {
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
            sub.push(defaultAppRow(recommended[i], paths, defaultId, ""));
        }
        return sub;
    }

    function compressSubmenu(paths: var, onOpenPassword: var): var {
        function go(fmt) {
            builder.coreBackend.compress(JSON.stringify(paths), fmt, "");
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
                    onOpenPassword({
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
                    onOpenPassword({
                        kind: "compress",
                        paths: paths,
                        format: "7z"
                    });
                }
            }
        ];
        if (builder.appTheme.showAdvancedArchives) {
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

    // Returns { items: [...], applyFilter: bool }.
    function buildItemMenu(pane: var, row: int, actions: var): var {
        var core = builder.coreBackend;
        var theme = builder.appTheme;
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
                            actions.newTab(entry.path);
                        });
                    }
                });
            if (!item.is_dir)
                m.push({
                    text: qsTr("Quick Look"),
                    icon: "eye",
                    action: function () {
                        actions.previewItem(item.path);
                    }
                });
            m.push({
                text: qsTr("Copy"),
                icon: "copy",
                shortcut: "Ctrl+C",
                action: function () {
                    actions.copySelection(false);
                }
            });
            if (!pane.engine.read_only) {
                m.push({
                    text: qsTr("Cut"),
                    icon: "scissors",
                    shortcut: "Ctrl+X",
                    action: function () {
                        actions.copySelection(true);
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
                        actions.deleteSelection();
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
            return {
                items: m,
                applyFilter: false
            };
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
                    actions.openQuickLook(item.path);
                }
            });
            m.push({
                text: qsTr("Delete Permanently"),
                icon: "trash",
                danger: true,
                separatorBefore: true,
                shortcut: "Del",
                action: function () {
                    actions.deleteSelection();
                }
            });
            m.push({
                text: qsTr("Properties"),
                icon: "info",
                separatorBefore: true,
                action: function () {
                    actions.showProperties(paths, false);
                }
            });
            return {
                items: m,
                applyFilter: false
            };
        }

        var inArchive = kind === "archive";
        var preloadedOpenData = null;
        if (!item.is_dir && !inArchive) {
            Qt.callLater(function () {
                preloadedOpenData = builder.openWithData(paths);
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
                        actions.newTab(paths[i]);
                }
            });
        if ((kind === "search" || kind === "recent" || kind === "starred") && item.parent_path)
            m.push({
                text: qsTr("Open Containing Folder"),
                icon: "folder-open",
                itemKey: "open_containing",
                action: function () {
                    actions.openContainingFolder(pane, item.parent_path, item.path);
                }
            });
        if (!item.is_dir && !inArchive) {
            m.push({
                text: qsTr("Open With"),
                icon: "app-window",
                itemKey: "open_with",
                submenu: function () {
                    var openData = preloadedOpenData || builder.openWithData(paths);
                    return builder.openWithMenu(paths, openData, actions.openCustomCommand);
                }
            });
            m.push({
                text: qsTr("Set Default Application"),
                icon: "check-square",
                itemKey: "set_default",
                submenu: function () {
                    var openData = preloadedOpenData || builder.openWithData(paths);
                    return builder.setDefaultMenu(paths, openData);
                }
            });
            if (single && kind !== "mtp" && core.is_disk_image_file(item.path)) {
                m.push({
                    text: qsTr("Mount Disk Image"),
                    icon: "disc",
                    itemKey: "mount_image",
                    action: function () {
                        actions.mountImage(item.path);
                    }
                });
            }
            if (single && kind !== "mtp" && core.is_flashable_image_file(item.path)) {
                m.push({
                    text: qsTr("Flash to USB…"),
                    icon: "usb",
                    itemKey: "flash_usb",
                    action: function () {
                        actions.openUsbFlash(item.path, "");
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
                actions.openQuickLook(item.path);
            }
        });
        if (!inArchive) {
            var termDir = item.is_dir ? item.path : (item.parent_path || pane.engine.current_path);
            m.push({
                text: qsTr("Open in Terminal"),
                icon: "terminal",
                itemKey: "terminal",
                action: function () {
                    actions.openBuiltinTerminalIn(termDir);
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
                    actions.copySelection(true);
                }
            });
            m.push({
                text: qsTr("Copy"),
                icon: "copy",
                shortcut: "Ctrl+C",
                itemKey: "copy",
                action: function () {
                    actions.copySelection(false);
                }
            });
            if (item.is_dir && single && NativeBridge.clipboardHasFiles())
                m.push({
                    text: qsTr("Paste Into Folder"),
                    icon: "clipboard",
                    itemKey: "paste",
                    action: function () {
                        actions.pasteInto(item.path);
                    }
                });
            m.push({
                text: qsTr("Copy Path"),
                icon: "copy-simple",
                shortcut: theme.shortcutFor("copyPath"),
                itemKey: "copy_path",
                action: function () {
                    actions.copyPathOfSelection();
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
                        actions.openBatchRename(pane.selectedItems());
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
                        actions.shareViaLink(paths);
                    }
                });
            }
            m.push({
                text: qsTr("Compress"),
                icon: "file-archive",
                itemKey: "compress",
                submenu: builder.compressSubmenu(paths, actions.openPassword)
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
                    submenu: builder.menuFromTree(scripts, function (script) {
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
                    actions.trashSelection();
                }
            });
            m.push({
                text: qsTr("Delete Permanently"),
                icon: "x-circle",
                shortcut: "Shift+Del",
                itemKey: "permanent_delete",
                danger: true,
                action: function () {
                    actions.deleteSelection();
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
                actions.showProperties(paths, false);
            }
        });
        if (single && item.is_dir && !item.is_symlink && !inArchive && core.is_disk_usage_supported(item.path)) {
            m.push({
                text: qsTr("Analyze Disk Usage"),
                icon: "chart-donut",
                itemKey: "disk_usage",
                action: function () {
                    actions.showProperties(paths, true);
                }
            });
        }

        return {
            items: m,
            applyFilter: true
        };
    }

    function buildEmptyMenu(pane: var, hasMtpClipboard: bool, actions: var): var {
        var core = builder.coreBackend;
        var theme = builder.appTheme;
        var e = pane.engine;
        var kind = e.location_kind;
        var m = [];
        m.push({
            text: qsTr("Refresh"),
            icon: "arrow-clockwise",
            shortcut: "Ctrl+R",
            itemKey: "refresh",
            action: function () {
                actions.refreshCurrentView();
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
            return {
                items: m,
                applyFilter: false
            };
        }
        if (kind === "dir" || (kind === "mtp" && !e.read_only)) {
            var newSub = [
                {
                    text: qsTr("Folder"),
                    icon: "folder-plus",
                    shortcut: "Ctrl+Shift+N",
                    action: function () {
                        actions.openNewFolder();
                    }
                },
                {
                    text: qsTr("Empty File"),
                    icon: "file-plus",
                    action: function () {
                        actions.openNewFile();
                    }
                },
                {
                    text: qsTr("Symlink…"),
                    icon: "link",
                    action: function () {
                        actions.openSymlinkModal(e.current_path);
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
                    submenu: builder.menuFromTree(templates, function (tpl) {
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
            if (NativeBridge.clipboardHasFiles() || hasMtpClipboard)
                m.push({
                    text: qsTr("Paste"),
                    icon: "clipboard",
                    shortcut: "Ctrl+V",
                    itemKey: "paste",
                    separatorBefore: true,
                    action: function () {
                        actions.pasteInto(e.current_path);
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
                    actions.openSelectPattern();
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
                    actions.openBuiltinTerminalIn(e.current_path);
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
                    submenu: builder.menuFromTree(scripts, function (script) {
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
                    actions.showProperties([e.current_path], false);
                }
            });
            if (core.is_disk_usage_supported(e.current_path)) {
                m.push({
                    text: qsTr("Analyze Disk Usage"),
                    icon: "chart-donut",
                    itemKey: "disk_usage",
                    action: function () {
                        actions.showProperties([e.current_path], true);
                    }
                });
            }
        }

        return {
            items: m,
            applyFilter: true
        };
    }
}
