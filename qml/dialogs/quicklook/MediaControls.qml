pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtMultimedia
import Loaf.Theme
import Loaf.Shaders
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Media playback transport bar: play/pause, GPU wavy seekbar with hover preview, and hover-expandable volume control.
RowLayout {
    id: root

    required property Theme appTheme
    required property bool popupVisible
    required property bool isVideo
    required property bool isGif
    required property bool isAudio
    required property bool playingNow
    required property real mediaProgress
    required property real mediaAspect
    required property int durationMs
    required property int gifFrameCount
    required property string gifSource
    required property bool hasAudio
    required property bool audioMuted
    required property real audioVolume

    readonly property alias previewVideoOutput: previewVideoOutputItem
    readonly property bool hoverSeeking: seekBar.hoverActive

    signal togglePlaybackRequested
    signal seekRequested(real ratio)
    signal hoverBucketChanged(int bucket)
    signal volumeChangedRequested(real volume, bool muted)
    signal toggleMuteRequested

    spacing: 8

    function formatTime(ms) {
        var total = Math.max(0, Math.floor(ms / 1000));
        var m = Math.floor(total / 60);
        var s = total % 60;
        return m + ":" + (s < 10 ? "0" : "") + s;
    }

    TopIconButton {
        iconName: root.playingNow ? "pause" : "play"
        accessibleName: root.playingNow ? qsTr("Pause") : qsTr("Play")
        onClicked: root.togglePlaybackRequested()
    }

    Item {
        id: seekBar
        Layout.fillWidth: true
        Layout.preferredHeight: 34

        property real phase: 0
        property bool seeking: false
        property real seekRatio: root.mediaProgress
        property real hoverRatio: 0
        readonly property bool hoverActive: seekMouse.containsMouse || seeking
        readonly property real displayRatio: seeking ? seekRatio : root.mediaProgress
        property int hoverBucket: -1

        function ratioFromX(mouseX) {
            return Math.max(0, Math.min(1, mouseX / Math.max(1, width)));
        }

        function previewTextAt(ratio) {
            if (root.isGif) {
                const frame = Math.round(Math.max(0, Math.min(1, ratio)) * Math.max(0, root.gifFrameCount - 1));
                return (frame + 1) + " / " + Math.max(1, root.gifFrameCount);
            }
            return root.formatTime(Math.max(0, Math.round(ratio * Math.max(0, root.durationMs))));
        }

        function updatePreview(ratio) {
            hoverRatio = Math.max(0, Math.min(1, ratio));
            var bucket = root.isGif ? Math.round(hoverRatio * Math.max(0, root.gifFrameCount - 1)) : Math.floor(hoverRatio * Math.max(0, root.durationMs) / 1000);
            if (bucket === hoverBucket)
                return;
            hoverBucket = bucket;
            if (root.isGif)
                previewGif.currentFrame = bucket;
            else if (root.isVideo)
                root.hoverBucketChanged(bucket);
        }

        NumberAnimation on phase {
            from: 0
            to: Math.PI * 2
            duration: 1400
            loops: Animation.Infinite
            running: root.appTheme.animate && root.popupVisible && root.playingNow
        }

        WavyUsageBar {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            height: 20
            value: seekBar.displayRatio
            barColor: root.appTheme.primary
            trackColor: root.appTheme.surfaceContainerHighest
            thickness: 4
            amplitude: (root.appTheme.animate && root.playingNow) ? 3.0 : 0.0
            wavelength: 18
            phase: seekBar.phase
            lowPower: root.appTheme.lowPower
        }

        Rectangle {
            readonly property real trackStart: 6
            readonly property real trackSpan: Math.max(1, seekBar.width - 12)
            width: seekMouse.pressed ? 5 : 4
            height: seekMouse.pressed ? 22 : 18
            radius: width / 2
            color: root.appTheme.primary
            y: (seekBar.height - height) / 2
            x: Math.max(trackStart, Math.min(seekBar.width - 6, trackStart + trackSpan * seekBar.displayRatio)) - width / 2
        }

        Rectangle {
            id: seekPreview
            visible: seekBar.hoverActive
            z: 10
            radius: root.appTheme.radiusM
            color: root.appTheme.surfaceContainerHigh
            border.color: root.appTheme.outlineAlpha(root.appTheme.borderSubtle)
            border.width: 1
            width: root.isAudio ? (seekPreviewText.implicitWidth + 24) : 172
            height: previewColumn.implicitHeight + 12
            y: -height - 8
            x: {
                var px = 6 + (seekBar.width - 12) * seekBar.hoverRatio;
                return Math.max(0, Math.min(seekBar.width - width, px - width / 2));
            }

            Column {
                id: previewColumn
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 6
                spacing: root.isAudio ? 0 : 6
                width: parent.width - 12

                Item {
                    visible: !root.isAudio
                    width: parent.width
                    height: visible ? Math.round(width / Math.max(0.1, root.mediaAspect)) : 0

                    Rectangle {
                        id: previewMask
                        anchors.fill: parent
                        radius: 10
                        visible: !previewAlphaMask.useSoftwareFallback
                    }

                    Item {
                        id: previewSurface
                        anchors.fill: parent

                        Rectangle {
                            anchors.fill: parent
                            color: "#000000"
                        }

                        VideoOutput {
                            id: previewVideoOutputItem
                            anchors.fill: parent
                            visible: root.isVideo
                            fillMode: VideoOutput.PreserveAspectFit
                        }

                        AnimatedImage {
                            id: previewGif
                            anchors.fill: parent
                            visible: root.isGif
                            source: root.isGif ? root.gifSource : ""
                            playing: false
                            fillMode: Image.PreserveAspectFit
                            cache: true
                            asynchronous: true
                        }
                    }

                    AlphaMask {
                        id: previewAlphaMask
                        anchors.fill: parent
                        sourceItem: previewSurface
                        maskItem: previewMask
                        lowPower: root.appTheme.lowPower
                    }
                }

                Text {
                    id: seekPreviewText
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: seekBar.previewTextAt(seekBar.hoverRatio)
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(11)
                    font.family: root.appTheme.fontFamily
                    font.bold: true
                }
            }
        }

        MouseArea {
            id: seekMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onPressed: function (mouse) {
                seekBar.seeking = true;
                seekBar.hoverBucket = -1;
                seekBar.updatePreview(seekBar.ratioFromX(mouse.x));
                seekBar.seekRatio = seekBar.hoverRatio;
            }
            onPositionChanged: function (mouse) {
                if (seekBar.hoverActive || pressed)
                    seekBar.updatePreview(seekBar.ratioFromX(mouse.x));
                if (pressed)
                    seekBar.seekRatio = seekBar.hoverRatio;
            }
            onReleased: function (mouse) {
                var ratio = seekBar.ratioFromX(mouse.x);
                seekBar.updatePreview(ratio);
                seekBar.seeking = false;
                root.seekRequested(ratio);
            }
            onCanceled: {
                seekBar.seeking = false;
                seekBar.seekRatio = root.mediaProgress;
                seekBar.hoverBucket = -1;
            }
            onExited: {
                if (!pressed)
                    seekBar.hoverBucket = -1;
            }
        }
    }

    Item {
        id: volumeArea
        visible: root.isVideo || root.isAudio
        Layout.preferredHeight: 36
        Layout.preferredWidth: volumeLayout.implicitWidth
        implicitWidth: volumeLayout.implicitWidth

        readonly property bool expanded: root.hasAudio && (volumeHover.containsMouse || muteMouse.containsMouse || volumeSliderMouse.pressed || volumeSliderMouse.containsMouse)

        MouseArea {
            id: volumeHover
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
        }

        RowLayout {
            id: volumeLayout
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4

            Item {
                visible: root.hasAudio
                Layout.preferredWidth: volumeArea.expanded ? 100 : 0
                Layout.preferredHeight: 32
                opacity: volumeArea.expanded ? 1.0 : 0.0
                clip: true

                Behavior on Layout.preferredWidth {
                    enabled: root.appTheme.animate
                    NumberAnimation {
                        duration: root.appTheme.durationNormal
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on opacity {
                    enabled: root.appTheme.animate
                    NumberAnimation {
                        duration: root.appTheme.durationFast
                    }
                }

                Rectangle {
                    id: volumeTrack
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    height: 6
                    radius: 3
                    color: root.appTheme.surfaceContainerHighest

                    readonly property real effectiveVolume: root.audioMuted ? 0 : Math.max(0, Math.min(1, root.audioVolume))

                    Rectangle {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        width: parent.width * parent.effectiveVolume
                        radius: 3
                        color: root.appTheme.primary
                    }

                    Rectangle {
                        width: 14
                        height: 14
                        radius: 7
                        color: root.appTheme.primary
                        y: (parent.height - height) / 2
                        x: Math.max(0, Math.min(parent.width - width, parent.width * parent.effectiveVolume - width / 2))
                    }
                }

                MouseArea {
                    id: volumeSliderMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    function setVolume(mouseX) {
                        var localX = mapToItem(volumeTrack, mouseX, 0).x;
                        var v = Math.max(0, Math.min(1, localX / Math.max(1, volumeTrack.width)));
                        root.volumeChangedRequested(v, v <= 0);
                    }
                    onPressed: function (mouse) {
                        setVolume(mouse.x);
                    }
                    onPositionChanged: function (mouse) {
                        if (pressed)
                            setVolume(mouse.x);
                    }
                }
            }

            Item {
                implicitWidth: 36
                implicitHeight: 36
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                opacity: root.hasAudio ? 1.0 : 0.45

                Rectangle {
                    anchors.fill: parent
                    radius: muteMouse.pressed ? root.appTheme.scaledRadius(10) : root.appTheme.pillRadius(width, height)
                    color: muteMouse.pressed ? root.appTheme.secondaryContainer : (muteMouse.containsMouse ? root.appTheme.hoverOverlay : "transparent")
                    Behavior on radius {
                        enabled: root.appTheme.animate
                        SpringAnimation {
                            spring: root.appTheme.springFast
                            damping: root.appTheme.springFastDamping
                        }
                    }
                    Behavior on color {
                        enabled: root.appTheme.animate
                        ColorAnimation {
                            duration: root.appTheme.durationFast
                        }
                    }
                }

                Loaf.Icon {
                    anchors.centerIn: parent
                    name: root.hasAudio ? ((root.audioMuted || root.audioVolume === 0) ? "speaker-slash" : (root.audioVolume < 0.5 ? "speaker-low" : "speaker-high")) : "speaker-slash"
                    size: 18
                    color: root.appTheme.textMain
                }

                MouseArea {
                    id: muteMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: root.hasAudio ? Qt.PointingHandCursor : Qt.ArrowCursor
                    enabled: root.hasAudio
                    onClicked: root.toggleMuteRequested()
                }
            }
        }
    }
}
