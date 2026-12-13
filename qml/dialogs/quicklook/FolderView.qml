pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Lazy folder grid preview showing immediate directory entries inside QuickLook.
Item {
    id: root

    required property Theme appTheme
    required property var entries

    signal entryActivated(string path)

    onEntriesChanged: folderGrid.positionViewAtBeginning()

    GridView {
        id: folderGrid
        anchors.fill: parent
        anchors.margins: 4
        clip: true
        cellWidth: 112
        cellHeight: 112
        model: root.entries || []
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: Loaf.ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        delegate: Item {
            id: folderCard
            required property var modelData
            readonly property var entry: modelData

            width: folderGrid.cellWidth
            height: folderGrid.cellHeight

            scale: folderMouse.pressed ? 0.94 : (folderMouse.containsMouse ? 1.03 : 1.0)
            Behavior on scale {
                enabled: root.appTheme.animate
                SpringAnimation {
                    spring: root.appTheme.springFast
                    damping: root.appTheme.springFastDamping
                }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 4
                radius: root.appTheme.radiusM
                color: folderMouse.containsMouse ? root.appTheme.hoverOverlay : "transparent"
                visible: folderMouse.containsMouse
                Behavior on color {
                    enabled: root.appTheme.animate
                    ColorAnimation {
                        duration: root.appTheme.durationFast
                    }
                }
            }

            Column {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                Item {
                    width: parent.width
                    height: 56

                    Image {
                        id: entryThumb
                        anchors.centerIn: parent
                        width: 48
                        height: 48
                        visible: status === Image.Ready && implicitWidth > 1 && implicitHeight > 1 && !folderCard.entry.is_dir && !!(folderCard.entry.image_url || folderCard.entry.thumb_id)
                        source: {
                            if (folderCard.entry.is_dir)
                                return "";
                            if (folderCard.entry.image_url)
                                return folderCard.entry.image_url;
                            if (folderCard.entry.thumb_id)
                                return "image://thumb/" + folderCard.entry.thumb_id;
                            return "";
                        }
                        sourceSize.width: 96
                        sourceSize.height: 96
                        fillMode: Image.PreserveAspectCrop
                        smooth: true
                        asynchronous: true
                        cache: false
                    }

                    Loaf.Icon {
                        anchors.centerIn: parent
                        visible: !entryThumb.visible
                        name: folderCard.entry.icon || (folderCard.entry.is_dir ? "folder" : "file")
                        size: 40
                        color: folderCard.entry.is_dir ? root.appTheme.primary : root.appTheme.textMain
                    }
                }

                Text {
                    id: folderEntryLabel
                    width: parent.width
                    text: LoafFormat.elideFileName(folderCard.entry.name || "", folderEntryLabel.font, folderEntryLabel.width, 2, folderCard.entry.is_dir === true)
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(11)
                    font.family: root.appTheme.fontFamily
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    maximumLineCount: 2
                    wrapMode: Text.WrapAnywhere
                }
            }

            MouseArea {
                id: folderMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.entryActivated(String(folderCard.entry.path || ""))
            }
        }
    }
}
