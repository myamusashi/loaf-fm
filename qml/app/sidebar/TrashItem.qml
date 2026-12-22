import QtQuick
import QtQuick.Layouts
import Loaf.Theme

// Collapsible Trash entry pinned above Settings in the sidebar rail.
Item {
    id: trashItem

    required property Theme appTheme
    required property bool showTrash
    required property bool expanded
    required property bool selected
    required property bool trashEmpty
    required property var dropEvaluator

    signal focusEntered(Item button)
    signal focusExited(Item button)
    signal clicked
    signal middleClicked
    signal emptyTrashRequested
    signal contextMenuRequested(Item sourceItem, real localX, real localY)
    signal filesDropped(var paths, bool asCopy, Item sourceItem, var dropEvent)
    signal tooltipShowRequested(Item anchor, string text)
    signal tooltipHideRequested(Item anchor)
    signal tooltipUpdateRequested(Item anchor, string text)

    Layout.fillWidth: true
    Layout.preferredHeight: trashItem.showTrash ? 44 : 0
    visible: Layout.preferredHeight > 0.01
    clip: true
    opacity: trashItem.showTrash ? 1.0 : 0.0

    Behavior on Layout.preferredHeight {
        enabled: trashItem.appTheme.animate
        SpringAnimation {
            spring: trashItem.appTheme.springFast
            damping: trashItem.appTheme.springFastDamping
        }
    }

    Behavior on opacity {
        enabled: trashItem.appTheme.animate
        NumberAnimation {
            duration: 180
            easing.type: Easing.OutCubic
        }
    }

    RailButton {
        id: trashButton
        anchors.fill: parent
        appTheme: trashItem.appTheme
        iconName: "trash"
        systemIcon: "user-trash-symbolic"
        label: qsTr("Trash")
        showLabel: trashItem.expanded
        selected: trashItem.selected
        accessibleName: qsTr("Trash")
        acceptsTrashDrop: true
        emptyTrashAction: true
        trashEmpty: trashItem.trashEmpty
        dropEvaluator: trashItem.dropEvaluator
        onFocusEntered: function (button) {
            trashItem.focusEntered(button);
        }
        onFocusExited: function (button) {
            trashItem.focusExited(button);
        }
        onClicked: trashItem.clicked()
        onMiddleClicked: trashItem.middleClicked()
        onEmptyTrashRequested: trashItem.emptyTrashRequested()
        onContextMenuRequested: function (sourceItem, localX, localY) {
            trashItem.contextMenuRequested(sourceItem, localX, localY);
        }
        onFilesDropped: function (paths, asCopy, d) {
            trashItem.filesDropped(paths, asCopy, trashButton, d);
        }
        onTooltipShowRequested: function (anchor, text) {
            trashItem.tooltipShowRequested(anchor, text);
        }
        onTooltipHideRequested: function (anchor) {
            trashItem.tooltipHideRequested(anchor);
        }
        onTooltipUpdateRequested: function (anchor, text) {
            trashItem.tooltipUpdateRequested(anchor, text);
        }
    }
}
