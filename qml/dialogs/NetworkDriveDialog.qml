import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Add or edit a saved SMB, WebDAV, SFTP, FTP/FTPS, or Rclone network drive profile.
Loaf.Dialog {
    id: networkDialog
    dialogWidth: 480

    property string editingId: ""
    property string editingProtocol: "smb"
    property string editingVfsCacheMode: "writes"
    readonly property bool isSmb: editingProtocol === "smb"
    readonly property bool isWebdav: editingProtocol === "webdav"
    readonly property bool isSftp: editingProtocol === "sftp"
    readonly property bool isFtp: editingProtocol === "ftp"
    readonly property bool isRclone: editingProtocol === "rclone"
    readonly property bool addingNew: editingId.length === 0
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
    readonly property var rcloneRemoteOptions: rcloneRemotes.map(function (r) {
        return {
            value: r.name,
            label: r.type ? (r.name + "  (" + r.type + ")") : r.name,
            icon: "cloud"
        };
    })
    title: editingId.length > 0 ? qsTr("Edit Network Drive") : qsTr("Add Network Drive")

    function openFor(profile) {
        var p = profile || {};
        editingId = p.profile_id || p.id || "";
        editingProtocol = p.protocol || "smb";
        editingVfsCacheMode = p.vfs_cache_mode || "writes";
        networkProtocolSelect.value = editingProtocol;
        networkNameField.text = theme.resolveRustMessage(p.name || p.label || "");
        networkServerField.text = p.server || "";
        networkShareField.text = p.share || "";
        networkUserField.text = p.username || "";
        networkDomainField.text = p.domain || "";
        networkPortField.text = (p.port && p.port > 0) ? p.port.toString() : "";
        networkSslSwitch.checked = (p.ssl !== undefined) ? p.ssl : (editingProtocol === "webdav");
        if (editingProtocol === "rclone" && typeof core !== "undefined" && core)
            core.refresh_rclone_remotes();
        open();
    }

    function protocolDescription() {
        if (isWebdav)
            return qsTr("Connect to a WebDAV cloud storage (Nextcloud, ownCloud, Apache) with your credentials.");
        if (isSftp)
            return qsTr("Connect over SSH (SFTP). Your SSH keys and ssh-agent are used automatically; leave username empty to use your SSH config.");
        if (isFtp)
            return qsTr("Connect to an FTP or FTPS server. Leave username empty for anonymous access.");
        if (isRclone) {
            if (typeof core !== "undefined" && core && !core.rclone_available)
                return qsTr("rclone was not found on PATH. Install rclone and configure remotes with `rclone config`.");
            return qsTr("Mount any cloud storage configured in rclone.conf (Google Drive, OneDrive, S3, Dropbox, etc.) via FUSE.");
        }
        return qsTr("Connect to a Windows, Samba or NAS share. Leave username empty for guest or passwordless shares.");
    }

    function defaultPortPlaceholder() {
        if (isWebdav)
            return networkSslSwitch.checked ? "443" : "80";
        if (isSftp)
            return "22";
        if (isFtp)
            return "21";
        return "445";
    }

    Loaf.Select {
        id: networkProtocolSelect
        Layout.fillWidth: true
        accessibleName: qsTr("Protocol")
        options: [
            {
                value: "smb",
                label: qsTr("SMB / CIFS"),
                icon: "network"
            },
            {
                value: "sftp",
                label: qsTr("SFTP (SSH)"),
                icon: "folder-simple-lock"
            },
            {
                value: "ftp",
                label: qsTr("FTP / FTPS"),
                icon: "swap"
            },
            {
                value: "webdav",
                label: qsTr("WebDAV"),
                icon: "globe"
            },
            {
                value: "rclone",
                label: qsTr("Rclone"),
                icon: "cloud"
            }
        ]
        value: networkDialog.editingProtocol
        onSelected: function (v) {
            var prev = networkDialog.editingProtocol;
            networkDialog.editingProtocol = v;
            if (v === "webdav" && prev !== "webdav")
                networkSslSwitch.checked = true;
            else if (v === "ftp" && prev !== "ftp")
                networkSslSwitch.checked = false;
            if (v === "rclone" && typeof core !== "undefined" && core)
                core.refresh_rclone_remotes();
        }
    }

    Text {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: theme.textMuted
        font.pixelSize: theme.fs(12)
        text: networkDialog.protocolDescription()
    }

    Text {
        text: qsTr("Display name")
        color: theme.textMuted
        font.pixelSize: theme.fs(12)
    }
    Loaf.TextField {
        id: networkNameField
        Layout.fillWidth: true
        color: theme.textMain
        placeholderText: networkDialog.isRclone ? qsTr("Google Drive") : (networkDialog.isSftp ? qsTr("Production Server") : (networkDialog.isFtp ? qsTr("FTP Archive") : (networkDialog.isWebdav ? qsTr("My Cloud") : qsTr("Studio NAS"))))
    }

    // Rclone remote picker + manual fallback
    ColumnLayout {
        visible: networkDialog.isRclone
        Layout.fillWidth: true
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("Rclone remote")
                color: theme.textMuted
                font.pixelSize: theme.fs(12)
                Layout.fillWidth: true
            }
            Loaf.Button {
                icon: "arrows-clockwise"
                variant: "ghost"
                Accessible.name: qsTr("Refresh rclone remotes")
                tooltipText: qsTr("Refresh remotes")
                onClicked: if (typeof core !== "undefined" && core)
                    core.refresh_rclone_remotes()
            }
        }

        Loaf.Select {
            visible: networkDialog.rcloneRemoteOptions.length > 0
            Layout.fillWidth: true
            placeholder: qsTr("Choose a configured remote…")
            options: networkDialog.rcloneRemoteOptions
            value: networkServerField.text.trim()
            onSelected: function (remoteName) {
                networkServerField.text = remoteName;
                if (networkNameField.text.trim().length === 0)
                    networkNameField.text = remoteName;
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Text {
                text: networkDialog.isRclone ? qsTr("Remote name (from rclone.conf)") : qsTr("Server / Host")
                color: theme.textMuted
                font.pixelSize: theme.fs(12)
            }
            Loaf.TextField {
                id: networkServerField
                Layout.fillWidth: true
                color: theme.textMain
                placeholderText: networkDialog.isRclone ? "gdrive" : (networkDialog.isWebdav ? "cloud.example.com" : (networkDialog.isSftp ? "server.example.com" : (networkDialog.isFtp ? "ftp.example.com" : "192.168.1.20")))
            }
        }
        ColumnLayout {
            visible: !networkDialog.isRclone
            Layout.preferredWidth: 90
            spacing: 6
            Text {
                text: qsTr("Port (opt)")
                color: theme.textMuted
                font.pixelSize: theme.fs(12)
            }
            Loaf.TextField {
                id: networkPortField
                Layout.fillWidth: true
                color: theme.textMain
                placeholderText: networkDialog.defaultPortPlaceholder()
            }
        }
    }

    Text {
        text: networkDialog.isSmb ? qsTr("Share name") : (networkDialog.isRclone ? qsTr("Remote subpath (optional)") : qsTr("Remote path (optional)"))
        color: theme.textMuted
        font.pixelSize: theme.fs(12)
    }
    Loaf.TextField {
        id: networkShareField
        Layout.fillWidth: true
        color: theme.textMain
        placeholderText: networkDialog.isWebdav ? "/remote.php/webdav" : (networkDialog.isSftp ? "/home/alice" : (networkDialog.isFtp ? "/pub" : (networkDialog.isRclone ? "Documents/Backups" : "media")))
    }

    RowLayout {
        visible: networkDialog.isWebdav || networkDialog.isFtp
        Layout.fillWidth: true
        spacing: 12
        Text {
            text: networkDialog.isFtp ? qsTr("Use FTPS (TLS/SSL)") : qsTr("Use HTTPS (SSL)")
            color: theme.textMain
            font.pixelSize: theme.fs(13)
            Layout.fillWidth: true
        }
        Loaf.Switch {
            id: networkSslSwitch
            checked: true
        }
    }

    ColumnLayout {
        visible: networkDialog.isRclone
        Layout.fillWidth: true
        spacing: 6
        Text {
            text: qsTr("VFS cache mode")
            color: theme.textMuted
            font.pixelSize: theme.fs(12)
        }
        Loaf.Select {
            Layout.fillWidth: true
            options: [
                {
                    value: "writes",
                    label: qsTr("Writes (recommended)")
                },
                {
                    value: "full",
                    label: qsTr("Full (best compatibility, caches reads & writes)")
                },
                {
                    value: "minimal",
                    label: qsTr("Minimal")
                },
                {
                    value: "off",
                    label: qsTr("Off")
                }
            ]
            value: networkDialog.editingVfsCacheMode
            onSelected: function (mode) {
                networkDialog.editingVfsCacheMode = mode;
            }
        }
    }

    RowLayout {
        visible: !networkDialog.isRclone
        Layout.fillWidth: true
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Text {
                text: qsTr("Username (optional)")
                color: theme.textMuted
                font.pixelSize: theme.fs(12)
            }
            Loaf.TextField {
                id: networkUserField
                Layout.fillWidth: true
                color: theme.textMain
                placeholderText: "alice"
            }
        }
        ColumnLayout {
            visible: networkDialog.isSmb
            Layout.fillWidth: true
            spacing: 6
            Text {
                text: qsTr("Domain (optional)")
                color: theme.textMuted
                font.pixelSize: theme.fs(12)
            }
            Loaf.TextField {
                id: networkDomainField
                Layout.fillWidth: true
                color: theme.textMain
                placeholderText: "WORKGROUP"
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Item {
            Layout.fillWidth: true
        }
        Loaf.Button {
            text: qsTr("Cancel")
            variant: "text"
            onClicked: networkDialog.close()
        }
        Loaf.Button {
            text: networkDialog.editingId.length > 0 ? qsTr("Save") : qsTr("Add and Connect")
            variant: "filled"
            enabled: networkServerField.text.trim().length > 0 && (!networkDialog.isSmb || networkShareField.text.trim().length > 0)
            onClicked: {
                var connectAfterSaving = networkDialog.addingNew;
                var proto = networkDialog.editingProtocol;
                var id = "";
                if (proto === "rclone") {
                    id = core.save_rclone_profile(networkDialog.editingId, networkNameField.text, networkServerField.text, networkShareField.text, networkDialog.editingVfsCacheMode);
                } else {
                    var portNum = parseInt(networkPortField.text.trim(), 10);
                    if (isNaN(portNum) || portNum <= 0 || portNum > 65535)
                        portNum = 0;
                    id = core.save_network_profile(networkDialog.editingId, proto, networkNameField.text, networkServerField.text, networkShareField.text, networkUserField.text, networkDomainField.text, portNum, networkSslSwitch.checked);
                }
                if (id.length === 0) {
                    window.toast("error", networkDialog.isRclone ? qsTr("Remote name is required") : qsTr("Server address is required"));
                    return;
                }
                networkDialog.editingId = id;
                networkDialog.close();
                if (connectAfterSaving)
                    core.connect_network(id, "", false);
                else
                    window.toast("info", qsTr("Network drive saved"));
            }
        }
    }
}
