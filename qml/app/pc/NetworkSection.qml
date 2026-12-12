pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import M3Shapes
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

ColumnLayout {
    id: root

    required property Theme appTheme
    required property PcDashboardController controller
    required property var discoveredServers

    signal openEditorRequested(var entry)
    signal addShareRequested(string server, string share)
    signal ignoreServerRequested(string server)

    spacing: 10

    Loaf.ListGroup {
        Repeater {
            model: root.discoveredServers

            delegate: Loaf.ListRow {
                id: serverRow
                required property var modelData
                readonly property var entry: modelData

                icon: "network"
                title: serverRow.entry.name || serverRow.entry.server || ""
                subtitle: root.controller.serverSubtitle(serverRow.entry)
                restingShape: MaterialShape.Cookie6Sided
                hoveredShape: MaterialShape.Cookie9Sided
                shapeColor: root.appTheme.secondaryContainer
                iconColor: root.appTheme.secondaryContainerFg
                onActivated: root.openEditorRequested({
                    server: serverRow.entry.server,
                    name: serverRow.entry.name,
                    share: ""
                })

                Repeater {
                    model: serverRow.entry.shares || []

                    delegate: Loaf.Button {
                        required property string modelData
                        text: modelData
                        icon: "plus"
                        variant: "tonal"
                        onClicked: root.addShareRequested(serverRow.entry.server, modelData)
                    }
                }

                Loaf.Button {
                    visible: (serverRow.entry.shares || []).length === 0
                    text: qsTr("Add Share…")
                    icon: "plus"
                    variant: "tonal"
                    onClicked: root.openEditorRequested({
                        server: serverRow.entry.server,
                        name: serverRow.entry.name,
                        share: ""
                    })
                }

                Loaf.Button {
                    icon: "eye-slash"
                    variant: "ghost"
                    Accessible.name: qsTr("Hide this server")
                    onClicked: root.ignoreServerRequested(serverRow.entry.server)
                }
            }
        }
    }
}
