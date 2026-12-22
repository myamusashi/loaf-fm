pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Theme
import Loaf.FilePane as FilePane
import Loaf.Settings as Settings
import Loaf.App.Pc as Pc

// Main content stage hosting single/split FilePanes, lazy SettingsView, and lazy PCView.
Item {
    id: stage

    required property Theme appTheme
    required property string activeView
    required property bool splitView
    required property var activePane
    required property bool keyboardNavActive
    required property Item keyForwardTarget
    required property bool settingsOpened
    required property int settingsTab
    required property string settingsSearchQuery
    required property bool pcOpened

    readonly property alias pane0: pane0
    readonly property alias pane1Loader: pane1Loader
    readonly property alias settingsLoader: settingsLoader
    readonly property alias pcLoader: pcLoader

    signal activePaneRequested(var pane)
    signal splitLoaded
    signal settingsTabSelected(int tabIndex)
    signal settingsSearchCleared
    signal openNetworkEditorRequested(var profile)
    signal removeNetworkDriveRequested(string profileId, string label)

    Item {
        id: paneRow
        readonly property real gap: 14
        // 0 = single pane, 1 = two equal panes
        property real split: stage.splitView ? 1 : 0
        readonly property real rightWidth: Math.max(0, Math.round((width - gap) / 2 * split))
        readonly property real leftWidth: width - (rightWidth > 0 ? rightWidth + gap * Math.min(1, split) : 0)

        anchors.fill: parent
        visible: stage.activeView === "files"

        Behavior on split {
            enabled: stage.appTheme.animate
            SpringAnimation {
                spring: stage.appTheme.springFast
                damping: stage.appTheme.springFastDamping
                epsilon: 0.002
            }
        }

        Rectangle {
            id: pane0Container
            x: 0
            width: paneRow.leftWidth
            height: parent.height
            radius: stage.appTheme.radiusXl
            color: stage.appTheme.backdropSurface(stage.appTheme.surfaceContainerLow)
            clip: true
            border.width: (stage.splitView && stage.activePane === pane0) ? 2 : (stage.keyboardNavActive ? 2 : 1)
            border.color: (stage.splitView && stage.activePane === pane0) ? stage.appTheme.primary : (stage.keyboardNavActive ? stage.appTheme.primary : stage.appTheme.outlineAlpha(stage.appTheme.outlineVariant))

            Behavior on border.color {
                enabled: stage.appTheme.animate
                ColorAnimation {
                    duration: stage.appTheme.durationFast
                }
            }
            Behavior on border.width {
                enabled: stage.appTheme.animate
                NumberAnimation {
                    duration: stage.appTheme.durationFast
                }
            }

            FilePane.View {
                id: pane0
                anchors.fill: parent
                anchors.margins: 14
                isActive: stage.activePane === pane0
                Keys.forwardTo: stage.keyForwardTarget ? [stage.keyForwardTarget] : []
                opacity: stage.splitView && !isActive ? 0.90 : 1.0
                onActivated: stage.activePaneRequested(pane0)
            }
        }

        Rectangle {
            id: pane1Container
            x: paneRow.width - width
            width: paneRow.rightWidth
            height: parent.height
            visible: width > 2
            opacity: Math.min(1, paneRow.split * 1.6)
            radius: stage.appTheme.radiusXl
            color: stage.appTheme.backdropSurface(stage.appTheme.surfaceContainerLow)
            clip: true
            border.width: (stage.splitView && pane1Loader.item && stage.activePane === pane1Loader.item) ? 2 : 1
            border.color: (stage.splitView && pane1Loader.item && stage.activePane === pane1Loader.item) ? stage.appTheme.primary : stage.appTheme.outlineAlpha(stage.appTheme.outlineVariant)

            Behavior on border.color {
                enabled: stage.appTheme.animate
                ColorAnimation {
                    duration: stage.appTheme.durationFast
                }
            }
            Behavior on border.width {
                enabled: stage.appTheme.animate
                NumberAnimation {
                    duration: stage.appTheme.durationFast
                }
            }

            Loader {
                id: pane1Loader
                readonly property bool wantPane: stage.splitView || pane1Container.visible

                // Keep the pane at its full width while the container animates, so
                // the contents slide in rather than reflow.
                x: 14
                y: 14
                width: Math.max(0, Math.round((paneRow.width - paneRow.gap) / 2) - 28)
                height: parent.height - 28
                active: false

                Component.onCompleted: {
                    if (wantPane)
                        active = true;
                }
                onWantPaneChanged: {
                    if (wantPane) {
                        pane1Unload.stop();
                        active = true;
                    } else if (active) {
                        pane1Unload.restart();
                    }
                }
                onLoaded: stage.splitLoaded()

                Timer {
                    id: pane1Unload
                    interval: 80
                    onTriggered: {
                        if (!pane1Loader.wantPane)
                            pane1Loader.active = false;
                    }
                }

                sourceComponent: FilePane.View {
                    id: pane1
                    closing: !pane1Loader.wantPane
                    isActive: stage.activePane === pane1
                    Keys.forwardTo: stage.keyForwardTarget ? [stage.keyForwardTarget] : []
                    opacity: !isActive ? 0.90 : 1.0
                    onActivated: stage.activePaneRequested(pane1)
                }
            }
        }
    }

    Rectangle {
        id: settingsContainer
        anchors.fill: parent
        radius: stage.appTheme.radiusXl
        color: stage.appTheme.backdropSurface(stage.appTheme.surfaceContainerLow)
        clip: true
        visible: opacity > 0.01
        opacity: stage.activeView === "settings" ? 1.0 : 0.0

        Behavior on opacity {
            enabled: stage.appTheme.animate
            NumberAnimation {
                duration: 200
                easing.type: Easing.OutCubic
            }
        }

        // Built on first open: keeps startup and memory light.
        Loader {
            id: settingsLoader
            anchors.fill: parent
            anchors.margins: 22
            active: stage.settingsOpened
            sourceComponent: Settings.View {
                id: settingsView
                searchQuery: stage.settingsSearchQuery
                Component.onCompleted: activeTab = stage.settingsTab
                onActiveTabChanged: stage.settingsTabSelected(activeTab)
                onSearchCleared: stage.settingsSearchCleared()
                onOpenNetworkEditorRequested: function (p) {
                    stage.openNetworkEditorRequested(p);
                }
                onRemoveNetworkDriveRequested: function (id, l) {
                    stage.removeNetworkDriveRequested(id, l);
                }
            }
        }
    }

    Rectangle {
        id: pcContainer
        anchors.fill: parent
        radius: stage.appTheme.radiusXl
        color: stage.appTheme.backdropSurface(stage.appTheme.surfaceContainerLow)
        clip: true
        visible: opacity > 0.01
        opacity: stage.activeView === "pc" ? 1.0 : 0.0

        Behavior on opacity {
            enabled: stage.appTheme.animate
            NumberAnimation {
                duration: 200
                easing.type: Easing.OutCubic
            }
        }

        Loader {
            id: pcLoader
            anchors.fill: parent
            anchors.margins: 22
            active: stage.pcOpened
            sourceComponent: Pc.View {
                id: pcView
            }
        }
    }
}
