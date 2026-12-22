pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf
import Loaf.Dialogs.Customize.Sidebar as SidebarCustomize

Loaf.Dialog {
    id: customizePlaces

    required property Theme appTheme
    required property LoafCore coreBackend
    required property real hostWidth
    required property real hostHeight
    property var all: []
    property var allDrives: []
    property string activeTab: "places"

    signal addPlaceRequested
    signal newCustomTabRequested
    signal addFolderToTabRequested(string tabId)
    signal renameCustomTabRequested(string tabId)
    signal removeNetworkDriveRequested(string profileId, string name)
    signal openNetworkEditorRequested

    title: qsTr("Customize Sidebar")
    dialogWidth: Math.max(280, Math.min(560, customizePlaces.hostWidth - 32))

    function reloadPlaces(): void {
        try {
            all = JSON.parse(customizePlaces.coreBackend.all_places_json() || "[]");
        } catch (e) {
            all = [];
        }
    }

    function reloadDrives(): void {
        try {
            allDrives = JSON.parse(customizePlaces.coreBackend.drives_json || "[]");
        } catch (e) {
            allDrives = [];
        }
    }

    onOpened: {
        reloadPlaces();
        reloadDrives();
        activeTab = "places";
    }

    Connections {
        target: customizePlaces.coreBackend
        function onPlaces_jsonChanged() {
            if (customizePlaces.visible)
                customizePlaces.reloadPlaces();
        }
        function onDrives_jsonChanged() {
            if (customizePlaces.visible)
                customizePlaces.reloadDrives();
        }
    }

    Loaf.Segmented {
        Layout.fillWidth: true
        options: [
            {
                value: "places",
                label: qsTr("Places"),
                shortLabel: qsTr("Places"),
                icon: "folder"
            },
            {
                value: "custom",
                label: qsTr("Custom"),
                shortLabel: qsTr("Custom"),
                icon: "tag"
            },
            {
                value: "drives",
                label: qsTr("Drives"),
                shortLabel: qsTr("Drives"),
                icon: "hard-drives"
            },
            {
                value: "network",
                label: qsTr("Network"),
                shortLabel: qsTr("Network"),
                icon: "network"
            }
        ]
        value: customizePlaces.activeTab
        onSelected: function (v) {
            customizePlaces.activeTab = v;
        }
    }

    SidebarCustomize.PlacesTab {
        visible: customizePlaces.activeTab === "places"
        Layout.fillWidth: true
        appTheme: customizePlaces.appTheme
        coreBackend: customizePlaces.coreBackend
        hostHeight: customizePlaces.hostHeight
        places: customizePlaces.all
        onAddPlaceRequested: customizePlaces.addPlaceRequested()
        onDoneRequested: customizePlaces.close()
    }

    SidebarCustomize.CustomTabsTab {
        visible: customizePlaces.activeTab === "custom"
        Layout.fillWidth: true
        appTheme: customizePlaces.appTheme
        hostHeight: customizePlaces.hostHeight
        onNewCustomTabRequested: customizePlaces.newCustomTabRequested()
        onAddFolderToTabRequested: function (tabId) {
            customizePlaces.addFolderToTabRequested(tabId);
        }
        onRenameCustomTabRequested: function (tabId) {
            customizePlaces.renameCustomTabRequested(tabId);
        }
        onDoneRequested: customizePlaces.close()
    }

    SidebarCustomize.DrivesTab {
        visible: customizePlaces.activeTab === "drives"
        Layout.fillWidth: true
        appTheme: customizePlaces.appTheme
        hostHeight: customizePlaces.hostHeight
        allDrives: customizePlaces.allDrives
        onDoneRequested: customizePlaces.close()
    }

    SidebarCustomize.NetworkTab {
        visible: customizePlaces.activeTab === "network"
        Layout.fillWidth: true
        appTheme: customizePlaces.appTheme
        coreBackend: customizePlaces.coreBackend
        hostHeight: customizePlaces.hostHeight
        places: customizePlaces.all
        onRemoveNetworkDriveRequested: function (profileId, name) {
            customizePlaces.removeNetworkDriveRequested(profileId, name);
        }
        onAddNetworkShareRequested: {
            customizePlaces.close();
            customizePlaces.openNetworkEditorRequested();
        }
        onDoneRequested: customizePlaces.close()
    }
}
