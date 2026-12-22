pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: drivesTab

    required property Theme appTheme
    required property real hostHeight
    required property var allDrives

    signal doneRequested

    spacing: 8

    Loaf.Switch {
        Layout.fillWidth: true
        label: qsTr("Show internal drives in sidebar")
        checked: drivesTab.appTheme.sidebarShowInternalDrives
        onToggled: function (c) {
            drivesTab.appTheme.sidebarShowInternalDrives = c;
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: drivesTab.appTheme.separator
    }

    Text {
        visible: drivesTab.allDrives.length === 0
        Layout.fillWidth: true
        Layout.topMargin: 8
        Layout.bottomMargin: 8
        text: qsTr("No drives are currently available.")
        color: drivesTab.appTheme.textMuted
        font.pixelSize: drivesTab.appTheme.fs(12)
        wrapMode: Text.Wrap
    }

    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(320, drivesTab.hostHeight * 0.42, contentHeight)
        clip: true
        model: drivesTab.allDrives
        ScrollBar.vertical: ScrollBar {}
        spacing: 4

        delegate: Rectangle {
            id: driveRow
            required property var modelData
            required property int index
            readonly property string driveId: (modelData && (modelData.device || modelData.name)) || ""
            readonly property bool isInternal: modelData && !modelData.is_external && modelData.provider !== "mtp"
            readonly property bool isIndividuallyHidden: drivesTab.appTheme.isDriveHiddenInSidebar(driveId)
            readonly property bool isEffectivelyHidden: isIndividuallyHidden || (!drivesTab.appTheme.sidebarShowInternalDrives && isInternal)

            width: ListView.view.width
            height: 40
            radius: drivesTab.appTheme.radiusM
            color: driveRowHover.containsMouse ? drivesTab.appTheme.hoverOverlay : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 10

                Item {
                    width: 20
                    height: 32
                }

                Loaf.Icon {
                    name: driveRow.modelData.icon || (driveRow.modelData.provider === "mtp" ? "device-mobile" : (driveRow.modelData.is_external ? "usb" : "hard-drive"))
                    size: 16
                    color: driveRow.isEffectivelyHidden ? drivesTab.appTheme.outline : drivesTab.appTheme.primary
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: drivesTab.appTheme.resolveRustMessage((driveRow.modelData.name && String(driveRow.modelData.name).length > 0 ? driveRow.modelData.name : driveRow.modelData.device) || "")
                        color: driveRow.isEffectivelyHidden ? drivesTab.appTheme.textMuted : drivesTab.appTheme.textMain
                        font.pixelSize: drivesTab.appTheme.fs(13)
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                        opacity: driveRow.isEffectivelyHidden ? 0.6 : 1.0
                    }

                    Text {
                        text: (driveRow.isInternal ? qsTr("Internal") : qsTr("External")) + (driveRow.modelData.device ? " • " + driveRow.modelData.device : "") + (driveRow.modelData.mount_point ? " • " + driveRow.modelData.mount_point : "") + (!drivesTab.appTheme.sidebarShowInternalDrives && driveRow.isInternal ? " (" + qsTr("hidden by setting") + ")" : "")
                        color: drivesTab.appTheme.textMuted
                        font.pixelSize: drivesTab.appTheme.fs(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Loaf.Button {
                    icon: driveRow.isEffectivelyHidden ? "eye-slash" : "eye"
                    variant: "text"
                    Accessible.name: driveRow.isEffectivelyHidden ? qsTr("Show in sidebar") : qsTr("Hide from sidebar")
                    tooltipText: Accessible.name
                    onClicked: {
                        if (driveRow.isInternal && !drivesTab.appTheme.sidebarShowInternalDrives) {
                            drivesTab.appTheme.sidebarShowInternalDrives = true;
                            if (driveRow.isIndividuallyHidden)
                                drivesTab.appTheme.setDriveHiddenInSidebar(driveRow.driveId, false);
                        } else {
                            drivesTab.appTheme.setDriveHiddenInSidebar(driveRow.driveId, !driveRow.isIndividuallyHidden);
                        }
                    }
                }
            }

            MouseArea {
                id: driveRowHover
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.NoButton
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: drivesTab.appTheme.separator
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Loaf.Button {
            text: qsTr("Unhide All Drives")
            icon: "arrow-counter-clockwise"
            variant: "tonal"
            enabled: Object.keys(drivesTab.appTheme.sidebarHiddenDrives).length > 0 || !drivesTab.appTheme.sidebarShowInternalDrives
            onClicked: {
                drivesTab.appTheme.sidebarHiddenDrives = {};
                drivesTab.appTheme.sidebarShowInternalDrives = true;
            }
        }

        Item {
            Layout.fillWidth: true
        }

        Loaf.Button {
            text: qsTr("Done")
            variant: "filled"
            onClicked: drivesTab.doneRequested()
        }
    }
}
