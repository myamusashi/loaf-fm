pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.Dialogs

// Properties dialog shell: hero summary card + lazily loaded tabs backed by PropertiesController.
Loaf.Dialog {
    id: dlg
    objectName: "propertiesDialog"

    property var paths: []
    property var info: ({})
    property string sizeText: ""
    property var dirSize: null
    property bool dirSizeRequested: false
    property int tab: 0
    property var apps: []
    property string defaultApp: ""
    property var details: []
    property bool detailsLoading: false
    property bool detailsLoaded: false
    property alias mode: controller.mode
    property alias recursive: controller.recursive
    property alias checksumLoading: controller.checksumLoading
    readonly property alias md5Text: controller.md5Text
    readonly property alias sha256Text: controller.sha256Text
    readonly property alias checksumError: controller.checksumError
    property alias compareHash: controller.compareHash
    readonly property bool multiple: paths.length > 1
    readonly property bool isFile: !multiple && info.is_dir !== true
    readonly property bool diskUsageSupported: !multiple && info.disk_usage_supported === true
    readonly property bool expandedStorage: tab === 5 && diskUsageSupported
    property real storageExpansion: 0
    readonly property string sizeKey: "props:" + paths.join("\n")
    readonly property bool hasCustomIcon: (info.custom_icon || "").length > 0
    readonly property var iconSpec: controller.hasIconSpec ? controller.iconSpec : null
    readonly property bool canEdit: !multiple && info.writable === true
    readonly property var tabs: {
        var t = [
            {
                value: 0,
                label: qsTr("Overview"),
                icon: "info"
            }
        ];
        if (!multiple)
            t.push({
                value: 5,
                label: qsTr("Storage"),
                icon: "hard-drives"
            });
        if (isFile)
            t.push({
                value: 1,
                label: qsTr("Details"),
                icon: "list-bullets"
            });
        if (!multiple)
            t.push({
                value: 2,
                label: qsTr("Permissions"),
                icon: "lock"
            });
        if (isFile) {
            t.push({
                value: 3,
                label: qsTr("Open With"),
                icon: "app-window"
            });
            t.push({
                value: 4,
                label: qsTr("Checksums"),
                icon: "fingerprint"
            });
        }
        return t;
    }

    dialogWidth: Math.min(window.width - 64, 640 + 140 * storageExpansion)
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    function resizeForTab() {
        var target = expandedStorage ? 1 : 0;
        storageResize.stop();
        if (opened && theme.animate) {
            storageResize.to = target;
            storageResize.start();
        } else {
            storageExpansion = target;
        }
    }

    onExpandedStorageChanged: resizeForTab()

    onAboutToHide: diskUsageController.reset()

    onClosed: {
        resizeForTab();
        diskUsageController.reset();
    }

    NumberAnimation {
        id: storageResize
        target: dlg
        property: "storageExpansion"
        duration: theme.durationNormal
        easing.type: Easing.OutCubic
    }

    Connections {
        target: theme
        function onAnimateChanged() {
            if (!theme.animate)
                dlg.resizeForTab();
        }
    }

    function reloadInfo() {
        info = multiple ? ({}) : JSON.parse(core.get_item_info(paths[0]) || "{}");
        controller.applyInfoMap(info);
        heroCard.nameText = info.name || "";
    }

    function ensureDirSize() {
        if (!dirSizeRequested && (multiple || info.is_dir) && paths.length > 0) {
            dirSizeRequested = true;
            if (sizeText.length === 0)
                sizeText = qsTr("Calculating…");
            core.start_dir_size(sizeKey, JSON.stringify(paths));
        }
    }

    function showFor(list, startDiskUsage) {
        diskUsageController.reset();
        paths = list;
        body.contentY = 0;
        sizeText = "";
        dirSize = null;
        dirSizeRequested = false;
        details = [];
        detailsLoading = false;
        detailsLoaded = false;
        controller.resetForSelection();
        reloadInfo();
        var analyze = !!startDiskUsage && diskUsageSupported;
        tab = analyze ? 5 : 0;
        apps = [];
        defaultApp = "";
        if (isFile) {
            apps = JSON.parse(core.open_with_apps(list[0]) || "[]");
            defaultApp = core.default_app_for(list[0]);
        }
        if (!analyze)
            ensureDirSize();
        open();
        if (analyze)
            diskUsageController.startScan(paths[0]);
    }

    function rename(rawName) {
        var name = (rawName !== undefined ? rawName : heroCard.nameText).trim();
        if (multiple || name.length === 0 || name === info.name)
            return;
        var err = core.rename_item(paths[0], name);
        if (err.length > 0) {
            window.toast("error", err);
            heroCard.nameText = info.name || "";
            return;
        }
        paths = [info.parent.replace(/\/$/, "") + "/" + name];
        diskUsageController.reset();
        reloadInfo();
    }

    function absoluteTime(ts) {
        return LoafFormat.absoluteTime(ts || 0);
    }

    function accessText() {
        if (info.readable && info.writable)
            return qsTr("Read and write");
        if (info.readable)
            return qsTr("Read only");
        if (info.writable)
            return qsTr("Write only");
        return qsTr("No access");
    }

    function openTab(v) {
        if (tab === 5 && v !== 5)
            diskUsageController.cancelIfRunning();
        tab = v;
        body.contentY = 0;
        if (v === 0)
            ensureDirSize();
        if (v === 1 && !detailsLoaded && !detailsLoading) {
            detailsLoading = true;
            core.start_item_details(paths[0]);
        }
        if (v === 4 && isFile && !controller.checksumLoading && controller.md5Text.length === 0 && controller.checksumError.length === 0) {
            controller.checksumLoading = true;
            NativeBridge.computeChecksums(paths[0]);
        }
    }

    PropertiesController {
        id: controller
    }

    DiskUsageViewController {
        id: diskUsageController
        coreBackend: core
    }

    Connections {
        target: core
        function onDir_size_ready(key, json) {
            if (key === dlg.sizeKey) {
                dlg.dirSize = JSON.parse(json);
                dlg.sizeText = dlg.dirSize.text;
                controller.applyDirSizeText(dlg.sizeText);
            }
        }
        function onItem_details_ready(path, json) {
            if (dlg.paths.length === 1 && path === dlg.paths[0]) {
                dlg.details = JSON.parse(json);
                controller.applyDetailsJson(json);
                dlg.detailsLoading = false;
                dlg.detailsLoaded = true;
            }
        }
        function onPermissions_changed(path, err) {
            if (!dlg.opened || dlg.paths.length === 0 || path !== dlg.paths[0])
                return;
            if (err.length > 0) {
                window.toast("error", err);
            } else {
                window.toast("info", qsTr("Permissions updated"));
                dlg.reloadInfo();
            }
        }
    }

    Connections {
        target: NativeBridge
        function onChecksumsReady(path, md5, sha256, error) {
            if (dlg.paths.length === 1 && path === dlg.paths[0])
                controller.applyChecksums(md5, sha256, error);
        }
    }

    LazyOverlayLoader {
        id: iconPickerLoader
        sourceComponent: IconPickerDialog {
            onChanged: dlg.reloadInfo()
        }
    }

    HeroCard {
        id: heroCard
        appTheme: theme
        info: dlg.info
        iconSpec: controller.iconSpec
        hasIconSpec: controller.hasIconSpec
        themeIconUrl: controller.hasIconSpec && controller.iconSpec.kind === "theme" ? window.systemIcon(controller.iconSpec.name || "") : ""
        multiple: dlg.multiple
        itemCount: dlg.paths.length
        canEdit: dlg.canEdit
        sizeText: dlg.sizeText
        shortFileSize: controller.shortFileSize
        dirSize: dlg.dirSize
        onEditIconRequested: iconPickerLoader.openWith("showFor", [dlg.paths[0], dlg.info])
        onRenameCommitted: function (newName) {
            dlg.rename(newName);
        }
    }

    Loaf.Segmented {
        id: tabBar
        visible: dlg.tabs.length > 1
        Layout.fillWidth: true
        options: dlg.tabs
        value: dlg.tab
        onSelected: function (v) {
            dlg.openTab(v);
        }
    }

    Flickable {
        id: body
        readonly property real overviewHeight: Math.min(window.height * 0.46, 420)
        readonly property real storageHeight: Math.min(window.height * 0.56, 500)
        readonly property real chromeHeight: dlg.topPadding + dlg.bottomPadding + heroCard.implicitHeight + (tabBar.visible ? tabBar.implicitHeight + 12 : 0) + footerRow.implicitHeight + 24
        readonly property real maxBodyHeight: Math.max(80, window.height - chromeHeight - 48)
        Layout.fillWidth: true
        Layout.preferredHeight: Math.max(80, Math.min(maxBodyHeight, overviewHeight + (storageHeight - overviewHeight) * dlg.storageExpansion))
        contentWidth: width
        contentHeight: tabBodyLoader.implicitHeight
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        ScrollBar.vertical: Loaf.ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        Loader {
            id: tabBodyLoader
            width: body.width
            sourceComponent: {
                switch (dlg.tab) {
                case 0:
                    return overviewTabComp;
                case 1:
                    return detailsTabComp;
                case 2:
                    return permissionsTabComp;
                case 3:
                    return openWithTabComp;
                case 4:
                    return checksumsTabComp;
                case 5:
                    return storageTabComp;
                default:
                    return overviewTabComp;
                }
            }
        }
    }

    Component {
        id: overviewTabComp

        OverviewTab {
            width: body.width
            appTheme: theme
            info: dlg.info
            multiple: dlg.multiple
            isFile: dlg.isFile
            dirSize: dlg.dirSize
            shortFileSize: controller.shortFileSize
            shortDirSize: controller.shortDirSize
            onShowInFolderRequested: {
                window.activePane.pendingSelect = [dlg.paths[0]];
                window.engine.set_path(dlg.info.parent);
                dlg.close();
            }
        }
    }

    Component {
        id: detailsTabComp

        DetailsTab {
            width: body.width
            appTheme: theme
            loading: dlg.detailsLoading
            loaded: dlg.detailsLoaded
            detailGroups: controller.detailGroups
        }
    }

    Component {
        id: permissionsTabComp

        PermissionsTab {
            width: body.width
            appTheme: theme
            info: dlg.info
            mode: controller.mode
            octalModeText: controller.octalModeText
            recursive: controller.recursive
            permissionsDirty: controller.permissionsDirty
            onBitToggled: function (mask) {
                controller.togglePermissionBit(mask);
            }
            onRecursiveToggled: function (checked) {
                controller.recursive = checked;
            }
            onApplyRequested: {
                core.start_set_permissions(dlg.paths[0], controller.effectiveModeForApply(), controller.recursive);
            }
        }
    }

    Component {
        id: openWithTabComp

        OpenWithTab {
            width: body.width
            appTheme: theme
            info: dlg.info
            apps: dlg.apps
            defaultApp: dlg.defaultApp
            onDefaultAppSelected: function (appId) {
                core.set_default_app(dlg.paths[0], appId);
                dlg.defaultApp = appId;
            }
        }
    }

    Component {
        id: checksumsTabComp

        ChecksumsTab {
            width: body.width
            appTheme: theme
            loading: controller.checksumLoading
            checksumError: controller.checksumError
            md5Text: controller.md5Text
            sha256Text: controller.sha256Text
            compareHash: controller.compareHash
            trimmedCompareHash: controller.trimmedCompareHash
            checksumMatches: controller.checksumMatches
            onCompareHashEdited: function (text) {
                controller.compareHash = text;
            }
            onToastRequested: function (kind, text) {
                window.toast(kind, text);
            }
        }
    }

    Component {
        id: storageTabComp

        StorageTab {
            width: body.width
            appTheme: theme
            info: dlg.info
            dirSize: dlg.dirSize
            sizeText: dlg.sizeText
            shortFileSize: controller.shortFileSize
            shortDirSize: controller.shortDirSize
            deviceShortName: controller.deviceShortName
            accessLabel: dlg.accessText()
            targetPath: dlg.paths.length === 1 ? dlg.paths[0] : ""
            diskUsageSupported: dlg.diskUsageSupported
            diskUsageController: diskUsageController
        }
    }

    RowLayout {
        id: footerRow
        Layout.fillWidth: true

        Item {
            Layout.fillWidth: true
        }

        Loaf.Button {
            text: qsTr("Close")
            variant: "filled"
            onClicked: dlg.close()
        }
    }
}
