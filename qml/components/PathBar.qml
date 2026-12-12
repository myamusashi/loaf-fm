pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Loaf.Theme
import Loaf.Components.Loaf as Loaf

// Shared breadcrumb + direct-edit path bar used by main.qml and PickerWindow.qml.
Rectangle {
    id: root

    required property Theme appTheme
    property bool editing: false
    property string editIconName: "folder"
    property string readOnlyText: ""
    property string breadcrumbsJson: "[]"
    property bool showFileBreadcrumbs: true
    property string nonFileView: ""
    property string nonFileIconName: "desktop"
    property string nonFileLabel: ""
    property bool acceptRightClick: false
    property bool acceptMiddleClick: false
    property bool acceptDrop: false
    property bool allowForwardCrumbClick: false
    property var completionHandler: null

    readonly property alias inputActiveFocus: pathInput.activeFocus
    readonly property alias inputText: pathInput.text
    readonly property var breadcrumbModel: {
        try {
            return JSON.parse(root.breadcrumbsJson || "[]");
        } catch (e) {
            return [];
        }
    }

    signal startEditRequested
    signal commitEditRequested(string rawPath)
    signal cancelEditRequested
    signal barClicked
    signal barContextRequested(real sceneX, real sceneY)
    signal crumbClicked(string path)
    signal crumbMiddleClicked(string path)
    signal crumbContextRequested(string path, real sceneX, real sceneY)
    signal crumbDropped(var drop, string destPath, Item dropAreaItem)

    radius: root.appTheme.pillRadius(width, height)
    color: root.appTheme.backdropSurface(root.editing ? root.appTheme.surfaceContainerHighest : root.appTheme.surfaceContainer)
    border.width: root.editing ? 2 : 1
    border.color: root.editing ? root.appTheme.primary : root.appTheme.outlineAlpha(root.appTheme.outlineVariant)
    clip: true

    function beginEdit(initialText: string): void {
        pathInput.text = initialText;
        root.editing = true;
        pathInput.forceActiveFocus();
        pathInput.selectAll();
    }

    function finishEdit(): void {
        var raw = pathInput.text.trim();
        root.editing = false;
        root.commitEditRequested(raw);
    }

    Behavior on border.color {
        enabled: root.appTheme.animate
        ColorAnimation {
            duration: root.appTheme.durationFast
        }
    }
    Behavior on border.width {
        enabled: root.appTheme.animate
        NumberAnimation {
            duration: root.appTheme.durationFast
        }
    }

    MouseArea {
        id: pathBarMouse
        anchors.fill: parent
        enabled: !root.editing
        acceptedButtons: root.acceptRightClick ? (Qt.LeftButton | Qt.RightButton) : Qt.LeftButton
        cursorShape: root.appTheme.pathBarMode === "text" ? Qt.IBeamCursor : Qt.ArrowCursor
        onClicked: function (mouse) {
            if (root.acceptRightClick && mouse.button === Qt.RightButton) {
                var pt = mapToItem(Window.contentItem, mouse.x, mouse.y);
                root.barContextRequested(pt.x, pt.y);
            } else if (root.appTheme.pathBarMode === "text") {
                root.startEditRequested();
            } else {
                root.barClicked();
            }
        }
        onDoubleClicked: root.startEditRequested()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 6
        spacing: 8
        visible: root.editing || root.appTheme.pathBarMode === "text"

        Loaf.Icon {
            name: root.editIconName
            size: 16
            color: root.appTheme.primary
        }

        TextInput {
            id: pathInput
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.editing
            color: root.appTheme.textMain
            font.pixelSize: root.appTheme.fs(13)
            font.family: root.appTheme.monoFont
            selectByMouse: true
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Location")
            Keys.onReturnPressed: root.finishEdit()
            Keys.onEnterPressed: root.finishEdit()
            Keys.onEscapePressed: function (event) {
                root.editing = false;
                root.cancelEditRequested();
                event.accepted = true;
            }
            Keys.onTabPressed: function (event) {
                if (typeof root.completionHandler === "function") {
                    var done = root.completionHandler(pathInput.text);
                    if (done !== pathInput.text) {
                        pathInput.text = done;
                        pathInput.cursorPosition = pathInput.text.length;
                    }
                }
                event.accepted = true;
            }
            onActiveFocusChanged: {
                if (!activeFocus && root.editing) {
                    Qt.callLater(function () {
                        if (root.editing && !pathInput.activeFocus)
                            root.editing = false;
                    });
                }
            }
        }

        // Read-only path mirror for "text only" mode.
        Text {
            visible: !root.editing
            Layout.fillWidth: true
            Layout.fillHeight: true
            text: root.readOnlyText
            color: root.appTheme.textMain
            font.pixelSize: root.appTheme.fs(13)
            font.family: root.appTheme.monoFont
            elide: Text.ElideMiddle
            verticalAlignment: Text.AlignVCenter
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Current location")
        }

        TopIconButton {
            visible: root.editing
            iconName: "check"
            accessibleName: qsTr("Go")
            onClicked: root.finishEdit()
        }
    }

    ListView {
        id: breadcrumbs
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        orientation: ListView.Horizontal
        spacing: 4
        clip: true
        visible: !root.editing && root.showFileBreadcrumbs && root.appTheme.pathBarMode !== "text"
        model: root.breadcrumbModel
        onCountChanged: Qt.callLater(positionViewAtEnd)
        interactive: contentWidth > width
        boundsBehavior: Flickable.StopAtBounds

        add: Transition {
            enabled: root.appTheme.animate
            ParallelAnimation {
                NumberAnimation {
                    property: "opacity"
                    from: 0.0
                    to: 1.0
                    duration: 180
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    property: "scale"
                    from: 0.8
                    to: 1.0
                    duration: 200
                    easing.type: Easing.OutBack
                }
            }
        }
        displaced: Transition {
            enabled: root.appTheme.animate
            NumberAnimation {
                properties: "x,y"
                duration: 220
                easing.type: Easing.OutCubic
            }
        }

        delegate: RowLayout {
            id: crumbDelegate
            required property var modelData
            required property int index

            height: breadcrumbs.height
            spacing: 4

            Item {
                id: chip
                readonly property var nextCrumb: root.breadcrumbModel[crumbDelegate.index + 1]
                readonly property bool isCurrent: !crumbDelegate.modelData.is_forward && (!nextCrumb || nextCrumb.is_forward)
                readonly property bool dropHover: root.acceptDrop && chipDrop.containsDrag

                Layout.preferredHeight: 32
                Layout.preferredWidth: chipRow.implicitWidth + 22
                Accessible.role: Accessible.Button
                Accessible.name: crumbDelegate.modelData.name

                Rectangle {
                    anchors.fill: parent
                    radius: root.appTheme.pillRadius(width, height)
                    color: chip.dropHover ? root.appTheme.primaryContainer : (crumbDelegate.modelData.is_forward ? "transparent" : (chip.isCurrent ? root.appTheme.secondaryContainer : root.appTheme.hoverOverlay))
                    border.color: chip.dropHover ? root.appTheme.primary : (crumbDelegate.modelData.is_forward ? root.appTheme.outlineAlpha(root.appTheme.outline) : "transparent")
                    border.width: (chip.dropHover || crumbDelegate.modelData.is_forward) ? 1 : 0
                    opacity: (chip.dropHover || chip.isCurrent || crumbDelegate.modelData.is_forward || chipMouse.containsMouse) ? 1.0 : 0.0
                    Behavior on opacity {
                        enabled: root.appTheme.animate
                        NumberAnimation {
                            duration: root.appTheme.durationFast
                        }
                    }
                }

                DropArea {
                    id: chipDrop
                    anchors.fill: parent
                    enabled: root.acceptDrop && crumbDelegate.modelData.path.indexOf("/") === 0
                    keys: ["text/uri-list"]
                    onDropped: function (drop) {
                        root.crumbDropped(drop, crumbDelegate.modelData.path, chipDrop);
                    }
                }

                RowLayout {
                    id: chipRow
                    anchors.centerIn: parent
                    spacing: 6

                    ThemedIcon {
                        visible: crumbDelegate.modelData.is_root_place === true
                        iconName: crumbDelegate.modelData.icon || "folder"
                        systemIconName: crumbDelegate.modelData.system_icon || "folder"
                        size: 15
                        color: chip.isCurrent ? root.appTheme.secondaryContainerFg : root.appTheme.textMain
                    }

                    Text {
                        text: crumbDelegate.modelData.name
                        color: crumbDelegate.modelData.is_forward ? root.appTheme.textMuted : (chip.isCurrent ? root.appTheme.secondaryContainerFg : (chipMouse.containsMouse ? root.appTheme.textMain : root.appTheme.textMuted))
                        font.pixelSize: root.appTheme.fs(12)
                        font.bold: chip.isCurrent
                    }
                }

                MouseArea {
                    id: chipMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: root.allowForwardCrumbClick || !crumbDelegate.modelData.is_forward
                    opacity: (!root.allowForwardCrumbClick && crumbDelegate.modelData.is_forward) ? 0.4 : 1.0
                    acceptedButtons: {
                        var buttons = Qt.LeftButton;
                        if (root.acceptMiddleClick)
                            buttons |= Qt.MiddleButton;
                        if (root.acceptRightClick)
                            buttons |= Qt.RightButton;
                        return buttons;
                    }
                    onClicked: function (mouse) {
                        var path = crumbDelegate.modelData.path;
                        if (root.acceptMiddleClick && mouse.button === Qt.MiddleButton) {
                            root.crumbMiddleClicked(path);
                        } else if (root.acceptRightClick && mouse.button === Qt.RightButton) {
                            var pt = mapToItem(Window.contentItem, mouse.x, mouse.y);
                            root.crumbContextRequested(path, pt.x, pt.y);
                        } else {
                            root.crumbClicked(path);
                        }
                    }
                }
            }

            Loaf.Icon {
                visible: crumbDelegate.index < breadcrumbs.count - 1
                name: "caret-right"
                size: 11
                color: root.appTheme.outline
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }

    // PC / Settings breadcrumbs when not viewing files.
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        spacing: 6
        visible: !root.showFileBreadcrumbs && root.nonFileView.length > 0 && !root.editing && root.appTheme.pathBarMode !== "text"

        RowLayout {
            visible: root.nonFileView === "settings"
            spacing: 6
            Loaf.Icon {
                name: "gear"
                size: 15
                color: root.appTheme.textMuted
            }
            Text {
                text: qsTr("Settings")
                color: root.appTheme.textMuted
                font.pixelSize: root.appTheme.fs(12)
            }
        }
        Loaf.Icon {
            visible: root.nonFileView === "settings"
            name: "caret-right"
            size: 11
            color: root.appTheme.outline
            Layout.alignment: Qt.AlignVCenter
        }
        Rectangle {
            Layout.preferredHeight: 30
            Layout.preferredWidth: curCrumb.implicitWidth + 20
            radius: root.appTheme.pillRadius(width, height)
            color: root.appTheme.secondaryContainer
            RowLayout {
                id: curCrumb
                anchors.centerIn: parent
                spacing: 6
                Loaf.Icon {
                    visible: root.nonFileView === "pc"
                    name: root.nonFileIconName
                    size: 15
                    color: root.appTheme.secondaryContainerFg
                }
                Text {
                    text: root.nonFileLabel
                    color: root.appTheme.secondaryContainerFg
                    font.pixelSize: root.appTheme.fs(12)
                    font.bold: true
                }
            }
        }
        Item {
            Layout.fillWidth: true
        }
    }
}
