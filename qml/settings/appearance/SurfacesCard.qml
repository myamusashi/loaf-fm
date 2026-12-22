import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

SettingControls.Card {
    id: card

    required property bool matchOpacity
    required property bool matchOutlines
    required property bool matchCorners
    required property bool isCompact

    visible: card.matchOpacity || card.matchOutlines || card.matchCorners
    title: qsTr("Surfaces")
    subtitle: qsTr("Window translucency, outline borders and corner radius")
    icon: "drop"

    SettingControls.Row {
        visible: card.matchOpacity
        icon: "drop"
        title: qsTr("Background opacity")
        subtitle: theme.lowPower ? qsTr("Disabled in low-power mode") : (theme.backgroundOpacity < 0.999 && !NativeBridge.alphaBuffer ? qsTr("Restart Loaf to apply transparency") : qsTr("Lets the desktop show through"))

        Loaf.Slider {
            Layout.preferredWidth: card.isCompact ? 170 : 260
            from: 0.0
            to: 1.0
            stepSize: 0.01
            value: theme.backgroundOpacity
            enabled: !theme.lowPower
            formatPercent: true
            accessibleName: qsTr("Background opacity")
            onMoved: function (v) {
                theme.backgroundOpacity = v;
            }
        }
    }

    SettingControls.Divider {
        visible: card.matchOpacity
    }

    SettingControls.Row {
        visible: card.matchOpacity
        icon: "square-half"
        title: qsTr("Panel backing opacity")
        subtitle: theme.lowPower ? qsTr("Disabled in low-power mode") : qsTr("Also used for menus")

        Loaf.Slider {
            Layout.preferredWidth: card.isCompact ? 170 : 260
            from: 0.0
            to: 1.0
            stepSize: 0.01
            value: theme.panelOpacity
            enabled: !theme.lowPower
            formatPercent: true
            accessibleName: qsTr("Panel backing opacity")
            onMoved: function (v) {
                theme.panelOpacity = v;
            }
        }
    }

    SettingControls.Divider {
        visible: card.matchOpacity && card.matchOutlines
    }

    SettingControls.Row {
        visible: card.matchOutlines
        icon: "frame-corners"
        title: qsTr("Outlines")
        subtitle: qsTr("Borders around cards, pills and inputs. 0 turns them off")

        Loaf.Slider {
            Layout.preferredWidth: card.isCompact ? 170 : 260
            from: 0
            to: 100
            stepSize: 5
            value: theme.showOutlines ? theme.outlineIntensity : 0
            customValueText: value <= 0 ? qsTr("Off") : Math.round(value) + "%"
            accessibleName: qsTr("Outlines")
            onMoved: function (v) {
                theme.showOutlines = v > 0;
                if (v > 0)
                    theme.outlineIntensity = Math.max(10, v);
            }
        }
    }

    SettingControls.Divider {
        visible: (card.matchOpacity || card.matchOutlines) && card.matchCorners
    }

    SettingControls.Row {
        visible: card.matchCorners
        icon: "corners-out"
        title: qsTr("Corner radius")
        subtitle: qsTr("Surface roundness, from square (0 px) to extra round")

        Loaf.Slider {
            Layout.preferredWidth: card.isCompact ? 170 : 260
            from: 0
            to: 24
            stepSize: 1
            value: theme.cornerRadius
            customValueText: theme.cornerRadius + " px"
            accessibleName: qsTr("Corner radius")
            onMoved: function (v) {
                theme.cornerRadius = Math.round(v);
            }
        }
    }
}
