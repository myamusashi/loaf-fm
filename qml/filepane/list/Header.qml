pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Sortable, resizable tabular header bar for FileListView.
Rectangle {
    id: listHeader

    required property Theme appTheme
    required property LoafEngine engineModel
    required property ListColumnsController columnsController
    required property real paneWidth

    signal sortRequested(string columnKey, bool defaultAsc)
    signal columnMenuRequested(real sceneX, real sceneY)

    height: 32
    radius: listHeader.appTheme.radiusM
    color: listHeader.appTheme.backdropSurface(listHeader.appTheme.surfaceContainer)
    border.width: 1
    border.color: listHeader.appTheme.outlineAlpha(listHeader.appTheme.outlineVariant)
    z: 2

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 12

        Repeater {
            model: listHeader.columnsController.activeHeaderColumns
            delegate: Item {
                id: headerCell
                required property var modelData

                visible: modelData.fill || listHeader.paneWidth >= 520
                Layout.fillWidth: modelData.fill
                Layout.preferredWidth: modelData.fill ? 100 : listHeader.columnsController.colWidth(modelData.key)
                Layout.minimumWidth: modelData.fill ? 100 : 56
                Layout.fillHeight: true

                // Left-edge drag handle on every resizable column (dragging left widens this column and shrinks Name).
                Item {
                    visible: !headerCell.modelData.fill
                    width: 10
                    anchors.left: parent.left
                    anchors.leftMargin: -11
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    z: 4

                    Rectangle {
                        anchors.centerIn: parent
                        width: resizeMouse.containsMouse || resizeMouse.pressed ? 2 : 1
                        height: resizeMouse.containsMouse || resizeMouse.pressed ? 18 : 12
                        radius: 1
                        color: resizeMouse.containsMouse || resizeMouse.pressed ? listHeader.appTheme.primary : listHeader.appTheme.outlineAlpha(listHeader.appTheme.outlineVariant)

                        Behavior on color {
                            enabled: listHeader.appTheme.animate
                            ColorAnimation {
                                duration: 100
                            }
                        }
                    }

                    MouseArea {
                        id: resizeMouse
                        property real startGlobalX: 0
                        property real startWidth: 0

                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.SplitHCursor
                        preventStealing: true
                        onPressed: function (mouse) {
                            startGlobalX = mapToGlobal(mouse.x, 0).x;
                            startWidth = listHeader.columnsController.colWidth(headerCell.modelData.key);
                        }
                        onPositionChanged: function (mouse) {
                            if (!pressed)
                                return;
                            var delta = startGlobalX - mapToGlobal(mouse.x, 0).x;
                            listHeader.columnsController.setColWidth(headerCell.modelData.key, startWidth + delta, false);
                        }
                        onReleased: listHeader.columnsController.setColWidth(headerCell.modelData.key, listHeader.columnsController.colWidth(headerCell.modelData.key), true)
                        onDoubleClicked: listHeader.columnsController.resetColWidth(headerCell.modelData.key)
                    }
                }

                RowLayout {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 6

                    Text {
                        text: headerCell.modelData.label
                        color: listHeader.engineModel.sort_by === headerCell.modelData.key ? listHeader.appTheme.primary : listHeader.appTheme.textMuted
                        font.pixelSize: listHeader.appTheme.fs(11)
                        font.bold: true
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Loaf.Icon {
                        visible: listHeader.engineModel.sort_by === headerCell.modelData.key
                        name: listHeader.engineModel.sort_ascending ? "sort-ascending" : "sort-descending"
                        size: 13
                        color: listHeader.appTheme.primary
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    Accessible.role: Accessible.ColumnHeader
                    Accessible.name: headerCell.modelData.label
                    onClicked: function (mouse) {
                        if (mouse.button === Qt.RightButton) {
                            var p = mapToItem(null, mouse.x, mouse.y);
                            listHeader.columnMenuRequested(p.x, p.y);
                            return;
                        }
                        listHeader.sortRequested(headerCell.modelData.key, headerCell.modelData.defaultAsc);
                    }
                }
            }
        }
    }
}
