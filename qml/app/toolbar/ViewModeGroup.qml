import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// M3E segmented pair: view mode toggle + View options menu anchor.
Rectangle {
    id: viewBtnGroup

    required property Theme appTheme
    required property string viewMode
    required property bool viewMenuOpen
    required property real hostWidth

    readonly property alias viewAnchorItem: viewTextView

    signal toggleViewModeRequested
    signal toggleViewMenuRequested
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)

    Layout.preferredHeight: 42
    Layout.preferredWidth: 42 + 1 + viewTextRow.implicitWidth + 20
    Layout.minimumWidth: 42 + 1 + viewTextRow.implicitWidth + 20
    radius: viewBtnGroup.appTheme.pillRadius(width, height)
    color: viewBtnGroup.appTheme.backdropSurface(viewBtnGroup.appTheme.surfaceContainer)
    border.width: viewIconBtn.activeFocus || viewTextView.activeFocus ? 2 : 1
    border.color: viewIconBtn.activeFocus || viewTextView.activeFocus ? viewBtnGroup.appTheme.primary : viewBtnGroup.appTheme.outlineAlpha(viewBtnGroup.appTheme.outlineVariant)
    clip: true

    RowLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        Rectangle {
            id: viewIconBtn
            Layout.fillHeight: true
            Layout.preferredWidth: 42
            Layout.minimumWidth: 42
            color: "transparent"
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Toggle view mode")
            Accessible.onPressAction: viewBtnGroup.toggleViewModeRequested()
            Keys.onReturnPressed: viewBtnGroup.toggleViewModeRequested()
            Keys.onEnterPressed: viewBtnGroup.toggleViewModeRequested()
            Keys.onSpacePressed: function (event) {
                viewBtnGroup.toggleViewModeRequested();
                event.accepted = true;
            }

            Rectangle {
                x: 0
                y: 0
                width: viewIconBtn.height
                height: viewIconBtn.height
                radius: viewBtnGroup.appTheme.pillRadius(width, height)
                color: viewIconArea.containsMouse || viewIconArea.pressed ? viewBtnGroup.appTheme.secondaryContainer : "transparent"
            }
            Rectangle {
                x: viewIconBtn.height / 2
                y: 0
                width: viewIconBtn.width - viewIconBtn.height / 2
                height: viewIconBtn.height
                radius: viewBtnGroup.appTheme.radiusS
                color: viewIconArea.containsMouse || viewIconArea.pressed ? viewBtnGroup.appTheme.secondaryContainer : "transparent"
            }

            Loaf.Icon {
                anchors.centerIn: parent
                name: viewBtnGroup.viewMode === "list" ? "list" : "squares-four"
                size: 16
                color: viewIconArea.containsMouse || viewIconArea.pressed ? viewBtnGroup.appTheme.secondaryContainerFg : viewBtnGroup.appTheme.primary
            }

            MouseArea {
                id: viewIconArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onEntered: viewBtnGroup.tooltipShowRequested(viewIconBtn, viewIconBtn.Accessible.name)
                onExited: viewBtnGroup.tooltipHideRequested(viewIconBtn)
                onClicked: viewBtnGroup.toggleViewModeRequested()
            }
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: viewBtnGroup.appTheme.outlineAlpha(viewBtnGroup.appTheme.outlineVariant)
        }

        Rectangle {
            id: viewTextView
            Layout.fillHeight: true
            Layout.preferredWidth: viewTextRow.implicitWidth + 20
            Layout.minimumWidth: viewTextRow.implicitWidth + 20
            color: "transparent"
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("View options")
            Accessible.onPressAction: viewBtnGroup.toggleViewMenuRequested()
            Keys.onReturnPressed: viewBtnGroup.toggleViewMenuRequested()
            Keys.onEnterPressed: viewBtnGroup.toggleViewMenuRequested()
            Keys.onSpacePressed: function (event) {
                viewBtnGroup.toggleViewMenuRequested();
                event.accepted = true;
            }

            Rectangle {
                x: viewTextView.width - viewTextView.height
                y: 0
                width: viewTextView.height
                height: viewTextView.height
                radius: viewBtnGroup.appTheme.pillRadius(width, height)
                color: viewTextArea.containsMouse || viewTextArea.pressed || viewBtnGroup.viewMenuOpen ? viewBtnGroup.appTheme.secondaryContainer : "transparent"
            }
            Rectangle {
                x: 0
                y: 0
                width: viewTextView.width - viewTextView.height / 2
                height: viewTextView.height
                radius: viewBtnGroup.appTheme.radiusS
                color: viewTextArea.containsMouse || viewTextArea.pressed || viewBtnGroup.viewMenuOpen ? viewBtnGroup.appTheme.secondaryContainer : "transparent"
            }

            RowLayout {
                id: viewTextRow
                anchors.centerIn: parent
                spacing: 6
                Text {
                    visible: viewBtnGroup.hostWidth >= 900
                    text: qsTr("View")
                    font.pixelSize: viewBtnGroup.appTheme.fs(12)
                    font.bold: true
                    color: viewTextArea.containsMouse || viewTextArea.pressed || viewBtnGroup.viewMenuOpen ? viewBtnGroup.appTheme.secondaryContainerFg : viewBtnGroup.appTheme.textMain
                }
                Loaf.Icon {
                    name: "caret-down"
                    size: 11
                    color: viewTextArea.containsMouse || viewTextArea.pressed || viewBtnGroup.viewMenuOpen ? viewBtnGroup.appTheme.secondaryContainerFg : viewBtnGroup.appTheme.outline
                    rotation: viewBtnGroup.viewMenuOpen ? 180 : 0
                    Behavior on rotation {
                        enabled: viewBtnGroup.appTheme.animate
                        NumberAnimation {
                            duration: 160
                        }
                    }
                }
            }

            MouseArea {
                id: viewTextArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onEntered: viewBtnGroup.tooltipShowRequested(viewTextView, viewTextView.Accessible.name)
                onExited: viewBtnGroup.tooltipHideRequested(viewTextView)
                onClicked: viewBtnGroup.toggleViewMenuRequested()
            }
        }
    }
}
