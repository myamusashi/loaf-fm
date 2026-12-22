import QtQuick
import Loaf.Theme
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

SettingControls.Card {
    id: card

    required property bool matchTopBar
    required property real segmentWidth

    visible: card.matchTopBar
    title: qsTr("Top Bar")
    subtitle: qsTr("Toolbar buttons and path display")
    icon: "browser"

    SettingControls.Row {
        icon: "arrow-u-up-left"
        title: qsTr("Back and forward buttons")

        Loaf.Segmented {
            segmentWidth: card.segmentWidth
            options: [
                //: Short label for Automatic toolbar buttons. Must stay short.
                {
                    value: "auto",
                    label: qsTr("Automatic"),
                    icon: "arrows-clockwise",
                    shortLabel: qsTr("Auto")
                },
                //: Short label for Always toolbar buttons. Must stay short.
                {
                    value: "always",
                    label: qsTr("Always"),
                    icon: "arrow-left",
                    shortLabel: qsTr("Show")
                },
                //: Short label for Hidden toolbar buttons. Must stay short.
                {
                    value: "hidden",
                    label: qsTr("Hidden"),
                    icon: "eye-slash",
                    shortLabel: qsTr("Hide")
                }
            ]
            value: theme.toolbarOperations
            onSelected: function (v) {
                theme.toolbarOperations = v;
            }
        }
    }

    SettingControls.Divider {}

    SettingControls.Row {
        icon: "tabs"
        title: qsTr("New tab button")

        Loaf.Switch {
            checked: theme.showNewTabButton
            onToggled: function (c) {
                theme.showNewTabButton = c;
            }
        }
    }

    SettingControls.Divider {}

    SettingControls.Row {
        icon: "app-window"
        title: qsTr("New window button")

        Loaf.Switch {
            checked: theme.showNewWindowButton
            onToggled: function (c) {
                theme.showNewWindowButton = c;
            }
        }
    }

    SettingControls.Divider {}

    SettingControls.Row {
        icon: "bread"
        title: qsTr("Path bar display")

        Loaf.Segmented {
            segmentWidth: card.segmentWidth
            options: [
                //: Short label for Breadcrumbs path bar mode. Must stay short.
                {
                    value: "chips",
                    label: qsTr("Breadcrumbs"),
                    icon: "bread",
                    shortLabel: qsTr("Chips")
                },
                //: Short label for Text Only path bar mode. Must stay short.
                {
                    value: "text",
                    label: qsTr("Text Only"),
                    icon: "text-t",
                    shortLabel: qsTr("Text")
                }
            ]
            value: theme.pathBarMode
            onSelected: function (v) {
                theme.pathBarMode = v;
            }
        }
    }
}
