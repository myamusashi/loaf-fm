pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Search box for PickerWindow: typing filters the current folder, Enter runs a subtree search.
Rectangle {
    id: root

    required property Theme appTheme
    required property bool searchMode

    readonly property alias text: searchField.text
    readonly property alias inputActiveFocus: searchField.activeFocus

    signal filterTextChanged(string text)
    signal searchSubmitted(string text)
    signal searchCleared

    radius: root.appTheme.pillRadius(width, height)
    color: root.appTheme.backdropSurface(searchField.activeFocus ? root.appTheme.surfaceContainerHighest : root.appTheme.surfaceContainer)
    border.width: searchField.activeFocus ? 2 : 1
    border.color: searchField.activeFocus ? root.appTheme.primary : root.appTheme.outlineAlpha(root.appTheme.outlineVariant)

    function clearText(): void {
        searchField.text = "";
    }

    function clearFocus(): void {
        if (searchField.activeFocus)
            searchField.focus = false;
    }

    Timer {
        id: searchDebounce
        interval: 250
        onTriggered: {
            if (searchField.text.trim().length > 0)
                root.searchSubmitted(searchField.text);
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 8
        spacing: 8

        Loaf.Icon {
            name: "magnifying-glass"
            size: 16
            color: root.appTheme.textMuted
        }

        TextInput {
            id: searchField
            Layout.fillWidth: true
            color: root.appTheme.textMain
            font.pixelSize: root.appTheme.fs(13)
            selectByMouse: true
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Search")

            function submitSearch(event: KeyEvent): void {
                if (searchField.text.trim().length > 0)
                    root.searchSubmitted(searchField.text);
                event.accepted = true;
            }

            onTextChanged: {
                if (root.searchMode)
                    searchDebounce.restart();
                else
                    root.filterTextChanged(searchField.text);
            }
            Keys.onReturnPressed: function (event) {
                searchField.submitSearch(event);
            }
            Keys.onEnterPressed: function (event) {
                searchField.submitSearch(event);
            }
            Keys.onEscapePressed: function (event) {
                if (searchField.text.length > 0) {
                    searchField.text = "";
                    root.searchCleared();
                    event.accepted = true;
                } else {
                    event.accepted = false;
                }
            }

            Text {
                text: root.searchMode ? qsTr("Search…") : qsTr("Filter this folder…")
                color: root.appTheme.outline
                font.pixelSize: root.appTheme.fs(13)
                visible: !searchField.text && !searchField.activeFocus
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Loaf.Icon {
            name: "x"
            size: 14
            color: root.appTheme.textMuted
            visible: searchField.text.length > 0
            opacity: searchClearMouse.containsMouse ? 1.0 : 0.6

            MouseArea {
                id: searchClearMouse
                anchors.fill: parent
                anchors.margins: -6
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    searchField.text = "";
                    root.searchCleared();
                }
            }
        }
    }
}
