pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Loaf.Menu {
    id: searchSettingsMenu

    required property Theme appTheme
    required property var engine
    required property string searchScope

    signal filterFolderRequested
    signal searchSubfoldersRequested
    signal searchEverywhereRequested
    signal searchContentsToggled(bool enabled)

    menuMinWidth: 260
    menuMaxWidth: 320
    model: []

    Text {
        Layout.leftMargin: 8
        Layout.topMargin: 4
        text: qsTr("SEARCH SCOPE")
        color: searchSettingsMenu.appTheme.textMuted
        font.pixelSize: searchSettingsMenu.appTheme.fs(10)
        font.bold: true
        font.letterSpacing: 0.8
    }

    Loaf.MenuItem {
        text: qsTr("Filter This Folder")
        icon: "folder"
        checkable: true
        checked: !searchSettingsMenu.engine.is_searching_everywhere
        onTriggered: searchSettingsMenu.filterFolderRequested()
    }

    Loaf.MenuItem {
        text: qsTr("Search Subfolders")
        icon: "tree-structure"
        checkable: true
        checked: searchSettingsMenu.engine.is_searching_everywhere && searchSettingsMenu.searchScope === "folder"
        onTriggered: searchSettingsMenu.searchSubfoldersRequested()
    }

    Loaf.MenuItem {
        text: qsTr("Search Everywhere")
        icon: "globe"
        checkable: true
        checked: searchSettingsMenu.engine.is_searching_everywhere && searchSettingsMenu.searchScope === "home"
        onTriggered: searchSettingsMenu.searchEverywhereRequested()
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        Layout.topMargin: 4
        Layout.bottomMargin: 4
        color: searchSettingsMenu.appTheme.outlineAlpha(searchSettingsMenu.appTheme.separator)
    }

    Text {
        Layout.leftMargin: 8
        text: qsTr("SEARCH OPTIONS")
        color: searchSettingsMenu.appTheme.textMuted
        font.pixelSize: searchSettingsMenu.appTheme.fs(10)
        font.bold: true
        font.letterSpacing: 0.8
    }

    Loaf.Switch {
        label: qsTr("Search File Contents")
        checked: searchSettingsMenu.appTheme.searchContents
        onToggled: function (c) {
            searchSettingsMenu.searchContentsToggled(c);
        }
    }
}
