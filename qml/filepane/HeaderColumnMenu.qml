import QtQuick
import QtQuick.Controls
import Loaf.Core
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Context menu for toggling visible list-view columns on the FilePane header.
Item {
    id: menuHost

    required property ListColumnsController columnsController

    signal toggleColumnRequested(string key)
    signal moreColumnsRequested
    signal resetColumnsRequested

    visible: false

    function openAt(mx, my) {
        var items = [];
        var allCols = columnsController.allOptionalColumns;
        var visKeys = columnsController.visibleColumnKeys;
        for (var i = 0; i < allCols.length; ++i) {
            var c = allCols[i];
            if (!c.quick && visKeys.indexOf(c.key) === -1)
                continue;
            (function (col) {
                    var on = visKeys.indexOf(col.key) !== -1;
                    items.push({
                        text: col.label,
                        icon: on ? "check" : "",
                        checked: on,
                        action: function () {
                            menuHost.toggleColumnRequested(col.key);
                        }
                    });
                })(c);
        }
        items.push({
            text: qsTr("More…"),
            icon: "sliders-horizontal",
            separatorBefore: true,
            action: function () {
                menuHost.moreColumnsRequested();
            }
        });
        items.push({
            text: qsTr("Reset Default Columns"),
            icon: "arrow-counter-clockwise",
            action: function () {
                menuHost.resetColumnsRequested();
            }
        });
        menuLoader.cancelUnload();
        menuLoader.active = true;
        if (menuLoader.item) {
            menuLoader.item.model = items;
            menuLoader.item.openAt(mx, my);
        }
    }

    LazyOverlayLoader {
        id: menuLoader
        sourceComponent: Component {
            Loaf.Menu {
                parent: Overlay.overlay
                model: []
                menuMinWidth: 210
            }
        }
    }
}
