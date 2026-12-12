pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

RowLayout {
    id: crumbBar

    required property Theme appTheme
    required property var breadcrumbs

    signal backRequested
    signal focusRequested(int nodeId)

    Layout.fillWidth: true
    spacing: 4

    Loaf.Button {
        objectName: "diskUsageBackBtn"
        visible: crumbBar.breadcrumbs.length > 1
        icon: "arrow-left"
        text: qsTr("Back")
        variant: "outlined"
        onClicked: crumbBar.backRequested()
    }

    Flow {
        id: crumbFlow
        Layout.fillWidth: true
        spacing: 4
        clip: true

        Repeater {
            model: crumbBar.breadcrumbs

            delegate: Rectangle {
                id: crumbPill
                required property var modelData
                required property int index
                readonly property bool isCurrent: index === crumbBar.breadcrumbs.length - 1

                objectName: "diskUsageCrumb_" + index
                implicitWidth: Math.max(0, Math.min(crumbFlow.width, crumbLabel.implicitWidth + 14))
                implicitHeight: 24
                radius: 12
                clip: true
                color: crumbPill.isCurrent ? crumbBar.appTheme.primaryContainer : (crumbMouse.containsMouse ? crumbBar.appTheme.hoverOverlay : crumbBar.appTheme.surfaceContainerHighest)

                Text {
                    id: crumbLabel
                    anchors.centerIn: parent
                    width: Math.max(0, parent.width - 14)
                    horizontalAlignment: Text.AlignHCenter
                    text: crumbPill.modelData.name || "/"
                    color: crumbPill.isCurrent ? crumbBar.appTheme.primaryContainerFg : crumbBar.appTheme.textMain
                    font.pixelSize: crumbBar.appTheme.fs(11)
                    font.bold: crumbPill.isCurrent
                    elide: Text.ElideMiddle
                    maximumLineCount: 1
                }

                MouseArea {
                    id: crumbMouse
                    anchors.fill: parent
                    enabled: !crumbPill.isCurrent
                    hoverEnabled: true
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: crumbBar.focusRequested(crumbPill.modelData.node_id)
                }
            }
        }
    }
}
