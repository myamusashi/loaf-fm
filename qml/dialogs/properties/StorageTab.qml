pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.Components.DiskUsage as DiskUsage

ColumnLayout {
    id: storageTab

    required property Theme appTheme
    required property var info
    required property var dirSize
    required property string sizeText
    required property string shortFileSize
    required property string shortDirSize
    required property string deviceShortName
    required property string accessLabel
    required property string targetPath
    required property bool diskUsageSupported
    required property DiskUsageViewController diskUsageController

    spacing: 8

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 132
        radius: storageTab.appTheme.radiusXl
        color: storageTab.appTheme.surfaceContainer
        border.width: 1
        border.color: storageTab.appTheme.outlineAlpha(storageTab.appTheme.borderSubtle)

        RowLayout {
            anchors.fill: parent
            anchors.margins: 18
            spacing: 20

            Item {
                Layout.preferredWidth: 88
                Layout.preferredHeight: 88

                MaterialShape {
                    anchors.fill: parent
                    shape: MaterialShape.Cookie12Sided
                    color: storageTab.appTheme.primaryContainer
                }

                Loaf.Icon {
                    anchors.centerIn: parent
                    name: storageTab.info.is_dir ? "folder" : "file"
                    size: 38
                    color: storageTab.appTheme.primaryContainerFg
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: storageTab.info.is_dir ? (storageTab.dirSize ? storageTab.shortDirSize : (storageTab.sizeText.length > 0 ? storageTab.sizeText : "–")) : (storageTab.shortFileSize.length > 0 ? storageTab.shortFileSize : "–")
                        color: storageTab.appTheme.textMain
                        font.pixelSize: storageTab.appTheme.fs(24)
                        font.bold: true
                    }

                    Text {
                        text: storageTab.info.is_dir ? qsTr("logical total") : qsTr("size")
                        color: storageTab.appTheme.textMuted
                        font.pixelSize: storageTab.appTheme.fs(13)
                        Layout.alignment: Qt.AlignBaseline
                    }

                    Item {
                        Layout.fillWidth: true
                    }

                    Text {
                        text: storageTab.info.is_dir ? (storageTab.dirSize ? qsTr("%n item(s)", "", storageTab.dirSize.items) : "") : (storageTab.info.size_on_disk_str || "")
                        color: storageTab.appTheme.textMuted
                        font.pixelSize: storageTab.appTheme.fs(12)
                    }
                }

                UsageBar {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 14
                    value: storageTab.info.used_fraction || 0
                    thickness: 6
                    barColor: (storageTab.info.used_fraction || 0) > 0.9 ? storageTab.appTheme.danger : storageTab.appTheme.primary
                }

                Text {
                    text: qsTr("%1 free of %2 on %3").arg(storageTab.info.free_space || "–").arg(storageTab.info.total_space || "–").arg(storageTab.info.mount_point || "/")
                    color: storageTab.appTheme.textMuted
                    font.pixelSize: storageTab.appTheme.fs(12)
                }
            }
        }
    }

    DiskUsage.View {
        id: diskUsageView
        visible: storageTab.diskUsageSupported
        appTheme: storageTab.appTheme
        controller: storageTab.diskUsageController
        targetPath: storageTab.targetPath
        supported: storageTab.diskUsageSupported
    }

    GridLayout {
        Layout.fillWidth: true
        columns: 3
        rowSpacing: 8
        columnSpacing: 8

        StatTile {
            appTheme: storageTab.appTheme
            icon: "hard-drive"
            label: qsTr("File system")
            value: storageTab.info.fs_type || "–"
        }

        StatTile {
            appTheme: storageTab.appTheme
            icon: "cpu"
            label: qsTr("Device")
            value: storageTab.deviceShortName.length > 0 ? storageTab.deviceShortName : "–"
            shape: MaterialShape.Clover4Leaf
            tone: storageTab.appTheme.secondaryContainer
            toneFg: storageTab.appTheme.secondaryContainerFg
        }

        StatTile {
            appTheme: storageTab.appTheme
            icon: storageTab.info.writable ? "lock-open" : "lock"
            label: qsTr("Your access")
            value: storageTab.accessLabel
            shape: MaterialShape.SoftBurst
            tone: storageTab.appTheme.tertiaryContainer
            toneFg: storageTab.appTheme.textMain
        }

        StatTile {
            appTheme: storageTab.appTheme
            icon: "hash"
            label: qsTr("Inode")
            value: String(storageTab.info.inode || "–")
            tone: storageTab.appTheme.surfaceContainerHighest
            toneFg: storageTab.appTheme.textMain
        }

        StatTile {
            appTheme: storageTab.appTheme
            icon: "link-simple"
            label: qsTr("Hard links")
            value: String(storageTab.info.hard_links || "–")
            shape: MaterialShape.Clover4Leaf
            tone: storageTab.appTheme.surfaceContainerHighest
            toneFg: storageTab.appTheme.textMain
        }

        StatTile {
            appTheme: storageTab.appTheme
            icon: storageTab.info.is_hidden ? "eye-slash" : "eye"
            label: qsTr("Visibility")
            value: storageTab.info.is_hidden ? qsTr("Hidden") : qsTr("Visible")
            shape: MaterialShape.SoftBurst
            tone: storageTab.appTheme.surfaceContainerHighest
            toneFg: storageTab.appTheme.textMain
        }
    }

    Item {
        Layout.preferredHeight: 4
    }
}
