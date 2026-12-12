pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Lazy PDF / EPUB document preview using async in-process MuPDF rendering (image://docpage/).
ListView {
    id: root

    required property Theme appTheme
    required property string docId
    required property int pageCount
    required property int pageMode

    signal pageAspectDetected(real aspect)

    property bool aspectLocked: false

    onDocIdChanged: {
        root.aspectLocked = false;
        positionViewAtBeginning();
    }

    clip: true
    spacing: 12
    boundsBehavior: Flickable.StopAtBounds
    model: root.pageCount > 0 ? Math.ceil(root.pageCount / Math.max(1, root.pageMode)) : 0
    ScrollBar.vertical: Loaf.ScrollBar {
        policy: ScrollBar.AsNeeded
    }

    delegate: Item {
        id: spreadItem
        required property int index
        readonly property int leftPage: index * root.pageMode + 1
        readonly property int rightPage: leftPage + 1
        readonly property int renderWidth: root.pageMode === 2 ? 900 : 1200

        width: root.width
        height: root.height

        Rectangle {
            anchors.fill: parent
            radius: root.appTheme.radiusM
            color: root.appTheme.surfaceContainerHigh
            border.color: root.appTheme.outlineAlpha(root.appTheme.separator)
            border.width: 1
            clip: true

            Row {
                anchors.fill: parent
                spacing: 0

                Item {
                    width: root.pageMode === 1 ? parent.width : parent.width / 2
                    height: parent.height

                    Image {
                        id: leftImg
                        anchors.fill: parent
                        anchors.margins: 1
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        asynchronous: true
                        cache: false
                        source: root.docId.length > 0 ? ("image://docpage/" + root.docId + "/" + spreadItem.leftPage + "/" + spreadItem.renderWidth) : ""
                        onStatusChanged: {
                            if (status === Image.Ready && implicitWidth > 0 && implicitHeight > 0 && !root.aspectLocked) {
                                root.aspectLocked = true;
                                root.pageAspectDetected(implicitWidth / implicitHeight);
                            }
                        }
                    }

                    Column {
                        anchors.centerIn: parent
                        visible: leftImg.status !== Image.Ready
                        spacing: 8
                        Loaf.Icon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            name: "file-pdf"
                            size: 28
                            color: root.appTheme.textMuted
                            opacity: 0.6
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: leftImg.status === Image.Error ? qsTr("Could not render page %1").arg(spreadItem.leftPage) : qsTr("Loading page %1").arg(spreadItem.leftPage)
                            color: root.appTheme.textMuted
                            font.pixelSize: root.appTheme.fs(12)
                            font.family: root.appTheme.fontFamily
                        }
                    }
                }

                Rectangle {
                    visible: root.pageMode === 2
                    width: 1
                    height: parent.height
                    color: root.appTheme.outlineAlpha(root.appTheme.separator)
                }

                Item {
                    visible: root.pageMode === 2
                    width: root.pageMode === 2 ? Math.max(0, parent.width / 2 - 1) : 0
                    height: parent.height

                    Image {
                        id: rightImg
                        anchors.fill: parent
                        anchors.margins: 1
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        asynchronous: true
                        cache: false
                        source: (root.docId.length > 0 && root.pageMode === 2 && spreadItem.rightPage <= root.pageCount) ? ("image://docpage/" + root.docId + "/" + spreadItem.rightPage + "/" + spreadItem.renderWidth) : ""
                    }

                    Column {
                        anchors.centerIn: parent
                        visible: rightImg.status !== Image.Ready && spreadItem.rightPage <= root.pageCount
                        spacing: 8
                        Loaf.Icon {
                            anchors.horizontalCenter: parent.horizontalCenter
                            name: "file-pdf"
                            size: 28
                            color: root.appTheme.textMuted
                            opacity: 0.6
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: rightImg.status === Image.Error ? qsTr("Could not render page %1").arg(spreadItem.rightPage) : qsTr("Loading page %1").arg(spreadItem.rightPage)
                            color: root.appTheme.textMuted
                            font.pixelSize: root.appTheme.fs(12)
                            font.family: root.appTheme.fontFamily
                        }
                    }
                }
            }
        }
    }
}
