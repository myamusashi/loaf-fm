pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: customTab

    required property Theme appTheme
    required property real hostHeight

    signal newCustomTabRequested
    signal addFolderToTabRequested(string tabId)
    signal renameCustomTabRequested(string tabId)
    signal doneRequested

    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Text {
            text: qsTr("Create your own sidebar tabs to group folders")
            color: customTab.appTheme.textMuted
            font.pixelSize: customTab.appTheme.fs(12)
            Layout.fillWidth: true
        }

        Loaf.Button {
            text: qsTr("New Tab…")
            icon: "plus"
            variant: "tonal"
            onClicked: customTab.newCustomTabRequested()
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: customTab.appTheme.separator
    }

    Item {
        visible: !customTab.appTheme.sidebarCustomTabs || customTab.appTheme.sidebarCustomTabs.length === 0
        Layout.fillWidth: true
        Layout.preferredHeight: 160

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 8

            Loaf.Icon {
                Layout.alignment: Qt.AlignHCenter
                name: "folder-plus"
                size: 34
                color: customTab.appTheme.outline
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("No custom tabs created yet")
                color: customTab.appTheme.textMuted
                font.pixelSize: customTab.appTheme.fs(13)
            }

            Loaf.Button {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Create New Tab…")
                icon: "plus"
                variant: "filled"
                onClicked: customTab.newCustomTabRequested()
            }
        }
    }

    ListView {
        visible: customTab.appTheme.sidebarCustomTabs && customTab.appTheme.sidebarCustomTabs.length > 0
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(320, customTab.hostHeight * 0.42, contentHeight)
        clip: true
        model: customTab.appTheme.sidebarCustomTabs
        ScrollBar.vertical: ScrollBar {}
        spacing: 8

        delegate: Rectangle {
            id: tabCard
            required property var modelData
            required property int index
            width: ListView.view.width
            height: tabCol.implicitHeight
            color: "transparent"

            ColumnLayout {
                id: tabCol
                anchors.fill: parent
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    spacing: 10

                    Loaf.Icon {
                        name: tabCard.modelData.icon || "tag"
                        size: 16
                        color: customTab.appTheme.primary
                    }

                    Text {
                        text: tabCard.modelData.name || ""
                        color: customTab.appTheme.textMain
                        font.pixelSize: customTab.appTheme.fs(13)
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Text {
                        text: qsTr("%1 items").arg(tabCard.modelData.items ? tabCard.modelData.items.length : 0)
                        color: customTab.appTheme.textMuted
                        font.pixelSize: customTab.appTheme.fs(11)
                    }

                    Loaf.Button {
                        icon: "plus"
                        variant: "text"
                        Accessible.name: qsTr("Add folder to tab")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Add Folder")
                        onClicked: customTab.addFolderToTabRequested(tabCard.modelData.id)
                    }

                    Loaf.Button {
                        icon: "pencil-simple"
                        variant: "text"
                        Accessible.name: qsTr("Rename tab")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Rename")
                        onClicked: customTab.renameCustomTabRequested(tabCard.modelData.id)
                    }

                    Loaf.Button {
                        icon: "trash"
                        variant: "danger"
                        Accessible.name: qsTr("Delete tab")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Delete")
                        onClicked: customTab.appTheme.removeCustomTab(tabCard.modelData.id)
                    }
                }

                Repeater {
                    model: tabCard.modelData.items || []

                    delegate: Rectangle {
                        id: folderRow
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 40
                        radius: customTab.appTheme.radiusM
                        color: itemHover.containsMouse ? customTab.appTheme.hoverOverlay : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 10

                            Loaf.Icon {
                                name: folderRow.modelData.icon || "folder"
                                size: 16
                                color: customTab.appTheme.secondaryContainerFg
                            }

                            Text {
                                text: folderRow.modelData.name || ""
                                color: customTab.appTheme.textMain
                                font.pixelSize: customTab.appTheme.fs(13)
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }

                            Text {
                                text: folderRow.modelData.path || ""
                                color: customTab.appTheme.textMuted
                                font.pixelSize: customTab.appTheme.fs(10)
                                font.family: "monospace"
                                elide: Text.ElideMiddle
                                Layout.maximumWidth: 140
                            }

                            Loaf.Button {
                                icon: "x"
                                variant: "text"
                                Accessible.name: qsTr("Remove folder")
                                onClicked: customTab.appTheme.removeCustomTabItem(tabCard.modelData.id, folderRow.modelData.id)
                            }
                        }

                        MouseArea {
                            id: itemHover
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: customTab.appTheme.separator
    }

    RowLayout {
        Layout.fillWidth: true
        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            text: qsTr("Done")
            variant: "filled"
            onClicked: customTab.doneRequested()
        }
    }
}
