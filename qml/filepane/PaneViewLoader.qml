import QtQuick
import Loaf.Theme

// Animated view Loader with deferred unload for switching between grid, grouped grid, and list views.
Loader {
    id: viewLoader

    required property Theme appTheme
    required property bool wantActive
    required property bool closing
    property bool animateTransition: true
    readonly property bool wantModel: !closing && (wantActive || visible)

    signal viewLoaded

    anchors.fill: parent
    z: 1
    visible: opacity > 0.01
    opacity: wantActive ? 1.0 : 0.0
    scale: wantActive ? 1.0 : 0.97
    enabled: visible
    active: false

    Component.onCompleted: {
        if (wantModel)
            active = true;
    }

    onWantModelChanged: {
        if (wantModel) {
            unloadTimer.stop();
            active = true;
        } else if (active) {
            unloadTimer.restart();
        }
    }

    onLoaded: viewLoaded()

    Behavior on opacity {
        enabled: viewLoader.animateTransition && viewLoader.appTheme.animate
        NumberAnimation {
            duration: 190
            easing.type: Easing.OutCubic
        }
    }

    Behavior on scale {
        enabled: viewLoader.animateTransition && viewLoader.appTheme.animate
        SpringAnimation {
            spring: viewLoader.appTheme.springFast
            damping: viewLoader.appTheme.springFastDamping
        }
    }

    Timer {
        id: unloadTimer
        interval: 80
        onTriggered: {
            if (!viewLoader.wantModel)
                viewLoader.active = false;
        }
    }
}
