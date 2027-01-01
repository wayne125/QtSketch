import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import "js/Selection.js" as Selection
import "js/ToolLabels.js" as ToolLabels
import "js/PageSizes.js" as PageSizes
import "js/RecentFiles.js" as RecentFiles
import "js/TextFormatting.js" as TextFormatting

ApplicationWindow {
    id: window
    property alias fileDialogsGroup: fileDialogsGroup
    property alias taskDialogsGroup: taskDialogsGroup
    property alias messageDialogsGroup: messageDialogsGroup
    property alias settingsDialogsGroup: settingsDialogsGroup

    function _sc(actionId) {
        return ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor(actionId) : ""
    }
    function _scTip(label, actionId) {
        return Theme.formatShortcutTip(label, window._sc(actionId))
    }

    // Windows uses a custom frameless Fluent caption bar; macOS and Linux use
    // native OS window decorations (macOS traffic-light buttons, desktop WM chrome).
    flags: Theme.isWindows ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window

    // Keep stock FluentWinUI3 controls (Label, Button, ComboBox, CheckBox, TabButton)
    // synchronized when Theme.isDark toggles live at runtime without requiring restart.
    palette.window: Theme.background
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surface
    palette.alternateBase: Theme.paneBackground
    palette.text: Theme.textPrimary
    palette.button: Theme.paneBackground
    palette.buttonText: Theme.textPrimary
    palette.brightText: Theme.textPrimary
    palette.placeholderText: Theme.textTertiary
    palette.light: Theme.hover
    palette.mid: Theme.outline
    palette.dark: Theme.outline
    palette.accent: Theme.accent
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.isDark ? "#0F1419" : "#FFFFFF"

    // Fluent's SmokeFillColorDefault: the scrim behind a modal content dialog.
    Overlay.modal: Rectangle { color: Theme.smokeFill }

    // Caption buttons to the Windows spec: 46x32 each, flush against one
    // another and the window's right edge, 10px Segoe Fluent Icons glyph. The
    // previous version used stock Buttons, which carry a 100x40 background in
    // every style — that width, not any spacing, is what pushed them apart.
    component CaptionButton: T.Button {
        id: capBtn
        property string glyph: ""
        property bool danger: false

        implicitWidth: Theme.captionButtonWidth
        implicitHeight: Theme.captionBarHeight
        focusPolicy: Qt.NoFocus

        background: Rectangle {
            color: capBtn.danger
                   ? (capBtn.down ? Qt.darker(Theme.closeButtonHover, 1.2)
                                  : (capBtn.hovered ? Theme.closeButtonHover : "transparent"))
                   : (capBtn.down ? Theme.pressed
                                  : (capBtn.hovered ? Theme.hover : "transparent"))
        }
        contentItem: Text {
            text: capBtn.glyph
            // Segoe Fluent Icons renders caption glyphs at 10px per the Windows
            // spec; they are drawn to look correct at that size, not scaled down.
            font { family: Theme.fontIcons; pixelSize: 10 }
            color: (capBtn.danger && (capBtn.hovered || capBtn.down)) ? "#FFFFFF" : Theme.textPrimary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    header: Rectangle {
        visible: Theme.isWindows
        enabled: Theme.isWindows
        height: Theme.isWindows ? 36 : 0
        clip: true
        color: Theme.background
        RowLayout {
            anchors.fill: parent
            spacing: 0
            Image {
                source: "icons/app_icon.svg"
                Layout.leftMargin: 10
                Layout.preferredWidth: 18
                Layout.preferredHeight: 18
                sourceSize: Qt.size(72, 72)
                smooth: true
                mipmap: true
                Layout.alignment: Qt.AlignVCenter
            }
            // Quick Access Toolbar (Save / Undo / Redo)
            RowLayout {
                Layout.leftMargin: 8
                Layout.alignment: Qt.AlignVCenter
                spacing: 2
                IconCell {
                    iconSource: "icons/save.svg"
                    tip: window._scTip("Save", "app.save")
                    cellWidth: 28
                    cellHeight: 28
                    iconSize: 15
                    enabled: !!window.activeSketch
                    onClicked: window.saveActive(false)
                }
                IconCell {
                    iconSource: "icons/undo.svg"
                    tip: window._scTip("Undo", "app.undo")
                    cellWidth: 28
                    cellHeight: 28
                    iconSize: 15
                    enabled: !!(window.activeCanvas && window.activeCanvas.canUndo)
                    onClicked: if (window.activeCanvas) window.activeCanvas.undo()
                }
                IconCell {
                    iconSource: "icons/redo.svg"
                    tip: window._scTip("Redo", "app.redo")
                    cellWidth: 28
                    cellHeight: 28
                    iconSize: 15
                    enabled: !!(window.activeCanvas && window.activeCanvas.canRedo)
                    onClicked: if (window.activeCanvas) window.activeCanvas.redo()
                }
            }
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Text {
                    anchors {
                        left: parent.left
                        right: parent.right
                        leftMargin: 10
                        rightMargin: 10
                        verticalCenter: parent.verticalCenter
                    }
                    text: window.title
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    onTapped: if (tapCount === 2) {
                        if (window.visibility === Window.Maximized)
                            window.showNormal()
                        else
                            window.showMaximized()
                    }
                }
                DragHandler {
                    onActiveChanged: if(active) window.startSystemMove()
                }
            }
            CaptionButton {
                glyph: Theme.icon(0xE713, 0xF0493)                       // Settings gear
                Accessible.name: "Application Options"
                ToolTip.text: window._scTip("Options", "app.options")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: window.openAppOptions(0)
            }
            CaptionButton {
                glyph: Theme.icon(0xE921, 0xF05B0)                       // ChromeMinimize
                Accessible.name: "Minimize"
                onClicked: window.showMinimized()
            }
            CaptionButton {
                // ChromeRestore when maximized, ChromeMaximize otherwise
                glyph: window.visibility === Window.Maximized ? Theme.icon(0xE923, 0xF05B2) : Theme.icon(0xE922, 0xF05AF)
                Accessible.name: window.visibility === Window.Maximized ? "Restore down" : "Maximize"
                onClicked: {
                    if (window.visibility === Window.Maximized)
                        window.showNormal()
                    else
                        window.showMaximized()
                }
            }
            CaptionButton {
                glyph: Theme.icon(0xE8BB, 0xF0156)                       // ChromeClose
                danger: true
                Accessible.name: "Close"
                onClicked: window.close()
            }
        }
    }

    // Resize handlers for frameless window. DragHandler is not an Item — it has no
    // x/y/width/height/anchors of its own (Qt 6.11 QML type reference, verified) — so
    // each edge/corner hit-strip needs its own wrapping Item; the handler then acts
    // within that Item's bounds (its documented "parent" scope), not the handler's.
    Item {
        anchors.fill: parent
        visible: Theme.isWindows
        enabled: Theme.isWindows
        Item {
            anchors { top: parent.top; left: parent.left; right: parent.right }
            height: 4
            DragHandler { target: null; cursorShape: Qt.SizeVerCursor; onActiveChanged: if (active) window.startSystemResize(Qt.TopEdge) }
        }
        Item {
            anchors { bottom: parent.bottom; left: parent.left; right: parent.right }
            height: 4
            DragHandler { target: null; cursorShape: Qt.SizeVerCursor; onActiveChanged: if (active) window.startSystemResize(Qt.BottomEdge) }
        }
        Item {
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
            width: 4
            DragHandler { target: null; cursorShape: Qt.SizeHorCursor; onActiveChanged: if (active) window.startSystemResize(Qt.LeftEdge) }
        }
        Item {
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: 4
            DragHandler { target: null; cursorShape: Qt.SizeHorCursor; onActiveChanged: if (active) window.startSystemResize(Qt.RightEdge) }
        }
        Item {
            anchors { top: parent.top; left: parent.left }
            width: 6; height: 6
            DragHandler { target: null; cursorShape: Qt.SizeFDiagCursor; onActiveChanged: if (active) window.startSystemResize(Qt.TopLeftCorner) }
        }
        Item {
            anchors { top: parent.top; right: parent.right }
            width: 6; height: 6
            DragHandler { target: null; cursorShape: Qt.SizeBDiagCursor; onActiveChanged: if (active) window.startSystemResize(Qt.TopRightCorner) }
        }
        Item {
            anchors { bottom: parent.bottom; left: parent.left }
            width: 6; height: 6
            DragHandler { target: null; cursorShape: Qt.SizeBDiagCursor; onActiveChanged: if (active) window.startSystemResize(Qt.BottomLeftCorner) }
        }
        Item {
            anchors { bottom: parent.bottom; right: parent.right }
            width: 6; height: 6
            DragHandler { target: null; cursorShape: Qt.SizeFDiagCursor; onActiveChanged: if (active) window.startSystemResize(Qt.BottomRightCorner) }
        }
    }

    property bool isProcessing: false
    onIsProcessingChanged: if (!isProcessing) window._retryPendingAutoSaveIfIdle()
    property bool _pendingInPlaceAutoSave: false
    property int _inPlaceAutoSaveFailures: 0
    property var _sessionRestoreQueue: []
    property bool _sessionRestoreOpenedAny: false
    property int _sessionRestoreAddedTabId: -1
    property bool _sessionRestoreWaitingBatch: false
    property int _explicitCheckReqId: 0
    property real canvasScaleX: 1.0
    property real canvasScaleY: 1.0
    property real zoomLevel: 1.0
    property real pixelsPerCm: 37.8
    property var pageMargins: ({ left: 2.0, right: 2.0, top: 2.0, bottom: 2.0 })
    // Page of the active document, in millimetres (see syncUiFromDocumentPageSettings).
    property var pageMm: ({ w: 210, h: 297 })
    property string canvasMode: "paged"
    property bool rulersVisible: true
    property bool _restoringSession: false

    // The currently-visible ChemCanvas instance and its bound document. Resolved once the
    // per-document Repeater below has instantiated at least one activeCanvas.
    property var activeCanvas: null
    readonly property var activeSketch: DocumentManager.documentFor(DocumentManager.activeDocId)
    property var dirtyDocs: ({})
    property var _initializedDocs: ({})
    property int _pendingCloseDocId: -1

    function canvasHasAnyContent(sk) {
        if (!sk || !sk.primitives) return false
        const p = sk.primitives
        return !!((p.atoms && p.atoms.length > 0) ||
                  (p.bonds && p.bonds.length > 0) ||
                  (p.rxnArrows && p.rxnArrows.length > 0) ||
                  (p.rxnPluses && p.rxnPluses.length > 0) ||
                  (p.multitailArrows && p.multitailArrows.length > 0) ||
                  (p.texts && p.texts.length > 0) ||
                  (p.images && p.images.length > 0) ||
                  (p.brackets && p.brackets.length > 0))
    }

    onActiveCanvasChanged: {
        window._marginDragActive = false
        window._marginDragBase = null
        propScopeTimer.stop()
        if (activeCanvas && activeCanvas.sketch) {
            activeCanvas.commitInlineTextEdit()
            AppController.setV8Process(activeCanvas.sketch)
            const docId = DocumentManager.activeDocId
            if (!window._initializedDocs[docId] && !docFilePaths[docId] && !dirtyDocs[docId] && !canvasHasAnyContent(activeCanvas.sketch)) {
                window._initializedDocs[docId] = true
                window.initPageSettings()
            } else {
                window.syncUiFromDocumentPageSettings(activeCanvas.sketch.getPageSettings())
            }
            if (activeCanvas.sketch) {
                Theme.cpkColorsEnabled = !activeCanvas.sketch.docMonochrome
            }
            // Properties/stereo/check badges only refresh for the active document —
            // kick the debounce so a newly focused tab isn't stale until its next edit.
            window._activeEditRev = activeCanvas.sketch ? activeCanvas.sketch.editRevision() : -1
            propUpdateTimer.restart()
            // A paste armed by a copy stays in the tab where the copy was made: after a tab
            // switch a click on the canvas must not paste. Paste and Ctrl+V still work.
            activeCanvas.clipboardPreview = null
        }
    }

    // Per-document file paths + display titles (UI-only state). titleRev bumps
    // force TabButton text bindings to re-evaluate after open/save-as/rename.
    property var docFilePaths: ({})
    property var docDiskFingerprints: ({})
    property var _autoSaveConflictWarned: ({})
    property int titleRev: 0
    property url pendingSaveUrl
    property url pendingRenderUrl
    property int pendingSdfBatchCount: 0
    function findOpenDocByUrl(fileUrl) {
        const key = fileIO.canonicalKey(fileUrl)
        if (key === "") return -1
        const ids = DocumentManager.docIds || []
        for (let i = 0; i < ids.length; ++i) {
            const id = ids[i]
            if (docFilePaths[id] && fileIO.canonicalKey(docFilePaths[id]) === key) {
                return id
            }
        }
        return -1
    }
    function hasDuplicateOpenPath(docId, canonKey) {
        if (canonKey === "") return false
        const ids = DocumentManager.docIds || []
        for (let i = 0; i < ids.length; ++i) {
            const otherId = ids[i]
            if (otherId === docId) continue
            if (docFilePaths[otherId] && fileIO.canonicalKey(docFilePaths[otherId]) === canonKey) {
                return true
            }
        }
        return false
    }
    function setDocFile(docId, fileUrl, precomputedFp) {
        docFilePaths[docId] = fileUrl
        docDiskFingerprints[docId] = (precomputedFp !== undefined && precomputedFp !== "")
            ? precomputedFp
            : fileIO.fileFingerprint(fileUrl)
        delete _autoSaveConflictWarned[docId]
        const s = fileUrl.toString()
        docTitles[docId] = decodeURIComponent(s.substring(s.lastIndexOf("/") + 1))
        titleRev++
        addRecentFile(fileUrl)
        recordSessionFilesForRestore()
    }
    function setImportedDocTitle(docId, fileUrl) {
        delete docFilePaths[docId]
        delete docDiskFingerprints[docId]
        delete _autoSaveConflictWarned[docId]
        const s = fileUrl.toString()
        docTitles[docId] = decodeURIComponent(s.substring(s.lastIndexOf("/") + 1))
        titleRev++
        addRecentFile(fileUrl)
        recordSessionFilesForRestore()
    }
    function clearDocSaveAssociation(docId) {
        if (docId < 0) return
        if (docFilePaths[docId]) {
            delete docFilePaths[docId]
            delete docDiskFingerprints[docId]
            delete _autoSaveConflictWarned[docId]
            delete docTitles[docId]   // titleFor() gives it a fresh "Untitled N"
            titleRev++
            recordSessionFilesForRestore()
        }
    }
    function clearAutosaveForDoc(docId) {
        const rid = DocumentManager.recoveryIdFor(docId)
        if (!rid) return
        const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        fileIO.remove(appData + "/recovery/autosave_" + rid + ".qtsketch")
        fileIO.remove(appData + "/recovery/autosave_" + rid + ".ket")
    }

    function addRecentFile(fileUrl) {
        if (fileUrl) uiSettings.recentFiles = RecentFiles.add(uiSettings.recentFiles, fileUrl.toString())
    }
    function removeRecentFile(fileUrl) {
        uiSettings.recentFiles = RecentFiles.remove(uiSettings.recentFiles, fileUrl.toString())
    }
    // Declared on window (root), not a nested Item, and called everywhere as
    // window.executeStructureOp(...) — the Structure menu's MenuItemRow children get
    // reparented into AppMenuBarItem's internal Popup (default property alias), and the
    // Qt Quick Compiler (qmlsc AOT) cannot resolve a bare, unqualified function name
    // declared on an un-id'd ancestor Item across that reparenting boundary (confirmed:
    // every OTHER menu in this same reparenting setup already calls its handlers via an
    // id-qualified path - window.saveActive(...)/window.printToPdf() in the File menu,
    // activeCanvas.xxx() in Edit - and those all work; this was the one unqualified
    // exception, and every Structure-menu item threw "ReferenceError: executeStructureOp
    // is not defined" at runtime as a result).
    function executeStructureOp(op) {
        if (op === "smartsSearch") { smartsSearchPopup.open(); return }
        if (op === "rgroups") { rgroupPanel.open(); return }
        if (!activeSketch) return
        if (op === "check") {
            if (window.isProcessing) return
            window.tagAsync("calc_props")
            activeSketch.requestSerialize("check")
            return
        }
        if (op === "layoutSelected") {
            if (window.isProcessing) return
            activeSketch.sendCommand("layoutSelectedChain", [])
            return
        }
        if (op === "bracketSelection") {
            if (window.isProcessing) return
            activeSketch.sendCommand("addBracketSelection", [])
            return
        }
        if (op === "iupac_name") {
            window.startAnnotationBatch("name")
            return
        }
        if (op === "invert_stereo") {
            if (window.isProcessing || window._annotationBatch !== null) return
            activeSketch.invertStereo()
            return
        }
        if (op === "enumerate_tautomers") {
            if (!window.beginJob()) return
            window.tagAsync("tautomers")
            activeSketch.requestScopedSerialize("enumerate_tautomers")
            return
        }
        if (op === "enumerate_stereoisomers") {
            if (!window.beginJob()) return
            window.tagAsync("stereoisomers")
            activeSketch.requestScopedSerialize("enumerate_stereoisomers")
            return
        }
        // One structure job at a time; structureResponseRoutes sets window.isProcessing = true
        // synchronously when structureReady dispatches to indigoSvc (so an early no-op return
        // never wedges isProcessing).
        if (window.isProcessing || window._annotationBatch !== null) return
        activeSketch.requestSerialize(op)
    }

    function applyStereoGroup(type, groupNum) {
        if (!activeSketch || window.isProcessing || window._annotationBatch !== null) return
        activeSketch.assignStereoGroup(type, groupNum)
    }

    function openNameToStructure() {
        if (window.refuseIfBusy()) return
        taskDialogsGroup.nameToStructureDialog.open()
    }

    function checkReactionBalance() {
        const raw = activeSketch ? activeSketch.analyzeReactionJson() : ""
        let res = null
        try {
            res = raw ? JSON.parse(raw) : null
        } catch (e) {
            res = null
        }
        if (!res || !res.valid) {
            messageDialogsGroup.workerErrorDialog.errorText =
                "Check Balance: " + (res && res.error ? res.error : "Could not analyze reaction.")
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return
        }
        messageDialogsGroup.noticeDialog.title = "Reaction Balance"
        messageDialogsGroup.noticeDialog.text = (res.balanced ? "\u2713 " : "\u26A0 ") + res.summary + "\n\n" + res.detail
        messageDialogsGroup.noticeDialog.open()
    }

    // What to do once a save started from the unsaved-changes prompt lands:
    // "close" closes _afterSaveDocId, "quit" retries the window close.
    property string _afterSave: ""
    property int _afterSaveDocId: -1
    function continueAfterSave() {
        const action = _afterSave
        const docId = _afterSaveDocId
        cancelAfterSave()
        if (action === "close") {
            window.flushPendingCanvasEdits(docId)
            if (!dirtyDocs[docId]) DocumentManager.closeDocument(docId)
        } else if (action === "quit") {
            Qt.callLater(function() { window.close() })
        }
    }
    function cancelAfterSave() {
        _afterSave = ""
        _afterSaveDocId = -1
    }

    // Async Indigo replies carry no document id. Tag each request with the
    // active document and its edit revision; apply the reply only to that
    // document and only if it has not changed since.
    property var _asyncTags: ({})
    property string _loadInputLabel: ""
    function tagAsync(kind) {
        const t = _asyncTags
        if (kind === "layout") t["load_input"] = null
        t[kind] = activeSketch ? { docId: DocumentManager.activeDocId, rev: activeSketch.editRevision() } : null
        _asyncTags = t
    }
    function clearTaggedPendingJob(kind) {
        const t = _asyncTags[kind]
        if (!t) return
        const sketch = DocumentManager.documentFor(t.docId)
        if (sketch) sketch.clearPendingJob(kind)
    }
    // Canvas the reply belongs to, or null if that document closed or changed.
    function asyncTarget(kind, label) {
        const t = _asyncTags[kind]
        if (!t) return activeCanvas
        return tagCanvas(t, label)
    }
    function tagCanvas(t, label) {
        const sketch = DocumentManager.documentFor(t.docId)
        let canvas = null
        if (sketch && sketch.editRevision() === t.rev) {
            for (let i = 0; i < canvasRepeater.count; i++) {
                const c = canvasRepeater.itemAt(i)
                if (c && c.modelData === t.docId) { canvas = c; break }
            }
        }
        if (!canvas && sketch && label) {
            messageDialogsGroup.workerErrorDialog.errorText =
                label + ": result discarded because the document changed while it was running. Run it again."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
        }
        return canvas
    }
    // calc_props, name and substructure-search replies carry the id of the request that produced them, so a
    // slow reply for one tab cannot land in another. Only the latest calc
    // request may update the panels; the check command gets an id too but
    // does not supersede a calculation.
    property int _calcSeq: 0
    property int _calcLatest: 0
    property int _validationConfigRev: 0
    property var _checkConfigRevByReq: ({})
    property int _propsRequest: 0
    property int _checkedDocId: -1
    property int _checkedRev: -1
    property int _checkedConfigRev: -1
    property bool _checkedValid: false
    property int _activeEditRev: -1
    property var _propsScopeByReq: ({})
    property var _calcTags: ({})
    // Latest substructure-search request; replies to older ones are dropped.
    property int _smartsRequest: 0
    property int _lastExplicitCheckReqId: 0
    property int _lastExplicitCheckDocId: -1
    property double _lastExplicitCheckRev: -1
    property var _annotationBatch: null

    TextMetrics {
        id: annotationMetrics
    }

    function measureAnnotationText(text, bondLength, explicitBold) {
        const ds = (activeSketch && activeSketch.drawingStyleMap) ? activeSketch.drawingStyleMap : ({})
        const docFamily = (ds.captionFontFamily && ds.captionFontFamily.length > 0)
            ? ds.captionFontFamily
            : ((activeSketch && activeSketch.docFontFamily && activeSketch.docFontFamily.length > 0)
               ? activeSketch.docFontFamily
               : Theme.fontFamily)
        const docSize = (ds.captionFontSizePt && ds.captionFontSizePt > 0)
            ? ds.captionFontSizePt
            : ((activeSketch && activeSketch.docFontSize && activeSketch.docFontSize > 0)
               ? activeSketch.docFontSize
               : 10)
        const modelToMm = (ds.modelToMmScale > 0) ? ds.modelToMmScale : (5.08 / 1.5)
        const bl = (bondLength && bondLength > 0) ? bondLength : Theme.baseBondLength
        const canonFontPx = Math.max(1, docSize * ((25.4 / 72.0) / modelToMm) * bl)
        annotationMetrics.font.family = docFamily
        annotationMetrics.font.pixelSize = Math.max(1, Math.round(canonFontPx))
        annotationMetrics.font.bold = (explicitBold !== undefined) ? !!explicitBold : !!ds.captionFontBold
        const lines = String(text).split("\n")
        let maxAdv = 0
        for (let i = 0; i < lines.length; i++) {
            annotationMetrics.text = lines[i]
            if (annotationMetrics.advanceWidth > maxAdv) maxAdv = annotationMetrics.advanceWidth
        }
        return { width: maxAdv / bl, lineHeight: (1.25 * canonFontPx) / bl }
    }

    function startAnnotationBatch(kind) {
        if (window._annotationBatch !== null || window.isProcessing) return
        if (!activeSketch || !activeCanvas) return
        const isName = (kind === "name")
        const structs = activeSketch.scopeStructureMolfiles(isName)
        if (!structs || structs.length === 0) return

        const propKeys = isName ? [] : propPanel.tickedPropKeys.slice()
        if (!isName && propKeys.length === 0) return

        const reqIds = []
        const pending = {}
        const items = []
        for (let i = 0; i < structs.length; i++) {
            const id = ++window._calcSeq
            reqIds.push(id)
            pending[id] = i
            items.push({ atomIds: structs[i].atomIds, bold: !!structs[i].bold, text: "", error: "" })
        }

        // Pre-populate batch and busy state BEFORE invoking Indigo so synchronous emits
        // (empty or reaction molfiles) resolve cleanly without racing or wedging busy flags.
        window._annotationBatch = {
            kind: kind,
            tag: { docId: DocumentManager.activeDocId, rev: activeSketch.editRevision() },
            pending: pending,
            items: items,
            remaining: structs.length,
            propKeys: propKeys
        }
        propPanel.iupacError = ""
        if (isName) {
            propPanel.iupacLoading = true
            syncFloatingPanel({ iupacLoading: true, iupacError: "" })
        } else {
            propPanel.copyBusy = true
            syncFloatingPanel({ copyBusy: true, iupacError: "" })
        }

        for (let i = 0; i < structs.length; i++) {
            if (isName) {
                indigoSvc.generateIupacName(structs[i].molfile, reqIds[i])
            } else {
                indigoSvc.calcProperties(structs[i].molfile, reqIds[i])
            }
        }
    }

    function finishAnnotationItem(requestId, text, error) {
        const batch = window._annotationBatch
        if (!batch || !Object.prototype.hasOwnProperty.call(batch.pending, requestId)) return
        const idx = batch.pending[requestId]
        delete batch.pending[requestId]
        if (batch.items[idx]) {
            batch.items[idx].text = text || ""
            batch.items[idx].error = error || ""
        }
        batch.remaining--
        if (batch.remaining > 0) return

        window._annotationBatch = null
        window._retryPendingAutoSaveIfIdle()
        propPanel.iupacLoading = false
        propPanel.copyBusy = false
        syncFloatingPanel({ iupacLoading: false, copyBusy: false })

        const label = (batch.kind === "name") ? "IUPAC name" : "Copy to canvas"
        const canvas = window.tagCanvas(batch.tag, label)
        if (!canvas) return
        if (canvas !== activeCanvas) {
            messageDialogsGroup.workerErrorDialog.errorText =
                label + ": result discarded because another tab is now active. Run it again."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return
        }

        const bl = activeCanvas.bondLength
        const placed = []
        const errors = []
        for (let i = 0; i < batch.items.length; i++) {
            const it = batch.items[i]
            if (it.error) errors.push(it.error)
            if (it.text && it.text.trim() !== "") {
                const m = window.measureAnnotationText(it.text, bl, it.bold)
                placed.push({
                    atomIds: it.atomIds,
                    text: it.text,
                    width: m.width,
                    lineHeight: m.lineHeight
                })
            }
        }

        if (placed.length > 0 && activeSketch) {
            activeSketch.placeStructureAnnotations(batch.kind, placed)
        }
        if (batch.kind === "name" && errors.length > 0) {
            const msg = errors.join("; ")
            propPanel.iupacError = msg
            syncFloatingPanel({ iupacError: msg })
            messageDialogsGroup.workerErrorDialog.errorText = "IUPAC name: " + msg
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
        } else if (batch.kind === "properties" && errors.length > 0) {
            messageDialogsGroup.workerErrorDialog.errorText = "Copy to canvas: " + errors.join("; ")
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
        }
    }
    function newCalcRequest(supersede) {
        const id = ++_calcSeq
        const t = _calcTags
        t[id] = activeSketch ? { docId: DocumentManager.activeDocId, rev: activeSketch.editRevision() } : null
        if (supersede) _calcLatest = id
        const cutoff = id - 16
        for (const k in t) {
            const num = Number(k)
            if (num <= cutoff &&
                num !== window._explicitCheckReqId &&
                num !== window._calcLatest &&
                num !== window._propsRequest &&
                num !== window._smartsRequest) {
                delete t[k]
            }
        }
        _calcTags = t
        return id
    }
    function _recordCheckConfigRev(id, isExplicit) {
        window._checkConfigRevByReq = TextFormatting.recordCheckRequest(
            window._checkConfigRevByReq,
            id,
            window._validationConfigRev,
            !!isExplicit,
            window._explicitCheckReqId,
            window._calcLatest)
    }
    // Canvas for a calc reply, or null when the reply is stale or its document changed.
    function calcTarget(id, isCalc) {
        if (isCalc && id !== _calcLatest) return null
        const t = _calcTags[id]
        return t ? tagCanvas(t, "") : null
    }
    // Start a background job unless one is already running. Tags are kept per
    // kind, so a second job could re-tag the first one's reply to another tab.
    function refuseIfBusy() {
        if (!window.isProcessing && window._annotationBatch === null) return false
        messageDialogsGroup.workerErrorDialog.errorText = window._annotationBatch !== null
            ? "An annotation batch is still running. Try again when it finishes."
            : "Another structure job is still running. Try again when it finishes."
        messageDialogsGroup.workerErrorDialog.severe = false
        messageDialogsGroup.workerErrorDialog.open()
        return true
    }
    function beginJob() {
        if (refuseIfBusy()) return false
        window.isProcessing = true
        return true
    }
    // Load a job's result into the tab that asked for it; report an empty or unreadable result.
    function applyJobResult(kind, label, molfile) {
        let problem = ""
        let applied = false
        if (!molfile) {
            window.clearTaggedPendingJob(kind)
            problem = label + ": no result. The structure may be empty or not supported by this operation."
        } else {
            const target = asyncTarget(kind, label)
            if (!target) {
                window.clearTaggedPendingJob(kind)
                return false
            }
            if (target.sketch) {
                const scopeOutcome = target.sketch.applyPendingJobResult(kind, molfile)
                if (scopeOutcome === "applied") {
                    target.refresh()
                    return true
                }
                if (scopeOutcome === "canceled") {
                    messageDialogsGroup.workerErrorDialog.errorText =
                        label + ": result discarded because the document changed while it was running. Run it again."
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                    return false
                }
                if (scopeOutcome !== "whole_doc_fallback" && scopeOutcome !== "unmanaged") {
                    problem = label + ": the result could not be applied to the selection."
                }
            }
            if (!problem) {
                const centerOnPage = (kind === "load_input")
                const preserveExt = (kind === "layout" || kind === "clean2d" || kind === "aromatize" ||
                                     kind === "dearomatize" || kind === "unfoldH" || kind === "foldH" ||
                                     kind === "normalize" || kind === "standardize" || kind === "ionize" ||
                                     kind === "canonical_tautomer" || kind === "mapping")
                if (target && !target.loadMolfile(molfile, centerOnPage, preserveExt)) {
                    problem = label + ": the result could not be loaded into the document."
                } else if (target) {
                    applied = true
                    if (kind === "load_input" || kind === "biopolymer") {
                        const tTag = _asyncTags[kind]
                        if (tTag && tTag.docId !== undefined) clearDocSaveAssociation(tTag.docId)
                    }
                    if (!preserveExt && target === activeCanvas) {
                        window.centerViewOnPage()
                    }
                }
            }
        }
        if (problem) {
            messageDialogsGroup.workerErrorDialog.errorText = problem
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
        }
        return applied
    }
    // Batch file replies are loaded into the active tab, so drop them if the
    // tab that asked is no longer active or has changed.
    function batchTargetIsActive() {
        const canvas = asyncTarget("batch", "Open batch file")
        if (canvas && canvas !== activeCanvas) {
            messageDialogsGroup.workerErrorDialog.errorText =
                "Open batch file: result discarded because another tab is now active. Open the file again."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return false
        }
        return !!canvas
    }

    // A batch file that loaded in part (record limit, or a read error part-way) still opens,
    // and a batch tool may use only some of its records; this says what was left out.
    function showNote(what, note) {
        if (!note) return
        messageDialogsGroup.noticeDialog.title = "Note"
        messageDialogsGroup.noticeDialog.text = what + ": " + note
        messageDialogsGroup.noticeDialog.open()
    }

    // Mark clean only after the write succeeds.
    function finishPlainSave(data) {
        if (!data) {
            cancelAfterSave()
            const isRxn = window.pendingSaveUrl.toString().toLowerCase().endsWith(".rxn")
            messageDialogsGroup.workerErrorDialog.errorText =
                "Save failed: the document could not be converted to this file type. " +
                (isRxn ? "A reaction file needs a reaction arrow. " : "") +
                "Choose another type with Save As; a QtSketch project (.qtsketch) keeps everything. Nothing was written."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return
        }
        const ok = fileIO.write(window.pendingSaveUrl, data)
        if (!ok) {
            cancelAfterSave()
            messageDialogsGroup.workerErrorDialog.errorText =
                "Save failed: could not write " + window.pendingSaveUrl + ". The document is still unsaved; any existing file at that path was left as it was."
            messageDialogsGroup.workerErrorDialog.severe = true
            messageDialogsGroup.workerErrorDialog.open()
            return
        }
        setDocFile(DocumentManager.activeDocId, window.pendingSaveUrl)
        if (activeCanvas) activeCanvas.setClean()
        const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        const rid = DocumentManager.recoveryIdFor(DocumentManager.activeDocId)
        fileIO.remove(appData + "/recovery/autosave_" + rid + ".qtsketch")
        fileIO.remove(appData + "/recovery/autosave_" + rid + ".ket")
        continueAfterSave()
    }

    function flushPendingCanvasEdits(targetDocId) {
        for (var i = 0; i < canvasRepeater.count; i++) {
            var c = canvasRepeater.itemAt(i)
            if (!c) continue
            if (targetDocId !== undefined && targetDocId >= 0 && c.modelData !== targetDocId) continue
            c.commitInlineTextEdit()
            c._commitNudge()
        }
    }

    function addDocumentFlushed() {
        window.flushPendingCanvasEdits(-1)
        return DocumentManager.addDocument()
    }

    function saveActive(forceDialog) {
        if (activeCanvas) {
            activeCanvas.commitInlineTextEdit()
            activeCanvas._commitNudge()
        }
        if (!activeSketch) { cancelAfterSave(); return }
        const path = docFilePaths[DocumentManager.activeDocId]
        if (!forceDialog && path) {
            const fileStr = path.toString().toLowerCase()
            let fmt = "mol"
            if (fileStr.endsWith(".sdf")) fmt = "sdf"
            else if (fileStr.endsWith(".rxn")) fmt = "rxn"
            else if (fileStr.endsWith(".ket")) fmt = "ket"
            else if (fileStr.endsWith(".qtsketch")) fmt = "qtsketch"
            addRecentFile(path)
            if (fmt === "qtsketch") {
                // Use new project save method for .qtsketch files. On failure, do NOT
                // fall back to writing a bare MOL file at the .qtsketch path (that
                // silently downgrades/corrupts the project) and do NOT mark clean or
                // delete the recovery file -- the document is still unsaved.
                const saveRes = DocumentManager.saveDocumentProject(DocumentManager.activeDocId, path, "")
                if (saveRes && saveRes.ok) {
                    pendingSaveUrl = path
                    docDiskFingerprints[DocumentManager.activeDocId] = saveRes.fingerprint || fileIO.fileFingerprint(path)
                    delete _autoSaveConflictWarned[DocumentManager.activeDocId]
                    if (activeCanvas) activeCanvas.setClean()
                    const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
                    const rid = DocumentManager.recoveryIdFor(DocumentManager.activeDocId)
                    fileIO.remove(appData + "/recovery/autosave_" + rid + ".qtsketch")
                    fileIO.remove(appData + "/recovery/autosave_" + rid + ".ket")
                    continueAfterSave()
                } else {
                    cancelAfterSave()
                    const detail = (saveRes && saveRes.error) ? (" " + saveRes.error) : ""
                    messageDialogsGroup.workerErrorDialog.errorText =
                        "Save failed: could not write the project file to " + path + "." + detail + " The document was not modified on disk; your previous save (if any) is intact."
                    messageDialogsGroup.workerErrorDialog.severe = !(saveRes && saveRes.error)
                    messageDialogsGroup.workerErrorDialog.open()
                }
            } else {
                requestPlainSave(path, fmt)
            }
        } else {
            fileDialogsGroup.saveDialog.open()
        }
    }

    // MOL, SDF and RXN files hold only the chemistry. Lists what a save in one of
    // them would leave out, for example "2 text labels, 1 image"; "" when nothing.
    function lossySaveSummary(fmt) {
        if (fmt !== "mol" && fmt !== "sdf" && fmt !== "rxn") return ""
        // The property panel fills its copy of the SDF fields about 0.6 s after a tab
        // switch or a record load. Ask the document now, so a quick save still warns.
        if (activeSketch) activeSketch.sendCommand("getSdfProps", [])
        const p = activeSketch ? activeSketch.primitives : null
        const parts = []
        function add(n, one, many) { if (n > 0) parts.push(n + " " + (n === 1 ? one : many)) }
        if (p) {
            add(p.texts ? p.texts.length : 0, "text label", "text labels")
            add(p.images ? p.images.length : 0, "image", "images")
            add(p.brackets ? p.brackets.length : 0, "bracket", "brackets")
            // A MOL or SDF file has no arrows or plus signs. An RXN file holds one
            // reaction, so it keeps one arrow and no multitail arrow.
            const arrows = p.rxnArrows ? p.rxnArrows.length : 0
            if (fmt === "rxn") {
                add(arrows - 1, "extra reaction arrow", "extra reaction arrows")
            } else {
                add(arrows, "reaction arrow", "reaction arrows")
                add(p.rxnPluses ? p.rxnPluses.length : 0, "plus sign", "plus signs")
            }
            add(p.multitailArrows ? p.multitailArrows.length : 0, "multitail arrow", "multitail arrows")
        }
        // An SDF file holds the data fields.
        if (fmt !== "sdf") {
            add(propPanel && propPanel.sdfProps ? Object.keys(propPanel.sdfProps).length : 0,
                "SDF data field", "SDF data fields")
        }
        return parts.join(", ")
    }
    // used by dialogs/FileDialogs.qml and dialogs/MessageDialogs.qml
    property url _lossySaveUrl
    property string _lossySaveFmt: ""
    // docId -> "fmt:what is lost" the user already agreed to save without.
    property var _lossySaveAccepted: ({})
    // Writes a MOL, SDF, RXN or KET file. Asks first when the format would drop content.
    function requestPlainSave(fileUrl, fmt) {
        if (!activeSketch) { cancelAfterSave(); return }
        const lost = lossySaveSummary(fmt)
        // Ask once per document for the same loss, not on every Ctrl+S.
        if (lost === "" || _lossySaveAccepted[DocumentManager.activeDocId] === fmt + ":" + lost) {
            writePlainSave(fileUrl, fmt)
            return
        }
        _lossySaveUrl = fileUrl
        _lossySaveFmt = fmt
        messageDialogsGroup.lossySaveDialog.lostText = lost
        messageDialogsGroup.lossySaveDialog.formatName = fmt.toUpperCase()
        messageDialogsGroup.lossySaveDialog.open()
    }
    function writePlainSave(fileUrl, fmt) {
        if (!activeSketch) { cancelAfterSave(); return }
        // finishPlainSave records the file name once the write succeeds.
        pendingSaveUrl = fileUrl
        activeSketch.requestStructure(fmt, "save")
    }

    // Dialog ids below are declared deep in this file's own scope, which is
    // NOT automatically visible outside it (QML id-scoping is document-local —
    // it does not turn an id into a property of the containing root object).
    // AppMenus.qml holds a `win` reference to this window and reaches these
    // dialogs via e.g. `win.openDialog.open()`, so each one needed here MUST
    // be re-exposed as an alias, or that reference silently fails at runtime
    // (same failure class as the earlier executeStructureOp scoping bug).
    property alias openDialog: fileDialogsGroup.openDialog
    property alias gridSaveDialog: fileDialogsGroup.gridSaveDialog
    property alias biopolymerDialog: biopolymerDialog
    property alias smilesDialog: taskDialogsGroup.smilesDialog
    property alias similarityDialog: taskDialogsGroup.similarityDialog
    property alias ionizeDialog: taskDialogsGroup.ionizeDialog
    property alias inchiLoadDialog: taskDialogsGroup.inchiLoadDialog
    property alias nameToStructureDialog: taskDialogsGroup.nameToStructureDialog
    property alias rgroupPerMoleculeResultsDialog: taskDialogsGroup.rgroupPerMoleculeResultsDialog
    // Same reasoning: dialogs/FileDialogs.qml's batch export handlers reach
    // these two backend services via win.indigoSvc/win.imagoSvc — both need
    // the same alias treatment as the dialog ids above.
    property alias indigoSvc: indigoSvc
    // used by dialogs/MessageDialogs.qml
    property alias fileIO: fileIO
    property alias imagoSvc: imagoSvc
    property alias uiSettings: uiSettings

    property var docTitles: ({})
    readonly property var _untitledSeq: [1]

    function titleFor(docId) {
        if (docTitles[docId] === undefined) {
            const n = _untitledSeq[0]
            _untitledSeq[0] = n + 1
            docTitles[docId] = "Untitled " + n
        }
        return docTitles[docId]
    }

    property var _recoveredFiles: []
    // docId -> old recovery file path awaiting deletion once its replacement
    // autosave copy actually lands (see onStructureReady's "autosave" branch).
    property var _pendingRecoveryCleanup: ({})

    function restoreRecoveryFiles() {
        const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        // Sort files so .qtsketch files are restored first (newer format)
        const sortedFiles = window._recoveredFiles.sort((a, b) => {
            const aIsKet = a.endsWith(".ket")
            const bIsKet = b.endsWith(".ket")
            if (aIsKet && !bIsKet) return 1  // ket files last
            if (!aIsKet && bIsKet) return -1 // qtsketch files first
            return 0
        })
        // Each recovery file must land in its own new document -- loadFromFile
        // operates on the currently-active document. Reuse only an empty starting
        // tab so session-restored documents are never replaced.
        window.flushPendingCanvasEdits(-1)
        let restored = 0
        for (let i = 0; i < sortedFiles.length; i++) {
            const reuseActive = (restored === 0 && window.isReusableBlankTab(DocumentManager.activeDocId))
            const addedId = reuseActive ? -1 : window.addDocumentFlushed()
            let path = appData + "/recovery/" + sortedFiles[i]
            const url = AppPreferencesService.localPathToUrl(path)
            const ok = window.loadFromFile(url, true)
            // Keep an unreadable or unloadable recovery file for the next launch.
            if (!ok) {
                console.warn("Recovery: could not restore", path, "- file kept")
                if (addedId >= 0) {
                    window.flushPendingCanvasEdits(addedId)
                    if (window.isReusableBlankTab(addedId)) DocumentManager.closeDocument(addedId)
                }
                continue
            }
            restored++
            // Recovered work is unsaved: drop the recovery path and keep the doc dirty.
            delete docFilePaths[DocumentManager.activeDocId]
            delete docDiskFingerprints[DocumentManager.activeDocId]
            delete _autoSaveConflictWarned[DocumentManager.activeDocId]
            delete docTitles[DocumentManager.activeDocId]
            titleRev++
            removeRecentFile(url)
            if (activeSketch) {
                activeSketch.setDirty(true)
                // Retire the old recovery file once its replacement copy
                // actually lands (onStructureReady's "autosave" branch below)
                // -- requestProjectSerialization is async, so checking
                // fileIO.exists() for the new copy on the very next line would
                // run before the write ever happens and never retry.
                window._pendingRecoveryCleanup[DocumentManager.activeDocId] = path
                activeSketch.requestProjectSerialization("autosave")
            }
        }
    }

    function discardRecoveryFiles() {
        const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        for (let i = 0; i < window._recoveredFiles.length; i++) {
            fileIO.remove(appData + "/recovery/" + window._recoveredFiles[i])
        }
        window._recoveredFiles = []
    }

    // Set by dialogs that surface AppPreferencesService.lastError themselves (export/import) to avoid a duplicate popup.
    property bool suppressPrefsErrorPopup: false

    // Failed preference saves from ordinary setters would otherwise be silent (UI shows the change, disk does not).
    function _reportPrefsError() {
        const msg = AppPreferencesService.lastError
        if (window.suppressPrefsErrorPopup || !msg || msg.length === 0) return
        if (messageDialogsGroup && messageDialogsGroup.workerErrorDialog) {
            messageDialogsGroup.workerErrorDialog.errorText = msg
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
        }
    }

    property var _userTemplates: []

    function loadUserTemplates() {
        // Always AppData: switching the custom library folder must not hide or orphan saved user templates.
        const baseDir = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        const path = baseDir + "/user_templates.json"
        if (fileIO.exists(path)) {
            const data = fileIO.read(path)
            try {
                window._userTemplates = JSON.parse(data)
            } catch (e) {
                window._userTemplates = []
            }
        } else {
            window._userTemplates = []
        }
    }
    
    function saveUserTemplates() {
        // Always AppData: switching the custom library folder must not hide or orphan saved user templates.
        const baseDir = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        fileIO.mkpath(baseDir)
        fileIO.write(baseDir + "/user_templates.json", JSON.stringify(window._userTemplates))
    }

    function recordSessionFilesForRestore() {
        if (window._restoringSession) return
        const recoveryDir = StandardPaths.writableLocation(StandardPaths.AppDataLocation) + "/recovery"
        const recoveryKey = fileIO.canonicalKey(AppPreferencesService.localPathToUrl(recoveryDir))
        const recoveryPrefix = recoveryKey ? (recoveryKey.endsWith("/") ? recoveryKey : (recoveryKey + "/")) : ""
        const paths = []
        const ids = DocumentManager.docIds || []
        for (let i = 0; i < ids.length; ++i) {
            const u = docFilePaths[ids[i]]
            if (!u) continue
            const s = AppPreferencesService.urlToLocalPath(u)
            const fileKey = fileIO.canonicalKey(u)
            if (s && !(recoveryPrefix && fileKey.startsWith(recoveryPrefix)) && paths.indexOf(s) < 0) {
                paths.push(s)
            }
        }
        AppPreferencesService.lastSessionFiles = paths
    }

    function isReusableBlankTab(docId) {
        const sk = DocumentManager.documentFor(docId)
        return !!(sk && !docFilePaths[docId] && !dirtyDocs[docId] && !canvasHasAnyContent(sk))
    }

    function canvasForDocId(docId) {
        for (let k = 0; k < canvasRepeater.count; ++k) {
            const c = canvasRepeater.itemAt(k)
            if (c && c.modelData === docId) return c
        }
        return null
    }

    function _retryPendingAutoSaveIfIdle() {
        if (!AppPreferencesService.autoSaveSavedFilesInPlace) return
        if (window.isProcessing || window._annotationBatch !== null) return
        if (window._pendingInPlaceAutoSave) {
            inPlaceAutoSaveTimer.restart()
        }
    }

    function _startSessionRestore(paths) {
        window._sessionRestoreQueue = paths ? paths.slice() : []
        window._sessionRestoreOpenedAny = false
        window._sessionRestoreAddedTabId = -1
        window._sessionRestoreWaitingBatch = false
        window._restoringSession = true
        window._stepSessionRestore()
    }

    function _finishSessionRestore() {
        window._sessionRestoreQueue = []
        window._sessionRestoreAddedTabId = -1
        window._sessionRestoreWaitingBatch = false
        window._restoringSession = false
        if (window._recoveredFiles && window._recoveredFiles.length > 0) {
            recoveryPromptTimer.start()
        }
    }

    function _onSessionRestoreItemDone(succeeded) {
        window._sessionRestoreWaitingBatch = false
        if (succeeded) {
            window._sessionRestoreOpenedAny = true
        } else if (window._sessionRestoreAddedTabId >= 0) {
            const tabId = window._sessionRestoreAddedTabId
            window.flushPendingCanvasEdits(tabId)
            if (window.isReusableBlankTab(tabId)) {
                DocumentManager.closeDocument(tabId)
            }
        }
        window._sessionRestoreAddedTabId = -1
        Qt.callLater(window._stepSessionRestore)
    }

    function _stepSessionRestore() {
        while (window._sessionRestoreQueue.length > 0) {
            const p = window._sessionRestoreQueue.shift()
            if (!p || !fileIO.exists(p)) continue
            const url = AppPreferencesService.localPathToUrl(p)
            if (!url || url.toString().length === 0) continue
            window.flushPendingCanvasEdits(-1)
            const existingId = window.findOpenDocByUrl(url)
            if (existingId >= 0) {
                DocumentManager.activeDocId = existingId
                window._sessionRestoreOpenedAny = true
                continue
            }
            const needNewTab = window._sessionRestoreOpenedAny || !window.isReusableBlankTab(DocumentManager.activeDocId)
            window._sessionRestoreAddedTabId = needNewTab ? window.addDocumentFlushed() : -1
            const ok = window.loadFromFile(url, true)
            if (!ok) {
                window._onSessionRestoreItemDone(false)
                return
            }
            if (window.isProcessing) {
                window._sessionRestoreWaitingBatch = true
                return
            }
            window._onSessionRestoreItemDone(true)
            return
        }
        window._finishSessionRestore()
    }

    function autoSaveSavedFilesInPlaceNow() {
        if (!AppPreferencesService.autoSaveSavedFilesInPlace) {
            window._pendingInPlaceAutoSave = false
            window._inPlaceAutoSaveFailures = 0
            return
        }
        if (window.isProcessing || window._annotationBatch !== null) {
            window._pendingInPlaceAutoSave = true
            inPlaceAutoSaveTimer.restart()
            return
        }
        let deferred = false
        let writeFailed = false
        const ids = DocumentManager.docIds || []
        for (let i = 0; i < ids.length; ++i) {
            const docId = ids[i]
            if (!window.dirtyDocs[docId]) continue
            const savedUrl = docFilePaths[docId]
            if (!savedUrl) continue
            if (!savedUrl.toString().toLowerCase().endsWith(".qtsketch")) continue
            const sketch = DocumentManager.documentFor(docId)
            if (!sketch) continue
            const c = window.canvasForDocId(docId)
            // Never interrupt active inline text editing or canvas gestures.
            const ma = c ? c.mouseArea : null
            const gestureActive = !!(c && (c.isEditingText || (c.visible && c.isEditingFormula) || c.textGestureActive || c._nudgePending ||
                (ma && (ma.isDragging || ma.rotatingSelection || ma.resizingSelection ||
                        ma.movingImage || ma.isAppControllerDragging || ma.movingSelection))))
            if (gestureActive) {
                deferred = true
                continue
            }
            const canonKey = fileIO.canonicalKey(savedUrl)
            const duplicateOpen = window.hasDuplicateOpenPath(docId, canonKey)
            if (duplicateOpen) {
                const warnKey = "dup:" + canonKey
                if (window._autoSaveConflictWarned[docId] !== warnKey) {
                    window._autoSaveConflictWarned[docId] = warnKey
                    window.showNote(
                        "Auto-save paused",
                        "Multiple open tabs reference " + savedUrl + ". Save explicitly with File \u2192 Save As to avoid overwriting another tab.")
                }
                continue
            }
            const recoverySuffix = AppPreferencesService.crashRecoveryIntervalSec > 0
                ? "crash recovery remains active."
                : "both automatic save mechanisms are currently inactive (crash-recovery autosave is Off)."
            const expectedFp = docDiskFingerprints[docId] || ""
            if (expectedFp === "") {
                const warnKey = "ext:unverified"
                if (window._autoSaveConflictWarned[docId] !== warnKey) {
                    window._autoSaveConflictWarned[docId] = warnKey
                    window.showNote(
                        "Auto-save paused",
                        "Disk fingerprint for " + savedUrl + " could not be verified when opened. In-place auto-save paused; " + recoverySuffix)
                }
                continue
            }
            const saveRes = DocumentManager.saveDocumentProject(docId, savedUrl, expectedFp)
            if (saveRes && saveRes.ok) {
                window.docDiskFingerprints[docId] = saveRes.fingerprint || fileIO.fileFingerprint(savedUrl)
                delete window._autoSaveConflictWarned[docId]
                if (c) c.setClean()
                clearAutosaveForDoc(docId)
                window._inPlaceAutoSaveFailures = 0
            } else if (saveRes && saveRes.conflict) {
                const warnKey = "ext:" + (saveRes.fingerprint || "")
                if (window._autoSaveConflictWarned[docId] !== warnKey) {
                    window._autoSaveConflictWarned[docId] = warnKey
                    window.showNote(
                        "Auto-save paused",
                        "The file " + savedUrl + " changed on disk since this tab opened. In-place auto-save paused to protect external changes; " + recoverySuffix)
                }
                continue
            } else {
                writeFailed = true
            }
        }
        if (writeFailed) window._inPlaceAutoSaveFailures++
        window._pendingInPlaceAutoSave = deferred || writeFailed
        if (deferred || (writeFailed && window._inPlaceAutoSaveFailures <= 3)) {
            inPlaceAutoSaveTimer.restart()
        } else if (writeFailed) {
            window.showNote(
                "Auto-save failed",
                "Repeated in-place auto-save failures occurred. Your recent edits are unsaved — please use File > Save As to save a copy.")
        }
    }

    function openAppOptions(categoryIdx) {
        appOptionsDialog.openCategory(categoryIdx !== undefined ? categoryIdx : 0)
    }

    // Mirrors externally-pushed PropertyPanel values onto the floating
    // instance too. Canvas-derived display values (most of PropertyPanel's
    // own computed bindings) don't need this -- both instances already
    // share the same `canvas: activeCanvas` binding and update themselves.
    // This is only for values a signal handler pushes directly onto
    // `propPanel.X`, which the floating instance would otherwise never see.
    function setRibbonMode(mode) {
        uiSettings.ribbonMode = mode
        uiSettings.ribbonCollapsed = (mode === "simplified")
        if (AppPreferencesService.defaultRibbonMode !== mode) {
            AppPreferencesService.defaultRibbonMode = mode
        }
    }

    function syncFloatingPanel(props) {
        if (!floatingPropPanel) return
        for (const key in props) floatingPropPanel[key] = props[key]
    }

    Settings {
        id: uiSettings
        category: "ui"
        property bool compactDensity: true
        property bool compactDensityV2: false
        property bool ribbonCollapsed: false
        property string ribbonMode: ""          // "classic" | "simplified" | "minimized"
        property bool cpkColorsEnabled: true
        property bool cpkColorsMigratedV2: false
        property string recentFiles: "[]"       // JSON array, see js/RecentFiles.js
        property string recentFilesJoined: ""   // read once by Component.onCompleted, then empty
        property bool fgFullStructure: true
        property string panelState: "docked"
        property real floatingPanelX: -1
        property real floatingPanelY: -1
        property string pageSize: "A4"          // for new documents; each document keeps its own size
        property string copyToCanvasProps: "[\"formula\",\"mw\"]"
        property bool allowPubChemNameLookup: false
    }
    Component.onCompleted: {
        if (AppPreferencesService.lastError && AppPreferencesService.lastError.length > 0) {
            Qt.callLater(window._reportPrefsError) // surface a load-time preferences error (unreadable/corrupt file)
        }
        if (uiSettings.recentFilesJoined !== "") {
            uiSettings.recentFiles = RecentFiles.fromJoined(uiSettings.recentFilesJoined)
            uiSettings.recentFilesJoined = ""
        }
        if (AppPreferencesService.defaultRibbonMode && AppPreferencesService.defaultRibbonMode !== "") {
            uiSettings.ribbonMode = AppPreferencesService.defaultRibbonMode
        } else if (uiSettings.ribbonMode === "") {
            uiSettings.ribbonMode = uiSettings.ribbonCollapsed ? "simplified" : "classic"
        }
        Theme.isDark = AppPreferencesService.effectiveDarkMode
        Theme.keepCanvasPaperWhiteInDarkMode = AppPreferencesService.keepCanvasPaperWhiteInDarkMode
        Theme.compactDensity = AppPreferencesService.compactDensity
        Theme.reducedMotion = AppPreferencesService.reducedMotion
        window.rulersVisible = AppPreferencesService.defaultShowRulers
        uiSettings.compactDensityV2 = AppPreferencesService.compactDensity
        if (!AppPreferencesService.defaultShowInspector && uiSettings.panelState !== "collapsed") {
            uiSettings.panelState = "collapsed"
        }
        if (AppPreferencesService.defaultStylePreset && SettingsService.hasPreset(AppPreferencesService.defaultStylePreset)
                && SettingsService.defaultNewDocumentPreset !== AppPreferencesService.defaultStylePreset) {
            SettingsService.defaultNewDocumentPreset = AppPreferencesService.defaultStylePreset
        }
        if (!uiSettings.cpkColorsMigratedV2) {
            uiSettings.cpkColorsMigratedV2 = true
            if (!uiSettings.cpkColorsEnabled && SettingsService.defaultNewDocumentPreset === "ACD/ChemSketch") {
                SettingsService.defaultNewDocumentPreset = "ACS Document 1996"
                AppPreferencesService.newDocColorModeOverride = "monochrome"
                const initId = DocumentManager.activeDocId
                if (activeSketch && !docFilePaths[initId] && !dirtyDocs[initId] && !canvasHasAnyContent(activeSketch)) {
                    activeSketch.syncDrawingStyleDirect({ colorMode: "monochrome", monochrome: true })
                }
            }
        }
        Theme.cpkColorsEnabled = activeSketch ? !activeSketch.docMonochrome : uiSettings.cpkColorsEnabled
        AppController.fgFullStructure = AppPreferencesService.defaultFgExpanded
        DocumentManager.applyUndoLimits(AppPreferencesService.undoMaxSteps, AppPreferencesService.undoMaxMemoryMiB)
        
        loadUserTemplates()
        const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        fileIO.mkpath(appData + "/recovery")
        // Look for both new .qtsketch format and legacy .ket format
        var recoveredQtsketch = fileIO.listFiles(appData + "/recovery", "autosave_*.qtsketch")
        var recoveredKet = fileIO.listFiles(appData + "/recovery", "autosave_*.ket")
        var recovered = recoveredQtsketch.concat(recoveredKet)
        if (recovered && recovered.length > 0) {
            window._recoveredFiles = recovered
        }
        if (AppPreferencesService.startupBehavior === "restore" && AppPreferencesService.lastSessionFiles.length > 0) {
            const toRestore = AppPreferencesService.lastSessionFiles.slice()
            Qt.callLater(function() { window._startSessionRestore(toRestore) })
        } else if (window._recoveredFiles.length > 0) {
            // Deferred, not opened inline: MessageDialog is a real top-level
            // platform window that centers itself on its parent's geometry. At
            // Component.onCompleted the window has not been shown or sized yet,
            // so it centered on (0,0) and opened at (-208,-137)-(210,110) --
            // title bar and Yes button off-screen, only "No" reachable, while
            // still holding modal keyboard focus (verified via the live window
            // rect). Waiting for the window to actually be sized fixes it.
            recoveryPromptTimer.start()
        }
    }

    Timer {
        id: recoveryPromptTimer
        interval: 250
        repeat: false
        onTriggered: messageDialogsGroup.recoveryDialog.open()
    }

    function selectTool(toolId) {
        if (!activeCanvas) return
        if (toolId === "ATOM_ANY") {
            periodicTablePopup.open()
        } else {
            if (activeCanvas.currentTool === toolId) {
                activeCanvas.currentTool = "SELECT"
            } else {
                activeCanvas.currentTool = toolId
            }
            activeCanvas.forceActiveFocus()
        }
    }

    // Scrolls the workspace so the page's center is centered in the visible
    // viewport. ChemCanvas.fitToMolecule() centers a molecule within the whole
    // A4 page (794x1123 at 100%), but the page is taller than the viewport, so
    // at the default scroll position a perfectly page-centered structure still
    // renders near the bottom edge -- which is what "SMILES import drops the
    // structure off the page" actually was. Deferred by a frame because the
    // content geometry is not final in the same tick a load completes.
    function centerViewOnPage() {
        Qt.callLater(function() {
            const flick = scrollView.contentItem
            if (!flick) return
            // Scroll extent comes from workspaceContent, not flick.contentHeight:
            // ScrollView sizes itself from its content item's implicit geometry and
            // leaves the Flickable's own contentWidth/contentHeight at -1, which
            // silently clamped every target scroll position to 0.
            const maxY = Math.max(0, workspaceContent.height - flick.height)
            const maxX = Math.max(0, workspaceContent.width  - flick.width)
            const targetY = docRect.y + (docRect.height * window.zoomLevel) / 2 - flick.height / 2
            const targetX = docRect.x + (docRect.width  * window.zoomLevel) / 2 - flick.width  / 2
            flick.contentY = Math.max(0, Math.min(targetY, maxY))
            flick.contentX = Math.max(0, Math.min(targetX, maxX))
        })
    }

    Connections {
        target: AppController
        function onFgFullStructureChanged() {
            uiSettings.fgFullStructure = AppController.fgFullStructure
            AppPreferencesService.defaultFgExpanded = AppController.fgFullStructure
        }
    }

    Connections {
        target: SettingsService
        function onDefaultPresetChanged() {
            if (SettingsService.defaultNewDocumentPreset
                    && AppPreferencesService.defaultStylePreset !== SettingsService.defaultNewDocumentPreset) {
                AppPreferencesService.defaultStylePreset = SettingsService.defaultNewDocumentPreset
            }
        }
    }

    Connections {
        target: AppPreferencesService
        function onEffectiveDarkModeChanged() { Theme.isDark = AppPreferencesService.effectiveDarkMode }
        function onLastErrorChanged() { window._reportPrefsError() }
        function onKeepCanvasPaperWhiteInDarkModeChanged() { Theme.keepCanvasPaperWhiteInDarkMode = AppPreferencesService.keepCanvasPaperWhiteInDarkMode }
        function onCompactDensityChanged() {
            Theme.compactDensity = AppPreferencesService.compactDensity
            uiSettings.compactDensityV2 = AppPreferencesService.compactDensity
        }
        function onReducedMotionChanged() { Theme.reducedMotion = AppPreferencesService.reducedMotion }
        function onDefaultShowRulersChanged() { window.rulersVisible = AppPreferencesService.defaultShowRulers }
        function onDefaultRibbonModeChanged() {
            if (AppPreferencesService.defaultRibbonMode && AppPreferencesService.defaultRibbonMode !== "") {
                uiSettings.ribbonMode = AppPreferencesService.defaultRibbonMode
                uiSettings.ribbonCollapsed = (AppPreferencesService.defaultRibbonMode === "simplified")
            }
        }
        function onDefaultShowInspectorChanged() {
            if (!AppPreferencesService.defaultShowInspector) {
                uiSettings.panelState = "collapsed"
            } else if (uiSettings.panelState === "collapsed") {
                uiSettings.panelState = "docked"
            }
        }
        function onCustomTemplatesDirChanged() {
            const reloadErr = DocumentManager.reloadTemplateLibrary()
            window.loadUserTemplates()
            for (let i = 0; i < canvasRepeater.count; ++i) {
                const c = canvasRepeater.itemAt(i)
                if (c && typeof c.currentTool === "string" && c.currentTool.startsWith("USER_")) {
                    c.currentTool = "SELECT"
                }
            }
            if (activeCanvas && typeof activeCanvas.currentTool === "string" && activeCanvas.currentTool.startsWith("USER_")) {
                activeCanvas.currentTool = "SELECT"
            }
            if (reloadErr && reloadErr.length > 0) {
                messageDialogsGroup.workerErrorDialog.errorText = reloadErr
                messageDialogsGroup.workerErrorDialog.severe = false
                messageDialogsGroup.workerErrorDialog.open()
            }
        }
        function onDefaultStylePresetChanged() {
            if (AppPreferencesService.defaultStylePreset && SettingsService.hasPreset(AppPreferencesService.defaultStylePreset)
                    && SettingsService.defaultNewDocumentPreset !== AppPreferencesService.defaultStylePreset) {
                SettingsService.defaultNewDocumentPreset = AppPreferencesService.defaultStylePreset
            }
        }
        function onAutoSaveSavedFilesInPlaceChanged() {
            if (AppPreferencesService.autoSaveSavedFilesInPlace) {
                for (let i = 0; i < DocumentManager.docIds.length; ++i) {
                    if (window.dirtyDocs[DocumentManager.docIds[i]]) {
                        window._pendingInPlaceAutoSave = true
                        inPlaceAutoSaveTimer.restart()
                        break
                    }
                }
            } else {
                window._pendingInPlaceAutoSave = false
                window._inPlaceAutoSaveFailures = 0
            }
        }
        function onDefaultFgExpandedChanged() {
            if (AppController.fgFullStructure !== AppPreferencesService.defaultFgExpanded) {
                AppController.fgFullStructure = AppPreferencesService.defaultFgExpanded
            }
        }
        function onUndoMaxStepsChanged() {
            DocumentManager.applyUndoLimits(AppPreferencesService.undoMaxSteps, AppPreferencesService.undoMaxMemoryMiB)
        }
        function onUndoMaxMemoryMiBChanged() {
            DocumentManager.applyUndoLimits(AppPreferencesService.undoMaxSteps, AppPreferencesService.undoMaxMemoryMiB)
        }
        function _handleValidationRuleChanged() {
            window._validationConfigRev++
            if (AppPreferencesService.validationMode === "on_demand") {
                for (let i = 0; i < DocumentManager.docIds.length; ++i) {
                    const sk = DocumentManager.documentFor(DocumentManager.docIds[i])
                    if (sk) sk.setCheckIssues("{}")
                }
            } else if (activeSketch) {
                activeSketch.requestSerialize("calc_props")
            }
        }
        function onValidationModeChanged() { _handleValidationRuleChanged() }
        function onCheckValenceChanged() { _handleValidationRuleChanged() }
        function onCheckStereoChanged() { _handleValidationRuleChanged() }
        function onCheckOverlapAtomsChanged() { _handleValidationRuleChanged() }
        function onCheckOverlapBondsChanged() { _handleValidationRuleChanged() }
        function onCheckRadicalsChanged() { _handleValidationRuleChanged() }
        function onCheckQueryRGroupsChanged() { _handleValidationRuleChanged() }
    }

    visible: true
    width: 1400
    height: 900
    title: (window.titleRev, window.titleFor(DocumentManager.activeDocId))
           + (activeCanvas && activeCanvas.isDirty ? " *" : "")
           + " - QtSketch"
    color: Theme.background

    property bool _forceQuit: false
    // used by dialogs/MessageDialogs.qml
    property int _quitDirtyCount: 0

    onClosing: function(close_event) {
        if (window._forceQuit) return
        window.flushPendingCanvasEdits(-1)
        // Check ALL tabs for unsaved changes, not just the active one
        var anyDirty = false
        for (var i = 0; i < canvasRepeater.count; i++) {
            var item = canvasRepeater.itemAt(i)
            if (item && item.isDirty) { anyDirty = true; break }
        }
        if (anyDirty) {
            close_event.accepted = false
            // Quit, not tab close: drop any stale tab-close id.
            window._pendingCloseDocId = -1
            // Show the dirty tab the prompt's Save will act on.
            DocumentManager.activeDocId = item.modelData
            // Discard drops every unsaved tab, so the prompt states how many there are.
            var dirtyCount = 0
            for (var k = 0; k < canvasRepeater.count; k++) {
                var c = canvasRepeater.itemAt(k)
                if (c && c.isDirty) dirtyCount++
            }
            window._quitDirtyCount = dirtyCount
            messageDialogsGroup.unsavedChangesDialog.open()
        } else {
            window.recordSessionFilesForRestore()
            // Clean exit. Only remove the autosave files for documents that
            // are actually open (and confirmed clean, since anyDirty was
            // false) in THIS session -- a blanket wildcard sweep over every
            // autosave_*.qtsketch/.ket file would also delete recovery files
            // from an unrelated, never-actually-recovered earlier crash
            // (e.g. the user answered "No" to the recovery prompt, or a
            // restore silently failed for one file), permanently losing the
            // only copy of that unsaved work.
            removeOpenAutosaveFiles()
        }
    }

    // used by dialogs/MessageDialogs.qml
    function removeOpenAutosaveFiles() {
        const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
        for (var j = 0; j < DocumentManager.docIds.length; j++) {
            var rid = DocumentManager.recoveryIdFor(DocumentManager.docIds[j])
            fileIO.remove(appData + "/recovery/autosave_" + rid + ".qtsketch")
            fileIO.remove(appData + "/recovery/autosave_" + rid + ".ket")
        }
    }

    // Change cursor globally when processing
    ProgressBar {
        id: processingBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 2
        indeterminate: true
        visible: window.isProcessing
        z: 9999
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Indigo Backend
        IndigoService {
            id: indigoSvc
        }

        // Imago OCR Backend — chemical-structure image recognition for Insert Image
        ImagoService {
            id: imagoSvc
            onImageRecognized: function(molfile, warningsCount, error) {
                window.isProcessing = false
                const targetCanvas = window.asyncTarget("imago", "Insert Image")
                const targetSketch = targetCanvas ? targetCanvas.sketch : null
                if (!targetSketch) return
                const fileUrl = fileDialogsGroup.imageFileDialog.pendingFileUrl
                const cx = fileDialogsGroup.imageFileDialog.chemX
                const cy = fileDialogsGroup.imageFileDialog.chemY
                if (!error && molfile && warningsCount <= fileDialogsGroup.imageFileDialog.maxAcceptableWarnings) {
                    targetSketch.sendCommand("insertRecognizedStructure", [molfile, cx, cy])
                    imageConfirmBanner.targetDocId = targetCanvas.modelData
                    imageConfirmBanner.expectedRev = targetSketch.editRevision()
                    imageConfirmBanner.pendingFileUrl = fileUrl
                    imageConfirmBanner.chemX = cx
                    imageConfirmBanner.chemY = cy
                    imageConfirmBanner.showBanner(warningsCount)
                } else {
                    // Recognition failed or low-confidence — fall back to a plain image embed.
                    const dataUri = fileIO.readImageAsDataUri(fileUrl)
                    if (dataUri === "") {
                        messageDialogsGroup.workerErrorDialog.errorText = "Failed to load image. Ensure it is a supported format (png, jpg, gif, bmp) and under 5 MB."
                        messageDialogsGroup.workerErrorDialog.severe = false
                        messageDialogsGroup.workerErrorDialog.open()
                    } else {
                        targetSketch.addImage(dataUri, cx - 1.5, cy - 1.5, 3.0, 3.0)
                    }
                }
            }
        }

        // Global Shortcuts — bare-letter tool keys live in ChemCanvas Keys.onPressed
        // (via ShortcutRegistry) so hover-atom/hover-bond hotkeys win over tool switches.
        Shortcut {
            readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.rgroups") : ""
            sequence: _seq
            enabled: _seq !== ""
            onActivated: rgroupPanel.open()
        }
        Shortcut {
            readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.command_palette") : ""
            sequence: _seq
            enabled: _seq !== "" && !appOptionsDialog.opened && !settingsDialogsGroup.settingsDialog.opened && !templateBrowserDialog.opened && !userTemplateDialog.opened
            onActivated: commandPalette.open()
        }
        Shortcut {
            readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.copy_image") : ""
            sequence: _seq
            enabled: _seq !== "" && !!activeCanvas
            onActivated: if (activeCanvas) activeCanvas.copyAsImage()
        }
        Shortcut {
            readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.clean_2d") : ""
            sequence: _seq
            enabled: _seq !== "" && !window.isProcessing
            onActivated: window.executeStructureOp("clean2d")
        }
        Shortcut {
            readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.validate") : ""
            sequence: _seq
            enabled: _seq !== "" && !window.isProcessing
            onActivated: window.executeStructureOp("check")
        }

        CommandPalette {
            id: commandPalette
            window: window
        }

        Connections {
            target: indigoSvc
            function onLayoutFinished(newMol, error) {
                window.isProcessing = false
                const isLoadInput = !!window._asyncTags["load_input"]
                const kind = isLoadInput ? "load_input" : "layout"
                const label = isLoadInput ? (window._loadInputLabel || "Load Structure") : "Layout"
                // IndigoService::layout preserves the structure's original centroid,
                // so no forced re-centering for in-place Layout -- only Load from SMILES/InChI centers.
                if (newMol) {
                    window.applyJobResult(kind, label, newMol)
                } else {
                    if (!isLoadInput) window.clearTaggedPendingJob("layout")
                    if (error) {
                        messageDialogsGroup.workerErrorDialog.errorText = label + ": " + error
                        messageDialogsGroup.workerErrorDialog.severe = false
                        messageDialogsGroup.workerErrorDialog.open()
                    }
                }
                if (isLoadInput) window._asyncTags["load_input"] = null
            }
            function onNameToStructureFinished(newMol, source, error, requestId) {
                if (!taskDialogsGroup.nameToStructureDialog.isActiveRequest(requestId)) return
                window.isProcessing = false
                if (newMol) {
                    taskDialogsGroup.nameToStructureDialog.handleDirectFinish(true, "", requestId)
                    window.applyJobResult("load_input", "Name / Formula \u2192 Structure", newMol)
                    window._asyncTags["load_input"] = null
                } else {
                    window._asyncTags["load_input"] = null
                    taskDialogsGroup.nameToStructureDialog.handleDirectFinish(
                        false, error || "Could not resolve chemical name or formula.", requestId)
                }
            }
            function onNameOrFormulaIdentified(candidates, directMolfile, resolvedTitle, source, error, requestId) {
                taskDialogsGroup.nameToStructureDialog.handleIdentificationResult(
                    candidates, directMolfile, resolvedTitle, source, error, requestId)
            }
            function onCommonScaffoldFinished(result, error) {
                window.isProcessing = false
                if (result) {
                    if (window.applyJobResult("scaffold", "Find Common Scaffold", result))
                        window.showNote("Find Common Scaffold", window._pendingBatchNote)
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Find Common Scaffold: " + (error || "unknown error") + window.batchNoteSuffix()
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onRgroupDecompositionFinished(result, error) {
                window.isProcessing = false
                if (result) {
                    if (window.applyJobResult("rgroup", "Decompose to R-Groups", result))
                        window.showNote("Decompose to R-Groups", window._pendingBatchNote)
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Decompose to R-Groups: " + (error || "unknown error") + window.batchNoteSuffix()
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onRgroupPerMoleculeDecompositionFinished(resultsJson, error) {
                window.isProcessing = false
                let rgResults = []
                try { rgResults = resultsJson ? JSON.parse(resultsJson) : [] } catch (e) { rgResults = [] }
                if (rgResults.length > 0) {
                    window._rgroupPerMoleculeResults = rgResults
                    taskDialogsGroup.rgroupPerMoleculeResultsDialog.open()
                    window.showNote("Decompose to R-Groups (per-molecule)", window._pendingBatchNote)
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Decompose to R-Groups (per-molecule): " + (error || "no record could be decomposed") + window.batchNoteSuffix()
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onSimilarityRankFinished(resultJson, error) {
                window.isProcessing = false
                if (resultJson) {
                    try {
                        const arr = JSON.parse(resultJson)
                        arr.sort((a, b) => b.score - a.score)
                        const labels = window._pendingBatchLabels || []
                        const head = []
                        if (window._pendingBatchNote) head.push(window._pendingBatchNote)
                        if (arr.length > 500) head.push("The 500 best of " + arr.length + " molecules are shown.")
                        const lines = arr.slice(0, 500).map((r, i) => {
                            const name = labels[r.index] || ("Record " + (r.index + 1))
                            return (i + 1) + ". " + name + " — " + (r.score * 100).toFixed(1) + "%"
                        })
                        messageDialogsGroup.similarityRankResultDialog.text = head.concat(lines).join("\n")
                        messageDialogsGroup.similarityRankResultDialog.open()
                    } catch (e) {
                        messageDialogsGroup.workerErrorDialog.errorText = "Rank by Similarity: failed to parse results."
                        messageDialogsGroup.workerErrorDialog.severe = false
                        messageDialogsGroup.workerErrorDialog.open()
                    }
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Rank by Similarity: " + (error || "unknown error")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onBatchAlignFinished(resultJson, error) {
                window.isProcessing = false
                if (resultJson) {
                    const target = window.asyncTarget("batchAlign", "Align Batch to Common Scaffold")
                    if (target && target.sketch) target.sketch.sendCommand("realignSdfBatch", [resultJson])
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Align Batch to Common Scaffold: " + (error || "unknown error")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            // An SDF, RDF, SMILES, CML or CDX file was read (see loadFromFile).
            function onBatchParsed(count, note) {
                if (count > 0 && activeSketch) {
                    if (!window.batchTargetIsActive()) {
                        window.isProcessing = false
                        if (window._sessionRestoreWaitingBatch) window._onSessionRestoreItemDone(false)
                        return
                    }
                    activeSketch.takeBatch(indigoSvc)
                    window.showNote("Open file", note)
                } else {
                    window.isProcessing = false
                    messageDialogsGroup.workerErrorDialog.errorText = "Open failed: no valid chemical records were found in " +
                        pendingSdfBatchUrl + "." + (note ? " " + note : "")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                    if (window._sessionRestoreWaitingBatch) window._onSessionRestoreItemDone(false)
                }
            }
            function onClean2dFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("clean2d", "Clean 2D", newMol)
            }
            function onAromatizeFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("aromatize", "Aromatize", newMol)
            }
            function onDearomatizeFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("dearomatize", "Dearomatize", newMol)
            }
            function onUnfoldHydrogensFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("unfoldH", "Add explicit hydrogens", newMol)
            }
            function onFoldHydrogensFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("foldH", "Remove explicit hydrogens", newMol)
            }
            function onNormalizeFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("normalize", "Normalize", newMol)
            }
            function onStandardizeFinished(newMol) {
                window.isProcessing = false
                window.applyJobResult("standardize", "Standardize", newMol)
            }
            function onSmilesFinished(smiles) { window.copyOrReport("SMILES", smiles) }
            function onCanonicalSmilesFinished(smiles) { window.copyOrReport("Canonical SMILES", smiles) }
            function onInchiFinished(inchi) { window.copyOrReport("InChI", inchi) }
            function onInchiKeyFinished(inchiKey) { window.copyOrReport("InChIKey", inchiKey) }
            function onHashFinished(hash) { window.copyOrReport("Hash", hash) }
            function onSimilarityFinished(result) {
                if (result) {
                    messageDialogsGroup.similarityResultDialog.text = "Tanimoto similarity: " + result
                    messageDialogsGroup.similarityResultDialog.open()
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText =
                        "Compare Similarity: no result. One of the two structures is empty or could not be read."
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onMassCompositionFinished(result) { window.copyOrReport("Mass Composition", result) }
            function onPkaValuesFinished(result) {
                window.copyOrReport("pKa Values", result,
                             "The structure has no ionisable group, or could not be converted.")
            }
            function onRenderFinished(success, error) {
                // Grid and batch exports also write PNG and other formats; name the real one.
                const m = window.pendingRenderUrl.toString().toLowerCase().match(/\.([a-z0-9]+)$/)
                const ext = m ? m[1].toUpperCase() : ""
                const note = window._pendingRenderNote
                window._pendingRenderNote = ""
                if (!success) {
                    messageDialogsGroup.workerErrorDialog.errorText = (ext ? ext + " export" : "Export") + " failed: " + error
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                } else if (error || note) {
                    // Partial success, e.g. some batch records could not be read.
                    messageDialogsGroup.workerErrorDialog.errorText = "Export finished: " + [note, error].filter(t => t).join(" ")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onReactionMappingFinished(result, error) {
                window.isProcessing = false
                if (result) {
                    window.applyJobResult("mapping", "Atom Mapping", result)
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Atom Mapping: " + (error || "unknown error")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onIonizeFinished(result, error) {
                window.isProcessing = false
                if (result) {
                    window.applyJobResult("ionize", "Ionize at pH", result)
                } else {
                    window.clearTaggedPendingJob("ionize")
                    messageDialogsGroup.workerErrorDialog.errorText = "Ionize at pH: " + (error || "unknown error")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onCanonicalTautomerFinished(result, error) {
                window.isProcessing = false
                if (result) {
                    window.applyJobResult("canonical_tautomer", "Canonical Tautomer", result)
                } else {
                    window.clearTaggedPendingJob("canonical_tautomer")
                    messageDialogsGroup.workerErrorDialog.errorText = "Canonical Tautomer: " + (error || "failed")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onTautomersReady(count, note, error) {
                window.isProcessing = false
                const target = window.asyncTarget("tautomers", "Enumerate Tautomers")
                if (!target) return
                if (target !== activeCanvas) {
                    messageDialogsGroup.workerErrorDialog.errorText =
                        "Enumerate Tautomers: result discarded because another tab is now active. Run it again."
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                    return
                }
                if (count > 0 && activeSketch) {
                    window.pendingSdfBatchUrl = ""
                    window._forceOpenBatchPicker = true
                    activeSketch.takeBatch(indigoSvc)
                    window.showNote("Enumerate Tautomers", note)
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Enumerate Tautomers: " + (error || "no tautomers found.")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onStereoisomersReady(count, note, error) {
                window.isProcessing = false
                const target = window.asyncTarget("stereoisomers", "Stereoisomers")
                if (!target) return
                if (target !== activeCanvas) {
                    messageDialogsGroup.workerErrorDialog.errorText =
                        "Stereoisomers: result discarded because another tab is now active. Run it again."
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                    return
                }
                if (count > 0 && activeSketch) {
                    window.pendingSdfBatchUrl = ""
                    window._forceOpenBatchPicker = true
                    activeSketch.takeBatch(indigoSvc)
                    window.showNote("Stereoisomers", note)
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText = "Stereoisomers: " + (error || "no stereoisomers found.")
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
            function onPropertiesReady(requestId, mw, mono, mf, atoms, bonds, tpsa, logp, hba, hbd, rotBonds, molarRefractivity, pka, heavyAtoms, isChiral, mostAbundantMass, fragmentCount, ringCount) {
                if (window._annotationBatch && Object.prototype.hasOwnProperty.call(window._annotationBatch.pending, requestId)) {
                    const fmt = propPanel.formatTickedProperties(window._annotationBatch.propKeys, {
                        mw: mw, mono: mono, mf: mf, atoms: atoms, bonds: bonds,
                        tpsa: tpsa, logp: logp, hba: hba, hbd: hbd, rotBonds: rotBonds,
                        molarRefractivity: molarRefractivity, pka: pka, heavyAtoms: heavyAtoms,
                        isChiral: isChiral, mostAbundantMass: mostAbundantMass,
                        fragmentCount: fragmentCount, ringCount: ringCount
                    })
                    window.finishAnnotationItem(requestId, fmt.ok ? fmt.text : "", fmt.ok ? "" : "property calculation failed")
                    return
                }
                if (!activeCanvas || requestId !== window._propsRequest || window.calcTarget(requestId, false) !== activeCanvas) return
                const scopeCount = window._propsScopeByReq[requestId] || 0
                propPanel.selectedStructureCount = scopeCount
                propPanel.molMW       = mw
                propPanel.molMono     = mono
                propPanel.molFormula  = mf
                propPanel.molAtoms    = atoms
                propPanel.molBonds    = bonds
                propPanel.molTPSA     = tpsa
                propPanel.molLogP     = logp
                propPanel.molHBA      = hba
                propPanel.molHBD      = hbd
                propPanel.molRotBonds = rotBonds
                propPanel.molMolarRefractivity = molarRefractivity
                propPanel.molPka      = pka
                propPanel.molHeavyAtoms = heavyAtoms
                propPanel.molIsChiral   = isChiral
                propPanel.molMostAbundantMass = mostAbundantMass
                propPanel.molFragmentCount = fragmentCount
                propPanel.molRingCount = ringCount
                syncFloatingPanel({
                    selectedStructureCount: scopeCount,
                    molMW: mw, molMono: mono, molFormula: mf, molAtoms: atoms,
                    molBonds: bonds, molTPSA: tpsa, molLogP: logp, molHBA: hba,
                    molHBD: hbd, molRotBonds: rotBonds, molMolarRefractivity: molarRefractivity,
                    molPka: pka, molHeavyAtoms: heavyAtoms, molIsChiral: isChiral,
                    molMostAbundantMass: mostAbundantMass, molFragmentCount: fragmentCount,
                    molRingCount: ringCount
                })
            }
            function onStereoDescriptorsReady(requestId, jsonMap) {
                if (!activeCanvas || window.calcTarget(requestId, true) !== activeCanvas) return
                if (activeSketch) activeSketch.setStereoDescriptors(jsonMap)
            }
            function onCheckIssuesReady(requestId, structuredJson) {
                let checkFailed = false
                let checkValid = true
                try {
                    const parsedCheck = JSON.parse(structuredJson)
                    checkFailed = !!(parsedCheck && parsedCheck.failed)
                    if (parsedCheck && parsedCheck.valid === false) checkValid = false
                } catch (e) {
                    checkFailed = true
                    checkValid = false
                }
                const decision = TextFormatting.consumeCheckIssuesReply(
                    window._checkConfigRevByReq,
                    requestId,
                    window._explicitCheckReqId,
                    window._validationConfigRev)
                if (decision.clearExplicit) window._explicitCheckReqId = 0
                if (decision.kind === "ignore") {
                    if (decision.clearPending) {
                        const target = window.calcTarget(requestId, false)
                        if (target && target.sketch) target.sketch.clearPendingJob("check")
                    }
                    return
                }
                if (decision.kind === "explicit") {
                    const target = window.calcTarget(requestId, false)
                    if (!activeCanvas || target !== activeCanvas || !activeSketch) {
                        if (target && target.sketch) target.sketch.clearPendingJob("check")
                        return
                    }
                    if (checkFailed) {
                        activeSketch.clearPendingJob("check")
                        return
                    }
                    const checkOutcome = activeSketch.applyScopedCheckIssues(structuredJson)
                    if (checkOutcome === "no_scope" || checkOutcome === "whole_doc_fallback") {
                        activeSketch.setCheckIssues(structuredJson)
                        window._checkedDocId = DocumentManager.activeDocId
                        window._checkedRev = activeSketch.editRevision()
                        window._checkedConfigRev = decision.rev
                        window._checkedValid = checkValid
                        window._activeEditRev = window._checkedRev
                    }
                    return
                }
                if (!activeCanvas || window.calcTarget(requestId, true) !== activeCanvas) return
                if (AppPreferencesService.validationMode !== "live") return
                if (DocumentManager.activeDocId === window._lastExplicitCheckDocId &&
                    activeSketch && activeSketch.editRevision() === window._lastExplicitCheckRev &&
                    requestId < window._lastExplicitCheckReqId) return
                if (checkFailed) return
                if (activeSketch) {
                    activeSketch.setCheckIssues(structuredJson)
                    window._checkedDocId = DocumentManager.activeDocId
                    window._checkedRev = activeSketch.editRevision()
                    window._checkedConfigRev = decision.rev
                    window._checkedValid = checkValid
                    window._activeEditRev = window._checkedRev
                }
            }
            function onSubstructureSearchFinished(resultJson, requestId) {
                if (requestId !== window._smartsRequest || !activeCanvas || window.calcTarget(requestId, false) !== activeCanvas) return
                const parsed = JSON.parse(resultJson)
                if (parsed.error) {
                    smartsSearchPopup.statusIsError = true
                    smartsSearchPopup.statusText = parsed.error
                    return
                }
                smartsSearchPopup.statusIsError = false
                smartsSearchPopup.statusText = parsed.matchCount + " match" + (parsed.matchCount === 1 ? "" : "es") + (parsed.truncated ? " (showing first 200)" : "") + " found"
                if (activeSketch) activeSketch.sendCommand("selectSubstructureMatches", [JSON.stringify(parsed)])
            }
            function onCheckFinished(requestId, report) {
                // Inline check warnings (badges, red bonds) are driven by checkIssuesReady,
                // which fires AFTER checkFinished (IndigoServiceAnalysis.cpp:213, 300-301),
                // so _explicitCheckReqId and the tracked entry are cleaned up in onCheckIssuesReady.
                if (!TextFormatting.canShowCheckFinished(
                        window._checkConfigRevByReq,
                        requestId,
                        window._explicitCheckReqId,
                        window._validationConfigRev)) return
                const target = window.calcTarget(requestId, false)
                if (!target || target !== activeCanvas) return
                taskDialogsGroup.checkResultDialog.reportText = report
                taskDialogsGroup.checkResultDialog.open()
            }
            function onIupacNameReady(name, error, requestId) {
                if (window._annotationBatch && Object.prototype.hasOwnProperty.call(window._annotationBatch.pending, requestId)) {
                    window.finishAnnotationItem(requestId, name, error)
                    return
                }
            }

            // Biopolymer load
            function onBiopolymerLoaded(molfile) {
                window.isProcessing = false
                const pendingUrl = window._pendingBioImportUrl
                window._pendingBioImportUrl = ""
                if (!molfile) {
                    window.applyJobResult("biopolymer", "Load biopolymer", molfile)
                    return
                }
                const origTag = window._asyncTags["biopolymer"]
                const origCanvas = window.asyncTarget("biopolymer", "Load biopolymer")
                if (!origCanvas) return

                let addedId = -1
                let targetDocId = origTag ? origTag.docId : DocumentManager.activeDocId
                if (pendingUrl.toString() !== "") {
                    const origSketch = DocumentManager.documentFor(targetDocId)
                    const origNeedsNewTab = origCanvas.isDirty || (!docFilePaths[targetDocId] && window.canvasHasAnyContent(origSketch))
                    if (origNeedsNewTab) {
                        window._tabBeforeOpen = DocumentManager.activeDocId
                        window.addDocumentFlushed()
                        addedId = DocumentManager.activeDocId
                        targetDocId = addedId
                        window.tagAsync("biopolymer")
                    }
                }
                if (window.applyJobResult("biopolymer", "Load biopolymer", molfile)) {
                    if (pendingUrl.toString() !== "" && targetDocId >= 0) {
                        window.setImportedDocTitle(targetDocId, pendingUrl)
                    }
                    biopolymerDialog.onLoadSuccess()
                } else {
                    window.dropFreshTab(addedId)
                }
            }
            function onBiopolymerLoadError(error) {
                window.isProcessing = false
                window._pendingBioImportUrl = ""
                if (biopolymerDialog.visible) {
                    biopolymerDialog.showLoadError(error)
                } else {
                    // File > Open of .helm or .idt does not open the dialog.
                    messageDialogsGroup.workerErrorDialog.errorText = "Open failed: " + error
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }

            // Biopolymer export results → shown in dialog textarea
            function onBioSequenceReady(text) { biopolymerDialog.showExportResult("Sequence", text) }
            function onBioFastaReady(text)    { biopolymerDialog.showExportResult("FASTA",    text) }
            function onBioHelmReady(text)     { biopolymerDialog.showExportResult("HELM",     text) }
            function onBioIdtReady(text)      { biopolymerDialog.showExportResult("IDT",      text) }
            function onBioAxoLabsReady(text)  { biopolymerDialog.showExportResult("AxoLabs",  text) }
        }

        Timer {
            id: propUpdateTimer
            interval: 600
            repeat: false
            onTriggered: if (activeSketch) activeSketch.requestSerialize("calc_props")
        }

        Timer {
            id: propScopeTimer
            interval: 75
            repeat: false
            onTriggered: if (activeSketch) activeSketch.requestScopedSerialize("calc_props_scoped")
        }

        Timer {
            id: inPlaceAutoSaveTimer
            interval: 2500
            repeat: false
            onTriggered: window.autoSaveSavedFilesInPlaceNow()
        }

        Timer {
            id: autosaveTimer
            interval: AppPreferencesService.crashRecoveryIntervalSec > 0
                ? (AppPreferencesService.crashRecoveryIntervalSec * 1000)
                : 60000
            repeat: true
            running: AppPreferencesService.crashRecoveryIntervalSec > 0
            onTriggered: {
                window.autoSaveSavedFilesInPlaceNow()
                for (let i = 0; i < DocumentManager.docIds.length; i++) {
                    let docId = DocumentManager.docIds[i]
                    if (window.dirtyDocs[docId]) {
                        const sketch = DocumentManager.documentFor(docId)
                        if (sketch) {
                            // Use new project serialization format instead of KET
                            sketch.requestProjectSerialization("autosave")
                        }
                    }
                }
            }
        }

        Connections {
            target: window.activeSketch
            readonly property var structureResponseRoutes: ({
                save: (data) => window.finishPlainSave(data),
                // Ordinary single-structure export now goes through the shared
                // ExportManager/RenderScene pipeline (resolved document style/
                // page settings, proper unit conversion) instead of the old
                // Indigo-direct render path -- render_grid (batch/reaction
                // grids) deliberately stays on indigoSvc, matching this
                // project's own hybrid design (grid layout algorithms are
                // unrelated to this migration).
                render_svg: (data) => window.exportCurrentDocument(data, "svg"),
                render_pdf: (data) => window.exportCurrentDocument(data, "pdf"),
                render_png: (data) => window.exportCurrentDocument(data, "png"),
                render_grid: (data) => indigoSvc.renderReactionGridToFile(data, window.pendingRenderUrl, "pdf"),
                automap: (data) => { window.tagAsync("mapping"); indigoSvc.autoMapReaction(data); },
                ionize: (data) => { window.isProcessing = true; window.tagAsync("ionize"); indigoSvc.ionizeAtPh(data, window.pendingIonizePh); },
                clear_mapping: (data) => { window.tagAsync("mapping"); indigoSvc.clearReactionMapping(data); },
                correct_reacting_centers: (data) => { window.tagAsync("mapping"); indigoSvc.correctReactingCenters(data); },
                smiles: (data) => indigoSvc.smiles(data),
                canonical_smiles: (data) => indigoSvc.canonicalSmiles(data),
                inchi: (data) => indigoSvc.inchi(data),
                inchikey: (data) => indigoSvc.inchiKey(data),
                hash: (data) => indigoSvc.hash(data),
                similarity: (data) => indigoSvc.similarity(data, window.pendingSimilarityRef),
                mass_composition: (data) => indigoSvc.massComposition(data),
                pka_values: (data) => indigoSvc.pkaValues(data),
                copy_mol: (data) => window.copyOrReport("MOL", data),
                layout: (data) => { window.isProcessing = true; window.tagAsync("layout"); indigoSvc.layout(data); },
                clean2d: (data) => { window.isProcessing = true; window.tagAsync("clean2d"); indigoSvc.clean2d(data, activeSketch ? activeSketch.pendingCleanIndices() : []); },
                aromatize: (data) => { window.isProcessing = true; window.tagAsync("aromatize"); indigoSvc.aromatize(data); },
                dearomatize: (data) => { window.isProcessing = true; window.tagAsync("dearomatize"); indigoSvc.dearomatize(data); },
                unfoldH: (data) => { window.isProcessing = true; window.tagAsync("unfoldH"); indigoSvc.unfoldHydrogens(data); },
                foldH: (data) => { window.isProcessing = true; window.tagAsync("foldH"); indigoSvc.foldHydrogens(data); },
                normalize: (data) => { window.isProcessing = true; window.tagAsync("normalize"); indigoSvc.normalize(data); },
                standardize: (data) => { window.isProcessing = true; window.tagAsync("standardize"); indigoSvc.standardize(data); },
                canonical_tautomer: (data) => {
                    window.isProcessing = true;
                    window.tagAsync("canonical_tautomer");
                    indigoSvc.canonicalTautomer(data);
                },
                enumerate_tautomers: (data) => {
                    if (!data) {
                        window.isProcessing = false;
                        messageDialogsGroup.workerErrorDialog.errorText = "Enumerate Tautomers: draw or select a molecule first.";
                        messageDialogsGroup.workerErrorDialog.severe = false;
                        messageDialogsGroup.workerErrorDialog.open();
                        return;
                    }
                    indigoSvc.enumerateTautomers(data);
                },
                enumerate_stereoisomers: (data) => {
                    if (!data) {
                        window.isProcessing = false;
                        messageDialogsGroup.workerErrorDialog.errorText = "Stereoisomers: draw or select a molecule first.";
                        messageDialogsGroup.workerErrorDialog.severe = false;
                        messageDialogsGroup.workerErrorDialog.open();
                        return;
                    }
                    indigoSvc.enumerateStereoisomers(data);
                },
                check: (data) => {
                    const reqId = window.newCalcRequest(false);
                    window._explicitCheckReqId = reqId;
                    window._lastExplicitCheckReqId = reqId;
                    window._lastExplicitCheckDocId = DocumentManager.activeDocId;
                    window._lastExplicitCheckRev = activeSketch ? activeSketch.editRevision() : -1;
                    window._recordCheckConfigRev(reqId, true);
                    indigoSvc.checkStructure(data, reqId);
                },
                calc_props: (data) => {
                    const calcId = window.newCalcRequest(true);
                    indigoSvc.calcStereoDescriptors(data, calcId);
                    if (AppPreferencesService.validationMode === "live") {
                        window._recordCheckConfigRev(calcId, false);
                        indigoSvc.checkStructure(data, calcId);
                    }
                    if (activeSketch) {
                        activeSketch.sendCommand("getMoleculeName", []);
                        activeSketch.sendCommand("getSdfProps", []);
                        activeSketch.requestScopedSerialize("calc_props_scoped");
                    }
                },
                calc_props_scoped: (data) => {
                    const id = window.newCalcRequest(false);
                    window._propsRequest = id;
                    const m = window._propsScopeByReq;
                    m[id] = activeSketch ? activeSketch.scopeStructureCount() : 0;
                    delete m[id - 16];
                    window._propsScopeByReq = m;
                    indigoSvc.calcProperties(data, id);
                },
                bio_seq: (data) => indigoSvc.exportBioSequence(data),
                bio_fasta: (data) => indigoSvc.exportBioFasta(data),
                bio_helm: (data) => indigoSvc.exportBioHelm(data),
                bio_idt: (data) => indigoSvc.exportBioIdt(data),
                bio_axolabs: (data) => indigoSvc.exportBioAxoLabs(data),
                    atom_props: (data) => {
                    const props = JSON.parse(data);
                    if (props && props.id !== undefined) {
                        atomPropsDialog.targetDocId = DocumentManager.activeDocId;
                        atomPropsDialog.openForAtom(props.id, props);
                    }
                },
                clipboard_ket: (data) => {
                    if (data && data.length > 0 && activeSketch) {
                        TextFormatting.setCopiedTextAnnotation(null);
                        activeSketch.setOsClipboardText(data);
                    }
                },
                sdf_batch_list: (data) => {
                    window.isProcessing = false;
                    const forceOpen = window._forceOpenBatchPicker;
                    window._forceOpenBatchPicker = false;
                    const parsed = JSON.parse(data);
                    window.pendingSdfBatchCount = parsed.count || 0;
                    if (!parsed.count || parsed.count <= 0) {
                        messageDialogsGroup.workerErrorDialog.errorText =
                            "Open failed: no valid chemical records were found" + (pendingSdfBatchUrl ? (" in " + pendingSdfBatchUrl) : "") + ".";
                        messageDialogsGroup.workerErrorDialog.severe = false;
                        messageDialogsGroup.workerErrorDialog.open();
                        if (window._sessionRestoreWaitingBatch) window._onSessionRestoreItemDone(false);
                    } else if ((parsed.count === 1 || window._sessionRestoreWaitingBatch) && !forceOpen) {
                        window.loadBatchRecord(0);
                        if (window._sessionRestoreWaitingBatch && !canvasHasAnyContent(activeSketch)) {
                            window._onSessionRestoreItemDone(false);
                        }
                    } else {
                        sdfRecordPicker.recordCount = parsed.count;
                        sdfRecordPicker.model = parsed.records;
                        sdfRecordPicker.open();
                    }
                },
                sdf_batch_realigned: (data) => {
                    const parsed = JSON.parse(data);
                    sdfRecordPicker.recordCount = parsed.count;
                    sdfRecordPicker.model = parsed.records;
                },
                sdf_batch_load: (data) => {
                    window.isProcessing = false;
                    if (activeCanvas) {
                        activeCanvas.fitToMolecule();
                        window.centerViewOnPage();
                        const batchPath = pendingSdfBatchUrl ? pendingSdfBatchUrl.toString().toLowerCase() : "";
                        if (batchPath.endsWith(".sdf") && window.pendingSdfBatchCount <= 1) {
                            setDocFile(DocumentManager.activeDocId, pendingSdfBatchUrl);
                            // Just read from disk: not unsaved work.
                            activeCanvas.setClean();
                        } else if (pendingSdfBatchUrl) {
                            setImportedDocTitle(DocumentManager.activeDocId, pendingSdfBatchUrl);
                        }
                    }
                    if (window._sessionRestoreWaitingBatch) window._onSessionRestoreItemDone(true);
                },
                sdf_batch_molfiles: (data) => {
                    const parsed = JSON.parse(data);
                    window._pendingBatchNote = parsed.note || "";
                    if (parsed.molfiles && parsed.molfiles.length >= 2) {
                        if (window._pendingBatchAction === "export_grid") {
                            window._pendingBatchGridMolfiles = parsed.molfiles;
                            fileDialogsGroup.batchGridSaveDialog.open();
                        } else if (window._pendingBatchAction === "export_file") {
                            window._pendingBatchGridMolfiles = parsed.molfiles;
                            window._pendingBatchPropsJson = parsed.props ? JSON.stringify(parsed.props) : "";
                            fileDialogsGroup.batchFileSaveDialog.open();
                        } else if (window._pendingBatchAction === "align") {
                            window.tagAsync("batchAlign");
                            indigoSvc.alignBatchToScaffold(parsed.molfiles);
                        } else if (window._pendingBatchAction === "decompose") {
                            window.tagAsync("rgroup");
                            indigoSvc.decomposeToRGroups(parsed.molfiles);
                        } else if (window._pendingBatchAction === "decompose_permolecule") {
                            indigoSvc.decomposeToRGroupsPerMolecule(parsed.molfiles, parsed.labels);
                        } else if (window._pendingBatchAction === "similarity") {
                            window._pendingBatchLabels = parsed.labels || [];
                            if (!window.pendingSimilarityRefMolfile) {
                                window.isProcessing = false;
                                messageDialogsGroup.workerErrorDialog.errorText = "Rank by Similarity: no active structure to compare against.";
                                messageDialogsGroup.workerErrorDialog.severe = false;
                                messageDialogsGroup.workerErrorDialog.open();
                            } else {
                                indigoSvc.rankBySimilarity(window.pendingSimilarityRefMolfile, parsed.molfiles);
                            }
                        } else {
                            window.tagAsync("scaffold");
                            indigoSvc.findCommonScaffold(parsed.molfiles);
                        }
                    } else {
                        // Exports never set the busy flag; do not clear another job's.
                        if (!window._pendingBatchAction.startsWith("export_")) window.isProcessing = false;
                        messageDialogsGroup.workerErrorDialog.errorText = "Batch structure analysis: not enough valid structures in this batch." + window.batchNoteSuffix();
                        messageDialogsGroup.workerErrorDialog.severe = false;
                        messageDialogsGroup.workerErrorDialog.open();
                    }
                },
                smarts_search: (data) => {
                    window._smartsRequest = window.newCalcRequest(false);
                    indigoSvc.substructureSearch(data, window.pendingSmartsQuery, window._smartsRequest);
                },
                mol_name: (data) => {
                    propPanel.molName = data;
                    syncFloatingPanel({ molName: data })
                },
                sdf_props: (data) => {
                    propPanel.sdfProps = JSON.parse(data);
                    syncFloatingPanel({ sdfProps: JSON.parse(data) })
                },
                clipboard_preview: (data) => {
                    if (activeCanvas) activeCanvas.clipboardPreview = data === "null" ? null : JSON.parse(data);
                }
            })

            function onStructureReady(reqId, data) {
                const handler = structureResponseRoutes[reqId];
                if (handler) handler(data);
            }
            function onStateUpdated(state, selection, dirty, undoState, redoState, result) {
                // Undo, redo and Settings can change the page. During a margin drag, keep the
                // live preview unless the document's own page settings changed from the drag base.
                if (activeCanvas && activeCanvas.sketch === activeSketch) {
                    const ps = activeSketch.getPageSettings()
                    if (!window._marginDragActive || window.pageSettingsChangedFromDragBase(ps)) {
                        if (window._marginDragActive) window._marginDragBase = ps
                        window.syncUiFromDocumentPageSettings(ps)
                    }
                    Theme.cpkColorsEnabled = !activeSketch.docMonochrome
                }
                if (result === "selectionOnly") {
                    propScopeTimer.restart()
                } else if (result !== "stereoUpdated" && result !== "checkUpdated") {
                    window._activeEditRev = activeSketch ? activeSketch.editRevision() : -1
                    propScopeTimer.stop()
                    propUpdateTimer.restart()
                    if (AppPreferencesService.autoSaveSavedFilesInPlace && dirty) {
                        window._inPlaceAutoSaveFailures = 0
                        window._pendingInPlaceAutoSave = true
                        inPlaceAutoSaveTimer.restart()
                    }
                    // A generated name is only valid for the exact structure it was
                    // generated from; any real structural edit (or undo/redo) invalidates it.
                    // Pure selection changes (click/rect/lasso select, select-all, etc.) are
                    // tagged "selectionOnly" by V8Process and don't touch the structure, so
                    // they must not wipe a name the user just generated.
                    propPanel.iupacError = ""
                    syncFloatingPanel({ iupacError: "" })
                }
            }
            function onStatusMessage(msg) {
                messageDialogsGroup.workerErrorDialog.errorText = msg
                messageDialogsGroup.workerErrorDialog.severe = false
                messageDialogsGroup.workerErrorDialog.open()
            }
            function onErrorOccurred(error) {
                window.isProcessing = false
                window._annotationBatch = null
                window._retryPendingAutoSaveIfIdle()
                if (window._sessionRestoreWaitingBatch) window._onSessionRestoreItemDone(false)
                propPanel.iupacLoading = false
                propPanel.copyBusy = false
                syncFloatingPanel({ iupacLoading: false, copyBusy: false })
                messageDialogsGroup.workerErrorDialog.errorText = error
                // Explicit even though severe defaults to true -- guards against
                // a previous recoverable-error call site's severe = false
                // lingering on this shared dialog instance.
                messageDialogsGroup.workerErrorDialog.severe = true
                messageDialogsGroup.workerErrorDialog.open()
            }
        }

        RibbonBar {
            id: ribbonBar
            win: window
            ribbonMode: uiSettings.ribbonMode || (uiSettings.ribbonCollapsed ? "simplified" : "classic")
            onRibbonModeSelected: (mode) => window.setRibbonMode(mode)
        }

        Shortcut {
            sequence: "Escape"
            enabled: ribbonBar.isMinimized && ribbonBar.flyoutOpen
            onActivated: ribbonBar.flyoutOpen = false
        }

        // Document tabs
        RowLayout {
            id: tabRow
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            spacing: 4
            TapHandler {
                enabled: ribbonBar.isMinimized && ribbonBar.flyoutOpen
                gesturePolicy: TapHandler.DragThreshold
                onPressedChanged: if (pressed) ribbonBar.flyoutOpen = false
            }

            Item {
                id: docTabBarWrapper
                clip: true
                Layout.fillWidth: false
                Layout.preferredWidth: docTabBar.contentWidth
                Layout.maximumWidth: Math.max(0, tabRow.width - newTabBtn.implicitWidth - tabRow.spacing * 2)
                implicitHeight: docTabBar.implicitHeight

                TabBar {
                    id: docTabBar
                    anchors.fill: parent
                    Binding on currentIndex {
                        value: DocumentManager.docIds.indexOf(DocumentManager.activeDocId)
                        restoreMode: Binding.RestoreNone
                    }
                    onCurrentIndexChanged: {
                        var ids = DocumentManager.docIds
                        if (currentIndex >= 0 && currentIndex < ids.length) DocumentManager.activeDocId = ids[currentIndex]
                    }

                    Repeater {
                        model: DocumentManager.docIds
                        TabButton {
                            id: tabBtn
                            indicator: Item {}
                            required property int modelData
                            // titleRev forces re-evaluation after open / save-as / rename
                            text: (window.titleRev, ((window.dirtyDocs[modelData] ? "● " : "") + window.titleFor(modelData)).replace(/&/g, "&&"))

                            // Content-sized and left-aligned, the Fluent tab behaviour.
                            // TabBar stretches its buttons to fill the bar by default,
                            // so a lone document tab spanned the whole window with its
                            // label centred in the middle of empty space. The +32 is
                            // room for the close affordance overlaid on the right.
                            width: Math.min(240, Math.max(120, implicitWidth + (DocumentManager.docIds.length > 1 ? 32 : 16)))
                            rightPadding: DocumentManager.docIds.length > 1 ? 26 : 12

                            onDoubleClicked: {
                                taskDialogsGroup.renameDialog.docId = modelData
                                taskDialogsGroup.renameDialog.open()
                            }

                            Text {
                                // Segoe Fluent Icons Dismiss (U+E8BB) -- same glyph the
                                // window's own Close caption button uses.
                                visible: DocumentManager.docIds.length > 1
                                text: Theme.icon(0xE8BB, 0xF0156)
                                anchors.right: parent ? parent.right : undefined
                                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                                anchors.rightMargin: 8
                                font { family: Theme.fontIcons; pixelSize: 10 }
                                color: tabMouseArea.containsMouse ? Theme.error : Theme.textSecondary
                                MouseArea {
                                    id: tabMouseArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        if (DocumentManager.docIds.length <= 1) return
                                        window.flushPendingCanvasEdits(-1)
                                        if (window.dirtyDocs[tabBtn.modelData]) {
                                            // Switch to the tab being closed first: fileDialogsGroup.saveDialog/the
                                            // structureReady Connections below only ever operate on
                                            // activeSketch/activeCanvas, so saving a *different*,
                                            // still-background tab here would silently save the
                                            // wrong document's content instead.
                                            DocumentManager.activeDocId = tabBtn.modelData
                                            window._pendingCloseDocId = tabBtn.modelData
                                            messageDialogsGroup.unsavedChangesDialog.open()
                                        } else {
                                            DocumentManager.closeDocument(tabBtn.modelData)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: tabIndicator
                    height: 2
                    color: Theme.accent
                    y: docTabBar.height - height
                    x: docTabBar.currentItem ? (docTabBar.currentItem.x - (docTabBar.contentItem && docTabBar.contentItem.contentX !== undefined ? docTabBar.contentItem.contentX : 0)) : 0
                    width: docTabBar.currentItem ? docTabBar.currentItem.width : 0
                    Behavior on x { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easingDecelerate } }
                    Behavior on width { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easingDecelerate } }
                }
            }

            ToolButton {
                id: newTabBtn
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: Theme.controlHeight
                implicitHeight: Theme.controlHeight
                leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                text: Theme.icon(0xE710, 0xF0415)
                font { family: Theme.fontIcons; pixelSize: Theme.iconSize }
                Accessible.name: "New document"
                ToolTip.text: window._scTip("New document", "app.new_doc")
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: window.addDocumentFlushed()
            }

            Item { Layout.fillWidth: true }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0
            TapHandler {
                enabled: ribbonBar.isMinimized && ribbonBar.flyoutOpen
                gesturePolicy: TapHandler.DragThreshold
                onPressedChanged: if (pressed) ribbonBar.flyoutOpen = false
            }

            // Unified floating 2-column left rail (Drawing Tools + Atoms)
            Rectangle {
                Layout.preferredWidth: Theme.leftRailWidth
                Layout.fillHeight: true
                Layout.leftMargin: 4
                Layout.rightMargin: 4
                Layout.topMargin: 2
                Layout.bottomMargin: 6
                radius: Theme.radiusSurface
                color: Theme.surface
                border.color: Theme.outline
                border.width: 1

                Flickable {
                    id: leftRailScroll
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    contentWidth: width - (leftRailVBar.visible ? leftRailVBar.width : 0)
                    contentHeight: leftRailContent.implicitHeight
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: false

                    onHeightChanged: contentY = Math.max(0, Math.min(contentY, Math.max(0, contentHeight - height)))
                    onContentHeightChanged: contentY = Math.max(0, Math.min(contentY, Math.max(0, contentHeight - height)))

                    WheelHandler {
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        enabled: leftRailScroll.contentHeight > leftRailScroll.height
                        onWheel: function(event) {
                            const dy = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y
                            if (dy !== 0) {
                                leftRailScroll.contentY = Math.max(0, Math.min(leftRailScroll.contentHeight - leftRailScroll.height, leftRailScroll.contentY - dy))
                                event.accepted = true
                            }
                        }
                    }

                    ScrollBar.vertical: ScrollBar {
                        id: leftRailVBar
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.right: parent.right
                        width: 5
                        padding: 0
                        policy: leftRailScroll.contentHeight > leftRailScroll.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                        visible: leftRailScroll.contentHeight > leftRailScroll.height
                        interactive: visible
                        contentItem: Rectangle {
                            implicitWidth: 3
                            radius: 1.5
                            color: leftRailVBar.pressed ? Theme.textSecondary : Theme.textTertiary
                            opacity: leftRailVBar.visible ? 0.55 : 0.0
                        }
                        background: Item {}
                    }

                    ColumnLayout {
                        id: leftRailContent
                        width: leftRailScroll.contentWidth
                        spacing: 0

                        ToolPanel {
                            Layout.fillWidth: true
                            embeddedInRail: true
                            sketch: window.activeSketch
                            win: window
                            currentTool: activeCanvas ? activeCanvas.currentTool : "SELECT"
                            onToolSelected: (toolId) => window.selectTool(toolId)
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            Layout.leftMargin: 8
                            Layout.rightMargin: 8
                            color: Theme.outline
                        }

                        AtomBar {
                            Layout.fillWidth: true
                            embeddedInRail: true
                            currentTool: activeCanvas ? activeCanvas.currentTool : "SELECT"
                            onToolSelected: (id) => window.selectTool(id)
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // Top Ruler
                Item {
                    id: topRulerSlot
                    visible: window.rulersVisible
                    Layout.fillWidth: true
                    Layout.preferredHeight: window.rulersVisible ? 24 : 0
                    Layout.leftMargin: window.rulersVisible ? 24 : 0 // Align with the left ruler width
                    onWidthChanged: Qt.callLater(topRuler.syncGeometry)
                    onHeightChanged: Qt.callLater(topRuler.syncGeometry)
                    onXChanged: Qt.callLater(topRuler.syncGeometry)
                    onYChanged: Qt.callLater(topRuler.syncGeometry)

                    // Ruler units label in the 24px corner above leftRuler.
                    Text {
                        text: "cm"
                        x: -20
                        y: 6
                        color: Theme.rulerColor
                        font { pixelSize: Theme.fontSizeCaption; family: Theme.fontMono }
                    }

                    Canvas {
                        id: topRuler
                        antialiasing: true
                        Accessible.role: Accessible.Graphic
                        Accessible.name: "Horizontal ruler"

                        readonly property real dpr: Screen.devicePixelRatio || 1
                        property real scrollX: scrollView.contentItem.contentX
                        property real zoom: window.zoomLevel
                        property real docX: docRect.x
                        property var margins: window.pageMargins
                        property var pageMm: window.pageMm

                        readonly property real cmPixels: window.pixelsPerCm * zoom
                        readonly property real startX: docX - scrollX

                        function syncGeometry() {
                            const d = dpr
                            const origin = topRulerSlot.mapToItem(null, 0, 0)
                            const sx = Theme.snapSize(origin.x, d) - origin.x
                            const sy = Theme.snapSize(origin.y, d) - origin.y
                            const sw = Theme.snapSize(topRulerSlot.width, d)
                            const sh = Theme.snapSize(topRulerSlot.height, d)
                            if (x !== sx) x = sx
                            if (y !== sy) y = sy
                            if (width !== sw) width = sw
                            if (height !== sh) height = sh
                            requestPaint()
                        }

                        Screen.onDevicePixelRatioChanged: Qt.callLater(syncGeometry)
                        Component.onCompleted: Qt.callLater(syncGeometry)
                        Connections {
                            target: window
                            function onWidthChanged() { Qt.callLater(topRuler.syncGeometry) }
                            function onHeightChanged() { Qt.callLater(topRuler.syncGeometry) }
                        }
                        Connections {
                            target: Theme
                            function onCompactDensityChanged() { Qt.callLater(topRuler.syncGeometry) }
                            function onIsDarkChanged() { topRuler.requestPaint() }
                        }
                        Connections {
                            target: uiSettings
                            function onPanelStateChanged() { Qt.callLater(topRuler.syncGeometry) }
                            function onRibbonCollapsedChanged() { Qt.callLater(topRuler.syncGeometry) }
                        }

                        onScrollXChanged: requestPaint()
                        onZoomChanged: requestPaint()
                        onDocXChanged: requestPaint()
                        onWidthChanged: requestPaint()
                        onMarginsChanged: requestPaint()
                        onPageMmChanged: requestPaint()

                        onPaint: {
                            const d = dpr;
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.fillStyle = Theme.surface.toString();
                            ctx.fillRect(0, 0, width, height);
                            ctx.strokeStyle = Theme.rulerColor;
                            ctx.fillStyle = Theme.rulerColor;
                            ctx.lineWidth = 1 / d;
                            ctx.font = Theme.fontSizeCaption + "px " + Theme.fontMonoCss;
                            ctx.beginPath();

                            const mmStep = cmPixels < 8 ? 10 : (cmPixels < 20 ? 5 : 1);
                            for (let mm = -500; mm < 1500; mm += mmStep) {
                                const i = mm / 10.0;
                                const x = Theme.snapLine(startX + (i * cmPixels) - topRuler.x, d);
                                if (x < 0) continue;
                                if (x > width) break;

                                if (mm % 10 === 0) {
                                    ctx.moveTo(x, 0); ctx.lineTo(x, height);
                                    if (mm !== 0) ctx.fillText((mm / 10).toString(), x + 2, 10);
                                } else if (mm % 5 === 0) {
                                    ctx.moveTo(x, height/2); ctx.lineTo(x, height);
                                } else {
                                    ctx.moveTo(x, height - 5); ctx.lineTo(x, height);
                                }
                            }
                            ctx.stroke();

                            // Shade left and right margins (Paged mode only)
                            if (window.canvasMode !== "infinite") {
                                ctx.save();
                                ctx.globalAlpha = 0.15;
                                ctx.fillStyle = Theme.rulerColor;

                                const pWidthMm = window.pageMm.w;
                                const marginLeftPx = startX + (window.pageMargins.left * cmPixels);
                                const marginRightPx = startX + ((pWidthMm/10 - window.pageMargins.right) * cmPixels);
                                const pageWidthPx = startX + ((pWidthMm/10) * cmPixels);

                                const leftRectW = Math.max(0, Math.min(marginLeftPx, width));
                                ctx.fillRect(0, 0, leftRectW, height);

                                const rightRectX = Math.max(0, Math.min(marginRightPx, width));
                                const rightRectW = Math.max(0, Math.min(pageWidthPx, width) - rightRectX);
                                ctx.fillRect(rightRectX, 0, rightRectW, height);

                                ctx.restore();
                            }

                            const borderY = (Math.round(height * d) - 0.5) / d;
                            ctx.beginPath();
                            ctx.moveTo(0, borderY);
                            ctx.lineTo(width, borderY);
                            ctx.stroke();
                        }

                        MouseArea {
                            id: leftMarginDrag
                            visible: window.canvasMode !== "infinite"
                            width: 6
                            height: parent.height
                            x: parent.startX + (window.pageMargins.left * parent.cmPixels) - 3
                            y: 0
                            cursorShape: Qt.SizeHorCursor

                            property real dragStartX: 0
                            property real marginStartX: 0

                            onPressed: (mouse) => {
                                window._marginDragActive = true
                                window.captureMarginDragBase()
                                let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                dragStartX = parentPos.x
                                marginStartX = window.pageMargins.left
                            }

                            onPositionChanged: (mouse) => {
                                if (pressed) {
                                    let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                    let deltaX = parentPos.x - dragStartX
                                    let deltaCm = deltaX / parent.cmPixels
                                    let newMargin = marginStartX + deltaCm

                                    let pWidthCm = window.pageMm.w / 10
                                    let maxMargin = pWidthCm - window.pageMargins.right - 1.0
                                    newMargin = Math.max(0.0, Math.min(newMargin, maxMargin))

                                    let margins = {
                                        left: newMargin,
                                        right: window.pageMargins.right,
                                        top: window.pageMargins.top,
                                        bottom: window.pageMargins.bottom
                                    }
                                    window.pageMargins = margins
                                }
                            }
                            onReleased: window.endMarginDrag(true)
                            onCanceled: window.endMarginDrag(false)
                        }

                        MouseArea {
                            id: rightMarginDrag
                            visible: window.canvasMode !== "infinite"
                            width: 6
                            height: parent.height
                            x: {
                                let pWidthCm = window.pageMm.w / 10
                                return parent.startX + ((pWidthCm - window.pageMargins.right) * parent.cmPixels) - 3
                            }
                            y: 0
                            cursorShape: Qt.SizeHorCursor

                            property real dragStartX: 0
                            property real marginStartX: 0

                            onPressed: (mouse) => {
                                window._marginDragActive = true
                                window.captureMarginDragBase()
                                let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                dragStartX = parentPos.x
                                marginStartX = window.pageMargins.right
                            }

                            onPositionChanged: (mouse) => {
                                if (pressed) {
                                    let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                    let deltaX = parentPos.x - dragStartX
                                    let deltaCm = deltaX / parent.cmPixels
                                    let newMargin = marginStartX - deltaCm

                                    let pWidthCm = window.pageMm.w / 10
                                    let maxMargin = pWidthCm - window.pageMargins.left - 1.0
                                    newMargin = Math.max(0.0, Math.min(newMargin, maxMargin))

                                    let margins = {
                                        left: window.pageMargins.left,
                                        right: newMargin,
                                        top: window.pageMargins.top,
                                        bottom: window.pageMargins.bottom
                                    }
                                    window.pageMargins = margins
                                }
                            }
                            onReleased: window.endMarginDrag(true)
                            onCanceled: window.endMarginDrag(false)
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    // Left Ruler
                    Item {
                        id: leftRulerSlot
                        visible: window.rulersVisible
                        Layout.preferredWidth: window.rulersVisible ? 24 : 0
                        Layout.fillHeight: true
                        onWidthChanged: Qt.callLater(leftRuler.syncGeometry)
                        onHeightChanged: Qt.callLater(leftRuler.syncGeometry)
                        onXChanged: Qt.callLater(leftRuler.syncGeometry)
                        onYChanged: Qt.callLater(leftRuler.syncGeometry)

                        Canvas {
                            id: leftRuler
                            antialiasing: true
                            Accessible.role: Accessible.Graphic
                            Accessible.name: "Vertical ruler"

                            readonly property real dpr: Screen.devicePixelRatio || 1
                            property real scrollY: scrollView.contentItem.contentY
                            property real zoom: window.zoomLevel
                            property real docY: docRect.y
                            property var margins: window.pageMargins
                            property var pageMm: window.pageMm

                            readonly property real cmPixels: window.pixelsPerCm * zoom
                            readonly property real startY: docY - scrollY

                            function syncGeometry() {
                                const d = dpr
                                const origin = leftRulerSlot.mapToItem(null, 0, 0)
                                const sx = Theme.snapSize(origin.x, d) - origin.x
                                const sy = Theme.snapSize(origin.y, d) - origin.y
                                const sw = Theme.snapSize(leftRulerSlot.width, d)
                                const sh = Theme.snapSize(leftRulerSlot.height, d)
                                if (x !== sx) x = sx
                                if (y !== sy) y = sy
                                if (width !== sw) width = sw
                                if (height !== sh) height = sh
                                requestPaint()
                            }

                            Screen.onDevicePixelRatioChanged: Qt.callLater(syncGeometry)
                            Component.onCompleted: Qt.callLater(syncGeometry)
                            Connections {
                                target: window
                                function onWidthChanged() { Qt.callLater(leftRuler.syncGeometry) }
                                function onHeightChanged() { Qt.callLater(leftRuler.syncGeometry) }
                            }
                            Connections {
                                target: Theme
                                function onCompactDensityChanged() { Qt.callLater(leftRuler.syncGeometry) }
                                function onIsDarkChanged() { leftRuler.requestPaint() }
                            }
                            Connections {
                                target: uiSettings
                                function onPanelStateChanged() { Qt.callLater(leftRuler.syncGeometry) }
                                function onRibbonCollapsedChanged() { Qt.callLater(leftRuler.syncGeometry) }
                            }

                            onScrollYChanged: requestPaint()
                            onZoomChanged: requestPaint()
                            onDocYChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onMarginsChanged: requestPaint()
                            onPageMmChanged: requestPaint()

                            onPaint: {
                                const d = dpr;
                                const ctx = getContext("2d");
                                ctx.clearRect(0, 0, width, height);
                                ctx.fillStyle = Theme.surface.toString();
                                ctx.fillRect(0, 0, width, height);
                                ctx.strokeStyle = Theme.rulerColor;
                                ctx.fillStyle = Theme.rulerColor;
                                ctx.lineWidth = 1 / d;
                                ctx.font = Theme.fontSizeCaption + "px " + Theme.fontMonoCss;
                                ctx.beginPath();

                                const mmStep = cmPixels < 8 ? 10 : (cmPixels < 20 ? 5 : 1);
                                for (let mm = -500; mm < 1500; mm += mmStep) {
                                    const i = mm / 10.0;
                                    const y = Theme.snapLine(startY + (i * cmPixels) - leftRuler.y, d);
                                    if (y < 0) continue;
                                    if (y > height) break;

                                    if (mm % 10 === 0) {
                                        ctx.moveTo(0, y); ctx.lineTo(width, y);
                                        if (mm !== 0) ctx.fillText((mm / 10).toString(), 2, y + 10);
                                    } else if (mm % 5 === 0) {
                                        ctx.moveTo(width/2, y); ctx.lineTo(width, y);
                                    } else {
                                        ctx.moveTo(width - 5, y); ctx.lineTo(width, y);
                                    }
                                }
                                ctx.stroke();

                                // Shade top and bottom margins (Paged mode only)
                                if (window.canvasMode !== "infinite") {
                                    ctx.save();
                                    ctx.globalAlpha = 0.15;
                                    ctx.fillStyle = Theme.rulerColor;

                                    const pHeightMm = window.pageMm.h;
                                    const marginTopPx = startY + (window.pageMargins.top * cmPixels);
                                    const marginBottomPx = startY + ((pHeightMm/10 - window.pageMargins.bottom) * cmPixels);
                                    const pageHeightPx = startY + ((pHeightMm/10) * cmPixels);

                                    const topRectH = Math.max(0, Math.min(marginTopPx, height));
                                    ctx.fillRect(0, 0, width, topRectH);

                                    const bottomRectY = Math.max(0, Math.min(marginBottomPx, height));
                                    const bottomRectH = Math.max(0, Math.min(pageHeightPx, height) - bottomRectY);
                                    ctx.fillRect(0, bottomRectY, width, bottomRectH);

                                    ctx.restore();
                                }

                                const borderX = (Math.round(width * d) - 0.5) / d;
                                ctx.beginPath();
                                ctx.moveTo(borderX, 0);
                                ctx.lineTo(borderX, height);
                                ctx.stroke();
                            }

                            MouseArea {
                                id: topMarginDrag
                                visible: window.canvasMode !== "infinite"
                                width: parent.width
                                height: 6
                                x: 0
                                y: parent.startY + (window.pageMargins.top * parent.cmPixels) - 3
                                cursorShape: Qt.SizeVerCursor

                                property real dragStartY: 0
                                property real marginStartY: 0

                                onPressed: (mouse) => {
                                    window._marginDragActive = true
                                    window.captureMarginDragBase()
                                    let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                    dragStartY = parentPos.y
                                    marginStartY = window.pageMargins.top
                                }

                                onPositionChanged: (mouse) => {
                                    if (pressed) {
                                        let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                        let deltaY = parentPos.y - dragStartY
                                        let deltaCm = deltaY / parent.cmPixels
                                        let newMargin = marginStartY + deltaCm

                                        let pHeightCm = window.pageMm.h / 10
                                        let maxMargin = pHeightCm - window.pageMargins.bottom - 1.0
                                        newMargin = Math.max(0.0, Math.min(newMargin, maxMargin))

                                        let margins = {
                                            left: window.pageMargins.left,
                                            right: window.pageMargins.right,
                                            top: newMargin,
                                            bottom: window.pageMargins.bottom
                                        }
                                        window.pageMargins = margins
                                    }
                                }
                                onReleased: window.endMarginDrag(true)
                                onCanceled: window.endMarginDrag(false)
                            }

                            MouseArea {
                                id: bottomMarginDrag
                                visible: window.canvasMode !== "infinite"
                                width: parent.width
                                height: 6
                                x: 0
                                y: {
                                    const pHeightCm = window.pageMm.h / 10
                                    return parent.startY + ((pHeightCm - window.pageMargins.bottom) * parent.cmPixels) - 3
                                }
                                cursorShape: Qt.SizeVerCursor

                                property real dragStartY: 0
                                property real marginStartY: 0

                                onPressed: (mouse) => {
                                    window._marginDragActive = true
                                    window.captureMarginDragBase()
                                    let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                    dragStartY = parentPos.y
                                    marginStartY = window.pageMargins.bottom
                                }

                                onPositionChanged: (mouse) => {
                                    if (pressed) {
                                        let parentPos = mapToItem(parent, mouse.x, mouse.y)
                                        let deltaY = parentPos.y - dragStartY
                                        let deltaCm = deltaY / parent.cmPixels
                                        let newMargin = marginStartY - deltaCm

                                        let pHeightCm = window.pageMm.h / 10
                                        let maxMargin = pHeightCm - window.pageMargins.top - 1.0
                                        newMargin = Math.max(0.0, Math.min(newMargin, maxMargin))

                                        let margins = {
                                            left: window.pageMargins.left,
                                            right: window.pageMargins.right,
                                            top: window.pageMargins.top,
                                            bottom: newMargin
                                        }
                                        window.pageMargins = margins
                                    }
                                }
                                onReleased: window.endMarginDrag(true)
                                onCanceled: window.endMarginDrag(false)
                            }
                        }
                    }

                    // Plain Item as the RowLayout-managed cell (Layout.fillWidth/
                    // fillHeight live here), so scrollView and the empty-canvas
                    // overlay below can both anchors.fill: parent as ordinary
                    // siblings without QML's "anchors on a layout-managed item is
                    // undefined behavior" warning (confirmed hit when scrollView
                    // itself carried both the Layout.* properties and was the
                    // anchor target for a RowLayout-level sibling).
                    Item {
                        id: workspaceViewport
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                    ScrollView {
                        id: scrollView
                        anchors.fill: parent
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOn
                        ScrollBar.vertical.policy: ScrollBar.AlwaysOn
                        // ScrollView infers its scrollable extent from the content item's
                        // IMPLICIT size, but workspaceContent is a plain Item whose explicit
                        // width/height (below) never becomes implicitWidth/implicitHeight
                        // automatically (unlike Column/Row/Layout types). Without this, ScrollView
                        // thought content was always exactly viewport-sized -- the scrollbar thumb
                        // filled the whole track (nothing to grab) and wheel/drag scrolling did
                        // nothing. Same bug class already hit and fixed in components/
                        // StatusPlaceholder.qml; see also centerViewOnPage()'s own comment above,
                        // which worked around half of this same problem for a different call site.
                        contentWidth: workspaceContent.width
                        contentHeight: workspaceContent.height
                        // Mouse drags on the page belong to the canvas (draw, move, rotate,
                        // rubber-band). An interactive Flickable steals the pointer grab once a
                        // drag passes its threshold: the canvas got onCanceled mid-gesture and
                        // the page scrolled instead. Scrolling stays available through the
                        // scroll bars.
                        Component.onCompleted: scrollView.contentItem.interactive = false

                        Item {
                            id: workspaceContent
                            width: window.canvasMode === "infinite"
                                ? Math.max(0, workspaceViewport.width - scrollView.ScrollBar.vertical.width)
                                : Math.max(workspaceViewport.width - scrollView.ScrollBar.vertical.width, (docRect.width * window.zoomLevel) + 100)
                            height: window.canvasMode === "infinite"
                                ? Math.max(0, workspaceViewport.height - scrollView.ScrollBar.horizontal.height)
                                : Math.max(workspaceViewport.height - scrollView.ScrollBar.horizontal.height, (docRect.height * window.zoomLevel) + 100)

                            Rectangle {
                                anchors.fill: parent
                                color: window.canvasMode === "infinite" ? Theme.canvasPaperColor : Theme.workspaceBackground
                            }

                            Rectangle {
                                visible: window.canvasMode !== "infinite"
                                x: docRect.x + 2
                                y: docRect.y + 3
                                width: docRect.width * window.zoomLevel
                                height: docRect.height * window.zoomLevel
                                radius: 2
                                color: "#18000000"
                            }

                            Rectangle {
                                id: docRect
                                width: window.canvasMode === "infinite"
                                    ? Math.max(1, Math.round(workspaceContent.width / Math.max(0.01, window.zoomLevel)))
                                    : Math.round(window.pageMm.w * window.pixelsPerCm / 10)
                                height: window.canvasMode === "infinite"
                                    ? Math.max(1, Math.round(workspaceContent.height / Math.max(0.01, window.zoomLevel)))
                                    : Math.round(window.pageMm.h * window.pixelsPerCm / 10)
                                color: Theme.canvasPaperColor
                                border.color: Theme.canvasPageBorderColor
                                border.width: window.canvasMode === "infinite" ? 0 : 1
                                scale: window.zoomLevel
                                transformOrigin: Item.TopLeft
                                
                                x: window.canvasMode === "infinite" ? 0 : Math.max(50, (parent.width - (width * window.zoomLevel)) / 2)
                                y: window.canvasMode === "infinite" ? 0 : 50

                                Repeater {
                                    id: canvasRepeater
                                    model: DocumentManager.docIds
                                    anchors.fill: parent

                                    ChemCanvas {
                                        id: canvasInstance
                                        required property int modelData
                                        anchors.fill: parent
                                        visible: modelData === DocumentManager.activeDocId
                                        sketch: DocumentManager.documentFor(modelData)
                                        viewportItem: scrollView
                                        viewportScrollX: scrollView.contentItem ? scrollView.contentItem.contentX : 0
                                        viewportScrollY: scrollView.contentItem ? scrollView.contentItem.contentY : 0
                                        viewportZoom: window.zoomLevel

                                        onIsDirtyChanged: {
                                            var d = window.dirtyDocs
                                            d[modelData] = isDirty
                                            window.dirtyDocs = d
                                            if (isDirty && AppPreferencesService.autoSaveSavedFilesInPlace) {
                                                window._inPlaceAutoSaveFailures = 0
                                                window._pendingInPlaceAutoSave = true
                                                inPlaceAutoSaveTimer.restart()
                                            }
                                        }
                                        onIsEditingTextChanged: {
                                            if (!isEditingText && window._pendingInPlaceAutoSave) {
                                                window._retryPendingAutoSaveIfIdle()
                                            }
                                        }
                                        onIsEditingFormulaChanged: {
                                            if (!isEditingFormula && window._pendingInPlaceAutoSave) {
                                                window._retryPendingAutoSaveIfIdle()
                                            }
                                        }
                                        onCopyImageFailed: window.reportCopyImage()
                                        Component.onCompleted: {
                                            if (modelData === DocumentManager.activeDocId) window.activeCanvas = canvasInstance
                                        }

                                        onAtomPropertiesRequested: (atomId) => {
                                            if (canvasInstance.sketch) canvasInstance.sketch.requestAtomProperties(atomId)
                                        }

                                        onTextEditRequested: (textId, content, chemX, chemY, isBold, isItalic) => {
                                            const existing = (textId >= 0) ? canvasInstance.findTextPrim(textId) : null
                                            taskDialogsGroup.textDialog.textId = textId
                                            taskDialogsGroup.textDialog.chemX = existing ? existing.x : chemX
                                            taskDialogsGroup.textDialog.chemY = existing ? existing.y : chemY
                                            taskDialogsGroup.textDialog.inputText = existing ? String(existing.content || "") : content
                                            taskDialogsGroup.textDialog.isBold = existing ? !!existing.bold : !!isBold
                                            taskDialogsGroup.textDialog.isItalic = existing ? !!existing.italic : !!isItalic
                                            taskDialogsGroup.textDialog.isUnderline = existing ? !!existing.underline : false
                                            taskDialogsGroup.textDialog.fontFamily = (existing && existing.fontFamily) ? existing.fontFamily : ""
                                            taskDialogsGroup.textDialog.fontSize = (existing && existing.fontSize > 0) ? existing.fontSize : 0
                                            taskDialogsGroup.textDialog.textColor = (existing && existing.color) ? existing.color : ""
                                            taskDialogsGroup.textDialog.textAlign = (existing && existing.align) ? existing.align : "left"
                                            taskDialogsGroup.textDialog.open()
                                        }
                                        onImageInsertRequested: (cx, cy) => {
                                            fileDialogsGroup.imageFileDialog.chemX = cx
                                            fileDialogsGroup.imageFileDialog.chemY = cy
                                            fileDialogsGroup.imageFileDialog.open()
                                        }

                                        Connections {
                                            target: canvasInstance.sketch
                                            function onStateUpdated(state, selection, dirty, undoState, redoState, result) {
                                                if (dirty && AppPreferencesService.autoSaveSavedFilesInPlace &&
                                                    result !== "selectionOnly" && result !== "stereoUpdated" && result !== "checkUpdated") {
                                                    window._inPlaceAutoSaveFailures = 0
                                                    window._pendingInPlaceAutoSave = true
                                                    inPlaceAutoSaveTimer.restart()
                                                }
                                            }
                                            function onStructureReady(reqId, data) {
                                                if (reqId === "autosave") {
                                                    // Writes the recovery copy for this tab, active or not.
                                                    const appData = StandardPaths.writableLocation(StandardPaths.AppDataLocation)
                                                    const rid = DocumentManager.recoveryIdFor(canvasInstance.modelData)
                                                    const newCopy = appData + "/recovery/autosave_" + rid + ".qtsketch"
                                                    const wroteOk = !!data && data.length > 0 && fileIO.write(newCopy, data)
                                                    // Retire the stale pre-restore recovery file for this exact
                                                    // document only if its replacement copy actually landed on disk.
                                                    const stalePath = window._pendingRecoveryCleanup[canvasInstance.modelData]
                                                    if (wroteOk && stalePath) {
                                                        delete window._pendingRecoveryCleanup[canvasInstance.modelData]
                                                        if (newCopy !== stalePath) fileIO.remove(stalePath)
                                                    }
                                                } else if (reqId === "autosave_template") {
                                                    window._finishTemplateSave(data)
                                                }
                                            }
                                        }
                                    }
                                }

                                Connections {
                                    target: DocumentManager
                                    function onDocIdsChanged() {
                                        const live = ({})
                                        const ids = DocumentManager.docIds || []
                                        for (let i = 0; i < ids.length; ++i) live[ids[i]] = true
                                        let removedPath = false
                                        for (const k in docFilePaths) { if (!live[k]) { delete docFilePaths[k]; removedPath = true } }
                                        for (const k in docDiskFingerprints) { if (!live[k]) delete docDiskFingerprints[k] }
                                        for (const k in _autoSaveConflictWarned) { if (!live[k]) delete _autoSaveConflictWarned[k] }
                                        const nextDirty = ({})
                                        for (const k in dirtyDocs) { if (live[k] && dirtyDocs[k]) nextDirty[k] = true }
                                        dirtyDocs = nextDirty
                                        if (removedPath) window.recordSessionFilesForRestore()
                                    }
                                    function onActiveDocIdChanged() {
                                        for (var i = 0; i < canvasRepeater.count; i++) {
                                            var item = canvasRepeater.itemAt(i)
                                            if (item && item.modelData === DocumentManager.activeDocId) {
                                                window.activeCanvas = item
                                            }
                                        }
                                    }
                                }

                            }
                        }
                    }

                    // A true sibling of scrollView (not a child of docRect, and not
                    // placed inside scrollView's own content either, to avoid
                    // relying on how ScrollView handles extra non-Flickable
                    // children), both anchors.fill: parent within the wrapper Item
                    // above. docRect is the full, zoomable/scrollable page (794x1123
                    // at 100% for A4) -- centering on IT places the hint at the
                    // page's true center, which sits below the visible viewport at
                    // default scroll/zoom (confirmed empirically: a debug marker
                    // centered on docRect rendered well below the on-screen page
                    // area). Filling the wrapper instead overlays it exactly on the
                    // visible viewport, independent of zoom/scroll, and being
                    // declared after scrollView here means it paints on top at the
                    // same default z.
                    Item {
                        anchors.fill: parent
                        StatusPlaceholder {
                            anchors.centerIn: parent
                            visible: !!(window.activeCanvas && !window.canvasHasAnyContent(window.activeSketch))
                            mode: "empty"
                            message: "Empty Canvas"
                            detail: "Select a tool on the left to start drawing,\nor drop a molecule file here"
                        }
                    }
                    } // end wrapper Item
                }
            }

            // Thin separator (hidden when the docked panel is collapsed/floating --
            // there's nothing for it to separate from in that state).
            Rectangle {
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                color: Theme.outline
                visible: uiSettings.panelState === "docked"
            }

            PropertyPanel {
                id: propPanel
                Layout.preferredWidth: uiSettings.panelState === "docked" ? Theme.propertyPanelWidth : 0
                Layout.fillHeight: true
                visible: uiSettings.panelState === "docked"
                canvas: activeCanvas
                win: window
            }

            // Slim re-expand tab, shown only when the panel isn't docked (covers
            // both "collapsed" and, once Task 4 lands, "floating").
            Rectangle {
                Layout.preferredWidth: 20
                Layout.fillHeight: true
                visible: uiSettings.panelState !== "docked"
                color: Theme.surface

                Text {
                    anchors.centerIn: parent
                    text: Theme.icon(0xE76B, 0xF0141)
                    font { family: Theme.fontIcons; pixelSize: 11 }
                    color: Theme.textSecondary
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: uiSettings.panelState = "docked"
                }
            }
        }

        // Resizable splitter + bottom-docked editable Reaction Stoichiometry panel
        Rectangle {
            visible: window.stoichiometryPanelVisible
            Layout.fillWidth: true
            Layout.preferredHeight: 5
            color: stoichSplitterMouse.containsMouse || stoichSplitterMouse.pressed ? Theme.accent : Theme.outline

            MouseArea {
                id: stoichSplitterMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeVerCursor
                property real startGlobalY: 0
                property real startHeight: 230
                onPressed: function(mouse) {
                    startGlobalY = mapToItem(null, 0, mouse.y).y
                    startHeight = window.stoichiometryPanelHeight
                }
                onPositionChanged: function(mouse) {
                    if (!pressed) return
                    const curY = mapToItem(null, 0, mouse.y).y
                    const delta = startGlobalY - curY
                    const otherH = (window.msPanelVisible ? window.msPanelHeight : 0) +
                                   (window.biopolymerWorkspaceVisible ? window.biopolymerWorkspaceHeight : 0)
                    const maxH = Math.min(window.height * 0.55, window.height - otherH - 260)
                    window.stoichiometryPanelHeight = Math.max(160, Math.min(maxH, startHeight + delta))
                }
            }
        }

        StoichiometryPanel {
            id: stoichiometryPanel
            visible: window.stoichiometryPanelVisible
            onVisibleChanged: if (visible) { window.msPanelVisible = false; window.biopolymerWorkspaceVisible = false }
            Layout.fillWidth: true
            Layout.preferredHeight: window.stoichiometryPanelVisible ? window.stoichiometryPanelHeight : 0
            sketch: window.activeSketch
            win: window
            onCloseRequested: window.stoichiometryPanelVisible = false
        }

        // Resizable splitter + per-document Mass Spectrometry docked viewer
        Rectangle {
            visible: window.msPanelVisible
            Layout.fillWidth: true
            Layout.preferredHeight: 5
            color: msSplitterMouse.containsMouse || msSplitterMouse.pressed ? Theme.accent : Theme.outline

            MouseArea {
                id: msSplitterMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeVerCursor
                property real startGlobalY: 0
                property real startHeight: 270
                onPressed: function(mouse) {
                    startGlobalY = mapToItem(null, 0, mouse.y).y
                    startHeight = window.msPanelHeight
                }
                onPositionChanged: function(mouse) {
                    if (!pressed) return
                    const curY = mapToItem(null, 0, mouse.y).y
                    const delta = startGlobalY - curY
                    const otherH = (window.stoichiometryPanelVisible ? window.stoichiometryPanelHeight : 0) +
                                   (window.biopolymerWorkspaceVisible ? window.biopolymerWorkspaceHeight : 0)
                    const maxH = Math.min(window.height * 0.65, window.height - otherH - 260)
                    window.msPanelHeight = Math.max(170, Math.min(maxH, startHeight + delta))
                }
            }
        }

        MSPanel {
            id: msPanel
            visible: window.msPanelVisible
            onVisibleChanged: if (visible) { window.stoichiometryPanelVisible = false; window.biopolymerWorkspaceVisible = false }
            Layout.fillWidth: true
            Layout.preferredHeight: window.msPanelVisible ? window.msPanelHeight : 0
            sketch: window.activeSketch
            onImportRequested: fileDialogsGroup.msOpenDialog.open()
            onExportRequested: fileDialogsGroup.msExportDialog.open()
            onCloseRequested: window.msPanelVisible = false
        }

        // Resizable splitter + Fluent 2 Biopolymer Workspace pane (M4)
        Rectangle {
            visible: window.biopolymerWorkspaceVisible
            Layout.fillWidth: true
            Layout.preferredHeight: 5
            color: bioSplitterMouse.containsMouse || bioSplitterMouse.pressed ? Theme.accent : Theme.outline

            MouseArea {
                id: bioSplitterMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeVerCursor
                property real startGlobalY: 0
                property real startHeight: 260
                onPressed: function(mouse) {
                    startGlobalY = mapToItem(null, 0, mouse.y).y
                    startHeight = window.biopolymerWorkspaceHeight
                }
                onPositionChanged: function(mouse) {
                    if (!pressed) return
                    const curY = mapToItem(null, 0, mouse.y).y
                    const delta = startGlobalY - curY
                    const otherH = (window.stoichiometryPanelVisible ? window.stoichiometryPanelHeight : 0) +
                                   (window.msPanelVisible ? window.msPanelHeight : 0)
                    const maxH = Math.min(window.height * 0.65, window.height - otherH - 260)
                    window.biopolymerWorkspaceHeight = Math.max(190, Math.min(maxH, startHeight + delta))
                }
            }
        }

        BiopolymerWorkspacePane {
            id: biopolymerWorkspacePane
            visible: window.biopolymerWorkspaceVisible
            onVisibleChanged: if (visible) { window.stoichiometryPanelVisible = false; window.msPanelVisible = false }
            Layout.fillWidth: true
            Layout.preferredHeight: window.biopolymerWorkspaceVisible
                ? (biopolymerWorkspacePane.drawerOpen
                   ? Math.min(Math.max(330, window.biopolymerWorkspaceHeight, biopolymerWorkspacePane.implicitHeight),
                              Math.max(330, window.height - 220))
                   : window.biopolymerWorkspaceHeight)
                : 0
            sketch: window.activeSketch
            win: window
            onCloseRequested: window.biopolymerWorkspaceVisible = false
            onImportCommitted: function(mode, sourceUrl, newTabId) {
                if (mode === "replace" && DocumentManager.activeDocId >= 0) {
                    window.clearDocSaveAssociation(DocumentManager.activeDocId)
                }
                if (sourceUrl && sourceUrl.toString() !== "") {
                    const targetDocId = (mode === "open_as_new" && newTabId >= 0) ? newTabId : DocumentManager.activeDocId
                    if (targetDocId >= 0) {
                        window.setImportedDocTitle(targetDocId, sourceUrl)
                    }
                }
            }
        }

        // Bottom bar: quick-atom picker + status/zoom controls, merged into
        // one row (was two stacked bars costing ~80px combined; see
        // docs/superpowers/specs/2026-10-06-layout-space-maximization-design.md).
        // Tall enough to actually contain a standard-height control plus its
        // padding; at a tighter fixed height the controls inside were
        // squeezed, which is what made the zoom handle read as oversized.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.controlHeight + 6
            color: Theme.background

            Rectangle {
                anchors.top: parent.top
                width: parent.width
                height: 1
                color: Theme.outline
            }

            RowLayout {
                anchors {
                    left: parent ? parent.left : undefined
                    right: parent ? parent.right : undefined
                    leftMargin: 10
                    rightMargin: 16
                    verticalCenter: parent ? parent.verticalCenter : undefined
                }
                spacing: Theme.spacingMedium

                Text {
                    id: statusToolText
                    text: activeCanvas ? ToolLabels.label(activeCanvas.currentTool) : "No document"
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 16
                    Layout.alignment: Qt.AlignVCenter
                    color: Theme.outline
                    visible: statusCountsText.visible
                }

                // text: bindings evaluate even while visible is false, so every
                // dereference below stays guarded down to the leaf array.
                Text {
                    id: statusCountsText
                    visible: !!(activeSketch && activeSketch.primitives && activeSketch.primitives.atoms && activeSketch.primitives.bonds)
                    text: {
                        if (!activeSketch || !activeSketch.primitives || !activeSketch.primitives.atoms || !activeSketch.primitives.bonds) return ""
                        const na = activeSketch.primitives.atoms.length
                        const nb = activeSketch.primitives.bonds.length
                        return na + (na === 1 ? " atom" : " atoms") + " \u00b7 " + nb + (nb === 1 ? " bond" : " bonds")
                    }
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 16
                    Layout.alignment: Qt.AlignVCenter
                    color: Theme.outline
                    visible: statusSelectionText.visible
                }

                Text {
                    id: statusSelectionText
                    visible: !!(activeSketch && activeSketch.selection && Selection.totalCount(activeSketch) > 0)
                    text: {
                        const sel = activeSketch ? activeSketch.selection : null
                        if (!sel) return ""
                        const na = sel.atom_ids ? sel.atom_ids.length : 0
                        const nb = sel.bond_ids ? sel.bond_ids.length : 0
                        const rest = Selection.totalCount(activeSketch) - na - nb
                        let parts = na + (na === 1 ? " atom, " : " atoms, ") + nb + (nb === 1 ? " bond" : " bonds") + " selected"
                        if (rest > 0) parts += " +" + rest
                        return parts
                    }
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }

                Rectangle {
                    visible: !!(activeSketch && activeSketch.primitives && activeSketch.primitives.atoms && activeSketch.primitives.atoms.length > 0 && statusIssueBadge.issueCount === 0 && !propUpdateTimer.running && window._checkedDocId === DocumentManager.activeDocId && window._checkedRev === window._activeEditRev && window._checkedConfigRev === window._validationConfigRev && window._checkedValid)
                    Layout.preferredWidth: validRow.implicitWidth + 8
                    Layout.preferredHeight: 20
                    Layout.alignment: Qt.AlignVCenter
                    color: "transparent"

                    RowLayout {
                        id: validRow
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            text: "\u2713"
                            color: Theme.success
                            font { pixelSize: Theme.fontSizeCaption; bold: true; family: Theme.fontFamily }
                        }
                        Text {
                            text: "Valid"
                            color: Theme.success
                            font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                        }
                    }
                }

                Rectangle {
                    id: statusIssueBadge
                    property int issueCount: {
                        const checkStereoOn = AppPreferencesService.checkStereo;
                        if (!activeSketch || !activeSketch.primitives) return 0;
                        let count = 0;
                        if (activeSketch.primitives.atoms) {
                            for (let i = 0; i < activeSketch.primitives.atoms.length; i++) {
                                if (activeSketch.primitives.atoms[i].checkWarning) count++;
                            }
                        }
                        if (activeSketch.primitives.bonds) {
                            for (let j = 0; j < activeSketch.primitives.bonds.length; j++) {
                                if (activeSketch.primitives.bonds[j].checkWarning ||
                                    (checkStereoOn && activeSketch.primitives.bonds[j].invalidStereo)) count++;
                            }
                        }
                        return count;
                    }
                    visible: issueCount > 0
                    Layout.preferredWidth: issueRow.implicitWidth + 12
                    Layout.preferredHeight: 20
                    Layout.alignment: Qt.AlignVCenter
                    radius: 10
                    color: Theme.error

                    RowLayout {
                        id: issueRow
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            // Segoe Fluent Icons: Warning (U+E7BA). Built from a
                            // char code rather than pasted inline — private-use
                            // codepoints do not survive every editing path.
                            text: Theme.icon(0xE7BA, 0xF0026)
                            color: Theme.badgeText
                            font { family: Theme.fontIcons; pixelSize: 12 }
                        }
                        Text {
                            text: parent.parent.issueCount + (parent.parent.issueCount === 1 ? " issue" : " issues")
                            color: Theme.badgeText
                            font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            // Re-expand the Properties panel if it's collapsed/floating --
                            // wired in Task 3/4; a no-op here if already docked.
                            if (typeof uiSettings !== "undefined" && uiSettings.panelState !== "docked") {
                                uiSettings.panelState = "docked"
                            }
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                // Strict Offline Mode lock badge
                AbstractButton {
                    id: offlineBadgeBtn
                    visible: AppPreferencesService.strictOfflineMode
                    Layout.preferredWidth: offlineBadgeRow.implicitWidth + 12
                    Layout.preferredHeight: 20
                    Layout.alignment: Qt.AlignVCenter
                    padding: 0
                    focusPolicy: Qt.TabFocus
                    hoverEnabled: true
                    Accessible.role: Accessible.Button
                    Accessible.name: "Strict Offline Mode — open Privacy & Network options"
                    Keys.onReturnPressed: (event) => { window.openAppOptions(3); event.accepted = true }
                    Keys.onEnterPressed: (event) => { window.openAppOptions(3); event.accepted = true }
                    onClicked: window.openAppOptions(3)

                    background: Rectangle {
                        radius: 10
                        color: offlineBadgeBtn.hovered ? Theme.hover : Theme.accentLight
                        border.color: Theme.accent
                        border.width: offlineBadgeBtn.activeFocus ? 2 : 1
                    }

                    contentItem: RowLayout {
                        id: offlineBadgeRow
                        spacing: 4
                        Item { Layout.preferredWidth: 4 }
                        Text {
                            text: Theme.icon(0xE72E, 0xF033E)
                            color: Theme.accent
                            font { family: Theme.fontIcons; pixelSize: 11 }
                        }
                        Text {
                            text: "Strict Offline"
                            color: Theme.accent
                            font { pixelSize: Theme.fontSizeCaption; bold: true; family: Theme.fontFamily }
                        }
                        Item { Layout.preferredWidth: 4 }
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.NoButton
                        cursorShape: Qt.PointingHandCursor
                    }

                    ToolTip.text: "Strict Offline Mode is active — click or press Enter to open Privacy & Network options"
                    ToolTip.visible: offlineBadgeBtn.hovered
                    ToolTip.delay: 500
                }

                Text {
                    text: {
                        const lbl = PageSizes.label(window.pageMm.w, window.pageMm.h)
                        const named = PageSizes.nameFor(window.pageMm.w, window.pageMm.h) !== "" || PageSizes.nameFor(window.pageMm.h, window.pageMm.w) !== ""
                        return named ? (lbl + " (" + Math.round(window.pageMm.w) + " \u00d7 " + Math.round(window.pageMm.h) + " mm)") : lbl
                    }
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    Layout.rightMargin: 6
                }

                ToolButton {
                    // ViewAll (large cells) when compact is active, GridView
                    // (dense cells) when comfortable is — the icon shows the
                    // layout the click switches TO, matching the tooltip.
                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    text: Theme.icon(Theme.compactDensity ? 0xE8A9 : 0xF0E2, Theme.compactDensity ? 0xF0573 : 0xF0E6A)
                    font { family: Theme.fontIcons; pixelSize: Theme.iconSize }
                    implicitWidth: Theme.controlHeight
                    implicitHeight: Theme.controlHeight
                    Accessible.name: Theme.compactDensity ? "Switch to comfortable density" : "Switch to compact density"
                    onClicked: {
                        const next = !Theme.compactDensity
                        Theme.compactDensity = next
                        AppPreferencesService.compactDensity = next
                        uiSettings.compactDensityV2 = next
                    }
                    ToolTip.text: Theme.compactDensity ? "Switch to comfortable density" : "Switch to compact density"
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                }

                Text {
                    text: Math.round(window.zoomLevel * 100) + "%"
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeBody; bold: true; family: Theme.fontMono }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: window.zoomLevel = 1.0
                    }
                }

                ToolButton {
                    // Segoe Fluent Icons ZoomOut (U+E71F). Explicit side paddings = 0 prevent
                    // FluentWinUI3's default 11px horizontal ToolButton padding from
                    // shrinking contentItem below the 16px glyph width and eliding it.
                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    text: Theme.icon(0xE71F, 0xF06EC)
                    font { family: Theme.fontIcons; pixelSize: Theme.iconSize }
                    implicitWidth: Theme.controlHeight
                    implicitHeight: Theme.controlHeight
                    Accessible.name: "Zoom out"
                    onClicked: window.zoomLevel = Math.max(0.1, window.zoomLevel - 0.1)
                }

                Slider {
                    id: zoomSlider
                    from: 0.1
                    to: 3.0
                    Layout.preferredWidth: 120
                    Layout.preferredHeight: Theme.controlHeight
                    onMoved: window.zoomLevel = value
                    Binding on value {
                        value: window.zoomLevel
                        restoreMode: Binding.RestoreBinding
                    }
                }

                ToolButton {
                    // Segoe Fluent Icons ZoomIn (U+E8A3)
                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    text: Theme.icon(0xE8A3, 0xF06ED)
                    font { family: Theme.fontIcons; pixelSize: Theme.iconSize }
                    implicitWidth: Theme.controlHeight
                    implicitHeight: Theme.controlHeight
                    Accessible.name: "Zoom in"
                    onClicked: window.zoomLevel = Math.min(3.0, window.zoomLevel + 0.1)
                }
            }
        }
    }

    Window {
        id: floatingPropertyWindow
        title: "Properties"
        width: 280
        height: 420
        visible: uiSettings.panelState === "floating"
        flags: Qt.Window
        color: Theme.paneBackground

        palette.window: Theme.paneBackground
        palette.windowText: Theme.textPrimary
        palette.base: Theme.surface
        palette.alternateBase: Theme.paneBackground
        palette.text: Theme.textPrimary
        palette.button: Theme.paneBackground
        palette.buttonText: Theme.textPrimary
        palette.brightText: Theme.textPrimary
        palette.placeholderText: Theme.textTertiary
        palette.light: Theme.hover
        palette.mid: Theme.outline
        palette.dark: Theme.outline
        palette.accent: Theme.accent
        palette.highlight: Theme.accent
        palette.highlightedText: Theme.isDark ? "#0F1419" : "#FFFFFF"

        Component.onCompleted: {
            if (uiSettings.floatingPanelX < 0 || uiSettings.floatingPanelY < 0) return
            let fits = false
            for (const screen of Qt.application.screens) {
                if (uiSettings.floatingPanelX >= screen.virtualX &&
                    uiSettings.floatingPanelX < screen.virtualX + screen.width &&
                    uiSettings.floatingPanelY >= screen.virtualY &&
                    uiSettings.floatingPanelY < screen.virtualY + screen.height) {
                    fits = true
                    break
                }
            }
            if (fits) {
                x = uiSettings.floatingPanelX
                y = uiSettings.floatingPanelY
            } else {
                x = window.x + 40
                y = window.y + 40
            }
        }

        onXChanged: if (visible) { uiSettings.floatingPanelX = x }
        onYChanged: if (visible) { uiSettings.floatingPanelY = y }

        onClosing: function(closeEvent) {
            closeEvent.accepted = false
            uiSettings.panelState = "docked"
        }

        PropertyPanel {
            id: floatingPropPanel
            anchors.fill: parent
            canvas: activeCanvas
            win: window
            isFloating: true
        }
    }

    property url pendingSdfBatchUrl: ""
    property bool msPanelVisible: false
    property real msPanelHeight: 270
    property bool stoichiometryPanelVisible: false
    property real stoichiometryPanelHeight: 230
    property bool biopolymerWorkspaceVisible: false
    property real biopolymerWorkspaceHeight: 310

    function toggleBiopolymerWorkspace() {
        biopolymerWorkspaceVisible = !biopolymerWorkspaceVisible
    }

    function openBiopolymerWorkspace(drawerTab) {
        biopolymerWorkspaceVisible = true
        if (drawerTab && biopolymerWorkspacePane) {
            biopolymerWorkspacePane.openDrawerTab(drawerTab)
        }
    }
    property bool _forceOpenBatchPicker: false
    property string _pendingBatchAction: "scaffold"
    property var _pendingBatchLabels: []
    property var _pendingBatchGridMolfiles: []
    // used by dialogs/FileDialogs.qml: SDF data fields for Export Batch to File
    property string _pendingBatchPropsJson: ""
    // What the running batch tool leaves out ("" for nothing), shown with its result.
    property string _pendingBatchNote: ""
    property string _pendingRenderNote: ""
    function batchNoteSuffix() { return _pendingBatchNote ? " " + _pendingBatchNote : "" }
    property string pendingSimilarityRefMolfile: ""
    property var _rgroupPerMoleculeResults: []
    property var _rgroupResultsDocId: -1

    FileIO {
        id: fileIO
    }

    SdfRecordPicker {
        id: sdfRecordPicker
        onRecordChosen: function(index) {
            window.loadBatchRecord(index)
        }
        onFindScaffoldRequested: {
            if (!activeSketch || !window.beginJob()) return
            _pendingBatchAction = "scaffold"
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles")
            sdfRecordPicker.close()
        }
        onDecomposeRequested: {
            if (!activeSketch || !window.beginJob()) return
            _pendingBatchAction = "decompose"
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles")
            sdfRecordPicker.close()
        }
        onDecomposePerMoleculeRequested: {
            if (!activeSketch || !window.beginJob()) return
            _pendingBatchAction = "decompose_permolecule"
            // The tab that starts the job; results load only into this tab.
            window._rgroupResultsDocId = DocumentManager.activeDocId
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles")
            sdfRecordPicker.close()
        }
        onRankBySimilarityRequested: {
            if (!activeSketch || !window.beginJob()) return
            _pendingBatchAction = "similarity"
            window.pendingSimilarityRefMolfile = activeCanvas ? activeCanvas.getMolfile() : ""
            // A ranking of only some of the records would be misleading, so it takes them all.
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles", ["molecules"])
            sdfRecordPicker.close()
        }
        onAlignToScaffoldRequested: {
            if (!activeSketch || !window.beginJob()) return
            _pendingBatchAction = "align"
            // Realign needs one aligned structure per record, so send them all (not the first 500).
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles", ["all"])
        }
        onExportGridRequested: {
            _pendingBatchAction = "export_grid"
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles")
            sdfRecordPicker.close()
        }
        onExportBatchFileRequested: {
            _pendingBatchAction = "export_file"
            // A file export writes every record, not only the first 500 shown in the picker.
            if (activeSketch) activeSketch.sendCommand("getSdfBatchMolfiles", ["all"])
            sdfRecordPicker.close()
        }
    }

    SubstructureSearchPopup {
        id: smartsSearchPopup
        onSearchRequested: function(smarts) {
            if (!activeSketch) return
            window.pendingSmartsQuery = smarts
            activeSketch.requestSerialize("smarts_search")
        }
        onClearRequested: {
            if (activeSketch) activeSketch.sendCommand("selectSubstructureMatches", ["{\"matches\":[]}"])
        }
    }
    property string pendingSmartsQuery: ""
    property string pendingSimilarityRef: ""
    property double pendingIonizePh: 7.4

    function printToPdf() {
        if (!activeCanvas) return
        activeCanvas.commitInlineTextEdit()
        activeCanvas._commitNudge()
        fileDialogsGroup.pdfSaveDialog.open()
    }

    // Ordinary (single-structure) PDF/SVG/PNG export via the shared
    // ExportManager/RenderScene pipeline. `projectJson` is the full document
    // snapshot from the requestProjectSerialization("render_*") round-trip
    // (same schema ProjectFile saves to disk) -- this carries the document's
    // chemistry, drawing style, page settings AND extension data (text,
    // images, reaction arrows/pluses, multitail arrows, brackets) through to
    // the renderer, unlike a bare molfile which can only represent chemistry.
    function syncUiFromDocumentPageSettings(ps) {
        if (!ps) return
        const mode = (ps.canvasMode === "infinite") ? "infinite" : "paged"
        if (window.canvasMode !== mode) window.canvasMode = mode
        const w = ps.widthMm || 210
        const h = ps.heightMm || 297
        if (pageMm.w !== w || pageMm.h !== h) pageMm = { w: w, h: h }
        const cm = (mm) => (mm !== undefined ? mm : 20) / 10.0
        const m = { left: cm(ps.marginLeftMm), right: cm(ps.marginRightMm),
                    top: cm(ps.marginTopMm), bottom: cm(ps.marginBottomMm) }
        if (pageMargins.left !== m.left || pageMargins.right !== m.right ||
            pageMargins.top !== m.top || pageMargins.bottom !== m.bottom) pageMargins = m
    }

    function pageSettingsFromUi() {
        const cur = activeSketch ? activeSketch.getPageSettings() : ({})
        return {
            canvasMode: cur.canvasMode || window.canvasMode || "paged",
            widthMm: pageMm.w,
            heightMm: pageMm.h,
            marginLeftMm: pageMargins.left * 10,
            marginRightMm: pageMargins.right * 10,
            marginTopMm: pageMargins.top * 10,
            marginBottomMm: pageMargins.bottom * 10,
            gridVisible: !!cur.gridVisible,
            snapToGrid: !!cur.snapToGrid,
            gridSpacingMm: cur.gridSpacingMm > 0 ? cur.gridSpacingMm : 5.0
        }
    }
    // An empty tab that was never saved takes the stored page default (when preset uses A4).
    function initPageSettings() {
        if (!activeSketch) return
        const ps = activeSketch.getPageSettings()
        syncUiFromDocumentPageSettings(ps)
        const isDefaultA4 = (!ps || (ps.canvasMode !== "infinite" && Math.abs((ps.widthMm || 210) - 210) < 0.6 && Math.abs((ps.heightMm || 297) - 297) < 0.6))
        if (isDefaultA4) {
            pageMm = PageSizes.sizeMm(uiSettings.pageSize)
            activeSketch.syncPageSettingsDirect(pageSettingsFromUi())
            syncUiFromDocumentPageSettings(activeSketch.getPageSettings())
        }
        Theme.cpkColorsEnabled = !activeSketch.docMonochrome
    }
    function toggleDocumentCpkColors() {
        if (!activeSketch) {
            uiSettings.cpkColorsEnabled = !uiSettings.cpkColorsEnabled
            Theme.cpkColorsEnabled = uiSettings.cpkColorsEnabled
            return
        }
        const nextMono = !activeSketch.docMonochrome
        activeSketch.setDrawingStyle({
            colorMode: nextMono ? "monochrome" : "cpk",
            monochrome: nextMono
        })
        Theme.cpkColorsEnabled = !nextMono
    }
    // A change by the user (ruler margins, page-size box): one undo step, and the tab is modified.
    property bool _marginDragActive: false
    property var _marginDragBase: null
    function captureMarginDragBase() {
        _marginDragBase = activeSketch ? activeSketch.getPageSettings() : null
    }
    function pageSettingsChangedFromDragBase(ps) {
        if (!ps || !_marginDragBase) return false
        return ps.widthMm !== _marginDragBase.widthMm ||
               ps.heightMm !== _marginDragBase.heightMm ||
               ps.marginLeftMm !== _marginDragBase.marginLeftMm ||
               ps.marginRightMm !== _marginDragBase.marginRightMm ||
               ps.marginTopMm !== _marginDragBase.marginTopMm ||
               ps.marginBottomMm !== _marginDragBase.marginBottomMm
    }
    function endMarginDrag(commit) {
        _marginDragActive = false
        _marginDragBase = null
        if (commit) commitPageSettings()
        if (activeSketch) syncUiFromDocumentPageSettings(activeSketch.getPageSettings())
    }
    function commitPageSettings() {
        if (activeSketch) activeSketch.setPageSettings(pageSettingsFromUi())
    }
    // used by PropertyPanel.qml
    function choosePageSize(name) {
        uiSettings.pageSize = name
        pageMm = PageSizes.sizeMm(name)
        commitPageSettings()
    }

    function exportCurrentDocument(projectJson, format) {
        if (activeCanvas) {
            activeCanvas.commitInlineTextEdit()
            activeCanvas._commitNudge()
        }
        if (!activeSketch) return
        if (!projectJson) {
            messageDialogsGroup.workerErrorDialog.errorText =
                "Export failed: could not serialize the current document."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return
        }
        ExportManager.exportProjectToFile(projectJson, window.pendingRenderUrl, format, {
            showExplicitH: activeSketch ? activeSketch.docShowExplicitH : false
        })
    }

    function reportCopyImage() {
        messageDialogsGroup.workerErrorDialog.errorText = "Copy as Image: nothing was copied. "
            + (canvasHasAnyContent(activeSketch) ? "The picture could not be drawn." : "The canvas is empty.")
        messageDialogsGroup.workerErrorDialog.severe = false
        messageDialogsGroup.workerErrorDialog.open()
    }

    Connections {
        target: ExportManager
        function onExportFinished(success, error) {
            // A successful export can still carry a note (e.g. some structures were skipped).
            if (!success || error) {
                messageDialogsGroup.workerErrorDialog.errorText =
                    success ? error : "Export failed: " + error
                messageDialogsGroup.workerErrorDialog.severe = false
                messageDialogsGroup.workerErrorDialog.open()
            }
        }
    }

    property url _pendingBioImportUrl: ""

    function inferFastaSeqType(text) {
        const lines = String(text || "").split(/\r?\n/)
        let letters = ""
        for (let i = 0; i < lines.length; ++i) {
            const trimmed = lines[i].trim()
            if (trimmed.startsWith(">") || trimmed.startsWith(";")) continue
            letters += trimmed.toUpperCase().replace(/[^A-Z]/g, "")
        }
        if (letters.length === 0) return "PEPTIDE"
        if (/^[ACGU]+$/.test(letters) && letters.indexOf("U") !== -1) return "RNA"
        if (/^[ACGTN]+$/.test(letters)) return "DNA"
        return "PEPTIDE"
    }

    // An empty result means the conversion failed; say so, or the user pastes stale text.
    function copyOrReport(what, text, why) {
        if (text) {
            TextFormatting.setCopiedTextAnnotation(null)
            indigoSvc.copyToClipboard(text)
            return
        }
        messageDialogsGroup.workerErrorDialog.errorText = "Copy " + what + ": nothing was copied. " +
            (why || "The structure could not be converted (an empty canvas, a reaction, or R-group or query features).")
        messageDialogsGroup.workerErrorDialog.severe = false
        messageDialogsGroup.workerErrorDialog.open()
    }

    // Opening a file must not replace unsaved work: when the active tab is dirty, or holds
    // content that was never saved, add a tab and return its id (-1 when the tab is reused).
    property int _tabBeforeOpen: -1
    function freshTabIfUnsaved() {
        const curId = DocumentManager.activeDocId
        window.flushPendingCanvasEdits(-1)
        if (dirtyDocs[curId] || (!docFilePaths[curId] && canvasHasAnyContent(activeSketch))) {
            _tabBeforeOpen = curId
            return window.addDocumentFlushed()
        }
        return -1
    }
    // The open failed: remove the tab added for it and return to the tab the user was in.
    function dropFreshTab(addedId) {
        if (addedId < 0) return
        window.flushPendingCanvasEdits(-1)
        if (!window.isReusableBlankTab(addedId)) return
        DocumentManager.closeDocument(addedId)
        delete docFilePaths[addedId]
        delete docDiskFingerprints[addedId]
        delete _autoSaveConflictWarned[addedId]
        delete docTitles[addedId]
        if (_tabBeforeOpen >= 0 && DocumentManager.documentFor(_tabBeforeOpen))
            DocumentManager.activeDocId = _tabBeforeOpen
    }

    // Loads one record of the batch held by the active tab. Unsaved work stays in its own tab,
    // which keeps the batch too; a record loaded here and not edited since is simply replaced.
    property var _batchRecordTab: null
    function loadBatchRecord(index) {
        const source = activeSketch
        if (!source) return
        const last = _batchRecordTab
        const replaceable = last && last.docId === DocumentManager.activeDocId && last.rev === source.editRevision()
        const addedId = replaceable ? -1 : freshTabIfUnsaved()
        if (addedId >= 0) activeSketch.copySdfBatchFrom(source)
        activeSketch.sendCommand("loadSdfBatchRecord", [index])
        if (addedId >= 0 && !canvasHasAnyContent(activeSketch)) {
            dropFreshTab(addedId)
            messageDialogsGroup.workerErrorDialog.errorText = "Record " + (index + 1) + " holds no structure. Your drawing was not changed."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return
        }
        _batchRecordTab = { docId: DocumentManager.activeDocId, rev: activeSketch.editRevision() }
    }

    // A second spectrum job cancels the first, so an import must not start during an export.
    function importSpectrum(fileUrl) {
        if (!activeSketch || !activeSketch.ms) return false
        if (activeSketch.ms.busy) {
            messageDialogsGroup.workerErrorDialog.errorText =
                "Another spectrum file is still being read or written. Try again when it finishes."
            messageDialogsGroup.workerErrorDialog.severe = false
            messageDialogsGroup.workerErrorDialog.open()
            return false
        }
        activeSketch.ms.importFromUrl(fileUrl)
        return true
    }

    function showOpenReadError(fileUrl) {
        const there = fileIO.exists(fileUrl)
        if (!there) removeRecentFile(fileUrl)
        messageDialogsGroup.workerErrorDialog.errorText =
            "Open failed: could not read " + fileUrl + (there
                ? ". The file exists but is empty, larger than the 50 MB limit, or not readable."
                : ". The file may be missing, empty, or inaccessible.")
        messageDialogsGroup.workerErrorDialog.severe = false
        messageDialogsGroup.workerErrorDialog.open()
    }

    function loadFromFile(fileUrl, silentReadError) {
        const fileStrEarly = fileUrl.toString().toLowerCase()
        if (fileStrEarly.endsWith(".mzml") || fileStrEarly.endsWith(".mgf") ||
            fileStrEarly.endsWith(".dta") || fileStrEarly.endsWith(".msp")) {
            window.msPanelVisible = true
            return importSpectrum(fileUrl)
        }
        if (refuseIfBusy()) return false
        if (fileStrEarly.endsWith(".rdf")) {
            pendingSdfBatchUrl = fileUrl
            window.isProcessing = true
            window.tagAsync("batch")
            indigoSvc.parseRdfBatch(fileUrl)
            return true
        } else if (fileStrEarly.endsWith(".smi") || fileStrEarly.endsWith(".smiles")) {
            pendingSdfBatchUrl = fileUrl
            window.isProcessing = true
            window.tagAsync("batch")
            indigoSvc.parseIndigoBatchFile(fileUrl, "smiles")
            return true
        } else if (fileStrEarly.endsWith(".cml")) {
            pendingSdfBatchUrl = fileUrl
            window.isProcessing = true
            window.tagAsync("batch")
            indigoSvc.parseIndigoBatchFile(fileUrl, "cml")
            return true
        } else if (fileStrEarly.endsWith(".cdx")) {
            pendingSdfBatchUrl = fileUrl
            window.isProcessing = true
            window.tagAsync("batch")
            indigoSvc.parseIndigoBatchFile(fileUrl, "cdx")
            return true
        } else if (fileStrEarly.endsWith(".rxn")) {
            const data = fileIO.read(fileUrl)
            if (data === "") {
                if (!silentReadError) showOpenReadError(fileUrl)
                return false
            }
            if (!activeSketch) return false
            const rxnTabId = window.freshTabIfUnsaved()
            const ok = activeSketch ? activeSketch.replaceWithReaction(data) : false
            if (!ok) window.dropFreshTab(rxnTabId)
            if (ok) {
                if (activeCanvas) activeCanvas.fitToMolecule()
                window.centerViewOnPage()
                setImportedDocTitle(DocumentManager.activeDocId, fileUrl)
                // Just read from disk: not unsaved work.
                if (activeCanvas) activeCanvas.setClean()
            } else {
                messageDialogsGroup.workerErrorDialog.errorText =
                    "Open Reaction: the file does not contain a valid reaction. The canvas was left unchanged."
                messageDialogsGroup.workerErrorDialog.severe = false
                messageDialogsGroup.workerErrorDialog.open()
            }
            return ok
        } else if (fileStrEarly.endsWith(".qtsketch") && activeSketch) {
            if (!fileIO.isReadableWithinLimit(fileUrl)) {
                if (!silentReadError) showOpenReadError(fileUrl)
                return false
            }
            const existingId = window.findOpenDocByUrl(fileUrl)
            if (existingId >= 0 && existingId !== DocumentManager.activeDocId) {
                DocumentManager.activeDocId = existingId
                return true
            }
            const preLoadFp = fileIO.fileFingerprint(fileUrl)
            const addedId = window.freshTabIfUnsaved()
            const diag = activeSketch ? activeSketch.loadProjectWithDiagnostics(fileUrl) : { ok: false, error: "No active document.", chemistryRecoverable: false }
            const loaded = !!diag.ok
            if (loaded) {
                window.syncUiFromDocumentPageSettings(activeSketch.getPageSettings())
                if (activeCanvas) activeCanvas.fitToMolecule()
                window.centerViewOnPage()
                setDocFile(DocumentManager.activeDocId, fileUrl, preLoadFp)
            } else {
                window.dropFreshTab(addedId)
                if (!silentReadError) {
                    if (diag.chemistryRecoverable) {
                        bioRecoveryDialog.pendingUrl = fileUrl
                        bioRecoveryDialog.errorText = diag.error || "Biopolymer metadata is incompatible or corrupted."
                        bioRecoveryDialog.open()
                    } else {
                        messageDialogsGroup.workerErrorDialog.errorText =
                            "Open failed: could not load the project file " + fileUrl +
                            (diag.error ? (" (" + diag.error + ")") : "") +
                            ". The previously open document is unchanged."
                        messageDialogsGroup.workerErrorDialog.severe = false
                        messageDialogsGroup.workerErrorDialog.open()
                    }
                }
            }
            return loaded
        }
        if (!fileIO.isReadableWithinLimit(fileUrl)) {
            if (!silentReadError) showOpenReadError(fileUrl)
            return false
        }
        const preReadFp = fileIO.fileFingerprint(fileUrl)
        const data = fileIO.read(fileUrl)
        if (data === "") {
            if (!silentReadError) showOpenReadError(fileUrl)
            return false
        }
        const fileStr = fileUrl.toString().toLowerCase()
        if (fileStr.endsWith(".fasta") || fileStr.endsWith(".fa")) {
            const rawType = window.inferFastaSeqType(data)
            const fallbackType = rawType === "DNA" ? "DNA" : (rawType === "RNA" ? "RNA" : "Peptide")
            window.openBiopolymerWorkspace("import")
            biopolymerWorkspacePane.openImportDraft(data, "FASTA", fallbackType, fileUrl)
            return true
        } else if (fileStr.endsWith(".helm")) {
            window.openBiopolymerWorkspace("import")
            biopolymerWorkspacePane.openImportDraft(data, "HELM", "Peptide", fileUrl)
            return true
        } else if (fileStr.endsWith(".idt")) {
            window.openBiopolymerWorkspace("import")
            biopolymerWorkspacePane.openImportDraft(data, "IDT", "DNA", fileUrl)
            return true
        } else {
            let fmt = "mol"
            if (fileStr.endsWith(".sdf")) fmt = "sdf"
            else if (fileStr.endsWith(".ket")) fmt = "ket"

            if (fmt === "sdf" && activeSketch) {
                pendingSdfBatchUrl = fileUrl
                window.isProcessing = true
                window.tagAsync("batch")
                indigoSvc.parseSdfBatch(data)
                return true
            } else if (activeCanvas) {
                const molTabId = window.freshTabIfUnsaved()
                if (!activeCanvas || !activeCanvas.loadStructure(fmt, data)) {
                    window.dropFreshTab(molTabId)
                    messageDialogsGroup.workerErrorDialog.errorText =
                        "Open failed: could not read a structure from " + fileUrl + "."
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                    return false
                }
                window.centerViewOnPage()
                setDocFile(DocumentManager.activeDocId, fileUrl, preReadFp)
                // Just read from disk: not unsaved work (undo still restores the old content).
                activeCanvas.setClean()
                return true
            }
        }
        return false
    }

    DropArea {
        anchors.fill: parent
        enabled: true
        onDropped: (drop) => {
            if (drop.hasUrls && drop.urls.length > 0) {
                loadFromFile(drop.urls[0])
                drop.accept()
            }
        }
    }

    PeriodicTablePopup {
        id: periodicTablePopup
        onElementSelected: (label) => {
            if (activeCanvas) activeCanvas.currentTool = "ATOM_" + label
        }
    }

    // Default Options shortcut: "Ctrl+,"
    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.options") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: window.openAppOptions(0)
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.load_smiles") : ""
        sequence: _seq
        enabled: _seq !== "" && !(window.activeCanvas && (window.activeCanvas.isEditingText || window.activeCanvas.isEditingFormula ||
                 (window.activeCanvas.selectedTextId >= 0 && _seq.toLowerCase() === "ctrl+i")))
        onActivated: taskDialogsGroup.smilesDialog.open()
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.biopolymer") : ""
        sequence: _seq
        enabled: _seq !== "" && !(window.activeCanvas && (window.activeCanvas.isEditingText || window.activeCanvas.isEditingFormula ||
                 (window.activeCanvas.selectedTextId >= 0 && _seq.toLowerCase() === "ctrl+b")))
        onActivated: window.toggleBiopolymerWorkspace()
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.spectrum_viewer") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: window.msPanelVisible = !window.msPanelVisible
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.new_doc") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: window.addDocumentFlushed()
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.save") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: window.saveActive(false)
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.save_as") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: window.saveActive(true)  // Save As: always prompt
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.open") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: fileDialogsGroup.openDialog.open()
    }

    Shortcut {
        sequence: "Ctrl+Shift+Z"
        enabled: !(ShortcutRegistry.revision >= 0 && ShortcutRegistry.checkConflict("app.redo", "Ctrl+Shift+Z").hasConflict)
        onActivated: if (activeCanvas) activeCanvas.redo()
    }

    Shortcut {
        readonly property string _seq: ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor("app.close_tab") : ""
        sequence: _seq
        enabled: _seq !== ""
        onActivated: {
            if (DocumentManager.docIds.length > 1) {
                window.flushPendingCanvasEdits(DocumentManager.activeDocId)
                if (window.dirtyDocs[DocumentManager.activeDocId]) {
                    window._pendingCloseDocId = DocumentManager.activeDocId
                    messageDialogsGroup.unsavedChangesDialog.open()
                } else {
                    DocumentManager.closeDocument(DocumentManager.activeDocId)
                }
            }
        }
    }

    RGroupPanel {
        id: rgroupPanel
        sketch: window.activeSketch
        canvas: window.activeCanvas
    }

    MessageDialog {
        id: bioRecoveryDialog
        property url pendingUrl: ""
        property string errorText: ""
        title: "Biopolymer Metadata Incompatible"
        buttons: MessageDialog.Yes | MessageDialog.Cancel
        text: errorText + "\n\nRecover chemistry only into a new tab?"
        onButtonClicked: function(button) {
            if (button === MessageDialog.Yes && activeSketch && pendingUrl.toString().length > 0) {
                const newId = activeSketch.recoverChemistryToNewTab(pendingUrl)
                if (newId >= 0) {
                    window.setImportedDocTitle(newId, pendingUrl)
                    if (activeCanvas) activeCanvas.fitToMolecule()
                    window.centerViewOnPage()
                } else {
                    messageDialogsGroup.workerErrorDialog.errorText =
                        "Chemistry recovery failed for " + pendingUrl + "."
                    messageDialogsGroup.workerErrorDialog.severe = false
                    messageDialogsGroup.workerErrorDialog.open()
                }
            }
        }
    }

    BiopolymerDialog {
        id: biopolymerDialog

        onPreviewSequenceViewRequested: function(seqType, text) {
            biopolymerDialog.close()
            window.openBiopolymerWorkspace("import")
            const fallbackType = seqType === "DNA" ? "DNA" : (seqType === "RNA" ? "RNA" : "Peptide")
            biopolymerWorkspacePane.openImportDraft(text, "Sequence", fallbackType)
        }

        onLoadRequested: function(format, seqType, text) {
            if (window.isProcessing) {
                biopolymerDialog.showLoadError("another structure job is still running. Try again when it finishes.")
                return
            }
            window._pendingBioImportUrl = ""
            window.isProcessing = true
            window.tagAsync("biopolymer")
            if      (format === "Sequence") indigoSvc.loadBioSequence(text, seqType)
            else if (format === "FASTA")    indigoSvc.loadBioFasta(text, seqType)
            else if (format === "HELM")     indigoSvc.loadBioHelm(text)
            else if (format === "IDT")      indigoSvc.loadBioIdt(text)
            else if (format === "AxoLabs")  indigoSvc.loadBioAxoLabs(text)
            else {
                window.isProcessing = false
                biopolymerDialog.showLoadError("Unsupported format: " + format)
            }
        }

        onExportRequested: function(format) {
            if (activeCanvas) {
                activeCanvas.commitInlineTextEdit()
                activeCanvas._commitNudge()
            }
            if (!activeSketch) return
            if      (format === "Sequence") activeSketch.requestSerialize("bio_seq")
            else if (format === "FASTA")    activeSketch.requestSerialize("bio_fasta")
            else if (format === "HELM")     activeSketch.requestSerialize("bio_helm")
            else if (format === "IDT")      activeSketch.requestSerialize("bio_idt")
            else if (format === "AxoLabs")  activeSketch.requestSerialize("bio_axolabs")
            else if (format === "PDF")      { biopolymerDialog.close(); fileDialogsGroup.pdfSaveDialog.open() }
            else if (format === "SVG")      { biopolymerDialog.close(); fileDialogsGroup.svgSaveDialog.open() }
        }
    }

    AtomPropertiesDialog {
        id: atomPropsDialog
        property int targetDocId: -1
        onPropertiesChanged: function(atomId, isotope, radical, valence) {
            let targetCanvas = null
            if (targetDocId >= 0) {
                for (let i = 0; i < canvasRepeater.count; ++i) {
                    const c = canvasRepeater.itemAt(i)
                    if (c && c.modelData === targetDocId) { targetCanvas = c; break }
                }
            } else {
                targetCanvas = activeCanvas
            }
            if (targetCanvas) {
                const flags = atomPropsDialog.lastChangeFlags || { isotope: true, radical: true, valence: true }
                targetCanvas.applyPropertyChange("atomProps", atomId, {
                    isotope: isotope,
                    radical: radical,
                    valence: valence,
                    changeIsotope: !!flags.isotope,
                    changeRadical: !!flags.radical,
                    changeValence: !!flags.valence
                })
            }
        }
    }

    FileDialogs {
        id: fileDialogsGroup
        win: window
    }
    TaskDialogs {
        id: taskDialogsGroup
        win: window
    }

    MessageDialogs {
        id: messageDialogsGroup
        win: window
    }

    property alias appOptionsDialog: appOptionsDialog

    SettingsDialogs {
        id: settingsDialogsGroup
        win: window
    }

    AppOptionsDialog {
        id: appOptionsDialog
        win: window
    }

    TemplateBrowserDialog {
        id: templateBrowserDialog
        win: window
        sketch: window.activeSketch
        currentTool: activeCanvas ? activeCanvas.currentTool : "SELECT"
        onTemplateSelected: (toolId) => window.selectTool(toolId)
    }

    function openTemplateBrowser(categoryName) {
        templateBrowserDialog.openCategory(categoryName || "")
    }

    // TaskDialog rather than a raw Dialog: TaskDialog already supplies
    // modal:true + anchors.centerIn:parent (components/TaskDialog.qml), which
    // this dialog was re-deriving by hand via explicit x/y bindings on
    // window.width/height -- every other dialog in the app goes through the
    // shared base, and this was the one exception.
    TaskDialog {
        id: userTemplateDialog
        title: "Save Template"
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Theme.dialogWidthSmall

        ColumnLayout {
            width: parent.width
            Label { text: "Template Name:" }
            TextField {
                id: templateNameInput
                Layout.fillWidth: true
                focus: true
                onAccepted: userTemplateDialog.accept()
            }
        }
        
        onAccepted: {
            if (window.activeSketch) {
                window._pendingTemplateName = templateNameInput.text
                window.activeSketch.requestSelectionStructure("autosave_template")
            }
        }
        onOpened: templateNameInput.text = ""
    }

    function saveSelectionAsTemplate() {
        if (!activeSketch) return
        userTemplateDialog.open()
    }

    property string _pendingTemplateName: ""

    function _finishTemplateSave(data) {
        if (!data || data === "") return
        var name = _pendingTemplateName
        if (!name) name = "Unnamed"
        window._userTemplates.push({ name: name, data: data })
        window.saveUserTemplates()
        // force property update
        var tmp = window._userTemplates
        window._userTemplates = []
        window._userTemplates = tmp
    }

    Popup {
        id: imageConfirmBanner
        parent: Overlay.overlay
        x: parent ? Math.round((parent.width - width) / 2) : 0
        y: parent ? (parent.height - height - 38) : 0
        width: Math.min((parent ? parent.width : window.width) - 40,
                        bannerLabelMetrics.advanceWidth + keepBannerBtn.implicitWidth + undoBannerBtn.implicitWidth + 110)
        height: 52
        padding: 0
        modal: false
        focus: false
        closePolicy: Popup.NoAutoClose

        property int targetDocId: -1
        property int expectedRev: -1
        property url pendingFileUrl
        property real chemX: 0
        property real chemY: 0

        TextMetrics {
            id: bannerLabelMetrics
            font: bannerText.font
            text: bannerText.text
        }

        background: Rectangle {
            color: Theme.surface
            radius: 4
            border.color: Theme.outline
            border.width: 1
        }

        function showBanner(warnings) {
            bannerText.text = "Recognized structure inserted (" + warnings + " warning" + (warnings === 1 ? "" : "s") + ")."
            bannerTimer.restart()
            open()
        }

        RowLayout {
            id: bannerRow
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 12
            anchors.topMargin: 8
            anchors.bottomMargin: 8
            spacing: 10
            Text {
                id: bannerText
                color: Theme.textPrimary
                font.pixelSize: Theme.fontSizeBody
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
                Layout.fillWidth: true
            }
            Button {
                id: keepBannerBtn
                text: "Keep"
                onClicked: { imageConfirmBanner.close(); bannerTimer.stop() }
            }
            Button {
                id: undoBannerBtn
                text: "Undo && use image instead"
                onClicked: {
                    imageConfirmBanner.close()
                    bannerTimer.stop()
                    let targetCanvas = null
                    for (let i = 0; i < canvasRepeater.count; i++) {
                        const c = canvasRepeater.itemAt(i)
                        if (c && c.modelData === imageConfirmBanner.targetDocId) { targetCanvas = c; break }
                    }
                    if (!targetCanvas || !targetCanvas.sketch) return
                    if (imageConfirmBanner.expectedRev >= 0 && targetCanvas.sketch.editRevision() !== imageConfirmBanner.expectedRev) return
                    targetCanvas.undo()
                    const dataUri = fileIO.readImageAsDataUri(imageConfirmBanner.pendingFileUrl)
                    if (dataUri !== "") {
                        targetCanvas.sketch.addImage(dataUri, imageConfirmBanner.chemX - 1.5, imageConfirmBanner.chemY - 1.5, 3.0, 3.0)
                    }
                }
            }
        }

        Timer {
            id: bannerTimer
            interval: 6000
            repeat: false
            onTriggered: imageConfirmBanner.close()
        }
    }
}
