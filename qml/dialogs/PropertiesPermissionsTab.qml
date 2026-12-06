pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Core
import Loaf.Theme
import Loaf.Components

ColumnLayout {
    id: permTab

    required property Theme appTheme
    required property LoafCore appCore
    required property var info
    required property var paths
    required property bool dialogOpened
    required property int mode
    required property string octalModeText
    required property bool recursive
    required property bool permissionsDirty

    signal bitToggled(int mask)
    signal recursiveToggled(bool checked)
    signal applyRequested
    signal toastRequested(string kind, string text)
    signal infoReloadRequested

    spacing: 8

    component PermChip: Rectangle {
        id: chip

        property string label: ""
        property string icon: ""
        property bool checked: false

        signal toggled

        implicitHeight: 36
        implicitWidth: chipRow.implicitWidth + 28
        radius: chipMouse.pressed ? permTab.appTheme.scaledRadius(8) : (chip.checked ? permTab.appTheme.scaledRadius(12) : height / 2)
        color: chip.checked ? permTab.appTheme.primary : (chipMouse.containsMouse ? permTab.appTheme.hoverOverlay : permTab.appTheme.surfaceContainerHighest)
        opacity: enabled ? 1 : 0.5
        Accessible.role: Accessible.CheckBox
        Accessible.name: chip.label
        Accessible.checked: chip.checked

        Behavior on radius {
            enabled: permTab.appTheme.animate
            SpringAnimation {
                spring: permTab.appTheme.springFast
                damping: permTab.appTheme.springFastDamping
            }
        }

        Behavior on color {
            enabled: permTab.appTheme.animate
            ColorAnimation {
                duration: permTab.appTheme.durationFast
            }
        }

        RowLayout {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6

            LoafIcon {
                name: chip.checked ? "check" : chip.icon
                size: 16
                color: chip.checked ? permTab.appTheme.primaryFg : permTab.appTheme.textMain
            }

            Text {
                text: chip.label
                color: chip.checked ? permTab.appTheme.primaryFg : permTab.appTheme.textMain
                font.pixelSize: permTab.appTheme.fs(12)
                font.bold: chip.checked
            }
        }

        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: chip.toggled()
        }
    }

    LoafListGroup {
        PropertiesInfoRow {
            appTheme: permTab.appTheme
            label: qsTr("Owner")
            value: permTab.info.owner || ""
        }

        PropertiesInfoRow {
            appTheme: permTab.appTheme
            label: qsTr("Group")
            value: permTab.info.group || ""
        }
    }

    Rectangle {
        visible: permTab.info.is_owner !== true
        Layout.fillWidth: true
        implicitHeight: lockNote.implicitHeight + 20
        radius: permTab.appTheme.radiusM
        color: permTab.appTheme.dangerContainer

        Text {
            id: lockNote
            anchors.fill: parent
            anchors.margins: 10
            text: qsTr("Only the owner can change these permissions.")
            color: permTab.appTheme.danger
            font.pixelSize: permTab.appTheme.fs(12)
            wrapMode: Text.Wrap
        }
    }

    Text {
        text: qsTr("Who can do what")
        color: permTab.appTheme.primary
        font.pixelSize: permTab.appTheme.fs(12)
        font.bold: true
        Layout.leftMargin: 4
        Layout.topMargin: 6
    }

    LoafListGroup {
        enabled: permTab.info.is_owner === true

        Repeater {
            model: [
                {
                    label: qsTr("Owner"),
                    shift: 6,
                    icon: "user"
                },
                {
                    label: qsTr("Group"),
                    shift: 3,
                    icon: "users"
                },
                {
                    label: qsTr("Others"),
                    shift: 0,
                    icon: "globe"
                }
            ]

            delegate: Item {
                id: permRow
                required property var modelData

                Layout.fillWidth: true
                implicitHeight: 56

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12

                    Item {
                        Layout.preferredWidth: 32
                        Layout.preferredHeight: 32

                        MaterialShape {
                            anchors.fill: parent
                            shape: MaterialShape.Cookie9Sided
                            color: permTab.appTheme.secondaryContainer
                        }

                        LoafIcon {
                            anchors.centerIn: parent
                            name: permRow.modelData.icon
                            size: 16
                            color: permTab.appTheme.secondaryContainerFg
                        }
                    }

                    Text {
                        text: permRow.modelData.label
                        color: permTab.appTheme.textMain
                        font.pixelSize: permTab.appTheme.fs(13)
                        Layout.fillWidth: true
                    }

                    Repeater {
                        model: [
                            {
                                bit: 4,
                                label: qsTr("Read"),
                                icon: "eye"
                            },
                            {
                                bit: 2,
                                label: qsTr("Write"),
                                icon: "pencil-simple"
                            },
                            {
                                bit: 1,
                                label: permTab.info.is_dir ? qsTr("Open") : qsTr("Run"),
                                icon: permTab.info.is_dir ? "folder-open" : "play"
                            }
                        ]

                        delegate: PermChip {
                            id: permBitChip
                            required property var modelData
                            readonly property int mask: permBitChip.modelData.bit << permRow.modelData.shift

                            label: permBitChip.modelData.label
                            icon: permBitChip.modelData.icon
                            checked: (permTab.mode & permBitChip.mask) !== 0
                            onToggled: permTab.bitToggled(permBitChip.mask)
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 4
        spacing: 10

        Rectangle {
            implicitHeight: 28
            implicitWidth: modeText.implicitWidth + 20
            radius: 14
            color: permTab.appTheme.surfaceContainerHighest

            Text {
                id: modeText
                anchors.centerIn: parent
                text: permTab.octalModeText
                color: permTab.appTheme.textMain
                font.pixelSize: permTab.appTheme.fs(12)
                font.family: permTab.appTheme.monoFont
            }
        }

        LoafCheckBox {
            visible: permTab.info.is_dir === true
            enabled: permTab.info.is_owner === true
            text: qsTr("Apply to everything inside")
            checked: permTab.recursive
            onToggled: permTab.recursiveToggled(checked)
        }

        Item {
            Layout.fillWidth: true
        }

        LoafButton {
            text: qsTr("Apply")
            icon: "check"
            variant: "filled"
            enabled: permTab.permissionsDirty
            onClicked: permTab.applyRequested()
        }

        Connections {
            target: permTab.appCore
            function onPermissions_changed(path, err) {
                if (!permTab.dialogOpened || permTab.paths.length === 0 || path !== permTab.paths[0])
                    return;
                if (err.length > 0) {
                    permTab.toastRequested("error", err);
                } else {
                    permTab.toastRequested("info", qsTr("Permissions updated"));
                    permTab.infoReloadRequested();
                }
            }
        }
    }
}
