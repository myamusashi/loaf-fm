pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Expanding search & filter pill for TopToolbar.
Rectangle {
    id: searchBar

    required property Theme appTheme
    required property var engine
    required property string activeView
    required property string searchScope
    required property real hostWidth

    readonly property alias searchInput: searchInput
    readonly property alias text: searchInput.text
    readonly property alias inputActiveFocus: searchInput.activeFocus

    signal showFilesRequested
    signal escapeToViewRequested
    signal downToListRequested
    signal activateSelectionRequested
    signal searchSettingsRequested(real sceneX, real sceneY)

    Layout.fillWidth: true
    Layout.preferredHeight: 42
    Layout.preferredWidth: (searchInput.activeFocus || searchBar.engine.is_searching_everywhere) ? (searchBar.hostWidth < 900 ? 280 : 380) : (searchBar.hostWidth < 900 ? 180 : 220)
    Layout.minimumWidth: searchBar.hostWidth < 760 ? 80 : 120
    Layout.maximumWidth: searchBar.Layout.preferredWidth
    radius: searchBar.appTheme.pillRadius(width, height)
    color: searchBar.appTheme.backdropSurface(searchInput.activeFocus ? searchBar.appTheme.surfaceContainerHighest : searchBar.appTheme.surfaceContainer)
    border.width: searchInput.activeFocus ? 2 : 1
    border.color: searchInput.activeFocus ? searchBar.appTheme.primary : searchBar.appTheme.outlineAlpha(searchBar.appTheme.outlineVariant)

    function syncSearchBox(): void {
        if (searchBar.activeView !== "files" || !searchBar.engine)
            return;
        var want = searchBar.engine.is_searching_everywhere ? searchBar.engine.search_query : searchBar.engine.filter_text;
        if (searchInput.text !== want)
            searchInput.text = want;
    }

    onEngineChanged: searchBar.syncSearchBox()

    Behavior on Layout.preferredWidth {
        enabled: searchBar.appTheme.animate
        SpringAnimation {
            spring: searchBar.appTheme.springFast
            damping: searchBar.appTheme.springFastDamping
        }
    }
    Behavior on color {
        enabled: searchBar.appTheme.animate
        ColorAnimation {
            duration: searchBar.appTheme.durationFast
        }
    }
    Behavior on border.color {
        enabled: searchBar.appTheme.animate
        ColorAnimation {
            duration: searchBar.appTheme.durationFast
        }
    }

    Connections {
        target: searchBar.engine
        function onFilter_textChanged() {
            if (!searchBar.engine.is_searching_everywhere)
                searchBar.syncSearchBox();
        }
        function onCurrent_pathChanged() {
            if (!searchBar.engine.is_searching_everywhere)
                searchBar.syncSearchBox();
        }
    }

    Timer {
        id: searchDebounce
        interval: 250
        onTriggered: {
            if (searchInput.text.trim().length > 0)
                searchBar.engine.search(searchInput.text, searchBar.searchScope, searchBar.appTheme.searchContents);
        }
    }

    RowLayout {
        id: searchRow
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 6
        spacing: 6

        Loaf.Icon {
            name: searchBar.engine.searching ? "hourglass" : "magnifying-glass"
            size: 16
            color: searchInput.activeFocus ? searchBar.appTheme.primary : searchBar.appTheme.outline
        }

        TextInput {
            id: searchInput
            Layout.fillWidth: true
            color: searchBar.appTheme.textMain
            font.pixelSize: searchBar.appTheme.fs(13)
            selectByMouse: true
            clip: true
            verticalAlignment: TextInput.AlignVCenter
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Search")

            onTextChanged: {
                if (searchBar.activeView === "pc")
                    searchBar.showFilesRequested();
                if (searchBar.activeView !== "files")
                    return;
                if (searchBar.engine.is_searching_everywhere)
                    searchDebounce.restart();
                else
                    searchBar.engine.set_filter(text);
            }
            Keys.onEscapePressed: function (event) {
                if (text.length > 0) {
                    text = "";
                } else {
                    if (searchBar.engine.is_searching_everywhere)
                        searchBar.engine.clear_search();
                    searchBar.escapeToViewRequested();
                }
                event.accepted = true;
            }
            Keys.onDownPressed: function (event) {
                searchBar.downToListRequested();
                event.accepted = true;
            }
            Keys.onReturnPressed: function (event) {
                searchBar.activateSelectionRequested();
                event.accepted = true;
            }

            Text {
                text: searchBar.activeView === "settings" ? qsTr("Search settings…") : (searchBar.engine.is_searching_everywhere ? qsTr("Search…") : qsTr("Filter this folder…"))
                color: searchBar.appTheme.outline
                font.pixelSize: searchBar.appTheme.fs(13)
                visible: !searchInput.text && !searchInput.activeFocus
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        TopIconButton {
            id: searchSettingsBtn
            visible: searchBar.activeView === "files"
            iconName: "sliders-horizontal"
            small: true
            accessibleName: qsTr("Search settings")
            onClicked: {
                var p = mapToItem(Window.contentItem, 0, height + 4);
                searchBar.searchSettingsRequested(p.x, p.y);
            }
        }

        TopIconButton {
            visible: searchBar.engine.is_searching_everywhere || searchInput.text.length > 0
            iconName: "x"
            small: true
            accessibleName: qsTr("Clear search")
            onClicked: {
                searchInput.text = "";
                if (searchBar.engine.is_searching_everywhere)
                    searchBar.engine.clear_search();
            }
        }
    }
}
