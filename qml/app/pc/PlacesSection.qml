pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

Item {
    id: root

    required property Theme appTheme
    required property var quickPlaces
    required property string viewMode
    required property int gridColumns

    // Places cycle through expressive shapes and the three tonal containers.
    readonly property list<int> placeShapes: [MaterialShape.Cookie9Sided, MaterialShape.Clover4Leaf, MaterialShape.Sunny, MaterialShape.Cookie6Sided, MaterialShape.Flower, MaterialShape.Burst, MaterialShape.Clover8Leaf, MaterialShape.Cookie4Sided, MaterialShape.Cookie12Sided]
    readonly property list<int> placeHoverShapes: [MaterialShape.Cookie12Sided, MaterialShape.Clover8Leaf, MaterialShape.VerySunny, MaterialShape.Cookie9Sided, MaterialShape.SoftBurst, MaterialShape.Sunny, MaterialShape.Cookie12Sided, MaterialShape.Clover4Leaf, MaterialShape.Flower]

    signal placeActivated(string path)

    implicitHeight: root.viewMode === "carousel" ? 60 : placesGrid.implicitHeight

    function placeShape(i: int): int {
        return root.placeShapes[i % root.placeShapes.length];
    }

    function placeHoverShape(i: int): int {
        return root.placeHoverShapes[i % root.placeHoverShapes.length];
    }

    function placeContainer(i: int): color {
        return [root.appTheme.primaryContainer, root.appTheme.secondaryContainer, root.appTheme.tertiaryContainer][i % 3];
    }

    function placeOnContainer(i: int): color {
        return [root.appTheme.primaryContainerFg, root.appTheme.secondaryContainerFg, root.appTheme.textMain][i % 3];
    }

    GridLayout {
        id: placesGrid
        visible: root.viewMode !== "carousel"
        anchors.fill: parent
        columns: root.gridColumns
        columnSpacing: 12
        rowSpacing: 12

        Repeater {
            model: root.quickPlaces

            delegate: Rectangle {
                id: placeGridCard
                required property int index
                required property var modelData

                Layout.fillWidth: true
                Layout.preferredHeight: 116
                radius: placeMouse.pressed ? root.appTheme.radiusL : root.appTheme.radiusXl
                color: placeMouse.containsMouse ? root.appTheme.surfaceContainerHigh : root.appTheme.surfaceContainer
                scale: placeMouse.containsMouse && !placeMouse.pressed ? 1.02 : 1.0

                Behavior on radius {
                    enabled: root.appTheme.animate
                    SpringAnimation {
                        spring: root.appTheme.springFast
                        damping: root.appTheme.springFastDamping
                    }
                }
                Behavior on color {
                    enabled: root.appTheme.animate
                    ColorAnimation {
                        duration: root.appTheme.durationFast
                    }
                }
                Behavior on scale {
                    enabled: root.appTheme.animate
                    SpringAnimation {
                        spring: root.appTheme.springFast
                        damping: root.appTheme.springFastDamping
                    }
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    width: parent.width - 24
                    spacing: 10

                    Item {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 56
                        Layout.preferredHeight: 56

                        MaterialShape {
                            anchors.fill: parent
                            shape: placeMouse.containsMouse ? root.placeHoverShape(placeGridCard.index) : root.placeShape(placeGridCard.index)
                            color: root.placeContainer(placeGridCard.index)
                            animationDuration: root.appTheme.animate ? 350 : 0
                            rotation: placeMouse.containsMouse ? 45 : 0
                            Behavior on rotation {
                                enabled: root.appTheme.animate
                                SpringAnimation {
                                    spring: root.appTheme.springDefault
                                    damping: root.appTheme.springDefaultDamping
                                }
                            }
                        }
                        Loaf.Icon {
                            anchors.centerIn: parent
                            name: placeGridCard.modelData.icon
                            size: 30
                            color: root.placeOnContainer(placeGridCard.index)
                        }
                    }
                    Text {
                        text: root.appTheme.resolveRustMessage(placeGridCard.modelData.name)
                        color: root.appTheme.textMain
                        font.pixelSize: root.appTheme.fs(13)
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }
                }

                MouseArea {
                    id: placeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.placeActivated(placeGridCard.modelData.path)
                }
            }
        }
    }

    ListView {
        visible: root.viewMode === "carousel"
        anchors.fill: parent
        orientation: ListView.Horizontal
        spacing: 10
        clip: true
        model: root.quickPlaces

        delegate: Rectangle {
            id: placeCarouselCard
            required property int index
            required property var modelData

            width: 156
            height: 60
            radius: root.appTheme.pillRadius(width, height)
            color: cPlaceMouse.containsMouse ? root.appTheme.surfaceContainerHigh : root.appTheme.surfaceContainer
            scale: cPlaceMouse.pressed ? 0.95 : 1.0

            Behavior on color {
                enabled: root.appTheme.animate
                ColorAnimation {
                    duration: root.appTheme.durationFast
                }
            }
            Behavior on scale {
                enabled: root.appTheme.animate
                SpringAnimation {
                    spring: root.appTheme.springFast
                    damping: root.appTheme.springFastDamping
                }
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 16
                spacing: 10

                Item {
                    Layout.preferredWidth: 40
                    Layout.preferredHeight: 40

                    MaterialShape {
                        anchors.fill: parent
                        shape: cPlaceMouse.containsMouse ? root.placeHoverShape(placeCarouselCard.index) : root.placeShape(placeCarouselCard.index)
                        color: root.placeContainer(placeCarouselCard.index)
                        animationDuration: root.appTheme.animate ? 350 : 0
                        rotation: cPlaceMouse.containsMouse ? 45 : 0
                        Behavior on rotation {
                            enabled: root.appTheme.animate
                            SpringAnimation {
                                spring: root.appTheme.springDefault
                                damping: root.appTheme.springDefaultDamping
                            }
                        }
                    }
                    Loaf.Icon {
                        anchors.centerIn: parent
                        name: placeCarouselCard.modelData.icon
                        size: 22
                        color: root.placeOnContainer(placeCarouselCard.index)
                    }
                }
                Text {
                    text: root.appTheme.resolveRustMessage(placeCarouselCard.modelData.name)
                    color: root.appTheme.textMain
                    font.pixelSize: root.appTheme.fs(12)
                    font.bold: true
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            MouseArea {
                id: cPlaceMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.placeActivated(placeCarouselCard.modelData.path)
            }
        }
    }
}
