pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// "Choose Details" dialog allowing users to toggle extra metadata columns for list view.
Loaf.Dialog {
    id: columnPickerDialog

    required property Theme appTheme
    required property ListColumnsController columnsController

    property string filterText: ""
    property string activeCat: "All"

    title: qsTr("Choose Details")
    dialogWidth: 440

    onOpened: {
        filterText = "";
        activeCat = "All";
    }

    TextField {
        Layout.fillWidth: true
        placeholderText: qsTr("Search attributes (e.g. ISO, Camera ID, Duration)…")
        text: columnPickerDialog.filterText
        color: columnPickerDialog.appTheme.textMain
        placeholderTextColor: columnPickerDialog.appTheme.textMuted
        onTextChanged: columnPickerDialog.filterText = text
        background: Rectangle {
            radius: columnPickerDialog.appTheme.radiusM
            color: columnPickerDialog.appTheme.surfaceContainer
            border.width: 1
            border.color: columnPickerDialog.appTheme.outlineAlpha(columnPickerDialog.appTheme.outlineVariant)
        }
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6
        Repeater {
            model: ["All", "Basic", "File System", "Camera & Photo", "Audio & Video", "Document"]
            delegate: Loaf.Button {
                required property string modelData
                text: modelData
                variant: columnPickerDialog.activeCat === modelData ? "filled" : "tonal"
                onClicked: columnPickerDialog.activeCat = modelData
            }
        }
    }

    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: 300
        clip: true
        spacing: 2
        model: columnPickerDialog.columnsController.filterColumns(columnPickerDialog.activeCat, columnPickerDialog.filterText)
        delegate: Rectangle {
            id: colRow
            required property var modelData
            readonly property bool isOn: columnPickerDialog.columnsController.visibleColumnKeys.indexOf(modelData.key) !== -1

            width: ListView.view ? ListView.view.width : 0
            height: 34
            radius: columnPickerDialog.appTheme.radiusM
            color: colRowMouse.containsMouse ? columnPickerDialog.appTheme.hoverOverlay : "transparent"

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 10
                Loaf.Icon {
                    name: colRow.isOn ? "check-square" : "square"
                    size: 16
                    color: colRow.isOn ? columnPickerDialog.appTheme.primary : columnPickerDialog.appTheme.textMuted
                }
                Text {
                    text: colRow.modelData.label
                    color: columnPickerDialog.appTheme.textMain
                    font.pixelSize: columnPickerDialog.appTheme.fs(12)
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
                Text {
                    text: colRow.modelData.category
                    color: columnPickerDialog.appTheme.textMuted
                    font.pixelSize: columnPickerDialog.appTheme.fs(10)
                }
            }
            MouseArea {
                id: colRowMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: columnPickerDialog.columnsController.toggleColumn(colRow.modelData.key)
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Loaf.Button {
            text: qsTr("Reset Defaults")
            variant: "ghost"
            onClicked: columnPickerDialog.columnsController.resetColumns()
        }
        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            text: qsTr("Done")
            variant: "filled"
            onClicked: columnPickerDialog.close()
        }
    }
}
