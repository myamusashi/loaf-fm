import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Settings navigation rail with animated selection pill, search match counters, and About footer.
Rectangle {
    id: navRail

    required property Theme appTheme
    required property bool isCompact
    required property var mainTabsModel
    required property int activeTab
    required property int aboutIndex
    required property string searchQuery
    required property var tabMatchCountFn

    property string hoveredTab: ""

    signal tabSelected(int tabIndex)
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)

    Layout.fillHeight: true
    Layout.preferredWidth: navRail.isCompact ? 68 : Math.max(160, Math.min(220, parent.width * 0.28))
    radius: navRail.appTheme.radiusXl
    color: navRail.appTheme.backdropSurface(navRail.appTheme.surfaceContainer)
    clip: true

    function updateHighlight() {
        if (navRail.activeTab === navRail.aboutIndex) {
            var ptAbout = aboutNavBtn.mapToItem(navRail, 0, 0);
            selectionHighlight.targetY = ptAbout.y;
            return;
        }
        var m = navRail.mainTabsModel || [];
        for (var i = 0; i < m.length; ++i) {
            if (m[i].index === navRail.activeTab) {
                var it = tabNavList.itemAtIndex(i);
                if (it) {
                    var p = it.mapToItem(navRail, 0, 0);
                    selectionHighlight.targetY = p.y;
                    return;
                }
            }
        }
        selectionHighlight.targetY = -100;
    }

    Behavior on Layout.preferredWidth {
        enabled: navRail.appTheme.animate
        NumberAnimation {
            duration: 230
            easing.type: Easing.OutCubic
        }
    }

    Behavior on color {
        enabled: navRail.appTheme.animate
        ColorAnimation {
            duration: navRail.appTheme.durationNormal
        }
    }

    Rectangle {
        id: selectionHighlight
        property real targetY: -100

        z: 1
        x: 12
        width: navRail.isCompact ? 44 : (navRail.width - 24)
        height: 44
        radius: navRail.appTheme.scaledRadius(22)
        color: navRail.appTheme.primaryContainer
        visible: opacity > 0.01
        opacity: targetY >= 0 ? 1.0 : 0.0
        y: targetY

        Behavior on y {
            enabled: navRail.appTheme.animate
            SpringAnimation {
                spring: navRail.appTheme.springFast
                damping: navRail.appTheme.springFastDamping
            }
        }

        Behavior on width {
            enabled: navRail.appTheme.animate
            SpringAnimation {
                spring: navRail.appTheme.springFast
                damping: navRail.appTheme.springFastDamping
            }
        }

        Behavior on opacity {
            enabled: navRail.appTheme.animate
            NumberAnimation {
                duration: 150
                easing.type: Easing.OutCubic
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 14
        anchors.bottomMargin: 14
        spacing: 8
        z: 2

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            height: 44

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: navRail.isCompact ? 12 : 16
                spacing: 8

                Item {
                    width: 44
                    height: 44

                    Loaf.Icon {
                        anchors.centerIn: parent
                        name: "gear"
                        size: 20
                        color: navRail.appTheme.primary
                    }
                }

                Text {
                    visible: !navRail.isCompact
                    text: qsTr("Settings")
                    color: navRail.appTheme.textMain
                    font.pixelSize: navRail.appTheme.fs(14)
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            color: navRail.appTheme.outlineAlpha(navRail.appTheme.separator)
        }

        ListView {
            id: tabNavList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 4
            boundsBehavior: Flickable.StopAtBounds
            model: navRail.mainTabsModel
            ScrollBar.vertical: Loaf.ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            onContentYChanged: navRail.updateHighlight()
            onCountChanged: Qt.callLater(navRail.updateHighlight)
            Component.onCompleted: Qt.callLater(navRail.updateHighlight)

            delegate: NavButton {
                required property var modelData
                width: tabNavList.width
                tabId: modelData.id
                iconName: modelData.iconName
                label: modelData.name
                isCurrent: modelData.index === navRail.activeTab
                compact: navRail.isCompact
                hovered: navRail.hoveredTab === modelData.id
                matchCount: typeof navRail.tabMatchCountFn === "function" ? navRail.tabMatchCountFn(modelData.id) : 0
                showSearchMatches: navRail.searchQuery.length > 0
                onHoverChanged: function (isHov, anchorItem) {
                    if (isHov) {
                        navRail.hoveredTab = modelData.id;
                        if (navRail.isCompact)
                            navRail.tooltipShowRequested(anchorItem, modelData.name);
                    } else {
                        if (navRail.hoveredTab === modelData.id)
                            navRail.hoveredTab = "";
                        navRail.tooltipHideRequested(anchorItem);
                    }
                }
                onClicked: navRail.tabSelected(modelData.index)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            color: navRail.appTheme.outlineAlpha(navRail.appTheme.separator)
        }

        NavButton {
            id: aboutNavBtn
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            tabId: "about"
            iconName: "bread"
            label: qsTr("About Loaf")
            isCurrent: navRail.activeTab === navRail.aboutIndex
            compact: navRail.isCompact
            hovered: navRail.hoveredTab === "about"
            matchCount: typeof navRail.tabMatchCountFn === "function" ? navRail.tabMatchCountFn("about") : 0
            showSearchMatches: navRail.searchQuery.length > 0
            showPressedTint: false
            onHoverChanged: function (isHov, anchorItem) {
                if (isHov) {
                    navRail.hoveredTab = "about";
                    if (navRail.isCompact)
                        navRail.tooltipShowRequested(anchorItem, qsTr("About Loaf"));
                } else {
                    if (navRail.hoveredTab === "about")
                        navRail.hoveredTab = "";
                    navRail.tooltipHideRequested(anchorItem);
                }
            }
            onClicked: navRail.tabSelected(navRail.aboutIndex)
        }
    }
}
