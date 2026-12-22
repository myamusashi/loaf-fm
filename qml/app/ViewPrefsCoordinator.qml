import QtQuick
import Loaf.Core
import Loaf.Theme

// Synchronizes per-folder, inherited, and universal view preferences across active panes.
Item {
    id: prefs

    required property Theme appTheme
    required property var activeEngine
    required property var pane0Engine
    required property var pane1Engine

    readonly property alias mode: viewPrefsBackend.mode

    visible: false

    ViewPrefsController {
        id: viewPrefsBackend
    }

    function liveSnapshot(eng: var): var {
        return {
            view: eng.view_mode,
            zoom: prefs.appTheme.zoomIndex,
            sort: eng.sort_by,
            sortAsc: eng.sort_ascending,
            group: eng.group_by,
            groupAsc: eng.group_ascending,
            folders: eng.folder_position,
            hidden: eng.show_hidden
        };
    }

    function load(): void {
        if (!prefs.pane0Engine)
            return;
        viewPrefsBackend.load(liveSnapshot(prefs.pane0Engine));
        refreshMode();
    }

    function applyTo(eng: var, p: var, withZoom: bool): void {
        if (!eng || !p)
            return;
        eng.apply_view_prefs(p.view || "", p.sort || "", !!p.sortAsc, p.group || "", !!p.groupAsc, p.folders || "", !!p.hidden, false);
        if (withZoom && prefs.appTheme.zoomIndex !== p.zoom)
            prefs.appTheme.zoomIndex = p.zoom;
    }

    function syncPane(eng: var): void {
        if (!eng)
            return;
        var p = viewPrefsBackend.scopeFor(eng.current_path, eng.location_kind);
        if (!p)
            return;
        applyTo(eng, p, eng === prefs.activeEngine);
        if (eng === prefs.activeEngine)
            refreshMode();
    }

    function syncAll(): void {
        syncPane(prefs.pane0Engine);
        if (prefs.pane1Engine)
            syncPane(prefs.pane1Engine);
        refreshMode();
    }

    function refreshMode(): void {
        var eng = prefs.activeEngine;
        viewPrefsBackend.refreshMode(eng ? eng.current_path : "", eng ? eng.location_kind : "");
    }

    function set(key: string, value: var): void {
        var eng = prefs.activeEngine;
        if (!eng)
            return;
        viewPrefsBackend.setPreference(eng.location_kind, eng.current_path, liveSnapshot(eng), key, value);
        syncAll();
    }

    function setMode(m: string): void {
        var eng = prefs.activeEngine;
        if (!eng)
            return;
        viewPrefsBackend.setMode(eng.location_kind, eng.current_path, liveSnapshot(eng), m);
        syncAll();
    }

    function setView(v: string): void {
        set("view", v);
    }

    function setZoom(i: real): void {
        set("zoom", Math.max(0, Math.min(prefs.appTheme.zoomLevels.length - 1, Math.round(i))));
    }

    function zoom(dir: real): void {
        setZoom(prefs.appTheme.zoomIndex + dir);
    }

    function toggleView(): void {
        if (!prefs.activeEngine)
            return;
        var cur = prefs.activeEngine.view_mode;
        set("view", cur === "grid" ? "list" : "grid");
    }

    function setHidden(v: bool): void {
        set("hidden", v);
    }

    function sortBy(key: string, defaultAsc: bool): void {
        var eng = prefs.activeEngine;
        if (!eng)
            return;
        var asc = (eng.sort_by === key) ? !eng.sort_ascending : defaultAsc;
        set("sort", key);
        set("sortAsc", asc);
    }
}
