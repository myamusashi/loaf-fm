pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: placesTab

    required property Theme appTheme
    required property LoafCore coreBackend
    required property real hostHeight
    required property var places

    signal addPlaceRequested
    signal doneRequested

    spacing: 8

    ListView {
        id: placesList
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(380, placesTab.hostHeight * 0.42, contentHeight)
        clip: true
        model: placesTab.places
        ScrollBar.vertical: ScrollBar {}
        spacing: 4

        delegate: Rectangle {
            id: placeRow
            required property var modelData
            required property int index
            width: ListView.view.width
            height: 40
            radius: placesTab.appTheme.radiusM
            color: dragHandleArea.containsMouse ? placesTab.appTheme.hoverOverlay : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 10
                Item {
                    width: 20
                    height: 32
                    Loaf.Icon {
                        anchors.centerIn: parent
                        name: "dots-six-vertical"
                        size: 16
                        color: dragHandleArea.containsMouse ? placesTab.appTheme.primary : placesTab.appTheme.outline
                    }
                    MouseArea {
                        id: dragHandleArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.SizeVerCursor
                        property int startY: 0
                        property int startIdx: -1
                        onPressed: function (mouse) {
                            startY = mouse.y;
                            startIdx = placeRow.index;
                        }
                        onPositionChanged: function (mouse) {
                            if (pressed) {
                                var pt = mapToItem(placesList.contentItem, mouse.x, mouse.y);
                                var targetIdx = Math.max(0, Math.min(placesTab.places.length - 1, Math.floor(pt.y / 44)));
                                if (targetIdx !== placeRow.index)
                                    placesTab.coreBackend.move_place(placeRow.modelData.id, targetIdx);
                            }
                        }
                    }
                }

                Loaf.Icon {
                    name: placeRow.modelData.icon || "folder"
                    size: 16
                    color: placeRow.modelData.hidden ? placesTab.appTheme.outline : placesTab.appTheme.primary
                }

                Text {
                    text: placesTab.appTheme.resolveRustMessage(placeRow.modelData.name || "")
                    color: placeRow.modelData.hidden ? placesTab.appTheme.textMuted : placesTab.appTheme.textMain
                    font.pixelSize: placesTab.appTheme.fs(13)
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    opacity: placeRow.modelData.hidden ? 0.55 : 1.0
                }
                Loaf.Button {
                    icon: placeRow.modelData.hidden ? "eye-slash" : "eye"
                    variant: "text"
                    Accessible.name: placeRow.modelData.hidden ? qsTr("Show in sidebar") : qsTr("Hide from sidebar")
                    tooltipText: Accessible.name
                    onClicked: placesTab.coreBackend.set_place_hidden(placeRow.modelData.id, !placeRow.modelData.hidden)
                }
                Loaf.Button {
                    icon: "trash"
                    variant: "text"
                    enabled: placeRow.modelData.kind === "bookmark" || (placeRow.modelData.id && placeRow.modelData.id.indexOf("bookmark:") === 0)
                    Accessible.name: qsTr("Remove bookmark")
                    tooltipText: Accessible.name
                    onClicked: {
                        if (placeRow.modelData.path)
                            placesTab.coreBackend.remove_bookmark(placeRow.modelData.path);
                        else
                            placesTab.coreBackend.set_place_hidden(placeRow.modelData.id, true);
                    }
                }
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: placesTab.appTheme.separator
    }

    Loaf.Switch {
        label: qsTr("Hide Trash when empty (shows when dragging)")
        checked: placesTab.appTheme.hideTrashWhenEmpty
        onToggled: function (c) {
            placesTab.appTheme.hideTrashWhenEmpty = c;
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8
        Loaf.Button {
            text: qsTr("Add Place…")
            icon: "plus"
            variant: "tonal"
            onClicked: placesTab.addPlaceRequested()
        }
        Loaf.Button {
            text: qsTr("Reset")
            variant: "text"
            onClicked: placesTab.coreBackend.reset_places()
        }
        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            text: qsTr("Done")
            variant: "filled"
            onClicked: placesTab.doneRequested()
        }
    }
}
