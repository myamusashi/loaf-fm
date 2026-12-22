import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf

// Quick Look (Space): preview images, videos, GIFs, audio, PDF/EPUB documents,
// folders, text/code/markdown, archives, and thumbnails without opening an app.
Loaf.Popup {
    id: quickLook
    parent: Overlay.overlay
    modal: false
    closePolicy: quickLook.fixedMode ? (Popup.CloseOnEscape | Popup.CloseOnPressOutside) : Popup.NoAutoClose
    onClosed: {
        suppressReposition = false;
        openAnim.stop();
        bodyHost.stopMedia();
        window.removeQuickLook(quickLook);
    }

    property bool hasAnimOrigin: false
    property bool suppressReposition: false

    function reposition() {
        if (suppressReposition)
            return;
        var margin = 10;
        var w = width > 0 ? width : (implicitWidth > 0 ? implicitWidth : 200);
        var h = (typeof computeHeight === "function") ? computeHeight() : (height > 0 ? height : (implicitHeight > 0 ? implicitHeight : 120));
        var winW = winWidth();
        var winH = winHeight();
        var tx = requestedX;
        var ty = requestedY;
        if (tx + w > winW - margin)
            tx = requestedX - w;
        if (ty + h > winH - margin)
            ty = requestedY - flipVerticalOffset - h;
        tx = Math.max(margin, Math.min(tx, Math.max(margin, winW - w - margin)));
        ty = Math.max(margin, Math.min(ty, Math.max(margin, winH - h - margin)));
        x = tx;
        y = ty;
    }

    transformOrigin: Item.Center
    scale: 0.15
    opacity: 0.0

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: quickLook.visible && (typeof window === "undefined" || !window || window.quickLook === quickLook)
        onActivated: quickLook.openCurrent()
    }

    function openCurrent() {
        if (!quickLook.sourcePath || quickLook.sourcePath.length === 0)
            return;
        if (quickLook.isFolder) {
            var pane = (typeof window !== "undefined" && window && window.activePane) ? window.activePane : null;
            if (pane && pane.engine) {
                pane.engine.set_path(quickLook.sourcePath);
                if (typeof window.showFiles === "function")
                    window.showFiles();
            }
            quickLook.close();
            return;
        }
        core.open_item(quickLook.sourcePath);
        quickLook.close();
    }

    enter: Transition {
        enabled: theme.animate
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
                from: 0.08
                to: 1.0
                duration: 420
                easing.type: Easing.OutBack
                easing.overshoot: 1.8
            }
        }
    }

    ParallelAnimation {
        id: openAnim
        property real toX: 0
        property real toY: 0
        SpringAnimation {
            target: quickLook
            property: "x"
            to: openAnim.toX
            spring: 4.0
            damping: 0.23
            mass: 1.0
            epsilon: 0.5
        }
        SpringAnimation {
            target: quickLook
            property: "y"
            to: openAnim.toY
            spring: 4.0
            damping: 0.23
            mass: 1.0
            epsilon: 0.5
        }
        onFinished: {
            quickLook.suppressReposition = false;
            quickLook.moveTo(openAnim.toX, openAnim.toY);
        }
    }

    exit: Transition {
        enabled: theme.animate
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 1.0
                to: 0.0
                duration: 160
                easing.type: Easing.InCubic
            }
            NumberAnimation {
                property: "scale"
                from: 1.0
                to: 0.20
                duration: 160
                easing.type: Easing.InCubic
            }
        }
    }

    property var info: ({})
    property string sourcePath: ""
    property real moveStartX: 0
    property real moveStartY: 0
    property real resizeStartX: 0
    property real resizeStartY: 0
    property real resizeStartWidth: 0
    property real resizeStartHeight: 0
    // Rendered once per open so scrolling never re-runs the highlighter.
    property string previewHtml: ""
    property var previewProperties: []
    property int documentPageMode: 1
    property real docPageAspect: 0.707
    property real mediaAspect: 16 / 9

    readonly property bool fixedMode: theme.quickLookMode === "fixed"
    readonly property bool isCode: info.language !== undefined && info.language !== "" && info.language !== "text"
    readonly property bool isMarkdown: info.language === "markdown"
    readonly property bool isVideo: info.kind === "video"
    readonly property bool isGif: info.kind === "gif"
    readonly property bool isAudio: info.kind === "audio"
    readonly property bool isPlayableMedia: isVideo || isGif || isAudio
    readonly property bool isFolder: info.kind === "folder"
    readonly property bool isDocument: info.kind === "document"
    readonly property bool isImageKind: info.kind === "image" || ((info.kind === "thumbnail" || info.kind === "media") && !!info.thumb_id)
    readonly property bool isTextKind: info.kind === "text" || info.kind === "archive"

    onDocumentPageModeChanged: if (isDocument)
        fitDocumentWindow()

    function mediaIcon() {
        if (isGif)
            return "gif";
        if (isDocument)
            return "file-pdf";
        if (isAudio)
            return "music";
        if (isVideo)
            return "video";
        return info.kind === "archive" ? "file-zip" : info.kind === "folder" ? "folder" : (info.kind === "image" ? "image" : (info.kind === "media" ? "video" : "file-text"));
    }

    function fallbackIcon() {
        if (isGif)
            return "gif";
        if (isAudio)
            return "music";
        if (isVideo)
            return "video";
        return info.kind === "folder" ? "folder" : (info.kind === "media" ? "video" : "file");
    }

    function computeTargetSize(kind, aspectHint, pageMode) {
        var winW = winWidth();
        var winH = winHeight();
        var w = Math.min(winW - 200, 820);
        var h = Math.min(winH - 200, 580);
        if (kind === "audio") {
            var paddingA = 40;
            var maxWA = Math.min(winW - 120, 480);
            var maxHA = Math.min(winH - 140, 560);
            var chromeHA = 150;
            var contentWA = Math.max(280, Math.min(maxWA - paddingA, maxHA - chromeHA));
            w = Math.round(contentWA + paddingA);
            h = Math.round(contentWA + chromeHA);
            if (h > maxHA) {
                h = maxHA;
                w = Math.round((h - chromeHA) + paddingA);
            }
        } else if (kind === "document") {
            var maxWD = Math.min(winW - 160, 1200);
            var maxHD = Math.min(winH - 140, 860);
            var frameW = 32;
            var frameH = 118;
            var aspectD = (aspectHint > 0 && isFinite(aspectHint)) ? aspectHint : 0.707;
            var pageAspect = (pageMode === 2) ? (aspectD * 2) : aspectD;
            h = maxHD;
            w = (h - frameH) * pageAspect + frameW;
            if (w > maxWD) {
                w = maxWD;
                h = (w - frameW) / pageAspect + frameH;
            }
            if (h > maxHD)
                h = maxHD;
            w = Math.max(420, Math.round(w));
            h = Math.max(360, Math.round(h));
        } else if (kind === "video" || kind === "gif") {
            var aspectV = (aspectHint > 0 && isFinite(aspectHint)) ? aspectHint : (16 / 9);
            if (aspectV < 0.25 || aspectV > 4)
                aspectV = 16 / 9;
            var paddingV = (quickLook.leftPadding || 0) + (quickLook.rightPadding || 0);
            if (paddingV < 20)
                paddingV = 40;
            var maxWV = Math.min(winW - 120, 1100);
            var maxHV = Math.min(winH - 140, 860);
            var chromeHV = 132;
            var contentWV = Math.max(320, Math.min(maxWV - paddingV, (maxHV - chromeHV) * aspectV));
            w = Math.round(contentWV + paddingV);
            h = Math.round(contentWV / aspectV + chromeHV);
            if (h > maxHV) {
                h = maxHV;
                contentWV = (h - chromeHV) * aspectV;
                w = Math.round(contentWV + paddingV);
            }
        }
        return {
            w: w,
            h: h
        };
    }

    function applySizedRecenter(size, recenter) {
        width = size.w;
        height = size.h;
        var doRecenter = (recenter === undefined) ? true : recenter;
        var cx = Math.round((winWidth() - width) / 2);
        var cy = Math.round((winHeight() - height) / 2);
        if (doRecenter && openAnim.running) {
            openAnim.toX = cx;
            openAnim.toY = cy;
        } else if (doRecenter && !suppressReposition) {
            if (!visible)
                openAt(cx, cy);
            else
                moveTo(cx, cy);
        }
    }

    function fitDocumentWindow(recenter) {
        if (!isDocument)
            return;
        applySizedRecenter(computeTargetSize("document", docPageAspect, documentPageMode), recenter);
    }

    function fitMediaWindow(recenter) {
        if (!isPlayableMedia)
            return;
        applySizedRecenter(computeTargetSize(info.kind, isAudio ? 1 : mediaAspect, 1), recenter);
    }

    function updateMediaAspect(aspect) {
        if (aspect > 0 && isFinite(aspect)) {
            mediaAspect = aspect;
            fitMediaWindow();
        }
    }

    contentPadding: 8
    width: Math.min((Window.window ? Window.window.width : 1200) - 200, 820)
    height: Math.min((Window.window ? Window.window.height : 800) - 200, 580)

    background: FloatingFrame {
        appTheme: theme
        fixedMode: quickLook.fixedMode
        onResizeStarted: function (fromLeft, fromRight, fromTop, fromBottom, dx, dy) {
            quickLook.raiseToFront();
            quickLook.beginResize(fromLeft, fromRight, fromTop, fromBottom, dx, dy);
        }
        onResizeMoved: function (fromLeft, fromRight, fromTop, fromBottom, dx, dy) {
            quickLook.resizeFromEdges(fromLeft, fromRight, fromTop, fromBottom, dx, dy);
        }
    }

    function moveTo(px, py) {
        var margin = 10;
        var winW = winWidth();
        var winH = winHeight();
        x = Math.max(margin, Math.min(px, winW - width - margin));
        y = Math.max(margin, Math.min(py, winH - height - margin));
        requestedX = x;
        requestedY = y;
    }

    function beginResize(fromLeft, fromRight, fromTop, fromBottom, dx, dy) {
        resizeStartWidth = width - (fromLeft ? -dx : (fromRight ? dx : 0));
        resizeStartHeight = height - (fromTop ? -dy : (fromBottom ? dy : 0));
        resizeStartX = x - (fromLeft ? dx : 0);
        resizeStartY = y - (fromTop ? dy : 0);
    }

    function resizeFromEdges(fromLeft, fromRight, fromTop, fromBottom, dx, dy) {
        if (fixedMode)
            return;
        var winW = winWidth();
        var winH = winHeight();
        var maxWidth = Math.max(1, winW - 20);
        var maxHeight = Math.max(1, winH - 20);
        var minWidth = Math.min(360, maxWidth);
        var minHeight = Math.min(240, maxHeight);
        var newWidth = Math.max(minWidth, Math.min(maxWidth, resizeStartWidth + (fromLeft ? -dx : (fromRight ? dx : 0))));
        var newHeight = Math.max(minHeight, Math.min(maxHeight, resizeStartHeight + (fromTop ? -dy : (fromBottom ? dy : 0))));
        var newX = resizeStartX + (fromLeft ? resizeStartWidth - newWidth : 0);
        var newY = resizeStartY + (fromTop ? resizeStartHeight - newHeight : 0);

        requestedX = newX;
        requestedY = newY;
        width = newWidth;
        height = newHeight;
        moveTo(newX, newY);
    }

    Connections {
        target: core
        function onQuick_look_ready(path, raw) {
            if (path !== quickLook.sourcePath)
                return;
            quickLook.applyPreview(raw);
        }
        function onQuick_look_link_resolved(origSourcePath, resolvedPath) {
            if (origSourcePath !== quickLook.sourcePath || !resolvedPath || resolvedPath.length === 0)
                return;
            quickLook.loadPath(resolvedPath);
        }
    }

    function applyPreview(raw) {
        var parsed = {};
        try {
            parsed = JSON.parse(raw || "{}");
        } catch (e) {
            parsed = {};
        }
        info = parsed;
        buildPreview();
        mediaAspect = isAudio ? 1 : (16 / 9);
        if (isPlayableMedia)
            fitMediaWindow();
        if (isDocument) {
            docPageAspect = 0.707;
            fitDocumentWindow();
        }
        if (!openAnim.running) {
            suppressReposition = false;
            Qt.callLater(function () {
                if (quickLook.visible)
                    quickLook.reposition();
            });
        }
    }

    function loadPath(path) {
        bodyHost.stopMedia();
        sourcePath = path;
        previewHtml = "";
        previewProperties = [];
        mediaAspect = 16 / 9;
        info = {
            name: path.substring(path.lastIndexOf("/") + 1),
            path: path,
            kind: "loading",
            note: ""
        };
        core.start_quick_look(path);
    }

    function showFor(path, anchorX, anchorY, anchorW, anchorH, instanceIndex) {
        var ax = anchorX;
        var ay = anchorY;
        var aw = anchorW;
        var ah = anchorH;
        var idx = instanceIndex === undefined ? 0 : instanceIndex;
        // Legacy call: showFor(path, instanceIndex)
        if (arguments.length === 2 && typeof anchorX === "number") {
            ax = -1;
            ay = -1;
            aw = 0;
            ah = 0;
            idx = anchorX;
        }
        loadPath(path);

        var kind = core.guess_quick_look_kind(path);
        var needsSizeCalc = (kind === "audio" || kind === "document" || kind === "video" || kind === "gif");
        var sized = needsSizeCalc ? computeTargetSize(kind, kind === "audio" ? 1 : (kind === "document" ? 0.707 : (16 / 9)), 1) : {
            w: width > 0 ? width : implicitWidth,
            h: height > 0 ? height : implicitHeight
        };
        var w = sized.w;
        var h = sized.h;
        var winW = winWidth();
        var winH = winHeight();

        var offset = fixedMode ? 0 : ((idx % 8) * 28);
        var px = Math.max(10, Math.min(Math.round((winW - w) / 2 + offset), winW - w - 10));
        var py = Math.max(10, Math.min(Math.round((winH - h) / 2 + offset), winH - h - 10));

        if (!visible) {
            hasAnimOrigin = (ax !== undefined && ax !== null && ax >= 0);
            var fromX = px;
            var fromY = py;
            if (hasAnimOrigin) {
                fromX = Math.max(10, Math.min(Math.round(ax + (aw > 0 ? aw / 2 : 0) - w / 2), winW - w - 10));
                fromY = Math.max(10, Math.min(Math.round(ay + (ah > 0 ? ah / 2 : 0) - h / 2), winH - h - 10));
            }
            requestedX = px;
            requestedY = py;
            suppressReposition = true;
            if (needsSizeCalc) {
                width = w;
                height = h;
            }
            x = fromX;
            y = fromY;
            if (!theme.animate) {
                scale = 1.0;
                opacity = 1.0;
            }
            open();
            if (hasAnimOrigin && theme.animate) {
                openAnim.stop();
                openAnim.toX = px;
                openAnim.toY = py;
                openAnim.start();
            } else {
                suppressReposition = false;
                moveTo(px, py);
            }
        } else if (fixedMode) {
            hasAnimOrigin = false;
            suppressReposition = false;
            if (needsSizeCalc) {
                width = w;
                height = h;
            }
            openAt(px, py);
        }
    }

    function openLink(link) {
        var raw = String(link || "");
        if (raw.indexOf("obsidian://") === 0) {
            var target = decodeURIComponent(raw.substring("obsidian://".length));
            core.start_quick_look_link(sourcePath, target);
            return;
        }
        if (raw.indexOf("http://") === 0 || raw.indexOf("https://") === 0 || raw.indexOf("mailto:") === 0) {
            Qt.openUrlExternally(raw);
            return;
        }
        if (raw.indexOf("file://") === 0) {
            loadPath(decodeURIComponent(raw.replace(/^file:\/\//, "")));
            return;
        }
        if (raw.charAt(0) === "/") {
            loadPath(raw);
            return;
        }
        core.start_quick_look_link(sourcePath, raw);
    }

    function raiseToFront() {
        window.activateQuickLook(quickLook);
    }

    function buildPreview() {
        if (!info || (info.kind !== "text" && info.kind !== "archive")) {
            previewHtml = "";
            previewProperties = [];
            return;
        }
        var formatted = LoafFormat.formatQuickLook(String(info.text || ""), String(info.kind || ""), String(info.language || ""), theme.lowPower, {
            primary: String(theme.primary),
            secondary: String(theme.secondaryContainerFg),
            warning: String(theme.warning),
            danger: String(theme.danger),
            success: String(theme.success),
            outline: String(theme.outline),
            separator: String(theme.outlineAlpha(theme.separator)),
            surfaceContainer: String(theme.surfaceContainer),
            surfaceContainerHigh: String(theme.surfaceContainerHigh),
            textMain: String(theme.textMain),
            textMuted: String(theme.textMuted),
            comment: String(theme.textMuted),
            string: String(theme.syntaxString),
            number: String(theme.syntaxNumber),
            keyword: String(theme.syntaxKeyword),
            codeFg: String(theme.secondaryContainerFg),
            muted: String(theme.textMuted),
            monoFont: String(theme.monoFont),
            fontScale: theme.fontScale
        });
        previewHtml = String(formatted.html || "");
        previewProperties = formatted.properties || [];
    }

    PreviewBodyHost {
        id: bodyHost
        width: quickLook.width - 2 * quickLook.contentPadding
        appTheme: theme
        info: quickLook.info
        fixedMode: quickLook.fixedMode
        popupVisible: quickLook.visible
        popupHeight: quickLook.height
        previewHtml: quickLook.previewHtml
        previewProperties: quickLook.previewProperties
        documentPageMode: quickLook.documentPageMode
        mediaAspect: quickLook.mediaAspect
        isCode: quickLook.isCode
        isMarkdown: quickLook.isMarkdown
        isPlayableMedia: quickLook.isPlayableMedia
        isFolder: quickLook.isFolder
        isDocument: quickLook.isDocument
        isImageKind: quickLook.isImageKind
        isTextKind: quickLook.isTextKind
        headerIconName: quickLook.mediaIcon()
        fallbackIconName: quickLook.fallbackIcon()
        onRaiseRequested: quickLook.raiseToFront()
        onMoveStarted: function (dx, dy) {
            quickLook.raiseToFront();
            quickLook.moveStartX = quickLook.x - dx;
            quickLook.moveStartY = quickLook.y - dy;
        }
        onMoveMoved: function (dx, dy) {
            quickLook.moveTo(quickLook.moveStartX + dx, quickLook.moveStartY + dy);
        }
        onDocumentPageModeSelected: function (v) {
            quickLook.documentPageMode = v;
        }
        onCloseRequested: quickLook.close()
        onAspectDetected: function (aspect) {
            quickLook.updateMediaAspect(aspect);
        }
        onPageAspectDetected: function (aspect) {
            quickLook.docPageAspect = aspect;
            quickLook.fitDocumentWindow();
        }
        onLinkRequested: function (link) {
            quickLook.openLink(link);
        }
        onFolderEntryActivated: function (entryPath) {
            quickLook.showFor(entryPath, 0);
        }
    }
}
