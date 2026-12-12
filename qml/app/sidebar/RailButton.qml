pragma ComponentBehavior: Bound

import QtQuick
import M3Shapes
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// One interactive row of the navigation rail (icon + optional label + drop target).
Item {
    id: btn

    required property Theme appTheme
    property string iconName: "folder"
    property string systemIcon: ""
    property string label: ""
    property bool showLabel: false
    property bool selected: false
    property bool connected: false
    property bool dimmed: false
    property string dropPath: ""
    property bool acceptsTrashDrop: false
    // Trash tab only: while hovering when expanded, the icon becomes a broom button.
    property bool emptyTrashAction: false
    property bool trashEmpty: true
    property string accessibleName: label
    property var entryData: null
    property var dropEvaluator: null

    readonly property bool containsMouse: mouse.containsMouse
    readonly property bool showBroom: btn.emptyTrashAction && btn.showLabel && mouse.containsMouse && !btn.trashEmpty
    readonly property bool overBroom: mouse.mouseX >= iconBox.x && mouse.mouseX <= iconBox.x + iconBox.width
    readonly property bool dropHover: drop.containsDrag

    signal clicked
    signal middleClicked
    signal contextMenuRequested(Item sourceItem, real localX, real localY)
    signal filesDropped(var paths, bool asCopy, var dropEvent)
    signal emptyTrashRequested
    signal focusEntered(Item button)
    signal focusExited(Item button)
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)
    signal tooltipUpdateRequested(Item anchor, string text)

    implicitHeight: 44
    height: 44
    scale: mouse.pressed ? 0.94 : (mouse.containsMouse ? 1.015 : 1.0)
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: btn.accessibleName
    Accessible.onPressAction: btn.clicked()

    onActiveFocusChanged: {
        if (activeFocus)
            btn.focusEntered(btn);
        else
            btn.focusExited(btn);
    }
    Keys.onReturnPressed: btn.clicked()
    Keys.onEnterPressed: btn.clicked()
    Keys.onSpacePressed: btn.clicked()

    Behavior on scale {
        enabled: btn.appTheme.animate
        SpringAnimation {
            spring: 7.0
            damping: 0.55
            epsilon: 0.001
        }
    }

    Rectangle {
        x: 12
        width: btn.showLabel ? btn.width - 24 : 44
        height: 44
        // Expressive: pill morphs toward a rounded square while pressed.
        radius: btn.appTheme.scaledRadius(mouse.pressed ? 14 : 22)
        color: btn.dropHover ? btn.appTheme.primaryContainer : (mouse.pressed ? btn.appTheme.secondaryContainer : (mouse.containsMouse && !btn.selected ? btn.appTheme.hoverOverlay : "transparent"))
        border.width: btn.dropHover || btn.activeFocus ? 2 : 0
        border.color: btn.appTheme.primary

        Behavior on radius {
            enabled: btn.appTheme.animate
            SpringAnimation {
                spring: btn.appTheme.springFast
                damping: btn.appTheme.springFastDamping
            }
        }
        Behavior on color {
            enabled: btn.appTheme.animate
            ColorAnimation {
                duration: btn.appTheme.durationFast
            }
        }
        Behavior on width {
            enabled: btn.appTheme.animate
            NumberAnimation {
                duration: 160
                easing.type: Easing.OutCubic
            }
        }
    }

    Item {
        id: iconBox
        x: 12
        width: 44
        height: 44
        opacity: btn.dimmed ? 0.45 : 1.0
        scale: mouse.pressed ? 0.88 : (mouse.containsMouse ? 1.08 : 1.0)
        Behavior on scale {
            enabled: btn.appTheme.animate
            SpringAnimation {
                spring: btn.appTheme.springFast
                damping: btn.appTheme.springFastDamping
            }
        }

        // Only the Trash row instantiates the hover broom shape.
        Loader {
            anchors.centerIn: parent
            active: btn.emptyTrashAction
            sourceComponent: Component {
                MaterialShape {
                    width: 38
                    height: 38
                    shape: btn.overBroom ? MaterialShape.Sunny : MaterialShape.Cookie6Sided
                    animationDuration: btn.appTheme.animate ? 350 : 0
                    visible: btn.showBroom
                    opacity: btn.showBroom ? 1.0 : 0.0
                    rotation: btn.showBroom ? 135 : 0
                    color: btn.appTheme.backdropSurface(btn.appTheme.surfaceContainer)
                    Behavior on rotation {
                        enabled: btn.appTheme.animate
                        SpringAnimation {
                            spring: btn.appTheme.springFast
                            damping: btn.appTheme.springFastDamping
                        }
                    }
                    Behavior on opacity {
                        enabled: btn.appTheme.animate
                        NumberAnimation {
                            duration: 140
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }
        }

        ThemedIcon {
            visible: !btn.showBroom
            anchors.centerIn: parent
            iconName: btn.iconName
            systemIconName: btn.systemIcon
            size: 20
            color: btn.selected ? btn.appTheme.primaryContainerFg : (mouse.containsMouse ? btn.appTheme.textMain : btn.appTheme.textMuted)
        }

        Loaf.Icon {
            visible: btn.showBroom
            anchors.centerIn: parent
            name: "broom"
            size: 18
            color: btn.overBroom ? btn.appTheme.danger : btn.appTheme.textMuted
            Behavior on color {
                enabled: btn.appTheme.animate
                ColorAnimation {
                    duration: btn.appTheme.durationFast
                }
            }
        }

        // Connected status badge when sidebar is collapsed.
        Rectangle {
            visible: btn.connected && !btn.showLabel
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 7
            anchors.bottomMargin: 7
            width: 9
            height: 9
            radius: 4.5
            color: btn.appTheme.success
            border.width: 1.5
            border.color: btn.selected ? btn.appTheme.primaryContainer : btn.appTheme.backdropSurface(btn.appTheme.surfaceContainer)
        }
    }

    // Connected status indicator dot when sidebar is expanded.
    Rectangle {
        visible: btn.connected && btn.showLabel
        anchors.right: parent.right
        anchors.rightMargin: 24
        anchors.verticalCenter: parent.verticalCenter
        width: 8
        height: 8
        radius: 4
        color: btn.appTheme.success
    }

    Text {
        anchors.left: iconBox.right
        anchors.leftMargin: 6
        anchors.right: parent.right
        anchors.rightMargin: btn.showLabel ? 52 : 16
        anchors.verticalCenter: parent.verticalCenter
        visible: opacity > 0.01
        opacity: btn.showLabel ? (btn.dimmed ? 0.5 : 1.0) : 0.0
        scale: btn.showLabel ? 1.0 : 0.4
        transformOrigin: Item.Left
        transform: Translate {
            x: btn.showLabel ? 0 : -14
            Behavior on x {
                enabled: btn.appTheme.animate
                SpringAnimation {
                    spring: btn.appTheme.springFast
                    damping: btn.appTheme.springFastDamping
                }
            }
        }
        Behavior on opacity {
            enabled: btn.appTheme.animate
            NumberAnimation {
                duration: 160
            }
        }
        Behavior on scale {
            enabled: btn.appTheme.animate
            SpringAnimation {
                spring: btn.appTheme.springFast
                damping: btn.appTheme.springFastDamping
            }
        }
        text: btn.label
        color: btn.selected ? btn.appTheme.primaryContainerFg : (mouse.containsMouse ? btn.appTheme.textMain : btn.appTheme.textMuted)
        font.pixelSize: btn.appTheme.fs(13)
        font.bold: btn.selected
        font.weight: btn.appTheme.fw(btn.selected)
        font.family: btn.appTheme.fontFamily
        elide: Text.ElideRight
    }

    DropArea {
        id: drop
        anchors.fill: parent
        enabled: btn.dropPath.length > 0 || btn.acceptsTrashDrop
        keys: ["text/uri-list"]
        onDropped: function (d) {
            if (typeof btn.dropEvaluator !== "function")
                return;
            var res = btn.dropEvaluator(d);
            if (!res || !res.paths || res.paths.length === 0)
                return;
            d.accept(res.asCopy ? Qt.CopyAction : Qt.MoveAction);
            btn.filesDropped(res.paths, res.asCopy, d);
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
        onEntered: {
            if (btn.showLabel)
                return;
            var tip = (btn.showBroom && btn.overBroom) ? qsTr("Empty Trash") : (btn.connected ? (btn.label + " · " + qsTr("Connected")) : btn.label);
            if (tip.length > 0)
                btn.tooltipShowRequested(btn, tip);
        }
        onExited: btn.tooltipHideRequested(btn)
        onPositionChanged: {
            if (!btn.showBroom)
                return;
            btn.tooltipUpdateRequested(btn, btn.overBroom ? qsTr("Empty Trash") : btn.label);
        }
        onClicked: function (m) {
            if (m.button === Qt.RightButton)
                btn.contextMenuRequested(mouse, m.x, m.y);
            else if (m.button === Qt.MiddleButton)
                btn.middleClicked();
            else if (btn.showBroom && m.x >= iconBox.x && m.x <= iconBox.x + iconBox.width)
                btn.emptyTrashRequested();
            else
                btn.clicked();
        }
    }
}
