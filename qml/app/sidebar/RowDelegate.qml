import QtQuick
import Loaf.Theme

// Delegate row inside the sidebar ListView: renders either a SectionDivider or a RailButton.
Item {
    id: entry

    required property Theme appTheme
    required property var entryData
    required property int rowIndex
    required property bool expanded
    required property string activeId
    required property var dropEvaluator

    readonly property var modelData: entry.entryData
    readonly property bool isSection: entry.entryData.kind === "section"
    readonly property bool isDevice: entry.entryData.kind === "device"
    readonly property bool isCustomPlace: entry.entryData.kind === "custom_place"
    readonly property Item button: entry.isSection ? null : rowLoader.item

    signal activeRowReady
    signal urlsDroppedOnSection(string sectionKey, var urls)
    signal focusEntered(Item button, int rowIndex)
    signal focusExited(Item button)
    signal placeClicked(var place, bool newTab)
    signal driveClicked(var drive, bool newTab)
    signal placeMenuRequested(var place, Item sourceItem, real localX, real localY)
    signal driveMenuRequested(var drive, Item sourceItem, real localX, real localY)
    signal filesDropped(var paths, bool asCopy, string dropPath, Item sourceItem, var dropEvent)
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)
    signal tooltipUpdateRequested(Item anchor, string text)

    height: entry.isSection ? 18 : 44

    Component.onCompleted: {
        if (entry.entryData && entry.entryData.id === entry.activeId)
            entry.activeRowReady();
    }

    Loader {
        id: rowLoader
        anchors.fill: parent
        sourceComponent: entry.isSection ? sectionDividerComponent : railButtonComponent

        Component {
            id: sectionDividerComponent
            SectionDivider {
                appTheme: entry.appTheme
                title: entry.entryData.title || ""
                collapsed: entry.appTheme.isSectionCollapsed(entry.entryData.sectionKey)
                customSection: entry.entryData.isCustom === true
                onToggleCollapsedRequested: entry.appTheme.toggleSectionCollapsed(entry.entryData.sectionKey)
                onUrlsDropped: function (urls) {
                    entry.urlsDroppedOnSection(entry.entryData.sectionKey, urls);
                }
                onTooltipShowRequested: function (anchor, text) {
                    entry.tooltipShowRequested(anchor, text);
                }
                onTooltipHideRequested: function (anchor) {
                    entry.tooltipHideRequested(anchor);
                }
            }
        }

        Component {
            id: railButtonComponent
            RailButton {
                id: btn
                readonly property bool isNetworkEntry: entry.entryData.kind === "smb" || entry.entryData.kind === "network"
                readonly property bool isConnectedNetwork: isNetworkEntry && entry.entryData.connected === true

                appTheme: entry.appTheme
                entryData: entry.entryData
                iconName: entry.entryData.icon || "folder"
                systemIcon: entry.entryData.system_icon || ""
                label: entry.appTheme.resolveRustMessage(entry.entryData.name)
                showLabel: entry.expanded
                selected: entry.activeId === entry.entryData.id
                connected: isConnectedNetwork
                dimmed: entry.isDevice ? (entry.entryData.drive.provider !== "mtp" && !entry.entryData.drive.is_mounted) : entry.entryData.missing === true || (isNetworkEntry && !isConnectedNetwork)
                dropPath: entry.isDevice ? (entry.entryData.drive.is_mounted ? entry.entryData.path : "") : ((entry.entryData.kind === "place" || entry.entryData.kind === "bookmark" || entry.isCustomPlace || isConnectedNetwork) ? entry.entryData.path : "")
                accessibleName: label + (entry.isDevice && entry.entryData.drive.provider !== "mtp" && !entry.entryData.drive.is_mounted ? " (" + qsTr("unmounted") + ")" : (isNetworkEntry ? " (" + (isConnectedNetwork ? qsTr("connected") : qsTr("disconnected")) + ")" : ""))
                dropEvaluator: entry.dropEvaluator
                onFocusEntered: function (button) {
                    entry.focusEntered(button, entry.rowIndex);
                }
                onFocusExited: function (button) {
                    entry.focusExited(button);
                }
                onClicked: {
                    if (entry.isDevice)
                        entry.driveClicked(entry.entryData.drive, false);
                    else
                        entry.placeClicked(entry.entryData, false);
                }
                onMiddleClicked: {
                    if (entry.isDevice)
                        entry.driveClicked(entry.entryData.drive, true);
                    else
                        entry.placeClicked(entry.entryData, true);
                }
                onContextMenuRequested: function (sourceItem, localX, localY) {
                    if (entry.isDevice)
                        entry.driveMenuRequested(entry.entryData.drive, sourceItem, localX, localY);
                    else
                        entry.placeMenuRequested(entry.entryData, sourceItem, localX, localY);
                }
                onFilesDropped: function (paths, asCopy, d) {
                    if (dropPath.length > 0)
                        entry.filesDropped(paths, asCopy, dropPath, btn, d);
                }
                onTooltipShowRequested: function (anchor, text) {
                    entry.tooltipShowRequested(anchor, text);
                }
                onTooltipHideRequested: function (anchor) {
                    entry.tooltipHideRequested(anchor);
                }
                onTooltipUpdateRequested: function (anchor, text) {
                    entry.tooltipUpdateRequested(anchor, text);
                }
            }
        }
    }
}
