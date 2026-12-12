pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Rectangle {
    id: heroCard

    required property Theme appTheme
    required property var info
    required property var iconSpec
    required property bool hasIconSpec
    required property string themeIconUrl
    required property bool multiple
    required property int itemCount
    required property bool canEdit
    required property string sizeText
    required property string shortFileSize
    required property var dirSize
    property alias nameText: nameField.text

    signal editIconRequested
    signal renameCommitted(string newName)

    Layout.fillWidth: true
    implicitHeight: heroRow.implicitHeight + 32
    radius: heroCard.appTheme.radiusXl
    color: heroCard.appTheme.surfaceContainer
    border.width: 1
    border.color: heroCard.appTheme.outlineAlpha(heroCard.appTheme.borderSubtle)

    RowLayout {
        id: heroRow
        anchors.fill: parent
        anchors.margins: 16
        spacing: 20

        Item {
            id: iconTile
            readonly property bool hasImage: !heroCard.multiple && thumb.status === Image.Ready && (thumb.implicitWidth > 1 || thumb.implicitHeight > 1)
            readonly property bool hot: heroCard.canEdit && iconMouse.containsMouse

            Layout.preferredWidth: 112
            Layout.preferredHeight: 112
            Layout.alignment: Qt.AlignVCenter

            MaterialShape {
                anchors.fill: parent
                visible: !iconTile.hasImage
                shape: iconTile.hot ? MaterialShape.Sunny : MaterialShape.Cookie12Sided
                color: heroCard.info.is_dir ? heroCard.appTheme.primaryContainer : heroCard.appTheme.tertiaryContainer
                animationDuration: heroCard.appTheme.animate ? 450 : 0
                rotation: iconTile.hot ? 20 : 0

                Behavior on rotation {
                    enabled: heroCard.appTheme.animate
                    SpringAnimation {
                        spring: heroCard.appTheme.springDefault
                        damping: heroCard.appTheme.springDefaultDamping
                    }
                }
            }

            Loaf.Icon {
                visible: !iconTile.hasImage && !(heroCard.hasIconSpec && heroCard.iconSpec.kind === "theme")
                anchors.centerIn: parent
                name: heroCard.multiple ? "files" : (heroCard.hasIconSpec && heroCard.iconSpec.kind === "glyph" ? (heroCard.iconSpec.name || "file") : (heroCard.info.icon || "file"))
                weight: heroCard.hasIconSpec && heroCard.iconSpec.kind === "glyph" ? (heroCard.iconSpec.weight || "") : ""
                size: 48
                color: heroCard.hasIconSpec && heroCard.iconSpec.color ? heroCard.iconSpec.color : (heroCard.info.is_dir ? heroCard.appTheme.primaryContainerFg : heroCard.appTheme.textMain)
            }

            Image {
                visible: !iconTile.hasImage && heroCard.hasIconSpec && heroCard.iconSpec.kind === "theme"
                anchors.centerIn: parent
                width: 56
                height: 56
                source: heroCard.themeIconUrl
                sourceSize.width: 112
                sourceSize.height: 112
                fillMode: Image.PreserveAspectFit
            }

            Rectangle {
                anchors.fill: parent
                visible: iconTile.hasImage
                radius: iconTile.hot ? heroCard.appTheme.scaledRadius(40) : heroCard.appTheme.radiusXl
                color: heroCard.appTheme.surfaceContainerHighest
                clip: true

                Behavior on radius {
                    enabled: heroCard.appTheme.animate
                    SpringAnimation {
                        spring: heroCard.appTheme.springFast
                        damping: heroCard.appTheme.springFastDamping
                    }
                }

                Image {
                    id: thumb
                    anchors.fill: parent
                    source: !heroCard.multiple && (heroCard.info.thumb_id || "").length > 0 ? "image://thumb/" + heroCard.info.thumb_id + "/cover/round" : ""
                    sourceSize.width: 224
                    sourceSize.height: 224
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                }
            }

            Rectangle {
                visible: heroCard.canEdit
                width: 36
                height: 36
                radius: iconTile.hot ? heroCard.appTheme.scaledRadius(12) : 18
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.rightMargin: -2
                anchors.bottomMargin: -2
                color: heroCard.appTheme.primary
                border.width: 3
                border.color: heroCard.appTheme.surfaceContainer
                scale: iconTile.hot ? 1.08 : 1.0

                Behavior on radius {
                    enabled: heroCard.appTheme.animate
                    SpringAnimation {
                        spring: heroCard.appTheme.springFast
                        damping: heroCard.appTheme.springFastDamping
                    }
                }

                Behavior on scale {
                    enabled: heroCard.appTheme.animate
                    SpringAnimation {
                        spring: heroCard.appTheme.springFast
                        damping: heroCard.appTheme.springFastDamping
                    }
                }

                Loaf.Icon {
                    anchors.centerIn: parent
                    name: "pencil-simple"
                    size: 16
                    color: heroCard.appTheme.primaryFg
                }
            }

            MouseArea {
                id: iconMouse
                anchors.fill: parent
                enabled: heroCard.canEdit
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                Accessible.name: qsTr("Change icon")
                Accessible.role: Accessible.Button
                onClicked: heroCard.editIconRequested()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 10

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 44
                visible: !heroCard.multiple
                radius: heroCard.appTheme.radiusM
                color: nameField.activeFocus ? heroCard.appTheme.surfaceContainerHighest : (nameHover.hovered && heroCard.canEdit ? heroCard.appTheme.hoverOverlay : "transparent")
                border.width: nameField.activeFocus ? 2 : 0
                border.color: heroCard.appTheme.primary

                Behavior on color {
                    enabled: heroCard.appTheme.animate
                    ColorAnimation {
                        duration: heroCard.appTheme.durationFast
                    }
                }

                HoverHandler {
                    id: nameHover
                }

                TextInput {
                    id: nameField
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 36
                    verticalAlignment: TextInput.AlignVCenter
                    readOnly: !heroCard.canEdit
                    color: heroCard.appTheme.textMain
                    font.pixelSize: heroCard.appTheme.fs(20)
                    font.bold: true
                    clip: true
                    selectByMouse: true
                    selectionColor: heroCard.appTheme.primary
                    selectedTextColor: heroCard.appTheme.primaryFg
                    onAccepted: {
                        heroCard.renameCommitted(text);
                        focus = false;
                    }
                    onActiveFocusChanged: {
                        if (!activeFocus)
                            heroCard.renameCommitted(text);
                    }
                    Keys.onEscapePressed: {
                        text = heroCard.info.name || "";
                        focus = false;
                    }
                }

                Loaf.Icon {
                    visible: heroCard.canEdit && !nameField.activeFocus
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    name: "pencil-simple"
                    size: 16
                    color: heroCard.appTheme.textMuted
                    opacity: nameHover.hovered ? 1 : 0.5
                }
            }

            Text {
                visible: heroCard.multiple
                text: qsTr("%n item(s)", "", heroCard.itemCount)
                color: heroCard.appTheme.textMain
                font.pixelSize: heroCard.appTheme.fs(20)
                font.bold: true
                Layout.leftMargin: 10
            }

            Flow {
                Layout.fillWidth: true
                Layout.leftMargin: 10
                spacing: 6

                Repeater {
                    model: {
                        if (heroCard.multiple)
                            return [heroCard.sizeText];
                        var f = [heroCard.info.is_dir ? heroCard.appTheme.categoryName("folder") : (heroCard.info.type || "")];
                        if (heroCard.info.is_dir && heroCard.dirSize)
                            f.push(qsTr("%n item(s)", "", heroCard.dirSize.items));
                        else if (!heroCard.info.is_dir)
                            f.push(heroCard.shortFileSize);
                        if (heroCard.info.is_symlink)
                            f.push(qsTr("Link"));
                        if (heroCard.info.is_hidden)
                            f.push(qsTr("Hidden"));
                        return f.filter(function (x) {
                            return x.length > 0;
                        });
                    }

                    delegate: Rectangle {
                        id: factPill
                        required property string modelData
                        required property int index

                        implicitHeight: 26
                        implicitWidth: pillText.implicitWidth + 20
                        radius: 13
                        color: factPill.index === 0 ? heroCard.appTheme.secondaryContainer : heroCard.appTheme.surfaceContainerHighest

                        Text {
                            id: pillText
                            anchors.centerIn: parent
                            text: factPill.modelData
                            color: factPill.index === 0 ? heroCard.appTheme.secondaryContainerFg : heroCard.appTheme.textMain
                            font.pixelSize: heroCard.appTheme.fs(11)
                            font.bold: factPill.index === 0
                        }
                    }
                }
            }
        }
    }
}
