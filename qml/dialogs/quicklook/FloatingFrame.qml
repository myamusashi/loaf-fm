import QtQuick
import Loaf.Theme

// Floating window chrome and 8-edge resize handles for Quick Look.
Item {
    id: frame

    required property Theme appTheme
    required property bool fixedMode

    signal resizeStarted(bool fromLeft, bool fromRight, bool fromTop, bool fromBottom, real dx, real dy)
    signal resizeMoved(bool fromLeft, bool fromRight, bool fromTop, bool fromBottom, real dx, real dy)

    component ResizeEdge: Item {
        id: edge
        property bool fromLeft: false
        property bool fromRight: false
        property bool fromTop: false
        property bool fromBottom: false
        readonly property int resizeCursor: (fromLeft || fromRight) && (fromTop || fromBottom) ? (((fromLeft && fromTop) || (fromRight && fromBottom)) ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor) : ((fromLeft || fromRight) ? Qt.SizeHorCursor : Qt.SizeVerCursor)

        DragHandler {
            target: null
            acceptedButtons: Qt.LeftButton
            enabled: !frame.fixedMode
            onActiveChanged: {
                if (active)
                    frame.resizeStarted(edge.fromLeft, edge.fromRight, edge.fromTop, edge.fromBottom, translation.x, translation.y);
            }
            onTranslationChanged: {
                if (active)
                    frame.resizeMoved(edge.fromLeft, edge.fromRight, edge.fromTop, edge.fromBottom, translation.x, translation.y);
            }
        }
        HoverHandler {
            cursorShape: frame.fixedMode ? Qt.ArrowCursor : edge.resizeCursor
        }
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 3
        anchors.bottomMargin: -3
        radius: frame.appTheme.radiusL
        color: frame.appTheme.shadow
    }

    Rectangle {
        anchors.fill: parent
        radius: frame.appTheme.radiusL
        color: frame.appTheme.menuSurface
        border.color: frame.appTheme.outlineAlpha(frame.appTheme.borderSubtle)
        border.width: 1
    }

    Repeater {
        model: [
            {
                l: false,
                r: false,
                t: true,
                b: false
            },
            {
                l: false,
                r: false,
                t: false,
                b: true
            },
            {
                l: true,
                r: false,
                t: false,
                b: false
            },
            {
                l: false,
                r: true,
                t: false,
                b: false
            },
            {
                l: true,
                r: false,
                t: true,
                b: false
            },
            {
                l: false,
                r: true,
                t: true,
                b: false
            },
            {
                l: true,
                r: false,
                t: false,
                b: true
            },
            {
                l: false,
                r: true,
                t: false,
                b: true
            }
        ]
        delegate: ResizeEdge {
            required property var modelData
            visible: !frame.fixedMode
            fromLeft: modelData.l
            fromRight: modelData.r
            fromTop: modelData.t
            fromBottom: modelData.b
            readonly property bool corner: (fromLeft || fromRight) && (fromTop || fromBottom)
            x: fromRight ? (frame.width - width) : (fromLeft ? 0 : 12)
            y: fromBottom ? (frame.height - height) : (fromTop ? 0 : 12)
            width: corner ? 14 : ((fromLeft || fromRight) ? 12 : Math.max(0, frame.width - 24))
            height: corner ? 14 : ((fromTop || fromBottom) ? 12 : Math.max(0, frame.height - 24))
        }
    }
}
