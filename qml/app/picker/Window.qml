import QtQuick
import QtQuick.Window as QtWindow
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.FilePane as FilePane
import Loaf.Components.Loaf as Loaf
import Loaf.App.Sidebar as Sidebar

// Portal file chooser dialog.
QtWindow.Window {
    id: picker

    required property var request

    readonly property bool isSave: controller.isSave
    readonly property bool isSaveFiles: controller.isSaveFiles
    readonly property bool directoryMode: controller.directoryMode
    readonly property bool multiple: controller.multiple
    readonly property bool modal: controller.modal
    readonly property var filters: controller.filters
    readonly property bool appHasCatchAll: controller.appHasCatchAll
    readonly property bool useFooterFileType: controller.useFooterFileType
    readonly property var filterOptions: controller.filterOptions
    readonly property int activeFilter: controller.activeFilter
    readonly property var choiceValues: controller.choiceValues
    readonly property string acceptLabel: controller.acceptLabel
    readonly property bool fieldHasFocus: searchBox.inputActiveFocus || pathBar.inputActiveFocus || footer.nameFieldActiveFocus

    property bool answered: false
    property alias pathEditing: pathBar.editing

    signal finished(string handle)
    signal localCompleted(int code, var uris)

    width: 900
    height: 640
    minimumWidth: 660
    minimumHeight: 460
    title: controller.windowTitle
    color: theme.windowBackground
    modality: modal ? Qt.WindowModal : Qt.NonModal
    visible: true

    function selectFilter(index) {
        var prev = controller.activeFilter;
        if (prev === index)
            return;
        controller.activeFilter = index;
        if (controller.isSave)
            footer.setFileName(controller.updateSaveExtension(footer.fileNameText, prev, index));
    }

    // Directory-only and the selected filter are engine rules, so the
    // normal listing machinery does the filtering. A catch-all maps to no
    // engine filter at all, so toggling filters never leaves a restrictive rule behind.
    function applyPickerRules() {
        pane.engine.set_picker_rules(controller.activeFilterRuleJson(), controller.directoryMode);
    }

    function startEditingPath() {
        pathBar.beginEdit(pane.engine.location_kind === "dir" ? pane.engine.current_path : "");
    }

    function commitPathEdit(raw) {
        rootLayout.forceActiveFocus();
        if (raw.length === 0)
            return;
        pane.engine.set_path(raw);
        clearSearch();
    }

    function defocusInputs() {
        searchBox.clearFocus();
        if (pathBar.editing)
            pathBar.editing = false;
        rootLayout.forceActiveFocus();
    }

    function clearSearch() {
        searchBox.clearText();
        if (pane.engine.location_kind === "search")
            pane.engine.clear_search();
    }

    // Answers the request on the D-Bus side and closes the window. `uris`
    // are absolute paths; the backend percent-encodes them.
    function respond(code, uris) {
        if (answered)
            return;
        answered = true;
        if (request && request.local === true)
            localCompleted(code, uris);
        else
            NativeBridge.respondPicker(request.handle, code, controller.buildResponseJson(code, uris));
        finished(request.handle || "");
        destroy();
    }

    // The request was closed from the D-Bus side (Request.Close()); the
    // backend already replied with code 2, so just go away.
    function dismiss() {
        if (answered)
            return;
        answered = true;
        finished(request.handle);
        destroy();
    }

    function acceptRequest() {
        if (answered)
            return;
        var decision = controller.evaluateAccept(pane.engine.location_kind, pane.engine.current_path, footer.fileNameText, pane.selectedPaths());
        var action = decision.action;
        if (action === "focus_name") {
            footer.focusFileName();
        } else if (action === "navigate") {
            pane.engine.set_path(decision.path);
            if (decision.clearName)
                footer.setFileName("");
        } else if (action === "overwrite") {
            overwriteDialogLoader.cancelUnload();
            overwriteDialogLoader.active = true;
            var dialog = overwriteDialogLoader.item;
            if (dialog) {
                dialog.targets = decision.targets;
                dialog.existingCount = decision.existingCount;
                dialog.open();
            }
        } else if (action === "respond") {
            respond(0, decision.uris);
        }
    }

    onClosing: function (close) {
        close.accepted = false;
        respond(1, []);
    }

    Component.onCompleted: {
        controller.initializeFromRequest();
        var start = controller.resolveStartFolder(core.user_dir("DOCUMENTS"));
        if (start)
            pane.engine.set_path(start);
        if ((request.current_file || "").length > 0)
            pane.pendingSelect = [request.current_file];
        NativeBridge.setPickerTransient(picker, request.parent_window || "", controller.modal);
        applyPickerRules();
    }

    PickerController {
        id: controller
        request: picker.request
        onActiveFilterChanged: picker.applyPickerRules()
    }

    // One shared hover tooltip for this window so icon-only controls here get
    // the same 1s delay and toggle as the main window.
    Loaf.Tooltip {
        id: tooltip
    }

    Shortcut {
        sequences: ["Ctrl+L", "Alt+D"]
        onActivated: picker.startEditingPath()
    }

    ColumnLayout {
        id: rootLayout
        anchors.fill: parent
        spacing: 0
        focus: true

        // Navigating leaves search/filter mode; keep the field in sync.
        Connections {
            target: pane.engine
            function onCurrent_pathChanged() {
                if (searchBox.text.length > 0)
                    searchBox.clearText();
            }
        }

        Keys.onPressed: function (event) {
            if (event.key === Qt.Key_Escape) {
                // Escape in path-edit mode is handled by PathBar.
                // nameField has no Escape handler, so Escape reaches this handler.
                if (!pathBar.editing) {
                    picker.respond(1, []);
                    event.accepted = true;
                }
                return;
            }
            if (picker.fieldHasFocus)
                return;
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                picker.acceptRequest();
                event.accepted = true;
            } else if (event.key === Qt.Key_Left) {
                pane.moveSelection(-1, 0, event.modifiers & Qt.ShiftModifier);
                event.accepted = true;
            } else if (event.key === Qt.Key_Right) {
                pane.moveSelection(1, 0, event.modifiers & Qt.ShiftModifier);
                event.accepted = true;
            } else if (event.key === Qt.Key_Up) {
                pane.moveSelection(0, -1, event.modifiers & Qt.ShiftModifier);
                event.accepted = true;
            } else if (event.key === Qt.Key_Down) {
                pane.moveSelection(0, 1, event.modifiers & Qt.ShiftModifier);
                event.accepted = true;
            } else if (event.key === Qt.Key_Backspace) {
                pane.engine.navigate_up();
                event.accepted = true;
            } else if (event.key === Qt.Key_Home) {
                pane.selectRow(0, false, event.modifiers & Qt.ShiftModifier);
                pane.ensureVisible(0);
                event.accepted = true;
            } else if (event.key === Qt.Key_End) {
                var last = pane.engine.item_count - 1;
                pane.selectRow(last, false, event.modifiers & Qt.ShiftModifier);
                pane.ensureVisible(last);
                event.accepted = true;
            } else if (event.key === Qt.Key_A && (event.modifiers & Qt.ControlModifier)) {
                pane.selectAll();
                event.accepted = true;
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 52

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                text: controller.windowTitle
                color: theme.textMain
                font.pixelSize: theme.fs(18)
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                width: Math.min(implicitWidth, Math.max(0, parent.width - 40 - (filterRow.visible ? filterRow.width + 12 : 0)))
            }

            RowLayout {
                id: filterRow
                anchors.right: parent.right
                anchors.rightMargin: 20
                anchors.verticalCenter: parent.verticalCenter
                visible: !controller.useFooterFileType && controller.filters.length > 0
                spacing: 10

                Text {
                    text: qsTr("Filter")
                    color: theme.textMuted
                    font.pixelSize: theme.fs(13)
                }
                Loaf.Select {
                    id: filterSelect
                    Layout.preferredWidth: 220
                    options: controller.filterOptions
                    value: String(controller.activeFilter)
                    accessibleName: qsTr("File type filter")
                    onSelected: function (value) {
                        picker.selectFilter(parseInt(value));
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.bottomMargin: 10
            spacing: 10

            PathBar {
                id: pathBar
                Layout.fillWidth: true
                Layout.minimumWidth: 140
                Layout.preferredHeight: 40
                appTheme: theme
                editIconName: pane.engine.location_kind === "search" ? "magnifying-glass" : "folder"
                readOnlyText: pane.engine.location_kind === "dir" || pane.engine.location_kind === "archive" ? pane.engine.current_path : pane.engine.location_kind + "://"
                breadcrumbsJson: pane.engine.breadcrumbs_json
                completionHandler: function (text) {
                    return core.complete_path(text, pane.engine.show_hidden);
                }
                onStartEditRequested: picker.startEditingPath()
                onCommitEditRequested: function (rawPath) {
                    picker.commitPathEdit(rawPath);
                }
                onCancelEditRequested: rootLayout.forceActiveFocus()
                onBarClicked: picker.defocusInputs()
                onCrumbClicked: function (path) {
                    pane.engine.set_path(path);
                }
            }

            SearchBox {
                id: searchBox
                Layout.preferredWidth: 230
                Layout.preferredHeight: 40
                appTheme: theme
                searchMode: pane.engine.location_kind === "search"
                onFilterTextChanged: function (text) {
                    pane.engine.set_filter(text);
                }
                onSearchSubmitted: function (text) {
                    pane.engine.search(text, "folder", theme.searchContents);
                }
                onSearchCleared: {
                    if (pane.engine.location_kind === "search")
                        pane.engine.clear_search();
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            Layout.bottomMargin: 12
            spacing: 10

            Sidebar.Rail {
                id: sidebar
                Layout.fillHeight: true
                Layout.preferredWidth: implicitWidth
                expanded: true
                pickerMode: true
                activeId: {
                    var places = sidebar.places;
                    for (var i = 0; i < places.length; ++i) {
                        if (places[i].path && places[i].path === pane.engine.current_path)
                            return places[i].id;
                    }
                    return "";
                }
                // The picker only offers real folders; Recent/Starred/Trash
                // and This PC are hidden entirely.
                onPlaceClicked: function (place) {
                    if (place.path && place.path.indexOf("/") === 0 && !place.missing)
                        pane.engine.set_path(place.path);
                }
            }

            FilePane.View {
                id: pane
                Layout.fillWidth: true
                Layout.fillHeight: true
                showHeader: false
                pickerMode: true
                pickerMultiple: controller.multiple
                onFilePicked: function (path) {
                    if (controller.isSaveFiles)
                        return;
                    if (controller.isSave) {
                        footer.setFileName(path.split("/").pop());
                        return;
                    }
                    picker.respond(0, [path]);
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: theme.outlineAlpha(theme.outlineVariant)
        }

        Footer {
            id: footer
            Layout.fillWidth: true
            Layout.margins: 16
            appTheme: theme
            controller: controller
            initialFileName: picker.request.current_name || ""
            onCancelRequested: picker.respond(1, [])
            onAcceptRequested: picker.acceptRequest()
            onFilterSelected: function (index) {
                picker.selectFilter(index);
            }
            onChoiceUpdated: function (choiceId, value) {
                controller.setChoiceValue(choiceId, value);
            }
        }
    }

    LazyOverlayLoader {
        id: overwriteDialogLoader
        sourceComponent: Component {
            OverwriteDialog {
                appTheme: theme
                onConfirmed: function (targets) {
                    picker.respond(0, targets);
                }
            }
        }
    }
}
