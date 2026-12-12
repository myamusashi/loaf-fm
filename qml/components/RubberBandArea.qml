pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Core
import Loaf.Theme

// Shared rubber-band marquee + auto-scroll MouseArea used by Grid, Grouped Grid, and List views.
MouseArea {
    id: bgMouse

    required property Theme appTheme
    required property LoafEngine engineModel
    required property Flickable flickable
    property color bandColor: appTheme.selectionBox
    property bool respectOriginY: false

    property real sx: 0
    property real sy: 0
    property real pointerY: 0
    property bool active: false
    property bool justDragged: false

    signal backgroundPressed
    signal bandRectChanged(real x, real y, real w, real h)
    signal emptyRightClicked(real sceneX, real sceneY)
    signal emptyLeftClicked(real mouseX, real mouseY, int modifiers)
    signal emptyDoubleClicked(real mouseX, real mouseY, int button)

    parent: flickable.contentItem
    width: Math.max(flickable.width, flickable.contentWidth)
    height: Math.max(flickable.height + flickable.contentY, flickable.contentHeight)
    z: -1
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    preventStealing: appTheme.dragAction === "select"

    function updateBand(mx: real, my: real): void {
        var x = Math.min(sx, mx);
        var y = Math.min(sy, my);
        var w = Math.abs(mx - sx);
        var h = Math.abs(my - sy);
        bandRect.x = x;
        bandRect.y = y;
        bandRect.width = w;
        bandRect.height = h;
        bgMouse.bandRectChanged(x, y, w, h);
    }

    onPressed: function (mouse) {
        bgMouse.backgroundPressed();
        if (mouse.button !== Qt.LeftButton || bgMouse.appTheme.dragAction !== "select")
            return;
        sx = mouse.x;
        sy = mouse.y;
        pointerY = mouse.y - bgMouse.flickable.contentY;
        active = false;
        bgMouse.engineModel.begin_band_selection(!!(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)));
    }
    onPositionChanged: function (mouse) {
        if (bgMouse.appTheme.dragAction !== "select" || !(mouse.buttons & Qt.LeftButton))
            return;
        pointerY = mouse.y - bgMouse.flickable.contentY;
        if (!active && (Math.abs(mouse.x - sx) + Math.abs(mouse.y - sy)) > 6) {
            active = true;
            bandRect.visible = true;
        }
        if (active)
            updateBand(mouse.x, mouse.y);
    }
    onReleased: {
        if (active) {
            active = false;
            bandRect.visible = false;
            justDragged = true;
            resetDragged.restart();
        }
        bgMouse.engineModel.end_band_selection();
    }
    onCanceled: {
        active = false;
        bandRect.visible = false;
        bgMouse.engineModel.end_band_selection();
    }
    onClicked: function (mouse) {
        if (justDragged)
            return;
        if (mouse.button === Qt.RightButton) {
            var pt = mapToItem(Window.contentItem, mouse.x, mouse.y);
            bgMouse.emptyRightClicked(pt.x, pt.y);
        } else {
            bgMouse.emptyLeftClicked(mouse.x, mouse.y, mouse.modifiers);
        }
    }
    onDoubleClicked: function (mouse) {
        bgMouse.emptyDoubleClicked(mouse.x, mouse.y, mouse.button);
    }

    Rectangle {
        id: bandRect
        parent: bgMouse.flickable.contentItem
        z: 100
        visible: false
        color: bgMouse.bandColor
        border.color: bgMouse.appTheme.primary
        border.width: 1.5
        radius: bgMouse.appTheme.radiusM
    }

    Timer {
        id: resetDragged
        interval: 60
        onTriggered: bgMouse.justDragged = false
    }

    // Scroll while dragging the band past the viewport edges.
    Timer {
        interval: 20
        repeat: true
        running: bgMouse.active
        onTriggered: {
            var fv = bgMouse.flickable;
            var my = fv.contentY + bgMouse.pointerY;
            var top = fv.contentY;
            var bottom = top + fv.height;
            var minY = bgMouse.respectOriginY ? fv.originY : 0;
            var maxY = minY + Math.max(0, fv.contentHeight - fv.height);
            if (my < top + 32 && fv.contentY > minY)
                fv.contentY = Math.max(minY, fv.contentY - 12);
            else if (my > bottom - 32 && fv.contentY < maxY)
                fv.contentY = Math.min(maxY, fv.contentY + 12);
            else
                return;
            bgMouse.updateBand(bgMouse.mouseX, fv.contentY + bgMouse.pointerY);
        }
    }
}
