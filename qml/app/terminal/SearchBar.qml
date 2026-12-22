pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Floating M3 search pill anchored inside the top-right corner of the terminal viewport.
Rectangle {
    id: bar

    required property Theme appTheme
    required property int matchCount
    required property int currentIndex
    property alias text: input.text

    signal queryChanged(string query)
    signal nextRequested
    signal prevRequested
    signal closeRequested

    function focusInput() {
        input.forceActiveFocus();
        input.selectAll();
    }

    implicitHeight: 38
    implicitWidth: Math.min(340, Math.max(240, parent ? parent.width - 28 : 300))
    radius: appTheme.radiusM
    color: appTheme.surfaceContainerHigh
    border.width: 1
    border.color: input.activeFocus ? appTheme.primary : appTheme.outlineAlpha(appTheme.outlineVariant)

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 6
        spacing: 4

        Loaf.Icon {
            name: "magnifying-glass"
            size: 14
            color: bar.appTheme.textMuted
        }

        TextInput {
            id: input
            Layout.fillWidth: true
            color: bar.appTheme.textMain
            selectionColor: bar.appTheme.primary
            selectedTextColor: bar.appTheme.primaryFg
            font.pixelSize: bar.appTheme.fs(12)
            clip: true
            selectByMouse: true

            onTextChanged: bar.queryChanged(text)
            Keys.onReturnPressed: function (ev) {
                if (ev.modifiers & Qt.ShiftModifier)
                    bar.prevRequested();
                else
                    bar.nextRequested();
                ev.accepted = true;
            }
            Keys.onEnterPressed: bar.nextRequested()
            Keys.onEscapePressed: bar.closeRequested()

            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: input.text.length === 0
                text: qsTr("Find in terminal…")
                color: bar.appTheme.textMuted
                font.pixelSize: bar.appTheme.fs(12)
            }
        }

        Text {
            visible: input.text.length > 0
            text: bar.matchCount > 0 ? ((bar.currentIndex >= 0 ? (bar.currentIndex + 1) : 1) + "/" + bar.matchCount) : qsTr("0/0")
            color: bar.matchCount > 0 ? bar.appTheme.textMuted : bar.appTheme.danger
            font.pixelSize: bar.appTheme.fs(11)
        }

        Loaf.Button {
            icon: "caret-up"
            variant: "text"
            implicitWidth: 26
            implicitHeight: 26
            enabled: bar.matchCount > 0
            accessibleName: qsTr("Previous match")
            onClicked: bar.prevRequested()
        }

        Loaf.Button {
            icon: "caret-down"
            variant: "text"
            implicitWidth: 26
            implicitHeight: 26
            enabled: bar.matchCount > 0
            accessibleName: qsTr("Next match")
            onClicked: bar.nextRequested()
        }

        Loaf.Button {
            icon: "x"
            variant: "text"
            implicitWidth: 26
            implicitHeight: 26
            accessibleName: qsTr("Close search")
            onClicked: bar.closeRequested()
        }
    }
}
