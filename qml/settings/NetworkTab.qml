import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

ColumnLayout {
    id: root

    property string searchQuery: ""
    signal openNetworkEditorRequested(var profile)
    signal removeNetworkDriveRequested(string id, string label)

    function matches(keywords) {
        return Search.matches(searchQuery, keywords);
    }

    readonly property bool matchSaved: matches("saved drives network shares storage connect mount remote host server edit rename remove sftp ftp ftps webdav smb")
    readonly property bool matchRclone: matches("rclone cloud google drive onedrive dropbox s3 fuse remotes mount")
    readonly property bool matchDiscovery: matches("auto discovery scan network servers find detect lan avahi mdns bonjour netbios ws-discovery")
    readonly property int matchCount: (searchQuery && searchQuery.trim().length > 0) ? ((matchSaved ? 1 : 0) + (matchRclone ? 1 : 0) + (matchDiscovery ? 1 : 0)) : 0

    readonly property var rcloneRemotes: {
        if (typeof core !== "undefined" && core && core.rclone_remotes_json) {
            try {
                return JSON.parse(core.rclone_remotes_json || "[]");
            } catch (e) {
                return [];
            }
        }
        return [];
    }
    readonly property bool rcloneAvailable: typeof core !== "undefined" && core && core.rclone_available === true
    readonly property bool rcloneScanning: typeof core !== "undefined" && core && core.rclone_scanning === true

    Component.onCompleted: {
        if (typeof core !== "undefined" && core)
            core.refresh_rclone_remotes();
    }

    readonly property var profiles: {
        if (typeof core !== "undefined" && core && (core.network_profiles_json || core.smb_profiles_json)) {
            try {
                return JSON.parse(core.network_profiles_json || core.smb_profiles_json || "[]");
            } catch (e) {
                return [];
            }
        }
        return [];
    }

    readonly property var discovered: {
        if (typeof core !== "undefined" && core && core.smb_discovered_json) {
            try {
                return JSON.parse(core.smb_discovered_json || "[]");
            } catch (e) {
                return [];
            }
        }
        return [];
    }

    readonly property bool scanning: typeof core !== "undefined" && core && core.smb_discovery_scanning === true
    readonly property bool discoveryEnabled: theme.smbAutoDiscovery

    function serverSubtitle(entry) {
        var parts = [];
        if (entry.server && entry.server !== entry.name)
            parts.push(entry.server);
        if (entry.address && entry.address !== entry.server)
            parts.push(entry.address);
        return parts.join("  ·  ");
    }

    function addShare(server, share) {
        if (typeof core !== "undefined" && core && share)
            core.add_smb_discovered(server, share);
    }

    function connectDiscovered(entry) {
        if (!entry)
            return;
        if (entry.shares && entry.shares.length > 0) {
            addShare(entry.server, entry.shares[0]);
        } else {
            root.openNetworkEditorRequested({
                server: entry.server || "",
                name: entry.name || entry.server || ""
            });
        }
    }

    function openRename(drive) {
        renamePrompt.targetDrive = drive;
        renamePrompt.initialText = drive.label || drive.name || "";
        renamePrompt.open();
    }

    Layout.fillWidth: true
    spacing: 16

    function driveUri(d) {
        if (d.uri && d.uri.length > 0)
            return d.uri;
        var srv = d.server || "";
        if (d.port && d.port > 0)
            srv += ":" + d.port;
        var sh = d.share || "";
        if (sh && sh.indexOf("/") !== 0)
            sh = "/" + sh;
        var user = d.username ? (d.username + "@") : "";
        return "//" + user + srv + sh;
    }

    function driveSubtitle(d) {
        var parts = [driveUri(d)];
        if (d.connected && Number(d.total_bytes) > 0)
            parts.push(qsTr("%1 free of %2").arg(d.free_str || "").arg(d.total_str || ""));
        else if (!d.connected)
            parts.push(qsTr("Offline"));
        return parts.join("  ·  ");
    }

    // Saved drives
    SettingControls.Card {
        visible: root.matchSaved
        title: qsTr("Saved Drives")
        subtitle: qsTr("Network shares and remote storage you have added")
        icon: "hard-drives"

        SettingControls.Row {
            icon: "plus-circle"
            title: root.profiles.length === 0 ? qsTr("No saved drives yet") : qsTr("Add a drive")
            subtitle: qsTr("SMB, SFTP, FTP, WebDAV, or Rclone cloud storage")

            Loaf.Button {
                text: qsTr("Add Drive")
                icon: "plus"
                variant: "filled"
                onClicked: root.openNetworkEditorRequested({})
            }
        }

        Repeater {
            model: root.profiles

            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 0

                SettingControls.Divider {}

                SettingControls.Row {
                    icon: modelData.icon || "hard-drives"
                    title: modelData.label || qsTr("Network Drive")
                    subtitle: root.driveSubtitle(modelData)

                    Loaf.Button {
                        icon: "tag"
                        variant: "ghost"
                        Accessible.name: qsTr("Rename drive")
                        tooltipText: qsTr("Rename")
                        onClicked: root.openRename(modelData)
                    }

                    Loaf.Button {
                        icon: "pencil-simple"
                        variant: "ghost"
                        Accessible.name: qsTr("Edit drive")
                        tooltipText: qsTr("Edit")
                        onClicked: root.openNetworkEditorRequested(modelData)
                    }

                    Loaf.Button {
                        icon: "trash"
                        variant: "ghost"
                        Accessible.name: qsTr("Remove drive")
                        tooltipText: qsTr("Remove")
                        onClicked: root.removeNetworkDriveRequested(modelData.id, modelData.label)
                    }

                    Loaf.Button {
                        text: modelData.connected ? qsTr("Disconnect") : qsTr("Connect")
                        icon: modelData.connected ? "plug-slash" : "plug"
                        variant: modelData.connected ? "tonal" : "filled"
                        onClicked: {
                            if (typeof core === "undefined" || !core)
                                return;
                            if (modelData.connected)
                                core.disconnect_network(modelData.id);
                            else
                                core.connect_network(modelData.id, "", false);
                        }
                    }
                }
            }
        }
    }

    // Rclone remotes auto-discovered from rclone.conf
    SettingControls.Card {
        visible: root.matchRclone
        title: qsTr("Rclone Cloud Remotes")
        subtitle: qsTr("Remotes configured in rclone.conf mounted via FUSE")
        icon: "cloud"

        SettingControls.Row {
            icon: "cloud"
            title: !root.rcloneAvailable ? qsTr("rclone not installed") : (root.rcloneScanning ? qsTr("Scanning rclone remotes…") : (root.rcloneRemotes.length === 0 ? qsTr("No rclone remotes found") : qsTr("%n remote(s) configured", "", root.rcloneRemotes.length)))
            subtitle: !root.rcloneAvailable ? qsTr("Install rclone and fusermount3 on PATH, then run `rclone config`") : (root.rcloneRemotes.length === 0 ? qsTr("Run `rclone config` in a terminal to add cloud storage remotes") : qsTr("Add a remote to Saved Drives or connect directly"))

            Loaf.Button {
                icon: "arrows-clockwise"
                variant: "ghost"
                enabled: !root.rcloneScanning
                Accessible.name: qsTr("Refresh rclone remotes")
                tooltipText: qsTr("Refresh remotes")
                onClicked: if (typeof core !== "undefined" && core)
                    core.refresh_rclone_remotes()
            }
        }

        Repeater {
            model: root.rcloneAvailable ? root.rcloneRemotes : []

            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 0

                SettingControls.Divider {}

                SettingControls.Row {
                    icon: "cloud"
                    title: modelData.name || ""
                    subtitle: modelData.type ? qsTr("Rclone %1 remote").arg(modelData.type) : qsTr("Rclone remote")

                    Loaf.Button {
                        text: qsTr("Add")
                        icon: "plus"
                        variant: "tonal"
                        onClicked: {
                            if (typeof core !== "undefined" && core)
                                core.add_rclone_remote(modelData.name, modelData.type || "");
                        }
                    }

                    Loaf.Button {
                        text: qsTr("Connect")
                        icon: "plug"
                        variant: "filled"
                        onClicked: {
                            if (typeof core !== "undefined" && core) {
                                var id = core.add_rclone_remote(modelData.name, modelData.type || "");
                                if (id && id.length > 0)
                                    core.connect_network(id, "", false);
                            }
                        }
                    }
                }
            }
        }
    }

    // Discovery
    SettingControls.Card {
        visible: root.matchDiscovery
        title: qsTr("Auto Discovery")
        subtitle: qsTr("Find shared drives on your local network")
        icon: "broadcast"

        SettingControls.Row {
            icon: "broadcast"
            title: qsTr("Scan the local network")
            subtitle: !root.discoveryEnabled ? qsTr("Off. Turn on to look for NAS and shared folders on your LAN") : (root.scanning ? qsTr("Scanning…") : (root.discovered.length === 0 ? qsTr("Nothing found. Check that file sharing is on, then scan again") : qsTr("%n device(s) found", "", root.discovered.length)))

            Loaf.Button {
                id: refreshDiscoveryBtn
                visible: root.discoveryEnabled
                icon: "arrows-clockwise"
                variant: "ghost"
                enabled: !root.scanning
                Accessible.name: qsTr("Scan network now")
                tooltipText: qsTr("Scan again")
                onClicked: if (typeof core !== "undefined" && core)
                    core.refresh_smb_discovery()

                RotationAnimation {
                    target: refreshDiscoveryBtn
                    property: "rotation"
                    from: 0
                    to: 360
                    duration: 800
                    loops: Animation.Infinite
                    running: root.visible && root.scanning && theme.animate
                    onRunningChanged: if (!running)
                        refreshDiscoveryBtn.rotation = 0
                }
            }

            Loaf.Switch {
                checked: theme.smbAutoDiscovery
                Accessible.name: qsTr("Auto discovery")
                onToggled: function (c) {
                    theme.smbAutoDiscovery = c;
                }
            }
        }

        Repeater {
            model: root.discoveryEnabled ? root.discovered : []

            delegate: ColumnLayout {
                required property var modelData
                readonly property var entry: modelData
                Layout.fillWidth: true
                spacing: 0
                opacity: entry.ignored ? 0.55 : 1.0

                SettingControls.Divider {}

                SettingControls.Row {
                    icon: entry.ignored ? "eye-slash" : "network"
                    title: entry.name || entry.server || qsTr("Network Device")
                    subtitle: root.serverSubtitle(entry)

                    // Each share gets a one-click add; servers without a
                    // share list go through the editor instead.
                    Repeater {
                        model: !entry.ignored && entry.shares ? entry.shares : []
                        delegate: Loaf.Button {
                            required property string modelData
                            text: modelData
                            icon: "plus"
                            variant: "tonal"
                            onClicked: root.addShare(entry.server, modelData)
                        }
                    }

                    Loaf.Button {
                        icon: entry.ignored ? "eye" : "eye-slash"
                        variant: "ghost"
                        Accessible.name: entry.ignored ? qsTr("Show drive") : qsTr("Ignore drive")
                        tooltipText: entry.ignored ? qsTr("Restore") : qsTr("Ignore")
                        onClicked: {
                            if (typeof core === "undefined" || !core)
                                return;
                            if (entry.ignored)
                                core.unignore_smb_server(entry.server);
                            else
                                core.ignore_smb_server(entry.server);
                        }
                    }

                    Loaf.Button {
                        visible: !entry.ignored && (!entry.shares || entry.shares.length === 0)
                        text: qsTr("Connect")
                        icon: "plug"
                        variant: "filled"
                        onClicked: root.connectDiscovered(entry)
                    }
                }
            }
        }
    }

    // Single dialog for quick rename
    Loaf.TextPrompt {
        id: renamePrompt
        title: qsTr("Rename Drive")
        label: qsTr("Display name:")
        confirmText: qsTr("Save")
        property var targetDrive: null

        onAccepted: function (newName) {
            if (!targetDrive || !newName.trim())
                return;
            var d = targetDrive;
            if (typeof core !== "undefined" && core) {
                if (d.protocol === "rclone")
                    core.save_rclone_profile(d.id, newName.trim(), d.server || "", d.share || "", d.vfs_cache_mode || "writes");
                else
                    core.save_network_profile(d.id, d.protocol || "smb", newName.trim(), d.server || "", d.share || "", d.username || "", d.domain || "", d.port || 0, d.ssl !== undefined ? d.ssl : true);
            }
            if (typeof window !== "undefined" && window.toast)
                window.toast("info", qsTr("Drive renamed"));
        }
    }
}
