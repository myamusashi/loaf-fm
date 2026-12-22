import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

ColumnLayout {
    id: root

    property string searchQuery: ""

    function matches(keywords) {
        return Search.matches(searchQuery, keywords);
    }

    readonly property bool matchOpenDirs: matches("open folders directories navigation split view new tab current view")
    readonly property bool matchClickToOpen: matches("click to open single click double click behavior folder file")
    readonly property bool matchArchives: matches("open archives zip tar 7z enter extract browse default app")
    readonly property bool matchQuickLook: matches("quick look preview space floating fixed window single popup position")
    readonly property bool matchNewWindow: matches("open in new window instance running tab folders")
    readonly property bool matchDrag: matches("left click drag action selection box pan scroll view rubberband marquee mouse")
    readonly property bool matchScrollStrength: matches("scroll scrolling speed strength wheel touchpad mouse sensitivity")
    readonly property bool matchRename: matches("click rename inline single click")
    readonly property bool matchSession: matches("session restore tabs remember last folder window startup launch")
    readonly property bool matchTerminal: matches("terminal shell integrated ghostty sync directory cd dock bottom right cursor scrollback osc52 font")

    readonly property int matchCount: (searchQuery && searchQuery.trim().length > 0) ? ((matchOpenDirs ? 1 : 0) + (matchClickToOpen ? 1 : 0) + (matchArchives ? 1 : 0) + (matchQuickLook ? 1 : 0) + (matchNewWindow ? 1 : 0) + (matchDrag ? 1 : 0) + (matchScrollStrength ? 1 : 0) + (matchRename ? 1 : 0) + (matchSession ? 1 : 0) + (matchTerminal ? 1 : 0)) : 0

    Layout.fillWidth: true
    spacing: 16

    // Opening: what a click or Enter does
    SettingControls.Card {
        visible: root.matchOpenDirs || root.matchClickToOpen || root.matchArchives || root.matchQuickLook || root.matchNewWindow
        title: qsTr("Opening")
        subtitle: qsTr("How folders, files and archives open")
        icon: "folder-open"

        SettingControls.Row {
            visible: root.matchOpenDirs
            icon: "folder-open"
            title: qsTr("Open folders in")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "current",
                        label: qsTr("Current"),
                        icon: "folder",
                        shortLabel: qsTr("Current")
                    },
                    {
                        value: "split",
                        label: qsTr("Split"),
                        icon: "columns",
                        shortLabel: qsTr("Split")
                    },
                    //: Short label for New Tab in folder opening segment control. Must stay short.
                    {
                        value: "tab",
                        label: qsTr("New Tab"),
                        icon: "plus-square",
                        shortLabel: qsTr("Tab")
                    }
                ]
                value: theme.openFolderMode
                onSelected: function (v) {
                    theme.openFolderMode = v;
                }
            }
        }

        SettingControls.Divider {
            visible: root.matchOpenDirs && root.matchClickToOpen
        }

        SettingControls.Row {
            visible: root.matchClickToOpen
            icon: "cursor-click"
            title: qsTr("Click to open")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "double",
                        label: qsTr("Double-click"),
                        shortLabel: qsTr("Double"),
                        icon: "cursor-click"
                    },
                    {
                        value: "single",
                        label: qsTr("Single-click"),
                        shortLabel: qsTr("Single"),
                        icon: "cursor"
                    }
                ]
                value: theme.clickToOpen
                onSelected: function (v) {
                    theme.clickToOpen = v;
                }
            }
        }

        SettingControls.Divider {
            visible: (root.matchOpenDirs || root.matchClickToOpen) && root.matchArchives
        }

        SettingControls.Row {
            visible: root.matchArchives
            icon: "archive"
            title: qsTr("Open archives on Enter")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "browse",
                        label: qsTr("Browse"),
                        icon: "folder-open",
                        shortLabel: "Browse"
                    },
                    {
                        value: "extract",
                        label: qsTr("Extract"),
                        icon: "archive",
                        shortLabel: "Extract"
                    },
                    {
                        value: "open",
                        label: qsTr("Default App"),
                        icon: "arrow-square-out",
                        shortLabel: "App"
                    }
                ]
                value: theme.archiveOpenAction
                onSelected: function (v) {
                    theme.archiveOpenAction = v;
                }
            }
        }

        SettingControls.Divider {
            visible: (root.matchOpenDirs || root.matchClickToOpen || root.matchArchives) && root.matchQuickLook
        }

        SettingControls.Row {
            visible: root.matchQuickLook
            icon: "eye"
            title: qsTr("Quick Look")
            subtitle: qsTr("Floating windows can be moved and opened in multiples")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "floating",
                        label: qsTr("Floating"),
                        shortLabel: qsTr("Float"),
                        icon: "app-window"
                    },
                    {
                        value: "fixed",
                        label: qsTr("Fixed"),
                        shortLabel: qsTr("Fixed"),
                        icon: "square"
                    }
                ]
                value: theme.quickLookMode
                onSelected: function (v) {
                    theme.quickLookMode = v;
                }
            }
        }

        SettingControls.Divider {
            visible: (root.matchOpenDirs || root.matchClickToOpen || root.matchArchives || root.matchQuickLook) && root.matchNewWindow
        }

        SettingControls.Row {
            visible: root.matchNewWindow
            icon: "app-window"
            title: qsTr("Open in new window")
            subtitle: qsTr("Otherwise opens as a tab in the running window")

            Loaf.Switch {
                checked: typeof core !== "undefined" && core ? core.get_setting("openInNewWindow") !== "false" : true
                onToggled: if (typeof core !== "undefined" && core)
                    core.set_setting("openInNewWindow", checked ? "true" : "false")
            }
        }
    }

    // Mouse: pointer and wheel behavior
    SettingControls.Card {
        visible: root.matchDrag || root.matchScrollStrength || root.matchRename
        title: qsTr("Mouse & Scrolling")
        subtitle: qsTr("Drag, scroll and click-to-rename")
        icon: "cursor-click"

        SettingControls.Row {
            visible: root.matchDrag
            icon: "cursor-click"
            title: qsTr("Left-click drag action")
            subtitle: qsTr("Dragging on empty space")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "select",
                        label: qsTr("Selection Box"),
                        icon: "bounding-box"
                    },
                    {
                        value: "scroll",
                        label: qsTr("Pan View"),
                        icon: "hand-grabbing"
                    }
                ]
                value: theme.dragAction
                onSelected: function (v) {
                    theme.dragAction = v;
                }
            }
        }

        SettingControls.Divider {
            visible: root.matchDrag && root.matchScrollStrength
        }

        SettingControls.Row {
            visible: root.matchScrollStrength
            icon: "sliders-horizontal"
            title: qsTr("Scroll strength")
            subtitle: qsTr("33% is the default speed")

            Loaf.Slider {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 170 : 260
                from: 1
                to: 100
                stepSize: 1
                value: theme.scrollStrength
                formatPercent: false
                unit: "%"
                accessibleName: qsTr("Scroll strength")
                onMoved: function (v) {
                    theme.scrollStrength = Math.round(v);
                }
            }
        }

        SettingControls.Divider {
            visible: (root.matchDrag || root.matchScrollStrength) && root.matchRename
        }

        SettingControls.Row {
            visible: root.matchRename
            icon: "pencil-simple-line"
            title: qsTr("Click selected item to rename")
            subtitle: qsTr("F2 always renames")

            Loaf.Switch {
                checked: theme.clickToRename
                onToggled: function (c) {
                    theme.clickToRename = c;
                }
            }
        }
    }

    // Startup
    SettingControls.Card {
        visible: root.matchSession
        title: qsTr("Startup")
        subtitle: qsTr("What Loaf restores when it launches")
        icon: "clock-counter-clockwise"

        SettingControls.Row {
            visible: root.matchSession
            icon: "clock-counter-clockwise"
            title: qsTr("Restore session on launch")
            subtitle: qsTr("Reopen tabs and split panes on launch")

            Loaf.Switch {
                checked: typeof core !== "undefined" && core ? core.get_setting("restoreSession") !== "false" : true
                onToggled: if (typeof core !== "undefined" && core)
                    core.set_setting("restoreSession", checked ? "true" : "false")
            }
        }
    }

    // Integrated Terminal
    SettingControls.Card {
        visible: root.matchTerminal
        title: qsTr("Integrated Terminal")
        subtitle: qsTr("Directory sync, dock position, cursor and scrollback")
        icon: "terminal-window"

        SettingControls.Row {
            icon: "arrows-left-right"
            title: qsTr("Directory sync")
            subtitle: qsTr("Keep the shell and active folder in sync automatically")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "two_way",
                        label: qsTr("Two-way"),
                        icon: "arrows-left-right"
                    },
                    {
                        value: "loaf_to_terminal",
                        label: qsTr("Loaf → Term"),
                        shortLabel: qsTr("One-way"),
                        icon: "arrow-clockwise"
                    },
                    {
                        value: "manual",
                        label: qsTr("Manual"),
                        icon: "pause"
                    }
                ]
                value: theme.terminalSyncMode
                onSelected: function (v) {
                    theme.terminalSyncMode = v;
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "rows"
            title: qsTr("Dock position")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "bottom",
                        label: qsTr("Bottom"),
                        icon: "rows"
                    },
                    {
                        value: "right",
                        label: qsTr("Right"),
                        icon: "columns"
                    }
                ]
                value: theme.terminalDockPosition
                onSelected: function (v) {
                    theme.terminalDockPosition = v;
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "cursor-text"
            title: qsTr("Cursor style")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "bar",
                        label: qsTr("Bar")
                    },
                    {
                        value: "block",
                        label: qsTr("Block")
                    },
                    {
                        value: "underline",
                        label: qsTr("Underline")
                    }
                ]
                value: theme.terminalCursorStyle
                onSelected: function (v) {
                    theme.terminalCursorStyle = v;
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "sliders-horizontal"
            title: qsTr("Terminal font size")
            subtitle: qsTr("Uses the monospace font from Text settings")

            Loaf.Slider {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 170 : 240
                from: 8
                to: 28
                stepSize: 1
                value: theme.terminalFontSize
                formatPercent: false
                unit: " pt"
                accessibleName: qsTr("Terminal font size")
                onMoved: function (v) {
                    theme.terminalFontSize = Math.round(v);
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "sliders-horizontal"
            title: qsTr("Scrollback memory limit")

            Loaf.Slider {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 170 : 240
                from: 1
                to: 64
                stepSize: 1
                value: theme.terminalScrollbackMb
                formatPercent: false
                unit: " MB"
                accessibleName: qsTr("Scrollback memory limit")
                onMoved: function (v) {
                    theme.terminalScrollbackMb = Math.round(v);
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "cursor-text"
            title: qsTr("Blinking cursor")

            Loaf.Switch {
                checked: theme.terminalCursorBlink
                onToggled: function (c) {
                    theme.terminalCursorBlink = c;
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "clipboard-text"
            title: qsTr("Allow OSC 52 clipboard writes")
            subtitle: qsTr("Let terminal apps copy to the system clipboard")

            Loaf.Switch {
                checked: theme.terminalAllowOsc52Write
                onToggled: function (c) {
                    theme.terminalAllowOsc52Write = c;
                }
            }
        }

        SettingControls.Divider {}

        SettingControls.Row {
            icon: "terminal"
            title: qsTr("Custom shell")
            subtitle: qsTr("Leave empty to use your login shell (nu, bash, zsh, fish)")

            Loaf.TextField {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 140 : 220
                placeholderText: qsTr("System default")
                text: theme.terminalShell
                onEditingFinished: theme.terminalShell = text
            }
        }
    }
}
