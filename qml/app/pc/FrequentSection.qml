pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Item {
    id: root

    required property Theme appTheme
    required property var frequentDirs
    required property string viewMode
    required property int gridColumns

    signal directoryActivated(string path)

    implicitHeight: root.viewMode === "grid" ? freqGrid.implicitHeight : 48

    component FrequentChip: Rectangle {
        id: chip

        required property var entry
        property bool elideLabel: false
        readonly property real contentWidth: chipRow.implicitWidth + 24

        radius: root.appTheme.pillRadius(width, height)
        color: root.appTheme.surfaceContainer
        opacity: chipMouse.containsMouse ? 1.0 : 0.85
        scale: chipMouse.pressed ? 0.95 : 1.0

        Behavior on scale {
            enabled: root.appTheme.animate
            SpringAnimation {
                spring: root.appTheme.springFast
                damping: root.appTheme.springFastDamping
            }
        }

        RowLayout {
            id: chipRow
            anchors.centerIn: parent
            spacing: 8
            Loaf.Icon {
                name: chip.entry.icon || "folder"
                size: 16
                color: root.appTheme.primary
            }
            Text {
                text: root.appTheme.resolveRustMessage(chip.entry.name)
                color: root.appTheme.textMain
                font.pixelSize: root.appTheme.fs(12)
                font.bold: true
                elide: chip.elideLabel ? Text.ElideRight : Text.ElideNone
            }
        }

        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.directoryActivated(chip.entry.path)
        }
    }

    ListView {
        visible: root.viewMode !== "grid"
        anchors.fill: parent
        orientation: ListView.Horizontal
        spacing: 10
        clip: true
        model: root.frequentDirs

        delegate: FrequentChip {
            required property var modelData
            entry: modelData
            width: contentWidth
            height: 46
            elideLabel: false
        }
    }

    GridLayout {
        id: freqGrid
        visible: root.viewMode === "grid"
        anchors.fill: parent
        columns: root.gridColumns
        columnSpacing: 10
        rowSpacing: 10

        Repeater {
            model: root.frequentDirs

            delegate: FrequentChip {
                required property var modelData
                entry: modelData
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                elideLabel: true
            }
        }
    }
}
