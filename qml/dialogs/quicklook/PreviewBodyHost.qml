import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Quick Look title bar, drag handle, and preview content loader host.
ColumnLayout {
    id: bodyHost

    required property Theme appTheme
    required property var info
    required property bool fixedMode
    required property bool popupVisible
    required property real popupHeight
    required property string previewHtml
    required property var previewProperties
    required property int documentPageMode
    required property real mediaAspect
    required property bool isCode
    required property bool isMarkdown
    required property bool isPlayableMedia
    required property bool isFolder
    required property bool isDocument
    required property bool isImageKind
    required property bool isTextKind
    required property string headerIconName
    required property string fallbackIconName

    signal raiseRequested
    signal moveStarted(real dx, real dy)
    signal moveMoved(real dx, real dy)
    signal documentPageModeSelected(int mode)
    signal closeRequested
    signal aspectDetected(real aspect)
    signal pageAspectDetected(real aspect)
    signal linkRequested(string link)
    signal folderEntryActivated(string entryPath)

    spacing: 6

    function stopMedia() {
        if (mediaLoader.item && typeof mediaLoader.item.stopMedia === "function")
            mediaLoader.item.stopMedia();
    }

    TapHandler {
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressedChanged: if (pressed)
            bodyHost.raiseRequested()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        Loaf.Icon {
            name: bodyHost.headerIconName
            size: 22
            color: bodyHost.appTheme.primary
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1

            Text {
                Layout.fillWidth: true
                text: bodyHost.info.name || ""
                color: bodyHost.appTheme.textMain
                font.pixelSize: bodyHost.appTheme.fs(14)
                font.bold: true
                elide: Text.ElideMiddle
            }
            Text {
                Layout.fillWidth: true
                text: (bodyHost.info.size_str || "-") + "  ·  " + bodyHost.appTheme.relativeTime(bodyHost.info.modified || 0) + "  ·  " + (bodyHost.info.path || "")
                color: bodyHost.appTheme.textMuted
                font.pixelSize: bodyHost.appTheme.fs(11)
                elide: Text.ElideMiddle
            }

            DragHandler {
                target: null
                acceptedButtons: Qt.LeftButton
                enabled: !bodyHost.fixedMode
                onActiveChanged: {
                    if (active)
                        bodyHost.moveStarted(translation.x, translation.y);
                }
                onTranslationChanged: {
                    if (active)
                        bodyHost.moveMoved(translation.x, translation.y);
                }
            }
            HoverHandler {
                cursorShape: bodyHost.fixedMode ? Qt.ArrowCursor : Qt.SizeAllCursor
            }
        }

        Loaf.Segmented {
            visible: bodyHost.isDocument
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredWidth: 96
            Layout.maximumWidth: 96
            Layout.preferredHeight: 32
            implicitHeight: 32
            segmentWidth: 47
            iconOnly: true
            options: [
                {
                    value: 1,
                    label: qsTr("Single page"),
                    icon: "file-text"
                },
                {
                    value: 2,
                    label: qsTr("Two pages"),
                    icon: "book-open"
                }
            ]
            value: bodyHost.documentPageMode
            onSelected: function (v) {
                bodyHost.documentPageModeSelected(v);
            }
        }

        Item {
            Layout.preferredWidth: 28
            Layout.preferredHeight: 28
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: closeMouse.containsMouse ? bodyHost.appTheme.hoverOverlay : "transparent"
            }
            Loaf.Icon {
                anchors.centerIn: parent
                name: "x"
                size: 14
                color: bodyHost.appTheme.textMuted
            }
            MouseArea {
                id: closeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: bodyHost.closeRequested()
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: bodyHost.appTheme.outlineAlpha(bodyHost.appTheme.separator)
    }

    Loader {
        id: bodyLoader
        visible: !bodyHost.isPlayableMedia
        Layout.fillWidth: true
        Layout.fillHeight: true
        sourceComponent: bodyHost.isPlayableMedia ? null : (bodyHost.isTextKind ? textViewComp : (bodyHost.isDocument ? documentViewComp : (bodyHost.isFolder ? folderViewComp : (bodyHost.isImageKind ? imageViewComp : fallbackViewComp))))
    }

    Loader {
        id: mediaLoader
        visible: bodyHost.isPlayableMedia
        active: bodyHost.isPlayableMedia
        Layout.fillWidth: true
        Layout.fillHeight: true
        onActiveChanged: {
            if (active) {
                setSource(Qt.resolvedUrl("MediaView.qml"), {
                    appTheme: bodyHost.appTheme,
                    info: bodyHost.info,
                    popupVisible: bodyHost.popupVisible,
                    popupHeight: bodyHost.popupHeight,
                    mediaAspect: bodyHost.mediaAspect
                });
            } else {
                source = "";
            }
        }
        Binding {
            target: mediaLoader.item
            property: "info"
            value: bodyHost.info
            when: mediaLoader.status === Loader.Ready
        }
        Binding {
            target: mediaLoader.item
            property: "popupVisible"
            value: bodyHost.popupVisible
            when: mediaLoader.status === Loader.Ready
        }
        Binding {
            target: mediaLoader.item
            property: "popupHeight"
            value: bodyHost.popupHeight
            when: mediaLoader.status === Loader.Ready
        }
        Binding {
            target: mediaLoader.item
            property: "mediaAspect"
            value: bodyHost.mediaAspect
            when: mediaLoader.status === Loader.Ready
        }
        Connections {
            target: mediaLoader.item
            ignoreUnknownSignals: true
            function onAspectDetected(aspect) {
                bodyHost.aspectDetected(aspect);
            }
        }
    }

    Component {
        id: imageViewComp
        ImageView {
            appTheme: bodyHost.appTheme
            info: bodyHost.info
        }
    }

    Component {
        id: textViewComp
        TextView {
            appTheme: bodyHost.appTheme
            previewHtml: bodyHost.previewHtml
            previewProperties: bodyHost.previewProperties
            codeLike: (bodyHost.isCode || bodyHost.info.kind === "archive") && !bodyHost.isMarkdown
            isMarkdown: bodyHost.isMarkdown
            onLinkRequested: function (link) {
                bodyHost.linkRequested(link);
            }
        }
    }

    Component {
        id: documentViewComp
        DocumentView {
            appTheme: bodyHost.appTheme
            docId: String(bodyHost.info.thumb_id || "")
            pageCount: Number(bodyHost.info.page_count || 0)
            pageMode: bodyHost.documentPageMode
            onPageAspectDetected: function (aspect) {
                bodyHost.pageAspectDetected(aspect);
            }
        }
    }

    Component {
        id: folderViewComp
        FolderView {
            appTheme: bodyHost.appTheme
            entries: bodyHost.info.entries || []
            onEntryActivated: function (entryPath) {
                if (entryPath && entryPath.length > 0)
                    bodyHost.folderEntryActivated(entryPath);
            }
        }
    }

    Component {
        id: fallbackViewComp
        FallbackView {
            iconName: bodyHost.fallbackIconName
            noteText: bodyHost.info.note || ""
        }
    }

    Text {
        visible: bodyHost.info.truncated === true
        text: qsTr("Preview truncated: showing the first part of the file")
        color: bodyHost.appTheme.textMuted
        font.pixelSize: bodyHost.appTheme.fs(11)
    }
}
