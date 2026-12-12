pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Item {
    id: root

    required property Theme appTheme
    required property PcDashboardController controller
    required property bool customizing
    required property bool smbAutoDiscovery

    signal sectionReordered(int fromIndex, int toIndex)
    signal sectionVisibilityToggled(string sectionKey)
    signal sectionViewSelected(string sectionKey, string view)

    Layout.preferredHeight: root.customizing ? customizeGroup.implicitHeight : 0
    opacity: root.customizing ? 1 : 0
    visible: Layout.preferredHeight > 0.5
    clip: true

    function sectionIcon(key: string): string {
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

    function sectionTitle(key: string): string {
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

    function sectionExists(key: string): bool {
        if (key === "external")
            return root.controller.externalDrives.length > 0;
        if (key === "internal")
            return root.controller.internalDrives.length > 0;
        if (key === "remotes")
            return root.controller.remoteItems.length > 0;
        if (key === "network")
            return root.smbAutoDiscovery && root.controller.discoveredServers.length > 0;
        return true;
    }

    function sectionHasViews(key: string): bool {
        return key === "places" || key === "frequent";
    }

    function sync(): void {
        customizeModel.clear();
        var order = root.controller.sectionOrder;
        for (var i = 0; i < order.length; i++)
            customizeModel.append({
                key: order[i]
            });
    }

    function move(index: int, direction: int): void {
        var to = index + direction;
        if (to < 0 || to >= customizeModel.count)
            return;
        customizeModel.move(index, to, 1);
        root.sectionReordered(index, to);
    }

    onCustomizingChanged: {
        if (root.customizing)
            root.sync();
    }

    Behavior on Layout.preferredHeight {
        enabled: root.appTheme.animate
        SpringAnimation {
            spring: root.appTheme.springDefault
            damping: root.appTheme.springDefaultDamping * 2.5
        }
    }
    Behavior on opacity {
        enabled: root.appTheme.animate
        NumberAnimation {
            duration: root.appTheme.durationNormal
            easing.type: Easing.OutCubic
        }
    }

    ListModel {
        id: customizeModel
    }

    Loaf.ListGroup {
        id: customizeGroup
        width: parent.width
        height: implicitHeight

        ListView {
            id: customizeList
            Layout.fillWidth: true
            Layout.preferredHeight: contentHeight
            interactive: false
            spacing: 2
            model: customizeModel

            move: Transition {
                enabled: root.appTheme.animate
                NumberAnimation {
                    property: "y"
                    duration: root.appTheme.durationNormal
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.1
                }
            }
            displaced: Transition {
                enabled: root.appTheme.animate
                NumberAnimation {
                    property: "y"
                    duration: root.appTheme.durationNormal
                    easing.type: Easing.OutBack
                    easing.overshoot: 1.1
                }
            }

            delegate: Loaf.ListRow {
                id: customizeRow
                required property string key
                required property int index
                readonly property bool shown: {
                    var cfg = root.controller.sectionConfig[customizeRow.key];
                    return cfg ? cfg.visible !== false : true;
                }
                readonly property string currentView: {
                    var cfg = root.controller.sectionConfig[customizeRow.key];
                    return (cfg && cfg.view === "carousel") ? "carousel" : "grid";
                }

                width: customizeList.width
                icon: root.sectionIcon(customizeRow.key)
                title: root.sectionTitle(customizeRow.key)
                subtitle: root.sectionExists(customizeRow.key) ? "" : qsTr("Nothing to show right now")
                active: customizeRow.shown
                onActivated: root.sectionVisibilityToggled(customizeRow.key)

                Loaf.Segmented {
                    visible: root.sectionHasViews(customizeRow.key)
                    enabled: customizeRow.shown
                    Layout.fillWidth: false
                    Layout.preferredWidth: 96
                    iconOnly: true
                    value: customizeRow.currentView
                    options: [
                        {
                            value: "grid",
                            icon: "squares-four",
                            label: qsTr("Grid")
                        },
                        {
                            value: "carousel",
                            icon: "rows",
                            label: qsTr("Carousel")
                        }
                    ]
                    onSelected: function (v) {
                        root.sectionViewSelected(customizeRow.key, v);
                    }
                    Accessible.name: qsTr("Layout")
                }

                Loaf.Button {
                    icon: "caret-up"
                    variant: "ghost"
                    enabled: customizeRow.index > 0
                    Accessible.name: qsTr("Move up")
                    onClicked: root.move(customizeRow.index, -1)
                }

                Loaf.Button {
                    icon: "caret-down"
                    variant: "ghost"
                    enabled: customizeRow.index < customizeModel.count - 1
                    Accessible.name: qsTr("Move down")
                    onClicked: root.move(customizeRow.index, 1)
                }

                Loaf.Switch {
                    checked: customizeRow.shown
                    Accessible.name: qsTr("Show section")
                    onToggled: function (c) {
                        if (c !== customizeRow.shown)
                            root.sectionVisibilityToggled(customizeRow.key);
                    }
                }
            }
        }
    }
}
