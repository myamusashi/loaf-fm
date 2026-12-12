pragma ComponentBehavior: Bound

import QtQuick
import Loaf.Theme

// Lazy image/thumbnail preview body for QuickLook.
Item {
    id: root

    required property Theme appTheme
    required property var info
    property bool imageFailed: false
    readonly property int imageStatus: quickLookImage.status
    readonly property bool isBlankSentinel: quickLookImage.status === Image.Ready && quickLookImage.implicitWidth <= 1 && quickLookImage.implicitHeight <= 1

    onInfoChanged: root.imageFailed = false

    Image {
        id: quickLookImage
        anchors.fill: parent
        anchors.margins: 4
        source: root.info.kind === "image" ? ((root.imageFailed && root.info.thumb_id) ? ("image://thumb/" + root.info.thumb_id) : (root.info.image_url || "")) : ((root.info.kind === "thumbnail" || root.info.kind === "media") && root.info.thumb_id ? ("image://thumb/" + root.info.thumb_id) : "")
        sourceSize.width: 1024
        sourceSize.height: 1024
        onStatusChanged: if (status === Image.Error && root.info.kind === "image")
            root.imageFailed = true
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: true
        cache: true
    }

    Text {
        anchors.centerIn: parent
        visible: quickLookImage.status === Image.Error || root.isBlankSentinel
        text: qsTr("Could not render this image")
        color: root.appTheme.textMuted
        font.pixelSize: root.appTheme.fs(13)
    }
}
