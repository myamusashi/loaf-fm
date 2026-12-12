pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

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

    // 1. PLACES & BOOKMARKS
    ColumnLayout {
        visible: customizePlaces.activeTab === "places"
        Layout.fillWidth: true
        spacing: 8

        ListView {
            id: customizePlacesList
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(380, customizePlaces.hostHeight * 0.42, contentHeight)
            clip: true
            model: customizePlaces.all
            ScrollBar.vertical: ScrollBar {}
            spacing: 4

            delegate: Rectangle {
                id: placeRow
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 40
                radius: customizePlaces.appTheme.radiusM
                color: dragHandleArea.containsMouse ? customizePlaces.appTheme.hoverOverlay : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10
                    Item {
                        width: 20
                        height: 32
                        Loaf.Icon {
                            anchors.centerIn: parent
                            name: "dots-six-vertical"
                            size: 16
                            color: dragHandleArea.containsMouse ? customizePlaces.appTheme.primary : customizePlaces.appTheme.outline
                        }
                        MouseArea {
                            id: dragHandleArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.SizeVerCursor
                            property int startY: 0
                            property int startIdx: -1
                            onPressed: function (mouse) {
                                startY = mouse.y;
                                startIdx = placeRow.index;
                            }
                            onPositionChanged: function (mouse) {
                                if (pressed) {
                                    var pt = mapToItem(customizePlacesList.contentItem, mouse.x, mouse.y);
                                    var targetIdx = Math.max(0, Math.min(customizePlaces.all.length - 1, Math.floor(pt.y / 44)));
                                    if (targetIdx !== placeRow.index)
                                        customizePlaces.coreBackend.move_place(placeRow.modelData.id, targetIdx);
                                }
                            }
                        }
                    }

                    Loaf.Icon {
                        name: placeRow.modelData.icon || "folder"
                        size: 16
                        color: placeRow.modelData.hidden ? customizePlaces.appTheme.outline : customizePlaces.appTheme.primary
                    }

                    Text {
                        text: customizePlaces.appTheme.resolveRustMessage(placeRow.modelData.name || "")
                        color: placeRow.modelData.hidden ? customizePlaces.appTheme.textMuted : customizePlaces.appTheme.textMain
                        font.pixelSize: customizePlaces.appTheme.fs(13)
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        opacity: placeRow.modelData.hidden ? 0.55 : 1.0
                    }
                    Loaf.Button {
                        icon: placeRow.modelData.hidden ? "eye-slash" : "eye"
                        variant: "text"
                        Accessible.name: placeRow.modelData.hidden ? qsTr("Show in sidebar") : qsTr("Hide from sidebar")
                        tooltipText: Accessible.name
                        onClicked: customizePlaces.coreBackend.set_place_hidden(placeRow.modelData.id, !placeRow.modelData.hidden)
                    }
                    Loaf.Button {
                        icon: "trash"
                        variant: "text"
                        enabled: placeRow.modelData.kind === "bookmark" || (placeRow.modelData.id && placeRow.modelData.id.indexOf("bookmark:") === 0)
                        Accessible.name: qsTr("Remove bookmark")
                        tooltipText: Accessible.name
                        onClicked: {
                            if (placeRow.modelData.path)
                                customizePlaces.coreBackend.remove_bookmark(placeRow.modelData.path);
                            else
                                customizePlaces.coreBackend.set_place_hidden(placeRow.modelData.id, true);
                        }
                    }
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: customizePlaces.appTheme.separator
        }
        Loaf.Switch {
            label: qsTr("Hide Trash when empty (shows when dragging)")
            checked: customizePlaces.appTheme.hideTrashWhenEmpty
            onToggled: function (c) {
                customizePlaces.appTheme.hideTrashWhenEmpty = c;
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Loaf.Button {
                text: qsTr("Add Place…")
                icon: "plus"
                variant: "tonal"
                onClicked: customizePlaces.addPlaceRequested()
            }
            Loaf.Button {
                text: qsTr("Reset")
                variant: "text"
                onClicked: customizePlaces.coreBackend.reset_places()
            }
            Item {
                Layout.fillWidth: true
            }
            Loaf.Button {
                text: qsTr("Done")
                variant: "filled"
                onClicked: customizePlaces.close()
            }
        }
    }

    // 2. CUSTOM TABS
    ColumnLayout {
        visible: customizePlaces.activeTab === "custom"
        Layout.fillWidth: true
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Text {
                text: qsTr("Create your own sidebar tabs to group folders")
                color: customizePlaces.appTheme.textMuted
                font.pixelSize: customizePlaces.appTheme.fs(12)
                Layout.fillWidth: true
            }

            Loaf.Button {
                text: qsTr("New Tab…")
                icon: "plus"
                variant: "tonal"
                onClicked: customizePlaces.newCustomTabRequested()
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: customizePlaces.appTheme.separator
        }

        Item {
            visible: !customizePlaces.appTheme.sidebarCustomTabs || customizePlaces.appTheme.sidebarCustomTabs.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 160

            ColumnLayout {
                anchors.centerIn: parent
                spacing: 8

                Loaf.Icon {
                    Layout.alignment: Qt.AlignHCenter
                    name: "folder-plus"
                    size: 34
                    color: customizePlaces.appTheme.outline
                }

                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("No custom tabs created yet")
                    color: customizePlaces.appTheme.textMuted
                    font.pixelSize: customizePlaces.appTheme.fs(13)
                }

                Loaf.Button {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Create New Tab…")
                    icon: "plus"
                    variant: "filled"
                    onClicked: customizePlaces.newCustomTabRequested()
                }
            }
        }

        ListView {
            id: customTabsList
            visible: customizePlaces.appTheme.sidebarCustomTabs && customizePlaces.appTheme.sidebarCustomTabs.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(320, customizePlaces.hostHeight * 0.42, contentHeight)
            clip: true
            model: customizePlaces.appTheme.sidebarCustomTabs
            ScrollBar.vertical: ScrollBar {}
            spacing: 8

            delegate: Rectangle {
                id: tabCard
                required property var modelData
                required property int index
                width: ListView.view.width
                height: tabCol.implicitHeight
                color: "transparent"

                ColumnLayout {
                    id: tabCol
                    anchors.fill: parent
                    spacing: 0

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 40
                        spacing: 10

                        Loaf.Icon {
                            name: tabCard.modelData.icon || "tag"
                            size: 16
                            color: customizePlaces.appTheme.primary
                        }

                        Text {
                            text: tabCard.modelData.name || ""
                            color: customizePlaces.appTheme.textMain
                            font.pixelSize: customizePlaces.appTheme.fs(13)
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }

                        Text {
                            text: qsTr("%1 items").arg(tabCard.modelData.items ? tabCard.modelData.items.length : 0)
                            color: customizePlaces.appTheme.textMuted
                            font.pixelSize: customizePlaces.appTheme.fs(11)
                        }

                        Loaf.Button {
                            icon: "plus"
                            variant: "text"
                            Accessible.name: qsTr("Add folder to tab")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Add Folder")
                            onClicked: customizePlaces.addFolderToTabRequested(tabCard.modelData.id)
                        }

                        Loaf.Button {
                            icon: "pencil-simple"
                            variant: "text"
                            Accessible.name: qsTr("Rename tab")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Rename")
                            onClicked: customizePlaces.renameCustomTabRequested(tabCard.modelData.id)
                        }

                        Loaf.Button {
                            icon: "trash"
                            variant: "danger"
                            Accessible.name: qsTr("Delete tab")
                            ToolTip.visible: hovered
                            ToolTip.text: qsTr("Delete")
                            onClicked: customizePlaces.appTheme.removeCustomTab(tabCard.modelData.id)
                        }
                    }

                    Repeater {
                        model: tabCard.modelData.items || []

                        delegate: Rectangle {
                            id: folderRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: customizePlaces.appTheme.radiusM
                            color: itemHover.containsMouse ? customizePlaces.appTheme.hoverOverlay : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 10

                                Loaf.Icon {
                                    name: folderRow.modelData.icon || "folder"
                                    size: 16
                                    color: customizePlaces.appTheme.secondaryContainerFg
                                }

                                Text {
                                    text: folderRow.modelData.name || ""
                                    color: customizePlaces.appTheme.textMain
                                    font.pixelSize: customizePlaces.appTheme.fs(13)
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }

                                Text {
                                    text: folderRow.modelData.path || ""
                                    color: customizePlaces.appTheme.textMuted
                                    font.pixelSize: customizePlaces.appTheme.fs(10)
                                    font.family: "monospace"
                                    elide: Text.ElideMiddle
                                    Layout.maximumWidth: 140
                                }

                                Loaf.Button {
                                    icon: "x"
                                    variant: "text"
                                    Accessible.name: qsTr("Remove folder")
                                    onClicked: customizePlaces.appTheme.removeCustomTabItem(tabCard.modelData.id, folderRow.modelData.id)
                                }
                            }

                            MouseArea {
                                id: itemHover
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.NoButton
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: customizePlaces.appTheme.separator
        }

        RowLayout {
            Layout.fillWidth: true
            Item {
                Layout.fillWidth: true
            }
            Loaf.Button {
                text: qsTr("Done")
                variant: "filled"
                onClicked: customizePlaces.close()
            }
        }
    }

    // 3. STORAGE DRIVES
    ColumnLayout {
        visible: customizePlaces.activeTab === "drives"
        Layout.fillWidth: true
        spacing: 8

        Loaf.Switch {
            Layout.fillWidth: true
            label: qsTr("Show internal drives in sidebar")
            checked: customizePlaces.appTheme.sidebarShowInternalDrives
            onToggled: function (c) {
                customizePlaces.appTheme.sidebarShowInternalDrives = c;
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: customizePlaces.appTheme.separator
        }

        Text {
            visible: customizePlaces.allDrives.length === 0
            Layout.fillWidth: true
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            text: qsTr("No drives are currently available.")
            color: customizePlaces.appTheme.textMuted
            font.pixelSize: customizePlaces.appTheme.fs(12)
            wrapMode: Text.Wrap
        }

        ListView {
            id: customizeDrivesList
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(320, customizePlaces.hostHeight * 0.42, contentHeight)
            clip: true
            model: customizePlaces.allDrives
            ScrollBar.vertical: ScrollBar {}
            spacing: 4

            delegate: Rectangle {
                id: driveRow
                required property var modelData
                required property int index
                readonly property string driveId: (modelData && (modelData.device || modelData.name)) || ""
                readonly property bool isInternal: modelData && !modelData.is_external && modelData.provider !== "mtp"
                readonly property bool isIndividuallyHidden: customizePlaces.appTheme.isDriveHiddenInSidebar(driveId)
                readonly property bool isEffectivelyHidden: isIndividuallyHidden || (!customizePlaces.appTheme.sidebarShowInternalDrives && isInternal)

                width: ListView.view.width
                height: 40
                radius: customizePlaces.appTheme.radiusM
                color: driveRowHover.containsMouse ? customizePlaces.appTheme.hoverOverlay : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10

                    Item {
                        width: 20
                        height: 32
                    }

                    Loaf.Icon {
                        name: driveRow.modelData.icon || (driveRow.modelData.provider === "mtp" ? "device-mobile" : (driveRow.modelData.is_external ? "usb" : "hard-drive"))
                        size: 16
                        color: driveRow.isEffectivelyHidden ? customizePlaces.appTheme.outline : customizePlaces.appTheme.primary
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Text {
                            text: customizePlaces.appTheme.resolveRustMessage((driveRow.modelData.name && String(driveRow.modelData.name).length > 0 ? driveRow.modelData.name : driveRow.modelData.device) || "")
                            color: driveRow.isEffectivelyHidden ? customizePlaces.appTheme.textMuted : customizePlaces.appTheme.textMain
                            font.pixelSize: customizePlaces.appTheme.fs(13)
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            opacity: driveRow.isEffectivelyHidden ? 0.6 : 1.0
                        }

                        Text {
                            text: (driveRow.isInternal ? qsTr("Internal") : qsTr("External")) + (driveRow.modelData.device ? " • " + driveRow.modelData.device : "") + (driveRow.modelData.mount_point ? " • " + driveRow.modelData.mount_point : "") + (!customizePlaces.appTheme.sidebarShowInternalDrives && driveRow.isInternal ? " (" + qsTr("hidden by setting") + ")" : "")
                            color: customizePlaces.appTheme.textMuted
                            font.pixelSize: customizePlaces.appTheme.fs(11)
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    Loaf.Button {
                        icon: driveRow.isEffectivelyHidden ? "eye-slash" : "eye"
                        variant: "text"
                        Accessible.name: driveRow.isEffectivelyHidden ? qsTr("Show in sidebar") : qsTr("Hide from sidebar")
                        tooltipText: Accessible.name
                        onClicked: {
                            if (driveRow.isInternal && !customizePlaces.appTheme.sidebarShowInternalDrives) {
                                customizePlaces.appTheme.sidebarShowInternalDrives = true;
                                if (driveRow.isIndividuallyHidden)
                                    customizePlaces.appTheme.setDriveHiddenInSidebar(driveRow.driveId, false);
                            } else {
                                customizePlaces.appTheme.setDriveHiddenInSidebar(driveRow.driveId, !driveRow.isIndividuallyHidden);
                            }
                        }
                    }
                }

                MouseArea {
                    id: driveRowHover
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.NoButton
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: customizePlaces.appTheme.separator
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Loaf.Button {
                text: qsTr("Unhide All Drives")
                icon: "arrow-counter-clockwise"
                variant: "tonal"
                enabled: Object.keys(customizePlaces.appTheme.sidebarHiddenDrives).length > 0 || !customizePlaces.appTheme.sidebarShowInternalDrives
                onClicked: {
                    customizePlaces.appTheme.sidebarHiddenDrives = {};
                    customizePlaces.appTheme.sidebarShowInternalDrives = true;
                }
            }

            Item {
                Layout.fillWidth: true
            }

            Loaf.Button {
                text: qsTr("Done")
                variant: "filled"
                onClicked: customizePlaces.close()
            }
        }
    }

    // 4. NETWORK DRIVES
    ColumnLayout {
        visible: customizePlaces.activeTab === "network"
        Layout.fillWidth: true
        spacing: 8

        Text {
            visible: customizeNetworkList.count === 0
            Layout.fillWidth: true
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            text: qsTr("No network locations are currently available.")
            color: customizePlaces.appTheme.textMuted
            font.pixelSize: customizePlaces.appTheme.fs(12)
            wrapMode: Text.Wrap
        }

        ListView {
            id: customizeNetworkList
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(320, customizePlaces.hostHeight * 0.42, contentHeight)
            clip: true
            model: {
                var np = [];
                for (var i = 0; i < customizePlaces.all.length; ++i) {
                    var p = customizePlaces.all[i];
                    if (p.kind === "network" || p.kind === "smb" || p.kind === "smb-discovery")
                        np.push(p);
                }
                return np;
            }
            ScrollBar.vertical: ScrollBar {}
            spacing: 4

            delegate: Rectangle {
                id: netRow
                required property var modelData
                required property int index
                readonly property string netId: (modelData && (modelData.id || modelData.path || modelData.name)) || ""
                readonly property bool isHidden: customizePlaces.appTheme.isDriveHiddenInSidebar(netId)

                width: ListView.view.width
                height: 40
                radius: customizePlaces.appTheme.radiusM
                color: netRowHover.containsMouse ? customizePlaces.appTheme.hoverOverlay : "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 10

                    Item {
                        width: 20
                        height: 32
                    }

                    Loaf.Icon {
                        name: netRow.modelData.icon || "network"
                        size: 16
                        color: netRow.isHidden ? customizePlaces.appTheme.outline : customizePlaces.appTheme.primary
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Text {
                            text: customizePlaces.appTheme.resolveRustMessage(netRow.modelData.name || netRow.modelData.label || netRow.modelData.server || "")
                            color: netRow.isHidden ? customizePlaces.appTheme.textMuted : customizePlaces.appTheme.textMain
                            font.pixelSize: customizePlaces.appTheme.fs(13)
                            font.bold: true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            opacity: netRow.isHidden ? 0.6 : 1.0
                        }

                        Text {
                            text: netRow.modelData.path || netRow.modelData.server || qsTr("Network share")
                            color: customizePlaces.appTheme.textMuted
                            font.pixelSize: customizePlaces.appTheme.fs(11)
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }

                    Loaf.Button {
                        icon: netRow.isHidden ? "eye-slash" : "eye"
                        variant: "text"
                        Accessible.name: netRow.isHidden ? qsTr("Show in sidebar") : qsTr("Hide from sidebar")
                        tooltipText: Accessible.name
                        onClicked: customizePlaces.appTheme.setDriveHiddenInSidebar(netRow.netId, !netRow.isHidden)
                    }

                    Loaf.Button {
                        icon: "trash"
                        variant: "text"
                        enabled: !!netRow.modelData.profile_id || netRow.modelData.kind === "smb-discovery" || (netRow.modelData.kind === "network" && !!netRow.modelData.path)
                        Accessible.name: qsTr("Remove network share")
                        tooltipText: enabled ? Accessible.name : ""
                        onClicked: {
                            if (netRow.modelData.profile_id)
                                customizePlaces.removeNetworkDriveRequested(netRow.modelData.profile_id, netRow.modelData.name);
                            else if (netRow.modelData.kind === "smb-discovery")
                                customizePlaces.coreBackend.ignore_smb_server(netRow.modelData.server);
                            else if (netRow.modelData.kind === "network" && netRow.modelData.path)
                                customizePlaces.coreBackend.remove_bookmark(netRow.modelData.path);
                        }
                    }
                }

                MouseArea {
                    id: netRowHover
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.NoButton
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: customizePlaces.appTheme.separator
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Loaf.Button {
                text: qsTr("Add Network Share…")
                icon: "plus"
                variant: "tonal"
                onClicked: {
                    customizePlaces.close();
                    customizePlaces.openNetworkEditorRequested();
                }
            }

            Item {
                Layout.fillWidth: true
            }

            Loaf.Button {
                text: qsTr("Done")
                variant: "filled"
                onClicked: customizePlaces.close()
            }
        }
    }
}
