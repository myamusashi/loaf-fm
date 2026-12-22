import QtQuick
import Loaf.Core

// Manages tab state, split-pane seeding, session persistence/restoration, and location-bar URI routing.
Item {
    id: tabSession

    required property LoafCore coreBackend
    required property var hostWindow
    required property var pane0
    required property var pane1Loader
    required property var sidebarItem
    required property bool portalOnly
    required property bool hostVisible

    property var tabs: [
        {
            states: ["", ""],
            split: false,
            active: 0,
            title: ""
        }
    ]
    property int currentTab: 0
    property bool movingTab: false
    property string splitSeedPath: ""
    property string splitSeedState: ""
    property bool splitSeedFocusRight: false

    signal cancelDriveOpenRequested
    signal showFilesRequested
    signal closeWindowRequested

    visible: false

    SessionController {
        id: sessionController
    }

    Timer {
        id: sessionSaveTimer
        interval: 800
        repeat: false
        onTriggered: {
            if (tabSession.hostVisible && !tabSession.portalOnly && !NativeBridge.isAdmin)
                tabSession.saveSession();
        }
    }

    function parseLocationInput(raw: string, slugs: var): var {
        return sessionController.parseLocationInput(raw, slugs);
    }

    function titleFromState(stateJson: string): string {
        return sessionController.titleFromState(stateJson, coreBackend.user_dir("HOME"));
    }

    function sanitizeSessionState(stateStr: string): string {
        return sessionController.sanitizeState(stateStr, coreBackend.user_dir("HOME"));
    }

    function scheduleSessionSave(): void {
        if (hostVisible && !portalOnly && !NativeBridge.isAdmin)
            sessionSaveTimer.restart();
    }

    function saveCurrentTab(): void {
        var t = tabs[currentTab];
        if (!t)
            return;
        t.view = hostWindow.activeView;
        if (hostWindow.activeView !== "settings" && hostWindow.activeView !== "pc") {
            t.states = [pane0.engine.get_state(), hostWindow.splitView && pane1Loader.item ? pane1Loader.item.engine.get_state() : (t.states[1] || "")];
        }
        t.split = hostWindow.splitView;
        t.active = hostWindow.activePane === pane0 ? 0 : 1;
        if (hostWindow.activeView === "settings")
            t.title = qsTr("Settings");
        else if (hostWindow.activeView === "pc")
            t.title = coreBackend.pc_name || coreBackend.hostname || qsTr("This PC");
        else
            t.title = hostWindow.engine.current_dir_name;
    }

    function restoreTab(i: int): void {
        cancelDriveOpenRequested();
        var t = tabs[i];
        if (!t)
            return;
        currentTab = i;
        hostWindow.activePane = pane0;
        pane0.clearSelection();
        pane0.renamingPath = "";
        if (pane1Loader.item) {
            pane1Loader.item.clearSelection();
            pane1Loader.item.renamingPath = "";
        }
        hostWindow.splitView = !!t.split;
        if (t.view === "settings" || t.view === "pc") {
            pane0.engine.clear_entries();
            if (pane1Loader.item)
                pane1Loader.item.engine.clear_entries();
        } else {
            if (t.states && t.states[0])
                pane0.engine.restore_state(t.states[0]);
            if (t.split && t.states && t.states[1]) {
                if (pane1Loader.item)
                    pane1Loader.item.engine.restore_state(t.states[1]);
                else
                    splitSeedState = t.states[1];
            }
        }
        splitSeedFocusRight = !!(t.split && t.active === 1 && !pane1Loader.item);
        hostWindow.activePane = (t.split && t.active === 1 && pane1Loader.item) ? pane1Loader.item : pane0;
        if (t.view === "settings")
            hostWindow.activeView = "settings";
        else if (t.view === "pc")
            hostWindow.activeView = "pc";
        else
            showFilesRequested();
        scheduleSessionSave();
    }

    function switchTab(i: int): void {
        if (i === currentTab || i < 0 || i >= tabs.length)
            return;
        saveCurrentTab();
        restoreTab(i);
        tabsChanged();
    }

    function moveTab(from: int, to: int): void {
        if (from < 0 || to < 0 || from >= tabs.length || to >= tabs.length || from === to)
            return;
        saveCurrentTab();
        var active = tabs[currentTab];
        var list = tabs.slice();
        list.splice(to, 0, list.splice(from, 1)[0]);
        movingTab = true;
        try {
            tabs = list;
            currentTab = list.indexOf(active);
        } finally {
            movingTab = false;
        }
    }

    function resolveTabDestination(tabIndex: int, splitRight: bool): string {
        if (tabIndex < 0 || tabIndex >= tabs.length)
            return "";
        if (tabIndex === currentTab) {
            if (hostWindow.activeView === "settings" || hostWindow.activeView === "pc")
                return "";
            var eng = (splitRight && hostWindow.splitView && pane1Loader.item) ? pane1Loader.item.engine : pane0.engine;
            if (eng.read_only)
                return "";
            var kind = eng.location_kind;
            return (kind === "dir" || kind === "mtp") ? eng.current_path : "";
        }
        var t = tabs[tabIndex];
        if (!t || t.view === "settings" || t.view === "pc")
            return "";
        var paneIdx = (splitRight && t.split) ? 1 : 0;
        var stateStr = (t.states && t.states.length > paneIdx) ? t.states[paneIdx] : "";
        return sessionController.resolveSavedDestination(stateStr, coreBackend.user_dir("HOME"));
    }

    function newTab(path: string): void {
        saveCurrentTab();
        var isSettings = path === "settings://";
        var isPc = path === "pc://";
        var target = (isSettings || isPc) ? "" : (path || coreBackend.user_dir("HOME"));
        var list = tabs.slice();
        var state = JSON.stringify({
            location: target,
            back: [],
            forward: []
        });
        var title = isSettings ? qsTr("Settings") : (isPc ? (coreBackend.pc_name || coreBackend.hostname || qsTr("This PC")) : titleFromState(state));
        list.splice(currentTab + 1, 0, {
            states: [state, ""],
            split: false,
            active: 0,
            title: title,
            view: isSettings ? "settings" : (isPc ? "pc" : "files")
        });
        tabs = list;
        restoreTab(currentTab + 1);
    }

    function markCurrentTab(view: string, title: string): void {
        var t = tabs[currentTab];
        if (!t)
            return;
        if (t.view === view && t.title === title)
            return;
        t.view = view;
        t.title = title;
        tabsChanged();
    }

    function openPc(): void {
        if (hostWindow.activeView === "pc")
            return;
        for (var p = 0; p < tabs.length; ++p) {
            if (p !== currentTab && tabs[p] && tabs[p].view === "pc") {
                switchTab(p);
                return;
            }
        }
        hostWindow.activeView = "pc";
        markCurrentTab("pc", coreBackend.pc_name || coreBackend.hostname || qsTr("This PC"));
    }

    function openSettings(): void {
        if (hostWindow.activeView === "settings") {
            showFilesRequested();
            return;
        }
        for (var p = 0; p < tabs.length; ++p) {
            if (p !== currentTab && tabs[p] && tabs[p].view === "settings") {
                switchTab(p);
                return;
            }
        }
        hostWindow.activeView = "settings";
        markCurrentTab("settings", qsTr("Settings"));
    }

    function closeTab(i: int): void {
        if (tabs.length <= 1) {
            closeWindowRequested();
            return;
        }
        if (i === currentTab) {
            var list = tabs.slice();
            list.splice(i, 1);
            tabs = list;
            restoreTab(Math.min(i, tabs.length - 1));
        } else {
            saveCurrentTab();
            var l2 = tabs.slice();
            l2.splice(i, 1);
            tabs = l2;
            if (i < currentTab)
                currentTab -= 1;
        }
    }

    function seedSplit(): void {
        if (!pane1Loader.item)
            return;
        if (splitSeedState !== "") {
            var st = splitSeedState;
            splitSeedState = "";
            pane1Loader.item.engine.restore_state(st);
            if (splitSeedFocusRight) {
                splitSeedFocusRight = false;
                hostWindow.activePane = pane1Loader.item;
            }
            return;
        }
        if (splitSeedPath === "")
            return;
        var p = splitSeedPath;
        splitSeedPath = "";
        pane1Loader.item.engine.set_path(p);
        hostWindow.activePane = pane1Loader.item;
    }

    function toggleSplit(seedPath: string): void {
        if (hostWindow.activeView !== "files")
            return;
        if (hostWindow.splitView) {
            hostWindow.activePane = pane0;
            hostWindow.splitView = false;
            splitSeedPath = "";
            splitSeedFocusRight = false;
            scheduleSessionSave();
            return;
        }
        splitSeedPath = (typeof seedPath === "string" && seedPath.length > 0) ? seedPath : (hostWindow.engine.location_kind === "dir" ? hostWindow.engine.current_path : coreBackend.user_dir("HOME"));
        hostWindow.splitView = true;
        seedSplit();
        scheduleSessionSave();
    }

    function saveSession(): void {
        if (tabs.length === 0)
            return;
        saveCurrentTab();
        sessionController.saveSession(tabs, currentTab, hostWindow.width, hostWindow.height, hostWindow.visibility === Window.Maximized, sidebarItem.expanded);
    }

    function restoreSession(geometryOnly: bool): bool {
        var s = sessionController.loadSession(coreBackend.user_dir("HOME"), coreBackend.pc_name || coreBackend.hostname || qsTr("This PC"), qsTr("Settings"), NativeBridge.isAdmin);
        if (!s || !s.valid)
            return false;
        if (s.hasGeometry) {
            hostWindow.width = s.width;
            hostWindow.height = s.height;
        }
        if (!portalOnly && s.maximized === true)
            hostWindow.showMaximized();
        sidebarItem.expanded = s.sidebar === true;
        if (!geometryOnly && s.tabs && s.tabs.length > 0) {
            tabs = s.tabs;
            restoreTab(s.current);
            return true;
        }
        return false;
    }
}
