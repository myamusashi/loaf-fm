pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Portal picker footer: portal choices, Save filename input, file type selector, and Cancel/Accept buttons.
ColumnLayout {
    id: root

    required property Theme appTheme
    required property PickerController controller
    property string initialFileName: ""

    readonly property alias fileNameText: nameField.text
    readonly property alias nameFieldActiveFocus: nameField.activeFocus

    signal cancelRequested
    signal acceptRequested
    signal filterSelected(int index)
    signal choiceUpdated(string choiceId, var value)

    spacing: 12

    function setFileName(name: string): void {
        nameField.text = name;
    }

    function focusFileName(): void {
        nameField.forceActiveFocus();
    }

    RowLayout {
        Layout.fillWidth: true
        visible: (root.controller.request.choices || []).length > 0
        spacing: 18

        Repeater {
            model: root.controller.request.choices || []

            delegate: RowLayout {
                id: choiceRow
                required property var modelData
                spacing: 8

                // No options: a boolean choice.
                Loaf.Switch {
                    visible: (choiceRow.modelData.values || []).length === 0
                    label: choiceRow.modelData.label
                    checked: root.controller.choiceValues[choiceRow.modelData.id] === true
                    onToggled: function (checked) {
                        root.choiceUpdated(choiceRow.modelData.id, checked);
                    }
                }

                RowLayout {
                    visible: (choiceRow.modelData.values || []).length > 0
                    spacing: 8
                    Text {
                        text: choiceRow.modelData.label
                        color: root.appTheme.textMuted
                        font.pixelSize: root.appTheme.fs(13)
                    }
                    Loaf.Select {
                        Layout.preferredWidth: 180
                        options: (choiceRow.modelData.values || []).map(function (value) {
                            return {
                                "value": value.id,
                                "label": value.label
                            };
                        })
                        value: typeof root.controller.choiceValues[choiceRow.modelData.id] === "string" ? root.controller.choiceValues[choiceRow.modelData.id] : ""
                        accessibleName: choiceRow.modelData.label
                        onSelected: function (value) {
                            root.choiceUpdated(choiceRow.modelData.id, value);
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.controller.isSave
        spacing: 10

        Text {
            text: qsTr("Name")
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(13)
        }
        Loaf.TextField {
            id: nameField
            Layout.fillWidth: true
            text: root.initialFileName
            placeholderText: qsTr("File name")
            Accessible.name: qsTr("File name")
            onAccepted: root.acceptRequested()
            Keys.onEscapePressed: function (event) {
                event.accepted = false;
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        RowLayout {
            visible: root.controller.useFooterFileType
            spacing: 10

            Text {
                text: qsTr("File type")
                color: root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(13)
            }
            Loaf.Select {
                id: fileTypeSelect
                Layout.preferredWidth: 240
                options: root.controller.filterOptions
                value: String(root.controller.activeFilter)
                accessibleName: qsTr("File type")
                onSelected: function (value) {
                    root.filterSelected(parseInt(value));
                }
            }
        }

        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            text: qsTr("Cancel")
            variant: "text"
            onClicked: root.cancelRequested()
        }
        Loaf.Button {
            text: root.controller.acceptLabel
            variant: "filled"
            onClicked: root.acceptRequested()
        }
    }
}
