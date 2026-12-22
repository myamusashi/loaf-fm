pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme

// Pane hero header showing folder/search title, selection badge, MTP storage hint, and item count badge.
GridLayout {
    id: header

    required property Theme appTheme
    required property LoafEngine engineModel
    required property bool compactHeader
    required property real badgeWidthLimit
    required property int selectedCount

    columns: header.compactHeader ? 1 : 5
    columnSpacing: 10
    rowSpacing: 6

    Text {
        id: heroTitle
        text: header.engineModel.is_searching_everywhere ? (header.engineModel.searching ? qsTr("Searching…") : qsTr("Search results")) : header.engineModel.current_dir_name
        color: header.appTheme.textMain
        font.pixelSize: header.appTheme.fs(24)
        font.bold: true
        font.letterSpacing: -0.5
        elide: Text.ElideRight
        Layout.fillWidth: true
        Layout.minimumWidth: 60
        Accessible.role: Accessible.Heading
    }

    Rectangle {
        id: selBadge
        visible: header.selectedCount > 0
        Layout.preferredHeight: 28
        Layout.preferredWidth: Math.min(selLabel.implicitWidth + 20, header.badgeWidthLimit)
        Layout.maximumWidth: header.badgeWidthLimit
        radius: header.appTheme.pillRadius(width, height)
        color: header.appTheme.primaryContainer
        ToolTip.visible: selHover.hovered && selLabel.truncated
        ToolTip.text: selLabel.text

        HoverHandler {
            id: selHover
        }

        Text {
            id: selLabel
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: LoafFormat.formatCountWithSize(qsTr("%n selected", "", header.selectedCount), header.engineModel.selection_size_text, header.engineModel.selection_size_state)
            Accessible.name: text
            color: header.appTheme.primaryContainerFg
            font.pixelSize: header.appTheme.fs(11)
            font.bold: true
        }
    }

    Text {
        visible: header.engineModel.location_kind === "mtp" && header.engineModel.read_only
        text: qsTr("Choose storage")
        color: header.appTheme.textMuted
        font.pixelSize: header.appTheme.fs(11)
    }

    Rectangle {
        id: countBadge
        Layout.preferredHeight: 28
        Layout.preferredWidth: Math.min(countLabel.implicitWidth + 18, header.badgeWidthLimit)
        Layout.maximumWidth: header.badgeWidthLimit
        radius: header.appTheme.pillRadius(width, height)
        color: header.appTheme.surfaceContainerHigh
        ToolTip.visible: countHover.hovered && (header.engineModel.directory_size_state === "used" || countLabel.truncated)
        ToolTip.text: header.engineModel.directory_size_state === "used" ? qsTr("Filesystem used space includes system and reserved content and does not follow filters.") : countLabel.text

        HoverHandler {
            id: countHover
        }

        Text {
            id: countLabel
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 9
            anchors.rightMargin: 9
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: LoafFormat.formatCountWithSize(header.engineModel.is_searching_everywhere ? qsTr("%n result(s)", "", header.engineModel.item_count) : qsTr("%n item(s)", "", header.engineModel.item_count), header.engineModel.directory_size_text, header.engineModel.directory_size_state)
            Accessible.name: text
            color: header.appTheme.textMuted
            font.pixelSize: header.appTheme.fs(11)
            font.bold: true
        }
    }
}
