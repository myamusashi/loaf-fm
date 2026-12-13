import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// PC Dashboard: hostname header with device type icon, plus reorderable /
// customizable sections (places, frequent, internal drives, external drives).
// Drives are compact DriveCard rows grouped on one surface; all
// controls come from the shared component library (SectionHeader, LoafButton,
// MaterialShape, UsageBar, LoafMenu, LoafTextPrompt).
Item {
    id: pcView

    readonly property var knownSections: ["places", "frequent", "internal", "external", "remotes", "network"]
    readonly property var sectionOrder: controller.sectionOrder
    readonly property var sectionConfig: controller.sectionConfig
    property bool isCustomizing: false
    readonly property bool customizing: pcView.isCustomizing

    readonly property var allDrives: controller.allDrives
    readonly property var internalDrives: controller.internalDrives
    readonly property var externalDrives: controller.externalDrives
    readonly property var frequentDirs: controller.frequentDirs
    readonly property var discoveredServers: controller.discoveredServers
    readonly property var remoteItems: controller.remoteItems
    readonly property int connectedRemotes: controller.connectedRemotes
    readonly property real totalInternalBytes: controller.totalInternalBytes
    readonly property real usedInternalBytes: controller.usedInternalBytes
    readonly property real freeInternalBytes: controller.freeInternalBytes
    readonly property real overallUsage: controller.overallUsage
    readonly property var quickPlaces: controller.quickPlaces

    property string renameDevice: ""

    function sectionVisible(secKey) {
        var cfg = controller.sectionConfig[secKey];
        return cfg ? cfg.visible !== false : true;
    }

    function sectionView(secKey) {
        var cfg = controller.sectionConfig[secKey];
        return (cfg && cfg.view === "carousel") ? "carousel" : "grid";
    }

    // A section only exists when it has something to show. External Storage in
    // particular must never appear (not even while customizing) with no drives.
    function sectionExists(secKey) {
        if (secKey === "external")
            return pcView.externalDrives.length > 0;
        if (secKey === "internal")
            return pcView.internalDrives.length > 0;
        if (secKey === "remotes")
            return pcView.remoteItems.length > 0;
        if (secKey === "network")
            return theme.smbAutoDiscovery && pcView.discoveredServers.length > 0;
        return true;
    }

    function sectionIcon(key) {
        switch (key) {
        case "places":
            return "folder";
        case "frequent":
            return "clock";
        case "internal":
            return "hard-drives";
        case "external":
            return "usb";
        case "remotes":
            return "plugs-connected";
        default:
            return "network";
        }
    }

    function sectionTitle(key) {
        switch (key) {
        case "places":
            return qsTr("Places");
        case "frequent":
            return qsTr("Frequent");
        case "internal":
            return qsTr("Internal Storage");
        case "external":
            return qsTr("External Storage");
        case "remotes":
            return qsTr("Remotes");
        default:
            return qsTr("Network Shares");
        }
    }

    // Sections that can switch between a grid and a carousel.
    function sectionHasViews(key) {
        return key === "places" || key === "frequent";
    }

    function setSectionView(secId, view) {
        controller.setSectionView(secId, view);
    }

    function toggleSectionVisibility(secId) {
        controller.toggleSectionVisibility(secId);
    }

    function toggleSectionView(secId) {
        controller.toggleSectionView(secId);
    }

    function serverSubtitle(entry) {
        return controller.serverSubtitle(entry);
    }

    function addDiscoveredShare(server, share) {
        if (typeof core !== "undefined" && core && share)
            core.add_smb_discovered(server, share);
    }

    function columnCount(minCellWidth) {
        return Math.max(1, Math.floor(pcFlick.width / minCellWidth));
    }

    function isMounted(d) {
        if (!d)
            return false;
        if (d.mounted !== undefined)
            return d.mounted === true;
        return d.is_mounted === true;
    }

    function openDrive(d) {
        window.openDrive(d, false);
    }

    function mountDrive(d) {
        window.mountDrive(d);
    }

    function unmountDrive(d) {
        window.unmountDrive(d);
    }

    function openFolder(path) {
        window.showFiles();
        engine.set_path(path);
    }

    function openPopupMenu(items, sceneX, sceneY) {
        pcPopupMenuLoader.cancelUnload();
        pcPopupMenuLoader.active = true;
        var m = pcPopupMenuLoader.item;
        if (!m)
            return;
        m.model = items;
        m.openAt(sceneX, sceneY);
    }

    function requestRename(d) {
        if (!d)
            return;
        pcView.renameDevice = d.device;
        renamePromptLoader.cancelUnload();
        renamePromptLoader.active = true;
        var p = renamePromptLoader.item;
        if (!p)
            return;
        p.initialText = theme.resolveRustMessage(d.name || "");
        p.label = theme.resolveRustMessage(d.name || "");
        p.open();
    }

    function requestPcRename() {
        pcNamePromptLoader.cancelUnload();
        pcNamePromptLoader.active = true;
        var p = pcNamePromptLoader.item;
        if (!p)
            return;
        p.initialText = core.pc_name || core.hostname || qsTr("This PC");
        p.open();
    }

    function openPcMenu(px, py) {
        openPopupMenu([
            {
                "text": qsTr("Rename This PC…"),
                "icon": "pencil-simple",
                "action": function () {
                    pcView.requestPcRename();
                }
            },
            {
                "text": qsTr("Reset to Hostname"),
                "icon": "arrow-counter-clockwise",
                "separatorBefore": true,
                "enabled": core.pc_name.length > 0,
                "action": function () {
                    core.set_pc_custom_name("");
                }
            }
        ], px, py);
    }

    function driveMenuModel(d) {
        var mounted = pcView.isMounted(d);
        var external = d && d.is_external === true;
        var isMtp = d && d.provider === "mtp";
        var isGvfsMtp = d && d.provider === "gvfs-mtp";
        var isLoop = d && d.provider === "loop";
        var isVirtual = isMtp;
        var items = [];

        items.push({
            "text": qsTr("Open"),
            "icon": "folder-open",
            "enabled": mounted || isVirtual,
            "action": function () {
                pcView.openDrive(d);
            }
        });
        if (!mounted) {
            items.push({
                "text": isMtp ? qsTr("Browse") : qsTr("Mount"),
                "icon": isMtp ? "plugs-connected" : "download",
                "separatorBefore": true,
                "action": function () {
                    pcView.mountDrive(d);
                }
            });
        }
        if (mounted && !isVirtual && !isGvfsMtp && d.mount_point && d.mount_point.indexOf("/") === 0 && core.is_disk_usage_supported(d.mount_point)) {
            items.push({
                "text": qsTr("Analyze Disk Usage"),
                "icon": "chart-donut",
                "action": function () {
                    window.showProperties([d.mount_point], true);
                }
            });
        }
        if (mounted && !isMtp) {
            items.push({
                "text": qsTr("Unmount"),
                "icon": "eject",
                "separatorBefore": true,
                "action": function () {
                    pcView.unmountDrive(d);
                }
            });
        }
        if (isLoop && d.disk) {
            items.push({
                "text": qsTr("Detach Image"),
                "icon": "eject",
                "separatorBefore": !mounted,
                "action": function () {
                    core.eject_drive(d.disk);
                }
            });
        } else if (external && d.disk && !isVirtual && !isGvfsMtp) {
            if (d.disk.indexOf("/dev/") === 0) {
                items.push({
                    "text": qsTr("Flash Image to Drive…"),
                    "icon": "usb",
                    "separatorBefore": !mounted,
                    "action": function () {
                        window.openUsbFlash("", d.disk);
                    }
                });
                items.push({
                    "text": qsTr("Format…"),
                    "icon": "eraser",
                    "action": function () {
                        window.openDiskFormat(d.crypt_device || d.device || "", d.disk);
                    }
                });
            }
            items.push({
                "text": qsTr("Eject (Safely Remove)"),
                "icon": "eject",
                "separatorBefore": !mounted && d.disk.indexOf("/dev/") !== 0,
                "action": function () {
                    core.eject_drive(d.disk);
                }
            });
        }
        if (d.is_encrypted && d.crypt_device && !isVirtual && !isGvfsMtp && !isLoop) {
            items.push({
                "text": qsTr("Lock Encrypted Drive"),
                "icon": "lock",
                "enabled": !mounted,
                "action": function () {
                    core.lock_drive(d.crypt_device);
                }
            });
        }
        if (!isVirtual && !isGvfsMtp && !isLoop) {
            items.push({
                "text": qsTr("Rename"),
                "icon": "pencil-simple",
                "separatorBefore": true,
                "action": function () {
                    pcView.requestRename(d);
                }
            });
        }
        var driveId = (d && (d.device || d.name)) || "";
        if (driveId.length > 0) {
            var isHiddenInSidebar = theme.isDriveHiddenInSidebar(driveId);
            items.push({
                "text": isHiddenInSidebar ? qsTr("Show in Sidebar") : qsTr("Hide from Sidebar"),
                "icon": isHiddenInSidebar ? "eye" : "eye-slash",
                "separatorBefore": true,
                "action": function () {
                    theme.setDriveHiddenInSidebar(driveId, !isHiddenInSidebar);
                }
            });
        }
        return items;
    }

    function openDriveMenu(d, sceneX, sceneY) {
        openPopupMenu(pcView.driveMenuModel(d), sceneX, sceneY);
    }

    function openRemote(r) {
        if (!r)
            return;
        if (r.kind === "bookmark") {
            if (r.path)
                core.open_uri(r.path);
            return;
        }
        if (r.connected && r.path) {
            pcView.openFolder(r.path);
            return;
        }
        core.connect_network(r.id, "", false);
    }

    function remoteMenuModel(r) {
        var items = [];
        if (!r)
            return items;
        if (r.kind === "bookmark") {
            items.push({
                "text": qsTr("Open"),
                "icon": "folder-open",
                "action": function () {
                    pcView.openRemote(r);
                }
            });
            return items;
        }
        items.push({
            "text": qsTr("Open"),
            "icon": "folder-open",
            "enabled": r.connected === true,
            "action": function () {
                pcView.openRemote(r);
            }
        });
        if (!r.connected) {
            items.push({
                "text": qsTr("Connect"),
                "icon": "plug",
                "separatorBefore": true,
                "action": function () {
                    core.connect_network(r.id, "", false);
                }
            });
        } else {
            items.push({
                "text": qsTr("Disconnect"),
                "icon": "plug-slash",
                "separatorBefore": true,
                "action": function () {
                    core.disconnect_network(r.id);
                }
            });
        }
        items.push({
            "text": qsTr("Edit Remote…"),
            "icon": "pencil-simple",
            "separatorBefore": true,
            "action": function () {
                window.openSmbEditor(r);
            }
        });
        items.push({
            "text": qsTr("Remove Remote"),
            "icon": "x",
            "danger": true,
            "action": function () {
                window.removeNetworkDrive(r.id, r.name);
            }
        });
        return items;
    }

    function openRemoteMenu(r, sceneX, sceneY) {
        openPopupMenu(pcView.remoteMenuModel(r), sceneX, sceneY);
    }

    function sectionBodyComponent(key) {
        switch (key) {
        case "places":
            return placesSectionComponent;
        case "frequent":
            return frequentSectionComponent;
        case "internal":
            return internalDrivesSectionComponent;
        case "external":
            return externalDrivesSectionComponent;
        case "remotes":
            return remotesSectionComponent;
        default:
            return networkSectionComponent;
        }
    }

    Component.onCompleted: {
        controller.loadCustomization();
        controller.updateDrivesJson(core.drives_json || "[]");
        controller.updateFrequentDirsJson(core.frequent_dirs_json || "[]");
        controller.updateDiscoveredServersJson(core.smb_discovered_json || "[]");
        controller.updateNetworkAndPlacesJson(core.network_profiles_json || "[]", core.places_json || "[]");
    }

    PcDashboardController {
        id: controller
    }

    Connections {
        target: core
        function onDrives_jsonChanged() {
            controller.updateDrivesJson(core.drives_json || "[]");
        }
        function onFrequent_dirs_jsonChanged() {
            controller.updateFrequentDirsJson(core.frequent_dirs_json || "[]");
        }
        function onSmb_discovered_jsonChanged() {
            controller.updateDiscoveredServersJson(core.smb_discovered_json || "[]");
        }
        function onNetwork_profiles_jsonChanged() {
            controller.updateNetworkAndPlacesJson(core.network_profiles_json || "[]", core.places_json || "[]");
        }
        function onPlaces_jsonChanged() {
            controller.updateNetworkAndPlacesJson(core.network_profiles_json || "[]", core.places_json || "[]");
        }
    }

    Flickable {
        id: pcFlick
        anchors.fill: parent
        contentWidth: width
        contentHeight: pcCol.implicitHeight + 48
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: pcCol
            width: pcFlick.width
            spacing: 24

            HeroHeader {
                Layout.fillWidth: true
                Layout.topMargin: 4
                appTheme: theme
                deviceType: core.device_type
                pcName: core.pc_name
                hostname: core.hostname
                totalInternalBytes: pcView.totalInternalBytes
                freeInternalBytes: pcView.freeInternalBytes
                showDecorations: pcFlick.width > 720
                customizing: pcView.customizing
                onPcMenuRequested: function (sceneX, sceneY) {
                    pcView.openPcMenu(sceneX, sceneY);
                }
                onToggleCustomizingRequested: pcView.isCustomizing = !pcView.isCustomizing
            }

            CustomizePanel {
                Layout.fillWidth: true
                appTheme: theme
                controller: controller
                customizing: pcView.customizing
                smbAutoDiscovery: theme.smbAutoDiscovery
                onSectionReordered: function (fromIndex, toIndex) {
                    controller.reorderSection(fromIndex, toIndex);
                }
                onSectionVisibilityToggled: function (sectionKey) {
                    pcView.toggleSectionVisibility(sectionKey);
                }
                onSectionViewSelected: function (sectionKey, view) {
                    pcView.setSectionView(sectionKey, view);
                }
            }

            Repeater {
                model: pcView.sectionOrder

                delegate: ColumnLayout {
                    id: sectionDelegate
                    required property string modelData

                    property string secKey: sectionDelegate.modelData
                    property bool secVisible: pcView.sectionVisible(sectionDelegate.secKey)
                    property string secView: pcView.sectionView(sectionDelegate.secKey)
                    readonly property bool sectionHasContent: pcView.sectionExists(sectionDelegate.secKey)

                    Layout.fillWidth: true
                    spacing: 12
                    visible: sectionDelegate.sectionHasContent && sectionDelegate.secVisible
                    opacity: 0

                    Component.onCompleted: opacity = 1
                    Behavior on opacity {
                        enabled: theme.animate
                        NumberAnimation {
                            duration: theme.durationNormal
                            easing.type: Easing.OutCubic
                        }
                    }

                    SectionHeader {
                        Layout.fillWidth: true
                        icon: pcView.sectionIcon(sectionDelegate.secKey)
                        title: pcView.sectionTitle(sectionDelegate.secKey)
                        subtitle: sectionDelegate.secKey === "external" ? theme.plural(pcView.externalDrives.length, qsTr("1 drive connected"), qsTr("%1 drives connected")) : (sectionDelegate.secKey === "remotes" ? (pcView.connectedRemotes > 0 ? qsTr("%1 connected · %2 total").arg(pcView.connectedRemotes).arg(pcView.remoteItems.length) : theme.plural(pcView.remoteItems.length, qsTr("1 remote saved"), qsTr("%1 remotes saved"))) : (sectionDelegate.secKey === "network" ? theme.plural(pcView.discoveredServers.length, qsTr("1 server found"), qsTr("%1 servers found")) : (sectionDelegate.secKey === "internal" && pcView.totalInternalBytes > 0 ? qsTr("%1 free").arg(LoafFormat.formatBytes(pcView.freeInternalBytes)) : "")))
                        Loaf.Button {
                            visible: sectionDelegate.secKey === "network" && !pcView.customizing
                            text: qsTr("Scan")
                            icon: "arrows-clockwise"
                            variant: "tonal"
                            enabled: core.smb_discovery_scanning !== true
                            onClicked: core.refresh_smb_discovery()
                        }
                        Loaf.Button {
                            visible: sectionDelegate.secKey === "remotes" && !pcView.customizing
                            text: qsTr("Add")
                            icon: "plus"
                            variant: "tonal"
                            onClicked: window.openSmbEditor({})
                        }
                    }

                    Loader {
                        Layout.fillWidth: true
                        Layout.preferredHeight: item ? item.implicitHeight : 0
                        active: sectionDelegate.secVisible && sectionDelegate.sectionHasContent
                        sourceComponent: pcView.sectionBodyComponent(sectionDelegate.secKey)
                    }
                }
            }
        }
    }

    Component {
        id: placesSectionComponent

        PlacesSection {
            appTheme: theme
            quickPlaces: pcView.quickPlaces
            viewMode: pcView.sectionView("places")
            gridColumns: pcView.columnCount(150)
            onPlaceActivated: function (path) {
                pcView.openFolder(path);
            }
        }
    }

    Component {
        id: frequentSectionComponent

        FrequentSection {
            appTheme: theme
            frequentDirs: pcView.frequentDirs
            viewMode: pcView.sectionView("frequent")
            gridColumns: pcView.columnCount(200)
            onDirectoryActivated: function (path) {
                pcView.openFolder(path);
            }
        }
    }

    Component {
        id: internalDrivesSectionComponent

        ColumnLayout {
            spacing: 12
            Loaf.ListGroup {
                Repeater {
                    model: pcView.internalDrives
                    delegate: driveDelegate
                }
            }
        }
    }

    Component {
        id: externalDrivesSectionComponent

        ColumnLayout {
            spacing: 12
            Loaf.ListGroup {
                Repeater {
                    model: pcView.externalDrives
                    delegate: driveDelegate
                }
            }
        }
    }

    Component {
        id: remotesSectionComponent

        ColumnLayout {
            spacing: 12
            Loaf.ListGroup {
                Repeater {
                    model: pcView.remoteItems
                    delegate: remoteDelegate
                }
            }
        }
    }

    Component {
        id: networkSectionComponent

        NetworkSection {
            appTheme: theme
            controller: controller
            discoveredServers: pcView.discoveredServers
            onOpenEditorRequested: function (entry) {
                window.openSmbEditor(entry);
            }
            onAddShareRequested: function (server, share) {
                pcView.addDiscoveredShare(server, share);
            }
            onIgnoreServerRequested: function (server) {
                core.ignore_smb_server(server);
            }
        }
    }

    Component {
        id: driveDelegate

        DriveCard {
            id: driveCard
            required property var modelData
            drive: driveCard.modelData

            onActivated: pcView.openDrive(driveCard.drive)
            onMountRequested: pcView.mountDrive(driveCard.drive)
            onContextRequested: function (mx, my) {
                var p = driveCard.mapToItem(null, mx - driveCard.x, my - driveCard.y);
                pcView.openDriveMenu(driveCard.drive, p.x, p.y);
            }
        }
    }

    Component {
        id: remoteDelegate

        RemoteCard {
            id: remoteCard
            required property var modelData
            remote: remoteCard.modelData

            onActivated: pcView.openRemote(remoteCard.remote)
            onActionRequested: pcView.openRemote(remoteCard.remote)
            onContextRequested: function (mx, my) {
                var p = remoteCard.mapToItem(null, mx - remoteCard.x, my - remoteCard.y);
                pcView.openRemoteMenu(remoteCard.remote, p.x, p.y);
            }
        }
    }

    LazyOverlayLoader {
        id: pcPopupMenuLoader
        sourceComponent: Component {
            Loaf.Menu {
                parent: Overlay.overlay
                model: []
                menuMinWidth: 208
            }
        }
    }

    LazyOverlayLoader {
        id: renamePromptLoader
        sourceComponent: Component {
            Loaf.TextPrompt {
                id: renamePrompt
                title: qsTr("Rename Drive")
                confirmText: qsTr("Rename")
                placeholder: qsTr("Drive name")
                onAccepted: function (text) {
                    var name = String(text).trim();
                    if (name.length > 0 && pcView.renameDevice.length > 0)
                        core.rename_drive(pcView.renameDevice, name);
                }
            }
        }
    }

    LazyOverlayLoader {
        id: pcNamePromptLoader
        sourceComponent: Component {
            Loaf.TextPrompt {
                id: pcNamePrompt
                title: qsTr("Rename This PC")
                label: qsTr("Leave empty to use the hostname (%1)").arg(core.hostname || qsTr("This PC"))
                placeholder: core.hostname || qsTr("This PC")
                confirmText: qsTr("Save")
                onAccepted: function (text) {
                    core.set_pc_custom_name(String(text).trim());
                }
            }
        }
    }
}
