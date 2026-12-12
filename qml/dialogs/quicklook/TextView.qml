pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Lazy rich-text / highlighted-code / markdown / archive listing view for QuickLook.
Flickable {
    id: root

    required property Theme appTheme
    required property string previewHtml
    required property var previewProperties
    required property bool codeLike
    required property bool isMarkdown

    signal linkRequested(string link)

    clip: true
    contentWidth: root.codeLike ? Math.max(width, contentCol.implicitWidth + 24) : width
    contentHeight: Math.max(height, contentCol.implicitHeight + 24)
    boundsBehavior: Flickable.StopAtBounds

    ScrollBar.vertical: Loaf.ScrollBar {
        policy: ScrollBar.AsNeeded
    }
    ScrollBar.horizontal: Loaf.ScrollBar {
        policy: root.codeLike ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
    }

    Column {
        id: contentCol
        x: 12
        y: 12
        width: root.codeLike ? Math.max(root.width - 24, previewText.implicitWidth) : Math.max(0, root.width - 24)
        spacing: 10

        PropertiesCard {
            width: parent.width
            appTheme: root.appTheme
            properties: root.previewProperties
        }

        Text {
            id: previewText
            width: root.codeLike ? Math.max(parent.width, implicitWidth) : parent.width
            visible: root.previewHtml.length > 0
            text: root.previewHtml
            textFormat: Text.RichText
            color: root.appTheme.textMain
            font.pixelSize: root.appTheme.fs(13)
            font.family: root.codeLike ? root.appTheme.monoFont : root.appTheme.fontFamily
            wrapMode: root.codeLike ? Text.NoWrap : Text.Wrap
            lineHeight: root.isMarkdown ? 1.35 : 1.2
            onLinkActivated: function (link) {
                root.linkRequested(link);
            }

            HoverHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                cursorShape: previewText.hoveredLink.length > 0 ? Qt.PointingHandCursor : Qt.ArrowCursor
            }
        }
    }
}
