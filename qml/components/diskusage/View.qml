pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Reusable disk usage analyzer card hosted inside Properties > Storage.
Rectangle {
    id: root

    required property Theme appTheme
    required property DiskUsageViewController controller
    property string targetPath: ""
    property bool supported: false

    readonly property int activeScanId: root.controller.activeScanId
    readonly property bool scanning: root.controller.scanning
    readonly property bool cancelled: root.controller.cancelled
    readonly property bool hasProgress: root.controller.hasProgress
    readonly property var progressInfo: root.controller.progressInfo
    readonly property var focusData: root.controller.focusData
    readonly property bool hasResult: root.controller.hasResult
    readonly property bool isFailed: root.controller.isFailed
    readonly property bool isPartial: root.controller.isPartial
    readonly property var rings: root.controller.rings
    readonly property var entries: root.controller.entries
    readonly property var breadcrumbs: root.controller.breadcrumbs
    readonly property bool wideLayout: width >= 480

    Layout.fillWidth: true
    implicitHeight: contentCol.implicitHeight + 28
    radius: root.appTheme.radiusXl
    color: root.appTheme.surfaceContainer
    border.width: 1
    border.color: root.appTheme.outlineAlpha(root.appTheme.borderSubtle)

    function startScan(path) {
        var target = (path && path.length > 0) ? path : root.targetPath;
        if (!target || target.length === 0)
            return;
        chartPanel.clearHover();
        root.controller.startScan(target);
    }

    function cancelIfRunning() {
        root.controller.cancelIfRunning();
    }

    function reset() {
        chartPanel.clearHover();
        root.controller.reset();
    }

    function focusNode(nodeId) {
        root.controller.focusNode(nodeId);
    }

    function goBack() {
        root.controller.goBack();
    }

    Connections {
        target: root.controller
        function onFocusActivated() {
            entryList.resetSelection();
            chartPanel.playEntrance();
        }
    }

    ColumnLayout {
        id: contentCol
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Disk Usage")
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(14)
                    font.bold: true
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Allocated disk blocks on this filesystem (hard links counted once; differs from logical size and volume capacity).")
                    color: root.appTheme.textMuted
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.WordWrap
                }
            }

            Loaf.Button {
                objectName: "diskUsageAnalyzeBtn"
                visible: !root.scanning && !root.hasResult
                enabled: root.supported
                text: qsTr("Analyze Disk Usage")
                icon: "chart-donut"
                variant: "filled"
                onClicked: root.startScan(root.targetPath)
            }

            Loaf.Button {
                objectName: "diskUsageCancelBtn"
                visible: root.scanning
                text: qsTr("Cancel")
                icon: "x"
                variant: "tonal"
                onClicked: root.cancelIfRunning()
            }

            Loaf.Button {
                objectName: "diskUsageRescanBtn"
                visible: !root.scanning && root.hasResult
                enabled: root.supported
                text: qsTr("Rescan")
                icon: "arrow-clockwise"
                variant: "tonal"
                onClicked: root.startScan(root.targetPath)
            }
        }

        ColumnLayout {
            visible: root.scanning
            Layout.fillWidth: true
            spacing: 6

            Rectangle {
                id: progressTrack
                Layout.fillWidth: true
                implicitHeight: 6
                radius: 3
                color: root.appTheme.track
                clip: true

                Rectangle {
                    id: progressPulse
                    width: Math.max(48, progressTrack.width * 0.32)
                    height: parent.height
                    radius: 3
                    color: root.appTheme.primary
                    x: 0

                    SequentialAnimation on x {
                        running: root.scanning && root.appTheme.animate && progressTrack.width > 0
                        loops: Animation.Infinite

                        NumberAnimation {
                            from: -progressPulse.width
                            to: progressTrack.width
                            duration: 1100
                            easing.type: Easing.InOutQuad
                        }
                    }
                }
            }

            Text {
                objectName: "diskUsageStatusText"
                Layout.fillWidth: true
                text: root.hasProgress ? qsTr("Scanning… %1 items · %2 allocated").arg(root.progressInfo.items || 0).arg(root.progressInfo.allocated_str || "0 B") : qsTr("Scanning folder…")
                color: root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(11)
                elide: Text.ElideMiddle
            }
        }

        Rectangle {
            visible: !root.scanning && (root.cancelled || root.isPartial || root.isFailed)
            Layout.fillWidth: true
            implicitHeight: statusRow.implicitHeight + 12
            radius: root.appTheme.radiusS
            color: root.isFailed ? root.appTheme.dangerContainer : root.appTheme.surfaceContainerHighest

            RowLayout {
                id: statusRow
                anchors.fill: parent
                anchors.margins: 8
                spacing: 8

                Loaf.Icon {
                    name: root.isFailed ? "warning-circle" : "warning"
                    size: 16
                    color: root.isFailed ? root.appTheme.danger : root.appTheme.textMain
                }

                Text {
                    objectName: "diskUsageBannerText"
                    Layout.fillWidth: true
                    text: root.cancelled ? qsTr("Disk usage scan cancelled.") : (root.hasResult ? (root.focusData.error_message || qsTr("Scan finished with warnings.")) : "")
                    color: root.isFailed ? root.appTheme.danger : root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(11)
                    wrapMode: Text.WordWrap
                }
            }
        }

        Text {
            objectName: "diskUsageMetricsText"
            visible: root.hasResult && !root.isFailed
            Layout.fillWidth: true
            text: root.hasResult ? qsTr("Allocated: %1  ·  Logical: %2  ·  Items: %3 files, %4 folders").arg(root.focusData.allocated_str || "0 B").arg(root.focusData.logical_str || "0 B").arg(root.focusData.file_count || 0).arg(root.focusData.dir_count || 0) : ""
            color: root.appTheme.textMuted
            font.pixelSize: root.appTheme.fs(11)
            wrapMode: Text.WordWrap
        }

        Breadcrumbs {
            visible: root.hasResult && !root.isFailed && root.breadcrumbs.length > 0
            appTheme: root.appTheme
            breadcrumbs: root.breadcrumbs
            onBackRequested: root.goBack()
            onFocusRequested: function (nodeId) {
                root.focusNode(nodeId);
            }
        }

        GridLayout {
            visible: root.hasResult && !root.isFailed
            Layout.fillWidth: true
            columns: root.wideLayout ? 2 : 1
            columnSpacing: 12
            rowSpacing: 10

            Chart {
                id: chartPanel
                appTheme: root.appTheme
                rings: root.rings
                breadcrumbs: root.breadcrumbs
                focusData: root.focusData
                hasResult: root.hasResult
                wideLayout: root.wideLayout
                hostWidth: root.width
                onBackRequested: root.goBack()
                onFocusRequested: function (nodeId) {
                    root.focusNode(nodeId);
                }
            }

            EntryList {
                id: entryList
                appTheme: root.appTheme
                entries: root.entries
                onBackRequested: root.goBack()
                onFocusRequested: function (nodeId) {
                    root.focusNode(nodeId);
                }
            }
        }
    }
}
