import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

SettingControls.Card {
    id: card

    required property bool matchTheme
    required property bool matchPalette
    required property real segmentWidth
    required property bool isCompact

    readonly property var paletteOptions: [
        {
            id: "wallpaper",
            label: qsTr("Wallpaper")
        },
        {
            id: "lavender",
            label: qsTr("Loaf Violet")
        },
        {
            id: "amber",
            label: qsTr("Loaf Amber")
        },
        {
            id: "catppuccin",
            label: qsTr("Catppuccin")
        },
        {
            id: "nord",
            label: qsTr("Nord")
        },
        {
            id: "tokyonight",
            label: qsTr("Tokyo Night")
        },
        {
            id: "gruvbox",
            label: qsTr("Gruvbox")
        },
        {
            id: "rosepine",
            label: qsTr("Rosé Pine")
        }
    ]

    visible: card.matchTheme || card.matchPalette
    title: qsTr("Theme")
    subtitle: qsTr("Color scheme and accent palette")
    icon: "palette"

    SettingControls.Row {
        id: schemeRow
        visible: card.matchTheme
        icon: "circle-half"
        title: qsTr("Color scheme")

        Loaf.Segmented {
            segmentWidth: card.segmentWidth
            options: [
                {
                    value: "auto",
                    label: qsTr("Auto"),
                    icon: "circle-half"
                },
                {
                    value: "light",
                    label: qsTr("Light"),
                    icon: "sun"
                },
                {
                    value: "dark",
                    label: qsTr("Dark"),
                    icon: "moon"
                }
            ]
            value: theme.themeMode
            onSelected: function (v) {
                theme.themeMode = v;
            }
        }
    }

    SettingControls.Divider {
        visible: schemeRow.visible && card.matchPalette
    }

    SettingControls.Row {
        visible: card.matchPalette
        icon: "paint-brush"
        title: qsTr("Accent palette")
        subtitle: {
            for (var i = 0; i < card.paletteOptions.length; ++i)
                if (card.paletteOptions[i].id === theme.accentName)
                    return card.paletteOptions[i].label;
            return "";
        }

        Flow {
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
            Layout.maximumWidth: card.isCompact ? 4 * 40 : 8 * 40
            Layout.preferredWidth: Layout.maximumWidth
            spacing: 8
            layoutDirection: Qt.RightToLeft

            Repeater {
                model: card.paletteOptions.slice().reverse()

                delegate: Item {
                    id: palSwatch
                    required property var modelData
                    width: 32
                    height: 32
                    readonly property var pal: theme.paletteFor(modelData.id)
                    readonly property bool isSelected: theme.accentName === modelData.id
                    readonly property color primaryColor: modelData.id === "wallpaper" && isSelected ? theme.primary : (theme.isDark ? pal.darkPrimary : pal.lightPrimary)
                    readonly property color surfaceColor: theme.isDark ? pal.darkSurfaceHighest : pal.lightSurfaceHighest

                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width + 6
                        height: width
                        radius: width / 2
                        color: "transparent"
                        border.width: 2
                        border.color: theme.primary
                        opacity: palSwatch.isSelected ? 1 : 0
                        Behavior on opacity {
                            enabled: theme.animate
                            NumberAnimation {
                                duration: theme.durationFast
                            }
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: palSwatch.surfaceColor
                        border.width: 1
                        border.color: theme.outlineAlpha(theme.outlineVariant)
                        scale: palMouse.pressed ? 0.9 : (palMouse.containsMouse ? 1.08 : 1.0)
                        Behavior on scale {
                            enabled: theme.animate
                            NumberAnimation {
                                duration: 120
                                easing.type: Easing.OutCubic
                            }
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            radius: 9
                            color: palSwatch.primaryColor
                        }

                        Loaf.Icon {
                            anchors.centerIn: parent
                            visible: palSwatch.modelData.id === "wallpaper" || palSwatch.isSelected
                            name: palSwatch.isSelected ? "check" : "image"
                            size: 12
                            color: theme.onColor(palSwatch.primaryColor)
                        }
                    }

                    MouseArea {
                        id: palMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: if (typeof tooltip !== "undefined")
                            tooltip.show(palMouse, palSwatch.modelData.label)
                        onExited: if (typeof tooltip !== "undefined")
                            tooltip.hide(palMouse)
                        onClicked: theme.accentName = palSwatch.modelData.id
                    }

                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: isSelected
                }
            }
        }
    }
}
