pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtMultimedia
import M3Shapes
import Loaf.Theme
import Loaf.Shaders
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Lazily-loaded playable media preview (video, GIF, audio) so QtMultimedia is never loaded at startup.
Item {
    id: root

    property Theme appTheme: null
    property var info: ({})
    property bool popupVisible: false
    property real popupHeight: 580
    property real mediaAspect: 16 / 9

    signal aspectDetected(real aspect)

    readonly property bool isVideo: root.info.kind === "video"
    readonly property bool isGif: root.info.kind === "gif"
    readonly property bool isAudio: root.info.kind === "audio"
    readonly property bool playingNow: root.isGif ? gifImage.playing : (mediaPlayer.playbackState === MediaPlayer.PlayingState)
    readonly property int mediaPos: root.isGif ? gifImage.currentFrame : mediaPlayer.position
    readonly property int mediaDur: root.isGif ? Math.max(1, gifImage.frameCount - 1) : Math.max(1, mediaPlayer.duration)
    readonly property real mediaProgressValue: Math.max(0, Math.min(1, root.mediaPos / Math.max(1, root.mediaDur)))

    function stopMedia() {
        aspectRetry.running = false;
        if (mediaPlayer.playbackState !== MediaPlayer.StoppedState)
            mediaPlayer.stop();
        if (previewPlayer.playbackState !== MediaPlayer.StoppedState)
            previewPlayer.stop();
        gifImage.playing = false;
    }

    function loadMedia() {
        stopMedia();
        gifImage.source = "";
        gifImage.currentFrame = 0;
        mediaPlayer.source = "";
        previewPlayer.source = "";
        if (root.isVideo || root.isAudio) {
            mediaPlayer.source = root.info.media_url || "";
            audioOutput.muted = root.isVideo;
            audioOutput.volume = 0.8;
            mediaPlayer.play();
            if (root.isVideo) {
                previewPlayer.source = root.info.media_url || "";
                aspectRetry.ticks = 0;
                aspectRetry.running = true;
            }
        } else if (root.isGif) {
            gifImage.source = root.info.media_url || root.info.image_url || "";
            gifImage.playing = true;
        }
    }

    function togglePlayback() {
        if (root.isGif) {
            gifImage.playing = !gifImage.playing;
            return;
        }
        if (mediaPlayer.playbackState === MediaPlayer.PlayingState)
            mediaPlayer.pause();
        else
            mediaPlayer.play();
    }

    function seekTo(ratio) {
        var r = Math.max(0, Math.min(1, ratio));
        if (root.isGif)
            gifImage.currentFrame = Math.round(r * Math.max(0, gifImage.frameCount - 1));
        else
            mediaPlayer.position = Math.round(r * Math.max(0, mediaPlayer.duration));
    }

    onInfoChanged: loadMedia()
    Component.onCompleted: loadMedia()
    Component.onDestruction: stopMedia()

    MediaPlayer {
        id: mediaPlayer
        source: ""
        audioOutput: AudioOutput {
            id: audioOutput
            muted: true
            volume: 0.8
        }
        videoOutput: videoOutput
        onMetaDataChanged: videoOutput.syncAspect()
        onTracksChanged: videoOutput.syncAspect()
        onPlaybackStateChanged: videoOutput.syncAspect()
        onDurationChanged: videoOutput.syncAspect()
        onHasVideoChanged: videoOutput.syncAspect()
    }

    MediaPlayer {
        id: previewPlayer
        source: ""
        audioOutput: AudioOutput {
            muted: true
            volume: 0
        }
        videoOutput: mediaControls.previewVideoOutput
    }

    Timer {
        id: aspectRetry
        interval: 200
        repeat: true
        property int ticks: 0
        onTriggered: {
            ticks++;
            videoOutput.syncAspect();
            if (ticks > 30 || !root.popupVisible || !root.isVideo)
                running = false;
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 6

        Item {
            id: mediaFrame
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(120, Math.min(width / Math.max(0.1, root.mediaAspect), Math.max(120, root.popupHeight - 150)))

            Rectangle {
                id: mediaMaskRect
                anchors.fill: parent
                radius: root.appTheme.radiusM
                visible: !mediaSurfaceMask.useSoftwareFallback
            }

            Item {
                id: mediaSurface
                anchors.fill: parent

                Rectangle {
                    anchors.fill: parent
                    color: root.isAudio ? root.appTheme.surfaceContainerHigh : "#000000"
                }

                Item {
                    id: audioDisc
                    visible: root.isAudio
                    anchors.fill: parent
                    scale: mediaPress.pressed ? 0.96 : (mediaPress.containsMouse ? 1.02 : 1.0)
                    Behavior on scale {
                        enabled: root.appTheme.animate
                        SpringAnimation {
                            spring: root.appTheme.springFast
                            damping: root.appTheme.springFastDamping
                        }
                    }

                    MaterialShape {
                        id: audioShape
                        anchors.centerIn: parent
                        width: Math.min(parent.width, parent.height) * 0.62
                        height: width
                        shape: mediaPress.pressed ? MaterialShape.Cookie9Sided : (mediaPress.containsMouse ? MaterialShape.Sunny : MaterialShape.Cookie12Sided)
                        animationDuration: root.appTheme.animate ? 350 : 0
                        color: root.appTheme.primaryContainer
                        rotation: 0

                        NumberAnimation on rotation {
                            from: 0
                            to: 360
                            duration: 18000
                            loops: Animation.Infinite
                            running: root.popupVisible && root.isAudio && root.appTheme.animate
                            paused: !root.playingNow
                        }
                    }

                    Item {
                        id: audioCoverFrame
                        anchors.centerIn: audioShape
                        width: audioShape.width * 0.86
                        height: width
                        rotation: audioShape.rotation
                        readonly property bool hasCover: audioCoverImg.status === Image.Ready && audioCoverImg.implicitWidth > 1 && audioCoverImg.implicitHeight > 1
                        visible: !!(root.info.thumb_id && String(root.info.thumb_id).length > 0) && hasCover

                        MaterialShape {
                            id: audioCoverMaskShape
                            anchors.fill: parent
                            shape: audioShape.shape
                            animationDuration: root.appTheme.animate ? 350 : 0
                            visible: !audioCoverAlphaMask.useSoftwareFallback
                        }

                        Image {
                            id: audioCoverImg
                            anchors.fill: parent
                            source: root.isAudio && root.info.thumb_id ? ("image://thumb/" + root.info.thumb_id) : ""
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            cache: false
                            smooth: true
                            mipmap: true
                            sourceSize.width: 512
                            sourceSize.height: 512
                        }

                        AlphaMask {
                            id: audioCoverAlphaMask
                            anchors.fill: parent
                            sourceItem: audioCoverImg
                            maskItem: audioCoverMaskShape
                            lowPower: root.appTheme.lowPower
                        }
                    }

                    Loaf.Icon {
                        anchors.centerIn: audioShape
                        visible: !audioCoverFrame.visible
                        name: "music-note"
                        size: Math.max(40, audioShape.width * 0.28)
                        color: root.appTheme.primary
                    }

                    Column {
                        anchors.top: audioShape.bottom
                        anchors.topMargin: 14
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: Math.min(parent.width - 40, 420)
                        spacing: 4
                        visible: root.isAudio

                        Text {
                            width: parent.width
                            visible: !!(root.info.title && String(root.info.title).length > 0)
                            text: root.info.title || ""
                            color: root.appTheme.textMain
                            font.pixelSize: root.appTheme.fs(15)
                            font.bold: true
                            font.family: root.appTheme.fontFamily
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            readonly property string subtitleText: {
                                var parts = [];
                                if (root.info.artist && String(root.info.artist).length > 0)
                                    parts.push(String(root.info.artist));
                                if (root.info.album && String(root.info.album).length > 0)
                                    parts.push(String(root.info.album));
                                return parts.join(" · ");
                            }
                            visible: subtitleText.length > 0
                            text: subtitleText
                            color: root.appTheme.textMuted
                            font.pixelSize: root.appTheme.fs(12)
                            font.family: root.appTheme.fontFamily
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                        }
                    }
                }

                VideoOutput {
                    id: videoOutput
                    anchors.fill: parent
                    visible: root.isVideo
                    fillMode: VideoOutput.PreserveAspectFit

                    function syncAspect() {
                        if (root.isVideo && sourceRect.width > 0 && sourceRect.height > 0)
                            root.aspectDetected(sourceRect.width / sourceRect.height);
                    }

                    onSourceRectChanged: syncAspect()
                    Component.onCompleted: syncAspect()
                }

                AnimatedImage {
                    id: gifImage
                    anchors.fill: parent
                    visible: root.isGif
                    fillMode: Image.PreserveAspectFit
                    playing: false
                    cache: true
                    asynchronous: true
                    onStatusChanged: {
                        if (status === Image.Ready && root.isGif && implicitWidth > 0 && implicitHeight > 0)
                            root.aspectDetected(implicitWidth / implicitHeight);
                    }
                }
            }

            AlphaMask {
                id: mediaSurfaceMask
                anchors.fill: parent
                sourceItem: mediaSurface
                maskItem: mediaMaskRect
                lowPower: root.appTheme.lowPower
            }

            MouseArea {
                id: mediaPress
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.togglePlayback()
            }

            Rectangle {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 10
                radius: height / 2
                color: Qt.rgba(0, 0, 0, 0.55)
                border.color: Qt.rgba(1, 1, 1, 0.10)
                border.width: 1
                implicitWidth: timeChipText.implicitWidth + 16
                implicitHeight: 24
                width: implicitWidth
                height: implicitHeight
                z: 2

                Text {
                    id: timeChipText
                    anchors.centerIn: parent
                    text: root.isGif ? ((gifImage.currentFrame + 1) + " / " + Math.max(1, gifImage.frameCount)) : (mediaControls.formatTime(mediaPlayer.position) + " / " + mediaControls.formatTime(Math.max(0, mediaPlayer.duration)))
                    color: "#FFFFFF"
                    font.pixelSize: root.appTheme.fs(11)
                    font.family: root.appTheme.fontFamily
                    font.bold: true
                }
            }
        }

        MediaControls {
            id: mediaControls
            Layout.fillWidth: true
            Layout.leftMargin: 2
            Layout.rightMargin: 2
            appTheme: root.appTheme
            popupVisible: root.popupVisible
            isVideo: root.isVideo
            isGif: root.isGif
            isAudio: root.isAudio
            playingNow: root.playingNow
            mediaProgress: root.mediaProgressValue
            mediaAspect: root.mediaAspect
            durationMs: Math.max(0, mediaPlayer.duration)
            gifFrameCount: Math.max(1, gifImage.frameCount)
            gifSource: root.isGif ? String(root.info.media_url || root.info.image_url || "") : ""
            hasAudio: mediaPlayer.hasAudio
            audioMuted: audioOutput.muted
            audioVolume: audioOutput.volume
            onTogglePlaybackRequested: root.togglePlayback()
            onSeekRequested: function (ratio) {
                root.seekTo(ratio);
            }
            onHoverBucketChanged: function (bucket) {
                if (root.isVideo) {
                    previewPlayer.position = bucket * 1000;
                    previewPlayer.pause();
                }
            }
            onVolumeChangedRequested: function (vol, muted) {
                audioOutput.volume = vol;
                audioOutput.muted = muted;
            }
            onToggleMuteRequested: {
                if (audioOutput.muted) {
                    audioOutput.muted = false;
                    if (audioOutput.volume <= 0)
                        audioOutput.volume = 0.6;
                } else {
                    audioOutput.muted = true;
                }
            }
        }
    }
}
