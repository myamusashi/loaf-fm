pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

FocusScope {
    id: entryListRoot

    required property Theme appTheme
    required property var entries

    signal backRequested
    signal focusRequested(int nodeId)

    function resetSelection() {
        entriesList.currentIndex = (entryListRoot.entries && entryListRoot.entries.length > 0) ? 0 : -1;
    }

    Layout.fillWidth: true
    Layout.preferredHeight: Math.max(110, Math.min(240, entriesList.contentHeight + 4))

    ListView {
        id: entriesList
        objectName: "diskUsageList"
        anchors.fill: parent
        clip: true
        focus: true
        activeFocusOnTab: true
        keyNavigationEnabled: true
        model: entryListRoot.entries
        spacing: 2

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Folder contents by allocated size")

        ScrollBar.vertical: Loaf.ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        function activateCurrent() {
            if (entriesList.currentIndex < 0 || entriesList.currentIndex >= entryListRoot.entries.length)
                return;
            var item = entryListRoot.entries[entriesList.currentIndex];
            if (item && item.is_dir && item.node_id >= 0)
                entryListRoot.focusRequested(item.node_id);
        }

        Keys.onReturnPressed: entriesList.activateCurrent()
        Keys.onEnterPressed: entriesList.activateCurrent()
        Keys.onSpacePressed: entriesList.activateCurrent()
        Keys.onLeftPressed: entryListRoot.backRequested()
        Keys.onPressed: function (event) {
            if (event.key === Qt.Key_Backspace) {
                entryListRoot.backRequested();
                event.accepted = true;
            }
        }

        delegate: Rectangle {
            id: entryRow
            required property var modelData
            required property int index
            readonly property bool isCurrent: entriesList.currentIndex === index

            objectName: "diskUsageRow_" + index
            width: Math.max(0, entriesList.width - 8)
            height: 32
            radius: entryListRoot.appTheme.radiusS
            color: entryRow.isCurrent ? entryListRoot.appTheme.primaryContainer : (rowMouse.containsMouse ? entryListRoot.appTheme.hoverOverlay : "transparent")

            Accessible.role: Accessible.ListItem
            Accessible.name: (entryRow.modelData.name || "") + ", " + (entryRow.modelData.allocated_str || "0 B")

            Behavior on color {
                enabled: entryListRoot.appTheme.animate
                ColorAnimation {
                    duration: entryListRoot.appTheme.durationFast
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 8

                Loaf.Icon {
                    name: entryRow.modelData.is_dir ? "folder" : "file"
                    size: 15
                    color: entryRow.isCurrent ? entryListRoot.appTheme.primaryContainerFg : (entryRow.modelData.is_dir ? entryListRoot.appTheme.primary : entryListRoot.appTheme.textMuted)
                }

                Text {
                    Layout.fillWidth: true
                    text: entryRow.modelData.name || ""
                    color: entryRow.isCurrent ? entryListRoot.appTheme.primaryContainerFg : entryListRoot.appTheme.textMain
                    font.pixelSize: entryListRoot.appTheme.fs(12)
                    font.bold: entryRow.modelData.is_dir === true
                    elide: Text.ElideMiddle
                }

                Text {
                    text: entryRow.modelData.allocated_str || "0 B"
                    color: entryRow.isCurrent ? entryListRoot.appTheme.primaryContainerFg : entryListRoot.appTheme.textMain
                    font.pixelSize: entryListRoot.appTheme.fs(11)
                    font.bold: true
                }

                Text {
                    Layout.preferredWidth: 42
                    horizontalAlignment: Text.AlignRight
                    text: entryRow.modelData.allocated_bytes > 0 ? (entryRow.modelData.share_percent < 0.1 ? "<0.1%" : entryRow.modelData.share_percent.toFixed(1) + "%") : "0%"
                    color: entryRow.isCurrent ? entryListRoot.appTheme.primaryContainerFg : entryListRoot.appTheme.textMuted
                    font.pixelSize: entryListRoot.appTheme.fs(11)
                }
            }

            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: (entryRow.modelData.is_dir && entryRow.modelData.node_id >= 0) ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: {
                    entriesList.currentIndex = entryRow.index;
                    entriesList.forceActiveFocus();
                    if (entryRow.modelData.is_dir && entryRow.modelData.node_id >= 0)
                        entryListRoot.focusRequested(entryRow.modelData.node_id);
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: entryListRoot.entries.length === 0
            text: qsTr("This folder is empty")
            color: entryListRoot.appTheme.textMuted
            font.pixelSize: entryListRoot.appTheme.fs(12)
        }
    }
}
