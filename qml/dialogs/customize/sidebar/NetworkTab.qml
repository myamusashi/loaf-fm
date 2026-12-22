pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: networkTab

    required property Theme appTheme
    required property LoafCore coreBackend
    required property real hostHeight
    required property var places

    signal removeNetworkDriveRequested(string profileId, string name)
    signal addNetworkShareRequested
    signal doneRequested

    spacing: 8

    Text {
        visible: networkList.count === 0
        Layout.fillWidth: true
        Layout.topMargin: 8
        Layout.bottomMargin: 8
        text: qsTr("No network locations are currently available.")
        color: networkTab.appTheme.textMuted
        font.pixelSize: networkTab.appTheme.fs(12)
        wrapMode: Text.Wrap
    }

    ListView {
        id: networkList
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(320, networkTab.hostHeight * 0.42, contentHeight)
        clip: true
        model: {
            var np = [];
            for (var i = 0; i < networkTab.places.length; ++i) {
                var p = networkTab.places[i];
                if (p.kind === "network" || p.kind === "smb" || p.kind === "smb-discovery")
                    np.push(p);
            }
            return np;
        }
        ScrollBar.vertical: ScrollBar {}
        spacing: 4

        delegate: Rectangle {
            id: netRow
            required property var modelData
            required property int index
            readonly property string netId: (modelData && (modelData.id || modelData.path || modelData.name)) || ""
            readonly property bool isHidden: networkTab.appTheme.isDriveHiddenInSidebar(netId)

            width: ListView.view.width
            height: 40
            radius: networkTab.appTheme.radiusM
            color: netRowHover.containsMouse ? networkTab.appTheme.hoverOverlay : "transparent"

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
                    name: netRow.modelData.icon || "network"
                    size: 16
                    color: netRow.isHidden ? networkTab.appTheme.outline : networkTab.appTheme.primary
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1

                    Text {
                        text: networkTab.appTheme.resolveRustMessage(netRow.modelData.name || netRow.modelData.label || netRow.modelData.server || "")
                        color: netRow.isHidden ? networkTab.appTheme.textMuted : networkTab.appTheme.textMain
                        font.pixelSize: networkTab.appTheme.fs(13)
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                        opacity: netRow.isHidden ? 0.6 : 1.0
                    }

                    Text {
                        text: netRow.modelData.path || netRow.modelData.server || qsTr("Network share")
                        color: networkTab.appTheme.textMuted
                        font.pixelSize: networkTab.appTheme.fs(11)
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Loaf.Button {
                    icon: netRow.isHidden ? "eye-slash" : "eye"
                    variant: "text"
                    Accessible.name: netRow.isHidden ? qsTr("Show in sidebar") : qsTr("Hide from sidebar")
                    tooltipText: Accessible.name
                    onClicked: networkTab.appTheme.setDriveHiddenInSidebar(netRow.netId, !netRow.isHidden)
                }

                Loaf.Button {
                    icon: "trash"
                    variant: "text"
                    enabled: !!netRow.modelData.profile_id || netRow.modelData.kind === "smb-discovery" || (netRow.modelData.kind === "network" && !!netRow.modelData.path)
                    Accessible.name: qsTr("Remove network share")
                    tooltipText: enabled ? Accessible.name : ""
                    onClicked: {
                        if (netRow.modelData.profile_id)
                            networkTab.removeNetworkDriveRequested(netRow.modelData.profile_id, netRow.modelData.name);
                        else if (netRow.modelData.kind === "smb-discovery")
                            networkTab.coreBackend.ignore_smb_server(netRow.modelData.server);
                        else if (netRow.modelData.kind === "network" && netRow.modelData.path)
                            networkTab.coreBackend.remove_bookmark(netRow.modelData.path);
                    }
                }
            }

            MouseArea {
                id: netRowHover
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.NoButton
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: networkTab.appTheme.separator
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Loaf.Button {
            text: qsTr("Add Network Share…")
            icon: "plus"
            variant: "tonal"
            onClicked: networkTab.addNetworkShareRequested()
        }

        Item {
            Layout.fillWidth: true
        }

        Loaf.Button {
            text: qsTr("Done")
            variant: "filled"
            onClicked: networkTab.doneRequested()
        }
    }
}
