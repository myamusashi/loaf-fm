pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    property Item sourceItem: null
    property Item maskItem: null
    property bool live: true
    property bool lowPower: false
    readonly property bool useSoftwareFallback: root.lowPower || GraphicsInfo.api === GraphicsInfo.Software

    Loader {
        anchors.fill: parent
        active: !root.useSoftwareFallback && root.sourceItem !== null && root.maskItem !== null && root.width > 0 && root.height > 0
        sourceComponent: ShaderEffect {
            property variant source: ShaderEffectSource {
                sourceItem: root.sourceItem
                hideSource: true
                live: root.live
                smooth: true
            }
            property variant maskSource: ShaderEffectSource {
                sourceItem: root.maskItem
                hideSource: true
                live: root.live
                smooth: true
            }
            fragmentShader: "qrc:/qt/qml/Loaf/Shaders/shaders/alpha_mask.frag.qsb"
        }
    }
}
