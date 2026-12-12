pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme

ColumnLayout {
    id: chartRoot

    required property Theme appTheme
    required property var rings
    required property var breadcrumbs
    required property var focusData
    required property bool hasResult
    required property bool wideLayout
    required property real hostWidth

    property int hoveredSegmentIdx: -1

    signal backRequested
    signal focusRequested(int nodeId)

    function playEntrance() {
        chartRoot.hoveredSegmentIdx = -1;
        if (chartRoot.appTheme.animate)
            chartEnter.restart();
        else
            chartItem.opacity = 1.0;
    }

    function clearHover() {
        chartRoot.hoveredSegmentIdx = -1;
    }

    function updateHighlight() {
        var hovered = chartRoot.hoveredSegmentIdx;
        highlightMotion.stop();
        if (!chartRoot.appTheme.animate) {
            chartItem.highlightedIndex = hovered;
            chartItem.highlight = hovered >= 0 ? 1 : 0;
        } else {
            if (hovered >= 0 && hovered !== chartItem.highlightedIndex) {
                chartItem.highlightedIndex = hovered;
                chartItem.highlight = 0;
            }
            highlightMotion.to = hovered < 0 ? 0 : (ringMouse.pressed ? 1.6 : 1);
            highlightMotion.start();
        }
    }

    Layout.preferredWidth: chartRoot.wideLayout ? Math.min(310, (chartRoot.hostWidth - 28) * 0.43) : -1
    Layout.fillWidth: !chartRoot.wideLayout
    Layout.alignment: Qt.AlignTop
    spacing: 4

    onHoveredSegmentIdxChanged: chartRoot.updateHighlight()

    NumberAnimation {
        id: chartEnter
        target: chartItem
        property: "opacity"
        from: 0.25
        to: 1.0
        duration: 170
        easing.type: Easing.OutCubic
    }

    NumberAnimation {
        id: highlightMotion
        target: chartItem
        property: "highlight"
        duration: chartRoot.appTheme.durationFast
        easing.type: Easing.OutCubic
    }

    Connections {
        target: chartRoot.appTheme
        function onAnimateChanged() {
            if (!chartRoot.appTheme.animate) {
                chartEnter.stop();
                chartItem.opacity = 1.0;
            }
            chartRoot.updateHighlight();
        }
    }

    Item {
        Layout.alignment: Qt.AlignHCenter
        Layout.preferredWidth: Math.max(1, Math.min(300, (chartRoot.hostWidth - 28) * (chartRoot.wideLayout ? 0.43 : 1)))
        Layout.preferredHeight: width

        DiskUsageChartItem {
            id: chartItem
            objectName: "diskUsageChart"
            anchors.fill: parent
            segments: chartRoot.rings
            animate: chartRoot.appTheme.animate
            isDark: chartRoot.appTheme.isDark
            primaryColor: chartRoot.appTheme.primary
            secondaryColor: chartRoot.appTheme.secondaryContainerFg
            dangerColor: chartRoot.appTheme.danger
            trackColor: chartRoot.appTheme.surfaceContainerLow
            separatorColor: chartRoot.appTheme.surfaceContainer
            centerColor: chartRoot.appTheme.surfaceContainerHigh
            borderColor: chartRoot.appTheme.outlineAlpha(chartRoot.appTheme.borderSubtle)
            otherColor: chartRoot.appTheme.surfaceContainerHighest
            otherHighlightColor: chartRoot.appTheme.outlineVariant

            Column {
                anchors.centerIn: parent
                width: chartItem.centerR * 1.65
                spacing: 1

                Text {
                    objectName: "diskUsageCenterSize"
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: chartRoot.hasResult ? (chartRoot.focusData.allocated_str || "0 B") : ""
                    color: chartRoot.appTheme.textMain
                    font.pixelSize: chartRoot.appTheme.fs(12)
                    font.bold: true
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: chartRoot.appTheme.fs(9)
                }

                Text {
                    id: centerName
                    objectName: "diskUsageCenterName"
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: chartRoot.hasResult ? (chartRoot.focusData.focus_name || "") : ""
                    color: chartRoot.appTheme.textMuted
                    font.pixelSize: chartRoot.appTheme.fs(10)
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    visible: contentHeight <= chartItem.centerR * 0.65
                }
            }

            MouseArea {
                id: ringMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: {
                    if (chartRoot.hoveredSegmentIdx === -2 && chartRoot.breadcrumbs.length > 1)
                        return Qt.PointingHandCursor;
                    if (chartRoot.hoveredSegmentIdx >= 0 && chartRoot.rings[chartRoot.hoveredSegmentIdx] && chartRoot.rings[chartRoot.hoveredSegmentIdx].is_dir)
                        return Qt.PointingHandCursor;
                    return Qt.ArrowCursor;
                }
                onPressedChanged: chartRoot.updateHighlight()
                onPositionChanged: function (mouse) {
                    chartRoot.hoveredSegmentIdx = chartItem.segmentIndexAt(mouse.x, mouse.y);
                }
                onExited: chartRoot.hoveredSegmentIdx = -1
                onClicked: function (mouse) {
                    var hit = chartItem.segmentIndexAt(mouse.x, mouse.y);
                    if (hit === -2) {
                        chartRoot.backRequested();
                    } else if (hit >= 0) {
                        const seg = chartRoot.rings[hit];
                        if (seg && seg.is_dir && seg.node_id >= 0)
                            chartRoot.focusRequested(seg.node_id);
                    }
                }
            }
        }
    }

    Text {
        objectName: "diskUsageFullCenterName"
        Layout.fillWidth: true
        visible: !centerName.visible && centerName.text.length > 0
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        text: centerName.text
        color: chartRoot.appTheme.textMuted
        font.pixelSize: chartRoot.appTheme.fs(10)
    }

    Text {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        text: {
            if (chartRoot.hoveredSegmentIdx >= 0 && chartRoot.rings[chartRoot.hoveredSegmentIdx]) {
                const s = chartRoot.rings[chartRoot.hoveredSegmentIdx];
                return s.name + " · " + s.allocated_str + " (" + s.share_percent.toFixed(1) + "%)";
            }
            if (chartRoot.hasResult && chartRoot.focusData.allocated_bytes === 0)
                return qsTr("0 B allocated in this folder");
            return qsTr("Click a folder ring to focus");
        }
        color: chartRoot.appTheme.textMuted
        font.pixelSize: chartRoot.appTheme.fs(11)
        elide: Text.ElideMiddle
    }
}
