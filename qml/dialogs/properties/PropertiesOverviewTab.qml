pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Core
import Loaf.Theme
import Loaf.Components

ColumnLayout {
    id: overviewTab

    required property Theme appTheme
    required property var info
    required property bool multiple
    required property bool isFile
    required property var dirSize
    required property string shortFileSize
    required property string shortDirSize

    signal showInFolderRequested

    spacing: 8

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        PropertiesStatTile {
            appTheme: overviewTab.appTheme
            icon: "hard-drives"
            label: overviewTab.isFile ? qsTr("Size") : qsTr("Total size")
            value: overviewTab.isFile ? overviewTab.shortFileSize : (overviewTab.dirSize ? overviewTab.shortDirSize : qsTr("Calculating…"))
        }

        PropertiesStatTile {
            appTheme: overviewTab.appTheme
            icon: overviewTab.isFile ? "database" : "files"
            label: overviewTab.isFile ? qsTr("On disk") : qsTr("Items inside")
            value: overviewTab.isFile ? (overviewTab.info.size_on_disk_str || "–") : (overviewTab.dirSize ? String(overviewTab.dirSize.items) : "…")
            shape: MaterialShape.Clover4Leaf
            tone: overviewTab.appTheme.secondaryContainer
            toneFg: overviewTab.appTheme.secondaryContainerFg
        }

        PropertiesStatTile {
            appTheme: overviewTab.appTheme
            visible: !overviewTab.multiple
            icon: overviewTab.info.icon || "file"
            label: (overviewTab.info.mime || "").length > 0 ? overviewTab.info.mime : qsTr("Type")
            value: overviewTab.info.is_dir ? overviewTab.appTheme.categoryName("folder") : (overviewTab.info.type || "–")
            shape: MaterialShape.SoftBurst
            tone: overviewTab.appTheme.tertiaryContainer
            toneFg: overviewTab.appTheme.textMain
        }
    }

    RowLayout {
        visible: !overviewTab.multiple
        Layout.fillWidth: true
        spacing: 8

        Repeater {
            model: [
                {
                    label: qsTr("Created"),
                    ts: overviewTab.info.created_ts || 0,
                    icon: "plus-circle",
                    shape: MaterialShape.Cookie6Sided
                },
                {
                    label: qsTr("Modified"),
                    ts: overviewTab.info.modified_ts || 0,
                    icon: "pencil-simple",
                    shape: MaterialShape.Cookie9Sided
                },
                {
                    label: qsTr("Opened"),
                    ts: overviewTab.info.accessed_ts || 0,
                    icon: "eye",
                    shape: MaterialShape.Flower
                }
            ]

            delegate: PropertiesStatTile {
                id: timeTile
                required property var modelData

                appTheme: overviewTab.appTheme
                icon: timeTile.modelData.icon
                shape: timeTile.modelData.shape
                value: timeTile.modelData.ts > 0 ? overviewTab.appTheme.relativeTime(timeTile.modelData.ts) : qsTr("Unknown")
                label: timeTile.modelData.ts > 0 ? timeTile.modelData.label + " · " + LoafFormat.absoluteTime(timeTile.modelData.ts) : timeTile.modelData.label
                tone: overviewTab.appTheme.surfaceContainerHighest
                toneFg: overviewTab.appTheme.textMain
            }
        }
    }

    Rectangle {
        visible: !overviewTab.multiple
        Layout.fillWidth: true
        implicitHeight: 64
        radius: overviewTab.appTheme.radiusL
        color: overviewTab.appTheme.surfaceContainer
        border.width: 1
        border.color: overviewTab.appTheme.outlineAlpha(overviewTab.appTheme.borderSubtle)

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 10
            spacing: 12

            Item {
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36

                MaterialShape {
                    anchors.fill: parent
                    shape: MaterialShape.Cookie9Sided
                    color: overviewTab.appTheme.primaryContainer
                }

                LoafIcon {
                    anchors.centerIn: parent
                    name: overviewTab.info.is_symlink ? "link" : "folder-open"
                    size: 18
                    color: overviewTab.appTheme.primaryContainerFg
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                TextEdit {
                    Layout.fillWidth: true
                    text: overviewTab.info.parent || ""
                    color: overviewTab.appTheme.textMain
                    font.pixelSize: overviewTab.appTheme.fs(13)
                    wrapMode: Text.WrapAnywhere
                    readOnly: true
                    selectByMouse: true
                    selectionColor: overviewTab.appTheme.primary
                    selectedTextColor: overviewTab.appTheme.primaryFg
                }

                Text {
                    visible: overviewTab.info.is_symlink === true
                    Layout.fillWidth: true
                    text: "→ " + (overviewTab.info.link_target || "")
                    color: overviewTab.appTheme.textMuted
                    font.pixelSize: overviewTab.appTheme.fs(11)
                    elide: Text.ElideMiddle
                }
            }

            LoafButton {
                icon: "arrow-square-out"
                accessibleName: qsTr("Show in folder")
                tooltipText: qsTr("Show in folder")
                onClicked: overviewTab.showInFolderRequested()
            }
        }
    }

    Item {
        Layout.preferredHeight: 4
    }
}
