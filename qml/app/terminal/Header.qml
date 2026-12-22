pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Compact M3 header for the integrated terminal panel.
Item {
    id: header

    required property Theme appTheme
    required property string titleText
    required property string cwdText
    required property string syncMode
    required property string syncState
    required property bool running
    required property bool searchOpen
    required property string dockPosition
    property real panelRadius: 0

    signal syncChipClicked
    signal searchToggled
    signal dockPositionToggled
    signal restartRequested
    signal hideRequested
    signal closeRequested

    readonly property real dividerInset: {
        var r = panelRadius;
        var h = height;
        if (r <= h || r <= 0)
            return 0;
        var dy = r - h;
        return Math.ceil(r - Math.sqrt(Math.max(0, r * r - dy * dy)));
    }

    readonly property string shortCwd: {
        if (!cwdText || cwdText.length === 0)
            return "";
        var raw = cwdText.split("/");
        var parts = [];
        for (var i = 0; i < raw.length; ++i) {
            if (raw[i].length > 0)
                parts.push(raw[i]);
        }
        if (parts.length === 0)
            return "/";
        if (parts.length <= 2)
            return "/" + parts.join("/");
        return "…/" + parts[parts.length - 2] + "/" + parts[parts.length - 1];
    }

    readonly property string syncLabel: {
        if (syncState === "deferred")
            return qsTr("Busy — sync");
        if (syncMode === "manual")
            return qsTr("Manual");
        if (syncMode === "loaf_to_terminal")
            return qsTr("Loaf → Term");
        return qsTr("Synced");
    }

    readonly property string syncIcon: {
        if (syncState === "deferred")
            return "warning";
        if (syncMode === "manual")
            return "pause";
        if (syncMode === "two_way")
            return "arrows-left-right";
        return "check";
    }

    implicitHeight: 40

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: header.dividerInset
        anchors.rightMargin: header.dividerInset
        anchors.bottom: parent.bottom
        height: 1
        color: header.appTheme.outlineAlpha(header.appTheme.outlineVariant)
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Math.max(14, Math.round(header.panelRadius * 0.55))
        anchors.rightMargin: Math.max(10, Math.round(header.panelRadius * 0.45))
        spacing: 8

        Loaf.Icon {
            name: "terminal-window"
            size: 16
            color: header.running ? header.appTheme.primary : header.appTheme.textMuted
        }

        Text {
            text: header.titleText.length > 0 ? header.titleText : qsTr("Terminal")
            color: header.appTheme.textMain
            font.pixelSize: header.appTheme.fs(12)
            font.bold: true
            elide: Text.ElideRight
            Layout.maximumWidth: 200
        }

        Text {
            visible: header.shortCwd.length > 0 && header.width > 420
            text: header.shortCwd
            color: header.appTheme.textMuted
            font.pixelSize: header.appTheme.fs(11)
            elide: Text.ElideMiddle
            Layout.fillWidth: true
            Layout.maximumWidth: 260
        }

        Item {
            Layout.fillWidth: true
        }

        // Sync mode / deferred-sync pill
        Rectangle {
            id: syncPill
            implicitHeight: 24
            implicitWidth: syncPillRow.implicitWidth + 16
            radius: 12
            color: header.syncState === "deferred" ? header.appTheme.tertiaryContainer : (syncMouse.containsMouse ? header.appTheme.hoverOverlay : header.appTheme.surfaceContainerHigh)
            border.width: 1
            border.color: header.syncState === "deferred" ? header.appTheme.primary : header.appTheme.outlineAlpha(header.appTheme.outlineVariant)

            RowLayout {
                id: syncPillRow
                anchors.centerIn: parent
                spacing: 5
                Loaf.Icon {
                    name: header.syncIcon
                    size: 12
                    color: header.syncState === "deferred" ? header.appTheme.primary : header.appTheme.textMuted
                }
                Text {
                    text: header.syncLabel
                    color: header.syncState === "deferred" ? header.appTheme.textMain : header.appTheme.textMuted
                    font.pixelSize: header.appTheme.fs(11)
                    font.bold: header.syncState === "deferred"
                }
            }

            MouseArea {
                id: syncMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: header.syncChipClicked()
            }
        }

        Loaf.Button {
            icon: "magnifying-glass"
            variant: header.searchOpen ? "tonal" : "text"
            checked: header.searchOpen
            implicitWidth: 28
            implicitHeight: 28
            accessibleName: qsTr("Search terminal")
            tooltipText: qsTr("Search (Ctrl+Shift+F)")
            onClicked: header.searchToggled()
        }

        Loaf.Button {
            icon: header.dockPosition === "bottom" ? "columns" : "rows"
            variant: "text"
            implicitWidth: 28
            implicitHeight: 28
            accessibleName: header.dockPosition === "bottom" ? qsTr("Dock on right") : qsTr("Dock at bottom")
            tooltipText: accessibleName
            onClicked: header.dockPositionToggled()
        }

        Loaf.Button {
            icon: "arrows-clockwise"
            variant: "text"
            implicitWidth: 28
            implicitHeight: 28
            accessibleName: qsTr("Restart shell")
            tooltipText: accessibleName
            onClicked: header.restartRequested()
        }

        Loaf.Button {
            icon: "minus"
            variant: "text"
            implicitWidth: 28
            implicitHeight: 28
            accessibleName: qsTr("Hide terminal (keep running)")
            tooltipText: qsTr("Hide (F4)")
            onClicked: header.hideRequested()
        }

        Loaf.Button {
            icon: "x"
            variant: "text"
            implicitWidth: 28
            implicitHeight: 28
            accessibleName: qsTr("Close terminal")
            tooltipText: accessibleName
            onClicked: header.closeRequested()
        }
    }
}
