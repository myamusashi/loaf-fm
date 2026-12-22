pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Empty, error, and loading spinner overlays for FilePane stage.
Item {
    id: emptyState

    required property Theme appTheme
    required property LoafEngine engineModel

    anchors.fill: parent
    z: 5

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 10
        visible: emptyState.engineModel.item_count === 0 && (!emptyState.engineModel.loading || emptyState.engineModel.error_text.length > 0)

        Loaf.Icon {
            Layout.alignment: Qt.AlignHCenter
            name: emptyState.engineModel.error_text.length > 0 ? "warning" : (emptyState.engineModel.location_kind === "trash" ? "trash" : (emptyState.engineModel.is_searching_everywhere ? "magnifying-glass" : "folder-open"))
            size: 44
            color: emptyState.appTheme.textMuted
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: emptyState.engineModel.error_text.length > 0 ? emptyState.appTheme.resolveRustMessage(emptyState.engineModel.error_text) : (emptyState.engineModel.filter_text.length > 0 ? qsTr("No matching files") : (emptyState.engineModel.is_searching_everywhere ? qsTr("No results") : (emptyState.engineModel.location_kind === "trash" ? qsTr("Trash is empty") : (emptyState.engineModel.location_kind === "recent" ? qsTr("No recent files") : (emptyState.engineModel.location_kind === "starred" ? qsTr("Nothing starred yet") : qsTr("This folder is empty"))))))
            color: emptyState.appTheme.textMuted
            font.pixelSize: emptyState.appTheme.fs(14)
            font.bold: true
        }
    }

    Loaf.Icon {
        id: spinner
        visible: emptyState.engineModel.loading && emptyState.engineModel.item_count === 0 && emptyState.engineModel.error_text.length === 0
        anchors.centerIn: parent
        name: "hourglass"
        size: 30
        color: emptyState.appTheme.textMuted
        // Must stop when hidden: a running animator redraws every frame.
        RotationAnimator on rotation {
            running: spinner.visible && emptyState.appTheme.animate
            from: 0
            to: 360
            duration: 1200
            loops: Animation.Infinite
        }
    }
}
