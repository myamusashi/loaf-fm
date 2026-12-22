import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

SettingControls.Card {
    id: card

    required property bool matchMenus
    required property real segmentWidth

    visible: card.matchMenus
    title: qsTr("Sidebar & Menus")
    subtitle: qsTr("Sidebar contents and context menus")
    icon: "sliders"

    SettingControls.Row {
        visible: card.matchMenus
        icon: "list-bullets"
        title: qsTr("Context menu layout")
        subtitle: qsTr("Minimal hides cut, copy and delete")

        RowLayout {
            spacing: 8
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter

            Loaf.Segmented {
                segmentWidth: card.segmentWidth
                options: [
                    {
                        value: "full",
                        label: qsTr("Full"),
                        shortLabel: qsTr("Full"),
                        icon: "list-bullets"
                    },
                    //: Short label for Minimal context menu mode. Must stay short.
                    {
                        value: "minimal",
                        label: qsTr("Minimal"),
                        shortLabel: qsTr("Min"),
                        icon: "minus"
                    },
                    //: Short label for Custom context menu mode. Must stay short.
                    {
                        value: "custom",
                        label: qsTr("Custom"),
                        shortLabel: qsTr("Edit"),
                        icon: "pencil-simple"
                    }
                ]
                value: theme.contextMenuMode
                onSelected: function (v) {
                    theme.contextMenuMode = v;
                    if (v === "custom")
                        window.openCustomizeContextMenu();
                }
            }

            Loaf.Button {
                visible: theme.contextMenuMode === "custom"
                text: qsTr("Edit…")
                icon: "sliders"
                variant: "tonal"
                onClicked: window.openCustomizeContextMenu()
            }
        }
    }

    SettingControls.Divider {
        visible: card.matchMenus
    }

    SettingControls.Row {
        visible: card.matchMenus
        icon: "sidebar-simple"
        title: qsTr("Navigation sidebar")

        Loaf.Button {
            text: qsTr("Customize Sidebar…")
            icon: "sliders-horizontal"
            variant: "tonal"
            onClicked: window.openCustomizeSidebar()
        }
    }

    SettingControls.Divider {
        visible: card.matchMenus
    }

    SettingControls.Row {
        visible: card.matchMenus
        icon: "hard-drive"
        title: qsTr("Show internal drives")

        Loaf.Switch {
            checked: theme.sidebarShowInternalDrives
            onToggled: function (c) {
                theme.sidebarShowInternalDrives = c;
            }
        }
    }
}
