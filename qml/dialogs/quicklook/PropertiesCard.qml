pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Markdown YAML frontmatter properties card for QuickLook.
Rectangle {
    id: root

    required property Theme appTheme
    required property var properties

    visible: root.properties && root.properties.length > 0
    radius: root.appTheme.radiusM
    color: root.appTheme.surfaceContainerLow
    border.color: root.appTheme.outlineAlpha(root.appTheme.borderSubtle)
    border.width: 1
    implicitHeight: propsCol.implicitHeight + 16

    Column {
        id: propsCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        spacing: 8

        Text {
            text: qsTr("Properties")
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(10)
            font.weight: Font.DemiBold
            font.letterSpacing: 0.4
        }

        Repeater {
            model: root.properties || []

            RowLayout {
                id: propRow
                required property var modelData
                width: propsCol.width
                spacing: 12

                Text {
                    Layout.preferredWidth: Math.max(84, propsCol.width * 0.3)
                    Layout.alignment: Qt.AlignTop
                    text: propRow.modelData.key || ""
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    elide: Text.ElideRight
                }

                Loader {
                    id: valueLoader
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    readonly property var prop: propRow.modelData
                    sourceComponent: (prop.kind === "checkbox") ? checkboxValue : (prop.kind === "date") ? dateValue : (prop.kind === "list" || prop.kind === "pill") ? listValue : textValue

                    Component {
                        id: textValue
                        Text {
                            readonly property string textVal: valueLoader.prop.value ? String(valueLoader.prop.value) : ""
                            width: parent ? parent.width : implicitWidth
                            text: textVal.length > 0 ? textVal : "—"
                            color: textVal.length > 0 ? root.appTheme.textMain : root.appTheme.textMuted
                            font.pixelSize: root.appTheme.fs(12)
                            wrapMode: Text.Wrap
                        }
                    }

                    Component {
                        id: checkboxValue
                        Row {
                            readonly property bool checkedVal: String(valueLoader.prop.value || "").toLowerCase() === "true"
                            spacing: 8
                            Rectangle {
                                width: 16
                                height: 16
                                radius: Math.min(height / 2, root.appTheme.radiusS)
                                color: parent.checkedVal ? root.appTheme.primary : "transparent"
                                border.color: parent.checkedVal ? root.appTheme.primary : root.appTheme.outline
                                border.width: 1
                                Loaf.Icon {
                                    anchors.centerIn: parent
                                    visible: parent.parent.checkedVal
                                    name: "check"
                                    size: 10
                                    color: root.appTheme.primaryFg
                                }
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: parent.checkedVal ? qsTr("Yes") : qsTr("No")
                                color: root.appTheme.textMuted
                                font.pixelSize: root.appTheme.fs(11)
                            }
                        }
                    }

                    Component {
                        id: dateValue
                        Rectangle {
                            implicitWidth: dateRow.implicitWidth + 12
                            implicitHeight: 22
                            radius: Math.min(height / 2, root.appTheme.radiusM)
                            color: root.appTheme.surfaceContainerHigh
                            border.color: root.appTheme.outlineAlpha(root.appTheme.borderSubtle)
                            border.width: 1

                            Row {
                                id: dateRow
                                anchors.centerIn: parent
                                spacing: 6
                                Loaf.Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "calendar-blank"
                                    size: 11
                                    color: root.appTheme.textMuted
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: String(valueLoader.prop.value || "")
                                    color: root.appTheme.textMain
                                    font.pixelSize: root.appTheme.fs(11)
                                }
                            }
                        }
                    }

                    Component {
                        id: listValue
                        Flow {
                            width: parent ? parent.width : implicitWidth
                            spacing: 6
                            Repeater {
                                model: (valueLoader.prop.values && valueLoader.prop.values.length > 0) ? valueLoader.prop.values : ((valueLoader.prop.value && String(valueLoader.prop.value).length > 0) ? [valueLoader.prop.value] : [])
                                Rectangle {
                                    required property var modelData
                                    implicitWidth: pillText.implicitWidth + 12
                                    implicitHeight: 22
                                    radius: Math.min(height / 2, root.appTheme.radiusM)
                                    color: root.appTheme.surfaceContainerHigh
                                    border.color: root.appTheme.outlineAlpha(root.appTheme.borderSubtle)
                                    border.width: 1
                                    Text {
                                        id: pillText
                                        anchors.centerIn: parent
                                        text: String(parent.modelData)
                                        color: root.appTheme.textMain
                                        font.pixelSize: root.appTheme.fs(11)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
