import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

SettingControls.Card {
    id: card

    required property bool matchIconStyle
    required property bool matchIconWeight
    required property bool matchIconColor
    required property real segmentWidth
    required property bool isCompact

    visible: (theme.showExperimentalIcons && card.matchIconStyle) || (theme.iconSource === "phosphor" && card.matchIconWeight) || card.matchIconColor
    title: qsTr("Icons")
    subtitle: qsTr("Choose icon style, stroke weight, colorize scope and tint color")
    icon: "shapes"

    SettingControls.Row {
        visible: theme.showExperimentalIcons && card.matchIconStyle
        icon: "app-window"
        title: qsTr("Icon set")

        Loaf.Segmented {
            segmentWidth: card.segmentWidth
            options: [
                {
                    value: "phosphor",
                    label: qsTr("Phosphor"),
                    icon: "sparkle"
                },
                {
                    value: "system",
                    label: qsTr("System"),
                    icon: "desktop"
                },
                {
                    value: "adwaita",
                    label: qsTr("Adwaita"),
                    icon: "app-window"
                },
                {
                    value: "custom",
                    label: qsTr("Custom"),
                    icon: "palette"
                }
            ]
            value: theme.iconSource
            onSelected: function (v) {
                if (v === "custom" && theme.customIconTheme.length === 0 && typeof core !== "undefined" && core)
                    theme.customIconTheme = core.icon_theme;
                theme.iconSource = v;
            }
        }
    }

    SettingControls.Row {
        visible: theme.showExperimentalIcons && theme.iconSource === "custom" && card.matchIconStyle
        icon: "folder-simple"
        title: qsTr("Icon theme")

        Loaf.Select {
            Layout.preferredWidth: card.isCompact ? 180 : 260
            accessibleName: qsTr("Icon theme")
            options: (theme.iconSource === "custom" && typeof core !== "undefined" && core) ? JSON.parse(core.icon_themes_json() || "[]").map(function (t) {
                return {
                    value: t.id,
                    label: t.name,
                    iconUrl: core.resolve_icon(t.id, "folder")
                };
            }) : []
            value: theme.customIconTheme
            onSelected: function (v) {
                theme.customIconTheme = v;
            }
        }
    }

    SettingControls.Divider {
        visible: theme.showExperimentalIcons && card.matchIconStyle && theme.iconSource === "phosphor" && card.matchIconWeight
    }

    SettingControls.Row {
        visible: theme.iconSource === "phosphor" && card.matchIconWeight
        icon: "text-b"
        title: qsTr("Icon weight")

        Loaf.Segmented {
            segmentWidth: card.segmentWidth
            options: [
                //: Short label for Thin icon weight. Must stay short.
                {
                    value: "thin",
                    label: qsTr("Thin"),
                    shortLabel: qsTr("Th")
                },
                //: Short label for Light icon weight. Must stay short.
                {
                    value: "light",
                    label: qsTr("Light"),
                    shortLabel: qsTr("Lt")
                },
                //: Short label for Regular icon weight. Must stay short.
                {
                    value: "regular",
                    label: qsTr("Regular"),
                    shortLabel: qsTr("Reg")
                },
                //: Short label for Bold icon weight. Must stay short.
                {
                    value: "bold",
                    label: qsTr("Bold"),
                    shortLabel: qsTr("Bd")
                },
                //: Short label for Fill icon weight. Must stay short.
                {
                    value: "fill",
                    label: qsTr("Fill"),
                    shortLabel: qsTr("Fil")
                },
                //: Short label for Duotone icon weight. Must stay short.
                {
                    value: "duotone",
                    label: qsTr("Duotone"),
                    shortLabel: qsTr("Duo")
                }
            ]
            value: theme.phosphorWeight
            onSelected: function (v) {
                theme.phosphorWeight = v;
            }
        }
    }

    SettingControls.Row {
        visible: card.matchIconColor
        icon: "drop-half"
        title: qsTr("Colorize icons")
        subtitle: qsTr("Which icons get tinted")

        Loaf.Segmented {
            segmentWidth: card.segmentWidth
            options: [
                {
                    value: "all",
                    label: qsTr("All"),
                    shortLabel: "All",
                    icon: "shapes"
                },
                {
                    value: "none",
                    label: qsTr("None"),
                    shortLabel: "Non",
                    icon: "minus"
                },
                {
                    value: "files",
                    label: qsTr("Files"),
                    shortLabel: "Fil",
                    icon: "file"
                },
                {
                    value: "folders",
                    label: qsTr("Folders"),
                    shortLabel: "Fld",
                    icon: "folder"
                }
            ]
            value: theme.iconColorMode
            onSelected: function (v) {
                theme.iconColorMode = v;
            }
        }
    }

    SettingControls.Divider {
        visible: card.matchIconColor && theme.iconColorMode !== "none"
    }

    SettingControls.Row {
        visible: card.matchIconColor && theme.iconColorMode !== "none"
        icon: "drop"
        title: qsTr("Icon color")

        RowLayout {
            spacing: 10
            Layout.alignment: Qt.AlignRight | Qt.AlignVCenter

            Repeater {
                model: [
                    {
                        value: "primary",
                        label: qsTr("Primary"),
                        color: theme.primary
                    },
                    {
                        value: "secondary",
                        label: qsTr("Secondary"),
                        color: theme.secondaryContainerFg
                    },
                    {
                        value: "tertiary",
                        label: qsTr("Tertiary"),
                        color: theme.tertiaryContainer
                    },
                    {
                        value: "danger",
                        label: qsTr("Error"),
                        color: theme.danger
                    },
                    {
                        value: "textMain",
                        label: qsTr("On Surface"),
                        color: theme.textMain
                    },
                    {
                        value: "textMuted",
                        label: qsTr("On Surface Variant"),
                        color: theme.textMuted
                    }
                ]

                delegate: Rectangle {
                    id: swatchDot
                    required property var modelData
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: theme.scaledRadius(13)
                    color: modelData.color
                    border.width: theme.iconColor === modelData.value ? 2 : 1
                    border.color: theme.iconColor === modelData.value ? theme.primary : theme.outlineAlpha(theme.outlineVariant)
                    scale: swatchDotMouse.pressed ? 0.9 : (swatchDotMouse.containsMouse ? 1.12 : 1.0)

                    Behavior on scale {
                        enabled: theme.animate
                        SpringAnimation {
                            spring: theme.springFast
                            damping: theme.springFastDamping
                        }
                    }

                    Behavior on border.width {
                        enabled: theme.animate
                        NumberAnimation {
                            duration: theme.durationFast
                        }
                    }

                    Loaf.Icon {
                        anchors.centerIn: parent
                        name: "check"
                        size: 14
                        color: theme.onColor(swatchDot.modelData.color)
                        visible: theme.iconColor === swatchDot.modelData.value
                    }

                    MouseArea {
                        id: swatchDotMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: if (typeof tooltip !== "undefined")
                            tooltip.show(swatchDotMouse, swatchDot.modelData.label)
                        onExited: if (typeof tooltip !== "undefined")
                            tooltip.hide(swatchDotMouse)
                        onClicked: theme.iconColor = swatchDot.modelData.value
                    }
                }
            }
        }
    }
}
