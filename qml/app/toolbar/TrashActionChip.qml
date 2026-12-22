import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Two-step Empty Trash toolbar pill shown while viewing a non-empty Trash folder.
Rectangle {
    id: trashChip

    required property Theme appTheme
    required property real hostWidth
    required property bool emptyTrashArmed

    signal emptyTrashRequested

    Layout.preferredHeight: 42
    Layout.preferredWidth: emptyTrashRow.implicitWidth + 24
    Layout.minimumWidth: Layout.preferredWidth
    radius: trashChip.appTheme.pillRadius(width, height)
    color: emptyTrashMouse.containsMouse ? trashChip.appTheme.hoverOverlay : trashChip.appTheme.backdropSurface(trashChip.appTheme.surfaceContainer)
    border.width: 1
    border.color: emptyTrashMouse.containsMouse || trashChip.emptyTrashArmed ? trashChip.appTheme.danger : trashChip.appTheme.outlineAlpha(trashChip.appTheme.outlineVariant)
    clip: true

    Behavior on color {
        enabled: trashChip.appTheme.animate
        ColorAnimation {
            duration: trashChip.appTheme.durationFast
        }
    }

    Behavior on border.color {
        enabled: trashChip.appTheme.animate
        ColorAnimation {
            duration: trashChip.appTheme.durationFast
        }
    }

    RowLayout {
        id: emptyTrashRow
        anchors.centerIn: parent
        spacing: 8

        Loaf.Icon {
            name: "broom"
            size: 16
            color: emptyTrashMouse.containsMouse || trashChip.emptyTrashArmed ? trashChip.appTheme.danger : trashChip.appTheme.textMuted
            Behavior on color {
                enabled: trashChip.appTheme.animate
                ColorAnimation {
                    duration: trashChip.appTheme.durationFast
                }
            }
        }

        Text {
            visible: trashChip.hostWidth >= 900
            text: trashChip.emptyTrashArmed ? qsTr("Click again to confirm") : qsTr("Empty Trash")
            color: emptyTrashMouse.containsMouse || trashChip.emptyTrashArmed ? trashChip.appTheme.danger : trashChip.appTheme.textMain
            font.pixelSize: trashChip.appTheme.fs(13)
            font.bold: true
            Behavior on color {
                enabled: trashChip.appTheme.animate
                ColorAnimation {
                    duration: trashChip.appTheme.durationFast
                }
            }
        }
    }

    MouseArea {
        id: emptyTrashMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: trashChip.emptyTrashRequested()
    }
}
