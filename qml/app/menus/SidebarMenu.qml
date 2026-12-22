import QtQuick
import Loaf.Core
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

Loaf.Menu {
    id: sidebarMenu

    required property Theme appTheme
    required property LoafCore coreBackend
    required property bool sidebarExpanded

    signal toggleSidebarRequested
    signal customizeSidebarRequested
    signal openNetworkEditorRequested(var entry)
    signal newCustomTabRequested

    menuMinWidth: 210

    function showAt(px: real, py: real): void {
        model = [
            {
                text: sidebarMenu.sidebarExpanded ? qsTr("Collapse Sidebar") : qsTr("Expand Sidebar"),
                icon: sidebarMenu.sidebarExpanded ? "sidebar-simple" : "sidebar",
                action: function () {
                    sidebarMenu.toggleSidebarRequested();
                }
            },
            {
                text: qsTr("Customize Sidebar…"),
                icon: "sliders-horizontal",
                separatorBefore: true,
                action: function () {
                    sidebarMenu.customizeSidebarRequested();
                }
            },
            {
                text: qsTr("Add Network Share…"),
                icon: "network",
                action: function () {
                    sidebarMenu.openNetworkEditorRequested({});
                }
            },
            {
                text: qsTr("Scan for Network Shares"),
                icon: "arrows-clockwise",
                enabled: sidebarMenu.appTheme.smbAutoDiscovery,
                action: function () {
                    sidebarMenu.coreBackend.refresh_smb_discovery();
                }
            },
            {
                text: qsTr("New Custom Tab…"),
                icon: "plus",
                separatorBefore: true,
                action: function () {
                    sidebarMenu.newCustomTabRequested();
                }
            },
            {
                text: qsTr("Expand All Sections"),
                icon: "arrows-out-line-vertical",
                action: function () {
                    sidebarMenu.appTheme.sidebarCollapsedSections = {};
                }
            }
        ];
        openAt(px, py);
    }
}
