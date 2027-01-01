import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import "js/TextFormatting.js" as TextFormatting
import "components"


Item {
    id: root
    anchors.fill: parent

    property real scale: 1.0
    property real offsetX: 0
    property real offsetY: 0
    property Item viewportItem: null
    property real viewportScrollX: 0
    property real viewportScrollY: 0
    property real viewportZoom: 1.0
    property real bondLength: (96.0 / 25.4) * docModelToMm
    // Single source of truth for the canvas<->chem scale factor (mirrors chem-core.js's
    // Scale.canvasToModel/modelToCanvas, which isn't reachable here since chem-core.js only
    // runs inside the Node.js worker process, not the QML engine).
    readonly property real chemScale: scale * bondLength

    // Bound by MainWindow's per-document Repeater to this canvas's V8Process instance.
    property var sketch: null
    // sketch.bondLength is a real NOTIFY-backed Q_PROPERTY (unlike
    // getDrawingStyle(), a plain invokable QML cannot track as a binding
    // dependency), so this re-evaluates after style changes, undo, redo,
    // and project load, not just when `sketch` itself is reassigned.
    readonly property real docBondLength: (sketch && sketch.bondLength > 0) ? sketch.bondLength : 1.5
    readonly property var docStyle: (sketch && sketch.drawingStyleMap) ? sketch.drawingStyleMap : ({})
    readonly property var docPage: (sketch && sketch.pageSettingsMap) ? sketch.pageSettingsMap : ({})
    readonly property real docModelToMm: (docStyle.modelToMmScale > 0) ? docStyle.modelToMmScale : (5.08 / 1.5)
    readonly property real ptToModel: (25.4 / 72.0) / docModelToMm
    readonly property real ptToCanvasPx: ptToModel * chemScale
    readonly property real fixedAngleSnapDeg: (docStyle.fixedAngleSnapDeg !== undefined) ? docStyle.fixedAngleSnapDeg : 15.0
    readonly property real chainAngleDeg: (docStyle.chainAngleDeg > 0) ? docStyle.chainAngleDeg : 120.0
    readonly property bool gridVisible: !!docPage.gridVisible
    readonly property bool snapToGrid: !!docPage.snapToGrid
    readonly property real gridSpacingMm: (docPage.gridSpacingMm > 0) ? docPage.gridSpacingMm : 5.0
    property string currentTool: "SELECT" // "SELECT", "BOND", "ATOM", "BENZENE"
    property string currentArrowMode: "" // "" follows document arrowHeadStyle
    property bool showExplicitH: false
    property bool _syncingExplicitH: false
    // These must remain 'var' as they store plain JS objects from CanvasState.
    // In a future refactor, these should be moved to a C++ backed type or QtObject subclasses
    // to enable granular property change notifications.
    property var selectedAtom: null
    property var selectedBond: null
    property var selectedRxnArrow: null
    property bool isDirty: false
    signal copyImageFailed()
    property bool canUndo: false
    property bool canRedo: false
    property int selectedImageId: -1
    property int selectedTextId: -1
    readonly property bool isEditingText: inlineTextEditor.active
    readonly property bool isEditingFormula: inlineFormulaEditor.active
    readonly property int editingTextId: inlineTextEditor.active ? inlineTextEditor.textId : -1
    readonly property string inlineEditorText: inlineTextEditor.currentText
    readonly property string inlineEditorFontFamily: inlineTextEditor.fontFamily
    readonly property real inlineEditorFontSizePt: inlineTextEditor.fontSizePt
    readonly property bool inlineEditorBold: inlineTextEditor.isBold
    readonly property bool inlineEditorItalic: inlineTextEditor.isItalic
    readonly property bool inlineEditorUnderline: inlineTextEditor.isUnderline
    readonly property string inlineEditorColor: inlineTextEditor.textColor
    readonly property string inlineEditorAlign: inlineTextEditor.textAlign
    property real textPreviewDx: 0
    property real textPreviewDy: 0
    property real _textNudgeChemDx: 0
    property real _textNudgeChemDy: 0
    readonly property bool textGestureActive: mouse.movingText || mouse.panning
    property alias mouseArea: mouse
    property var clipboardPreview: null
    // True while an arrow-key nudge is moved but not yet committed (one undo step per
    // key hold). Must be committed before anything that calls cancelLiveDrag.
    property bool _nudgePending: false
    function _commitNudge() {
        if (!_nudgePending) return
        _nudgePending = false
        if (selectedTextId >= 0 && (_textNudgeChemDx !== 0 || _textNudgeChemDy !== 0)) {
            const dx = _textNudgeChemDx
            const dy = _textNudgeChemDy
            _textNudgeChemDx = 0
            _textNudgeChemDy = 0
            textPreviewDx = 0
            textPreviewDy = 0
            const t = findTextPrim(selectedTextId)
            if (t && sketch) sketch.moveText(selectedTextId, t.x + dx, t.y + dy)
            else { _renderVersion++; _overlayVersion++ }
            return
        }
        if (sketch) sketch.commitMove()
    }
    onActiveFocusChanged: if (!activeFocus) _commitNudge()
    Keys.onReleased: (event) => {
        if (!event.isAutoRepeat) _commitNudge()
    }
    onCurrentToolChanged: {
        commitInlineTextEdit()
        cancelInlineFormulaEdit()
        _commitNudge()
        mouse.resetLocalGestureFlags()
        if (sketch) sketch.cancelLiveDrag()
        selectedImageId = -1
        if (currentTool !== "TEXT" && currentTool !== "TEXT_NUMBER") selectedTextId = -1
    }

    onVisibleChanged: {
        if (!visible) {
            commitInlineTextEdit()
            cancelInlineFormulaEdit()
            _commitNudge()
            mouse.resetLocalGestureFlags()
            if (sketch) sketch.cancelLiveDrag()
        }
    }

    function _pastePosition() {
        return mouseArea.containsMouse
            ? canvasToChem(mouseArea.mouseX, mouseArea.mouseY)
            : canvasToChem(root.width / 2, root.height / 2)
    }

    property int _renderVersion: 0
    property int _overlayVersion: 0
    property bool _refreshing: false
    // Armed by loadStructure() only: fit-to-view should follow loading a file,
    // never the user's first interactive draw on a blank canvas.
    property bool _needsCentering: false
    property bool _panningActive: false

    focus: true

    signal atomPropertiesRequested(int atomId)
    // Emitted by the TEXT tool: textId is -1 for "create new at (chemX, chemY)"
    signal textEditRequested(int textId, string content, real chemX, real chemY, bool isBold, bool isItalic)
    signal imageInsertRequested(real cx, real cy)

    function findTextPrim(id) {
        if (id < 0 || !sketch || !sketch.primitives || !sketch.primitives.texts) return null
        const texts = sketch.primitives.texts
        for (let i = 0; i < texts.length; i++) {
            if (texts[i].id === id) return texts[i]
        }
        return null
    }

    function textBBoxCanvas(t) {
        if (!t) return null
        const docFamily = (sketch && sketch.docFontFamily && sketch.docFontFamily.length > 0)
            ? sketch.docFontFamily
            : Theme.fontFamily
        const docSize = (sketch && sketch.docFontSize && sketch.docFontSize > 0)
            ? sketch.docFontSize
            : 10
        const effFamily = TextFormatting.effectiveFontFamily(t, docFamily, Theme.fontFamily)
        const effPt = TextFormatting.effectiveFontSizePt(t, docSize)
        const txFont = Math.max(1, effPt * root.ptToCanvasPx)
        const textStr = String(t.content)
        const lines = textStr.split("\n")
        const maxW = AppController.maxTextLineWidthPx(
            textStr, effFamily, Math.max(1, Math.round(txFont)), !!t.bold, !!t.italic)
        const tp = chemToCanvas(t.x, t.y)
        const ox = (selectedTextId === t.id) ? textPreviewDx : 0
        const oy = (selectedTextId === t.id) ? textPreviewDy : 0
        const th = lines.length * txFont * 1.25
        return {
            minX: tp.x + ox,
            minY: tp.y + oy,
            maxX: tp.x + ox + Math.max(12, maxW),
            maxY: tp.y + oy + Math.max(12, th)
        }
    }

    function selectedTextBBoxCanvas() {
        const t = findTextPrim(selectedTextId)
        return t ? textBBoxCanvas(t) : null
    }

    // Finds a text annotation near a canvas point (px tolerance), or null.
    function hitTestText(cx, cy) {
        if (!sketch || !sketch.primitives || !sketch.primitives.texts) return null
        const pad = 4
        for (let i = sketch.primitives.texts.length - 1; i >= 0; i--) {
            const t = sketch.primitives.texts[i]
            const bb = textBBoxCanvas(t)
            if (!bb) continue
            if (cx >= bb.minX - pad && cx <= bb.maxX + pad &&
                cy >= bb.minY - pad && cy <= bb.maxY + pad) return t
        }
        return null
    }

    function startInlineTextEdit(t) {
        if (!t || !sketch) return
        _commitNudge()
        selectedImageId = -1
        selectedTextId = t.id
        sketch.selectItem(null, null)
        const docFamily = (sketch.docFontFamily && sketch.docFontFamily.length > 0) ? sketch.docFontFamily : Theme.fontFamily
        const docSize = (sketch.docFontSize && sketch.docFontSize > 0) ? sketch.docFontSize : 10
        inlineTextEditor.openForExisting(t, docFamily, docSize)
        _renderVersion++
        _overlayVersion++
    }

    function snapChemPoint(pt, shiftHeld) {
        if (!pt || !root.snapToGrid || shiftHeld) return pt
        const stepModel = root.gridSpacingMm / root.docModelToMm
        if (!(stepModel > 0)) return pt
        return Qt.point(Math.round(pt.x / stepModel) * stepModel, Math.round(pt.y / stepModel) * stepModel)
    }

    function computeBondDragEndChem(startChemX, startChemY, rawCanvasX, rawCanvasY, shiftHeld) {
        const anglePx = root.snapBondDragCanvasEnd(startChemX, startChemY, rawCanvasX, rawCanvasY, shiftHeld)
        return root.snapChemPoint(canvasToChem(anglePx.x, anglePx.y), shiftHeld)
    }

    function snapBondDragCanvasEnd(startChemX, startChemY, rawX, rawY, shiftHeld) {
        const incDeg = root.fixedAngleSnapDeg
        if (shiftHeld || !(incDeg > 0)) return { x: rawX, y: rawY }
        const startCanvas = chemToCanvas(startChemX, startChemY)
        const dx = rawX - startCanvas.x
        const dy = rawY - startCanvas.y
        const dist = Math.sqrt(dx * dx + dy * dy)
        if (!(dist > 0)) return { x: rawX, y: rawY }
        const step = incDeg * Math.PI / 180.0
        const snapped = Math.round(Math.atan2(dy, dx) / step) * step
        return {
            x: startCanvas.x + Math.cos(snapped) * dist,
            y: startCanvas.y + Math.sin(snapped) * dist
        }
    }

    function startNewInlineText(chemX, chemY, initialText, initialBold) {
        if (!sketch) return
        _commitNudge()
        selectedImageId = -1
        selectedTextId = -1
        sketch.selectItem(null, null)
        const docFamily = (sketch.docFontFamily && sketch.docFontFamily.length > 0) ? sketch.docFontFamily : Theme.fontFamily
        const docSize = (sketch.docFontSize && sketch.docFontSize > 0) ? sketch.docFontSize : 10
        const effBold = !!initialBold || !!root.docStyle.captionFontBold
        inlineTextEditor.openForNew(chemX, chemY, initialText, effBold, docFamily, docSize)
        _renderVersion++
        _overlayVersion++
    }

    function commitInlineTextEdit() {
        if (!inlineTextEditor.active) return
        if (Qt.inputMethod) Qt.inputMethod.commit()
        const tid = inlineTextEditor.textId
        const cx = inlineTextEditor.chemX
        const cy = inlineTextEditor.chemY
        const content = inlineTextEditor.text.trim()
        const autoFmt = inlineTextEditor.autoFormatFormula
        const style = inlineTextEditor.currentStyleMap()
        inlineTextEditor.close()
        let finalContent = content
        if (content.length > 0 && sketch && autoFmt) {
            const fInfo = sketch.identifyFormulaText(content, true)
            if (fInfo && fInfo.valid && fInfo.formattedDisplay && fInfo.formattedDisplay.length > 0) {
                finalContent = String(fInfo.formattedDisplay)
            }
        }
        if (sketch) {
            if (tid >= 0) {
                if (finalContent.length > 0) {
                    sketch.updateTextStyled(tid, finalContent, style)
                    selectedTextId = tid
                } else {
                    sketch.deleteText(tid)
                    if (selectedTextId === tid) selectedTextId = -1
                }
            } else if (finalContent.length > 0) {
                const newId = sketch.addTextStyled(finalContent, cx, cy, style)
                if (newId >= 0) selectedTextId = newId
            }
        }
        _renderVersion++
        _overlayVersion++
        root.forceActiveFocus()
    }

    function cancelInlineTextEdit() {
        if (!inlineTextEditor.active) return
        const prevId = inlineTextEditor.textId
        inlineTextEditor.close()
        if (prevId >= 0) selectedTextId = prevId
        _renderVersion++
        _overlayVersion++
        root.forceActiveFocus()
    }

    function formatInitialAtomFormula(prim) {
        if (!prim) return ""
        if (prim.isSgroup || prim.isRGroup || prim.isAtomList) return String(prim.label || "")
        const elem = String(prim.element || "")
        const iso = Number(prim.isotope || 0)
        const chg = Number(prim.charge || 0)
        const expVal = (prim.explicitValence !== undefined) ? Number(prim.explicitValence) : -1
        const impH = Number(prim.implicitHCount || 0)
        let isoPrefix = ""
        let base = ""
        if (elem === "H" && iso === 2) {
            base = "D"
        } else if (elem === "H" && iso === 3) {
            base = "T"
        } else {
            isoPrefix = (iso > 0) ? String(iso) : ""
            if (expVal >= 0 && elem.length > 0 && elem !== "H") {
                base = elem + (impH <= 0 ? "H0" : (impH === 1 ? "H" : ("H" + impH)))
            } else {
                base = String(prim.label || elem)
            }
        }
        const chgSuffix = chg === 0 ? ""
            : (chg === 1 ? "+" : (chg === -1 ? "-" : (chg > 1 ? (String(chg) + "+") : (String(-chg) + "-"))))
        let spec = isoPrefix + base + chgSuffix
        if (elem === "Ac" || elem === "Pr") spec = "[" + spec + "]"
        return spec
    }

    function startInlineFormulaEdit(targetId) {
        if (!sketch || targetId === null || targetId === undefined) return
        if (inlineTextEditor.active) commitInlineTextEdit()
        const prim = sketch.primitives.atomsById ? sketch.primitives.atomsById[String(targetId)] : null
        if (!prim) return
        selectedTextId = -1
        selectedImageId = -1
        const initText = formatInitialAtomFormula(prim)
        inlineFormulaEditor.openForAtom(targetId, prim.x, prim.y, initText)
    }

    function startInlineFormulaAtPoint(chemX, chemY) {
        if (!sketch) return
        if (inlineTextEditor.active) commitInlineTextEdit()
        selectedTextId = -1
        selectedImageId = -1
        inlineFormulaEditor.openAtPoint(chemX, chemY)
    }

    function cancelInlineFormulaEdit() {
        if (!inlineFormulaEditor.active) return
        inlineFormulaEditor.close()
        root.forceActiveFocus()
    }

    function applyTextStylePatch(patch) {
        if (!sketch || !patch) return
        if (inlineTextEditor.active) {
            if (patch.bold !== undefined) inlineTextEditor.isBold = !!patch.bold
            if (patch.italic !== undefined) inlineTextEditor.isItalic = !!patch.italic
            if (patch.underline !== undefined) inlineTextEditor.isUnderline = !!patch.underline
            if (patch.fontFamily !== undefined) inlineTextEditor.setFontFamily(patch.fontFamily)
            if (patch.fontSize !== undefined) inlineTextEditor.setFontSizePt(patch.fontSize)
            if (patch.color !== undefined) inlineTextEditor.textColor = String(patch.color)
            if (patch.align !== undefined) inlineTextEditor.textAlign = String(patch.align)
            inlineTextEditor.restoreFocus()
            return
        }
        if (selectedTextId >= 0) {
            sketch.setTextStyle(selectedTextId, patch)
        }
    }

    function toggleSelectedOrEditingStyle(key) {
        if (inlineTextEditor.active) {
            if (key === "bold") inlineTextEditor.isBold = !inlineTextEditor.isBold
            else if (key === "italic") inlineTextEditor.isItalic = !inlineTextEditor.isItalic
            else if (key === "underline") inlineTextEditor.isUnderline = !inlineTextEditor.isUnderline
            inlineTextEditor.restoreFocus()
            return
        }
        const t = findTextPrim(selectedTextId)
        if (!t || !sketch) return
        const patch = {}
        patch[key] = !t[key]
        sketch.setTextStyle(t.id, patch)
    }

    function toggleFormulaTextFormatting(id) {
        const t = findTextPrim(id)
        if (!t || !sketch) return
        const fInfo = sketch.identifyFormulaText(String(t.content || ""), true)
        if (fInfo && fInfo.valid && fInfo.formattedDisplay && fInfo.rawNormalized &&
                fInfo.formattedDisplay !== fInfo.rawNormalized) {
            const nextText = (t.content === fInfo.formattedDisplay)
                ? String(fInfo.rawNormalized)
                : String(fInfo.formattedDisplay)
            if (nextText !== t.content) sketch.updateTextStyled(t.id, nextText, {})
            return
        }
        const nextText = TextFormatting.toggleFormulaSubscripts(t.content)
        if (nextText !== t.content) sketch.updateTextStyled(t.id, nextText, {})
    }

    function expandFormulaTextTo2D(id) {
        commitInlineTextEdit()
        if (!sketch || id < 0) return false
        const res = sketch.expandFormulaTextTo2D(id)
        if (res && res.ok) {
            if (selectedTextId === id) selectedTextId = -1
            refresh()
            return true
        }
        return false
    }

    function applySelectedOrEditingSubscript() {
        if (inlineTextEditor.active) {
            inlineTextEditor.toggleFormulaFormat()
            return
        }
        if (selectedTextId >= 0) toggleFormulaTextFormatting(selectedTextId)
    }

    function applySelectedOrEditingSuperscript() {
        if (inlineTextEditor.active) {
            inlineTextEditor.applySuperscript()
            return
        }
        const t = findTextPrim(selectedTextId)
        if (t) startInlineTextEdit(t)
    }

    function insertSelectedOrEditingSymbol(snippet) {
        if (!snippet) return
        if (inlineTextEditor.active) {
            inlineTextEditor.insertSymbol(snippet)
            return
        }
        const t = findTextPrim(selectedTextId)
        if (!t || !sketch) return
        sketch.updateTextStyled(t.id, String(t.content || "") + snippet, {})
    }

    function duplicateTextAnnotation(id) {
        commitInlineTextEdit()
        const t = findTextPrim(id)
        if (!t || !sketch) return
        const offsetChem = Math.max(0.35, 16 / root.chemScale)
        const style = {
            bold: !!t.bold,
            italic: !!t.italic,
            underline: !!t.underline,
            fontFamily: t.fontFamily || "",
            fontSize: t.fontSize || 0,
            color: t.color || "",
            align: t.align || "left"
        }
        const newId = sketch.addTextStyled(t.content, t.x + offsetChem, t.y + offsetChem, style)
        if (newId >= 0) {
            mouse.resetLocalGestureFlags()
            selectedImageId = -1
            selectedTextId = newId
            sketch.selectItem(null, null)
            _overlayVersion++
        }
    }

    function computeNextNumbering() {
        if (!sketch || !sketch.primitives || !sketch.primitives.texts) return "1"
        let maxNum = 0
        const texts = sketch.primitives.texts
        for (let i = 0; i < texts.length; i++) {
            const content = texts[i].content.trim()
            const match = content.match(/^(\d+)([a-z])?$/)
            if (match) {
                const num = parseInt(match[1])
                if (num > maxNum) maxNum = num
            }
        }
        return (maxNum + 1).toString()
    }

    function hitTestImage(cx, cy) {
        if (!sketch || !sketch.primitives || !sketch.primitives.images) return null
        for (let i = sketch.primitives.images.length - 1; i >= 0; i--) {
            const img = sketch.primitives.images[i]
            const tl = chemToCanvas(img.x, img.y)
            const pw = img.w * chemScale
            const ph = img.h * chemScale
            if (cx >= tl.x && cx <= tl.x + pw && cy >= tl.y && cy <= tl.y + ph) return img
        }
        return null
    }

    onBondLengthChanged: {
        _renderVersion++
        _overlayVersion++
    }

    function _syncShowExplicitHFromDoc() {
        if (!sketch) return
        const docH = !!sketch.docShowExplicitH
        if (showExplicitH === docH) return
        _syncingExplicitH = true
        showExplicitH = docH
        _syncingExplicitH = false
    }

    Connections {
        target: sketch
        function onDrawingStyleChanged() {
            root._syncShowExplicitHFromDoc()
            _renderVersion++
            _overlayVersion++
        }
        function onPageSettingsChanged() {
            root._requestGridPaint()
            _overlayVersion++
        }
    }

    // Adding or closing a tab creates every canvas again, so start from the document's own state.
    // Without this a tab with unsaved work looked saved, and Quit discarded it without asking.
    Component.onCompleted: {
        if (!sketch) return
        const s = sketch.editState()
        _syncingExplicitH = true
        showExplicitH = !!s.showExplicitH
        _syncingExplicitH = false
        isDirty = s.dirty
        canUndo = s.canUndo
        canRedo = s.canRedo
    }

    onShowExplicitHChanged: {
        if (_syncingExplicitH || !sketch || showExplicitH === !!sketch.docShowExplicitH) return
        sketch.sendCommand("setShowExplicitH", [showExplicitH])
        refresh()
    }

    // Render data stored in pure JS file (CanvasState.js) so V4 does NOT build
    // InternalClass chains when the top-level component's properties change.

    // Incrementing this triggers all Canvas layers to repaint.

    function setOverlayState(s) {
        sketch.overlayState = s;
        _overlayVersion++;
    }

    // Public accessors for layers and mouse handlers
    
    
    

    
    

        

    

    

    

    

    // Claim shortcut/hover keys before window shortcuts take them.
    Keys.onShortcutOverride: (event) => {
        if (root.isEditingText || root.isEditingFormula) return
        if (selectedTextId >= 0) {
            const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
            const tk = event.key
            const isTextFmt = ctrl && (tk === Qt.Key_B || tk === Qt.Key_I || tk === Qt.Key_U || tk === Qt.Key_D)
            if ((isTextFmt && ShortcutRegistry.isTextFormatKeyAvailable(tk, event.modifiers)) ||
                (!ctrl && (tk === Qt.Key_Return || tk === Qt.Key_Enter || tk === Qt.Key_F2))) {
                event.accepted = true
                return
            }
        }
        const hovAtom = sketch.overlayState.hoverAtomId !== null && sketch.overlayState.hoverAtomId !== undefined
        if (selectedTextId < 0 && hovAtom &&
                !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) &&
                (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
            event.accepted = true
            return
        }
        const hovBond = !hovAtom && sketch.overlayState.hoverBondId !== null && sketch.overlayState.hoverBondId !== undefined
        const res = ShortcutRegistry.resolveCanvasKey(event.key, event.modifiers, hovAtom, hovBond)
        if (res && res.matched) {
            event.accepted = true
        }
    }

    Keys.onPressed: (event) => {
        if (root.isEditingText || root.isEditingFormula) return
        const isArrowKey = event.key === Qt.Key_Left || event.key === Qt.Key_Right ||
                           event.key === Qt.Key_Up || event.key === Qt.Key_Down
        if (!isArrowKey) _commitNudge()
        if ((event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.AltModifier) &&
                selectedTextId >= 0 && ShortcutRegistry.isTextFormatKeyAvailable(event.key, event.modifiers)) {
            if (event.key === Qt.Key_B) {
                toggleSelectedOrEditingStyle("bold")
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_I) {
                toggleSelectedOrEditingStyle("italic")
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_U) {
                toggleSelectedOrEditingStyle("underline")
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_D) {
                duplicateTextAnnotation(selectedTextId)
                event.accepted = true
                return
            }
        }
        if ((event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.AltModifier) &&
                (event.modifiers & Qt.ShiftModifier) && event.key === Qt.Key_Z &&
                !ShortcutRegistry.checkConflict("app.redo", "Ctrl+Shift+Z").hasConflict) {
            redo()
            event.accepted = true
            return
        }
        if (selectedTextId >= 0 && !(event.modifiers & Qt.ControlModifier) &&
                (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_F2)) {
            const t = findTextPrim(selectedTextId)
            if (t) {
                startInlineTextEdit(t)
                event.accepted = true
                return
            }
        }
        if (selectedTextId < 0 &&
                !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) &&
                (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) &&
                sketch.overlayState.hoverAtomId !== null && sketch.overlayState.hoverAtomId !== undefined) {
            startInlineFormulaEdit(sketch.overlayState.hoverAtomId)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) {
            mouse.resetLocalGestureFlags()
            if (sketch) sketch.cancelLiveDrag()
            if (selectedTextId >= 0) {
                sketch.deleteText(selectedTextId)
                selectedTextId = -1
            } else if (selectedImageId >= 0) {
                sketch.deleteImage(selectedImageId)
                selectedImageId = -1
            } else {
                sketch.deleteSelection()
            }
            refresh()
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Escape) {
            mouse.resetLocalGestureFlags()
            if (sketch) sketch.cancelLiveDrag()
            currentTool = "SELECT"
            selectedImageId = -1
            selectedTextId = -1
            clipboardPreview = null
            // Canvas-local helper, not sketch.setOverlayState: on V8Process that name
            // is only a property WRITE accessor, not Q_INVOKABLE, so the qualified
            // call threw "not a function" every time Escape was pressed and the
            // overlay was never cleared. Every other call site here is unqualified.
            setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null, lassoPath: null })
            sketch.selectItem(null, null)
            event.accepted = true
            return
        }
        // Context-sensitive shortcut resolution via ShortcutRegistry:
        // Hover-Atom -> Hover-Bond -> Tool switches -> Canvas-local app actions.
        const hovAtom = sketch.overlayState.hoverAtomId !== null && sketch.overlayState.hoverAtomId !== undefined
        const hovBond = !hovAtom && sketch.overlayState.hoverBondId !== null && sketch.overlayState.hoverBondId !== undefined
        const resolved = ShortcutRegistry.resolveCanvasKey(event.key, event.modifiers, hovAtom, hovBond)
        if (resolved && resolved.matched) {
            if (resolved.kind === "atom_label") {
                sketch.changeAtomLabel(resolveHitAtom(sketch.overlayState.hoverAtomId), resolved.payload)
                refresh()
                event.accepted = true
                return
            }
            if (resolved.kind === "atom_charge") {
                const targetId = resolveHitAtom(sketch.overlayState.hoverAtomId)
                const curCharge = sketch.atomCharge(targetId)
                const delta = parseInt(resolved.payload, 10) || 0
                applyPropertyChange("atomCharge", targetId, String(curCharge + delta))
                refresh()
                event.accepted = true
                return
            }
            if (resolved.kind === "atom_fg") {
                const rawHoverId = sketch.overlayState.hoverAtomId
                const targetId = resolveHitAtom(rawHoverId)
                const atomObj = sketch.primitives.atomsById
                    ? (sketch.primitives.atomsById[String(targetId)] || sketch.primitives.atomsById[String(rawHoverId)])
                    : null
                const ax = atomObj ? atomObj.x : 0
                const ay = atomObj ? atomObj.y : 0
                sketch.insertFunctionalGroup("FG_" + resolved.payload, ax, ay, targetId, AppController.fgFullStructure)
                refresh()
                event.accepted = true
                return
            }
            if (resolved.kind === "bond_type") {
                sketch.changeBondType(sketch.overlayState.hoverBondId, resolved.bondOrder, resolved.bondStereo)
                refresh()
                event.accepted = true
                return
            }
            if (resolved.kind === "tool") {
                currentTool = resolved.payload
                event.accepted = true
                return
            }
            if (resolved.kind === "canvas_app") {
                if (resolved.id === "app.undo") {
                    undo()
                    event.accepted = true
                    return
                }
                if (resolved.id === "app.redo") {
                    redo()
                    event.accepted = true
                    return
                }
                if (resolved.id === "app.copy") {
                    if (selectedTextId >= 0) {
                        const t = findTextPrim(selectedTextId)
                        if (t) {
                            sketch.setOsClipboardText(t.content)
                            TextFormatting.setCopiedTextAnnotation(t)
                            clipboardPreview = null
                        }
                    } else {
                        TextFormatting.setCopiedTextAnnotation(null)
                        sketch.copySelection()
                        sketch.sendCommand("getClipboardPreview", [])
                    }
                    event.accepted = true
                    return
                }
                if (resolved.id === "app.cut") {
                    mouse.resetLocalGestureFlags()
                    if (sketch) sketch.cancelLiveDrag()
                    if (selectedTextId >= 0) {
                        const t = findTextPrim(selectedTextId)
                        if (t) {
                            sketch.setOsClipboardText(t.content)
                            TextFormatting.setCopiedTextAnnotation(t)
                            clipboardPreview = null
                            sketch.deleteText(selectedTextId)
                            selectedTextId = -1
                        }
                    } else {
                        TextFormatting.setCopiedTextAnnotation(null)
                        sketch.cutSelection()
                        sketch.sendCommand("getClipboardPreview", [])
                    }
                    refresh()
                    event.accepted = true
                    return
                }
                if (resolved.id === "app.paste") {
                    if (_canPasteCopiedText()) {
                        _pasteCopiedTextAt(_pastePosition())
                    } else {
                        pasteSelection()
                    }
                    event.accepted = true
                    return
                }
                if (resolved.id === "app.select_all") {
                    selectedImageId = -1
                    selectedTextId = -1
                    sketch.selectAll()
                    event.accepted = true
                    return
                }
                if (resolved.id === "app.fit_screen") {
                    fitToMolecule()
                    event.accepted = true
                    return
                }
            }
        }
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right ||
                event.key === Qt.Key_Up || event.key === Qt.Key_Down) {
            const nudgePx = (event.modifiers & Qt.ShiftModifier) ? 1 : 10
            const f = root.chemScale
            let cdx = 0, cdy = 0
            if (event.key === Qt.Key_Left)  cdx = -nudgePx / f
            if (event.key === Qt.Key_Right) cdx =  nudgePx / f
            if (event.key === Qt.Key_Up)    cdy = -nudgePx / f
            if (event.key === Qt.Key_Down)  cdy =  nudgePx / f
            if (selectedTextId >= 0 && findTextPrim(selectedTextId)) {
                _textNudgeChemDx += cdx
                _textNudgeChemDy += cdy
                textPreviewDx = _textNudgeChemDx * f
                textPreviewDy = _textNudgeChemDy * f
                _nudgePending = true
                _renderVersion++
                _overlayVersion++
                event.accepted = true
                return
            }
            const sel = sketch.selection
            if ((sel.atom_ids && sel.atom_ids.length > 0) ||
                    (sel.bond_ids && sel.bond_ids.length > 0) ||
                    (sel.rxnArrow_ids && sel.rxnArrow_ids.length > 0) ||
                    (sel.rxnPlus_ids && sel.rxnPlus_ids.length > 0) ||
                    (sel.multitailArrow_ids && sel.multitailArrow_ids.length > 0)) {
                sketch.moveSelection(cdx, cdy)
                _nudgePending = true  // committed on key release
                refresh()
                event.accepted = true
            }
        }
    }

    Connections {
        target: sketch
        function onStateUpdated(state, selection, dirty, undoState, redoState, result) {
            if (selectedImageId >= 0) {
                const sel = sketch.selection
                const hasChemSel = !!((sel.atom_ids && sel.atom_ids.length > 0) ||
                                      (sel.bond_ids && sel.bond_ids.length > 0) ||
                                      (sel.rxnArrow_ids && sel.rxnArrow_ids.length > 0) ||
                                      (sel.rxnPlus_ids && sel.rxnPlus_ids.length > 0) ||
                                      (sel.multitailArrow_ids && sel.multitailArrow_ids.length > 0))
                let imgFound = false
                if (!hasChemSel && sketch.primitives && sketch.primitives.images) {
                    for (let ii = 0; ii < sketch.primitives.images.length; ++ii) {
                        if (sketch.primitives.images[ii].id === selectedImageId) { imgFound = true; break }
                    }
                }
                if (hasChemSel || !imgFound) selectedImageId = -1
            }
            if (selectedTextId >= 0) {
                const selT = sketch.selection
                const hasChemSelT = !!((selT.atom_ids && selT.atom_ids.length > 0) ||
                                       (selT.bond_ids && selT.bond_ids.length > 0) ||
                                       (selT.rxnArrow_ids && selT.rxnArrow_ids.length > 0) ||
                                       (selT.rxnPlus_ids && selT.rxnPlus_ids.length > 0) ||
                                       (selT.multitailArrow_ids && selT.multitailArrow_ids.length > 0))
                if (hasChemSelT || !findTextPrim(selectedTextId)) {
                    selectedTextId = -1
                    textPreviewDx = 0
                    textPreviewDy = 0
                    _textNudgeChemDx = 0
                    _textNudgeChemDy = 0
                }
            }
            if (sketch.selection.atom_ids && sketch.selection.atom_ids.length === 1 && (!sketch.selection.bond_ids || sketch.selection.bond_ids.length === 0)) {
                const atom = sketch.primitives.atomsById[sketch.selection.atom_ids[0].toString()]
                if (atom) {
                    selectedAtom = { id: sketch.selection.atom_ids[0], label: atom.label, charge: atom.charge, isSgroup: atom.isSgroup || false,
                        isAtomList: atom.isAtomList || false, atomListElements: atom.atomListElements || "", atomListNot: atom.atomListNot || false }
                } else {
                    selectedAtom = null
                }
                selectedBond = null
                selectedRxnArrow = null
            } else if (sketch.selection.bond_ids && sketch.selection.bond_ids.length === 1 && (!sketch.selection.atom_ids || sketch.selection.atom_ids.length === 0)) {
                const bId = sketch.selection.bond_ids[0]
                let bObj = null
                for (let i=0; i<sketch.primitives.bonds.length; i++) { if(sketch.primitives.bonds[i].id === bId) bObj = sketch.primitives.bonds[i] }
                selectedAtom = null
                selectedBond = { id: bId, type: bObj ? bObj.type : 1 }
                selectedRxnArrow = null
            } else if (sketch.selection.rxnArrow_ids && sketch.selection.rxnArrow_ids.length === 1
                       && (!sketch.selection.atom_ids || sketch.selection.atom_ids.length === 0)
                       && (!sketch.selection.bond_ids || sketch.selection.bond_ids.length === 0)) {
                const arId = sketch.selection.rxnArrow_ids[0]
                let arObj = null
                if (sketch.primitives.rxnArrows) {
                    for (let i = 0; i < sketch.primitives.rxnArrows.length; i++) {
                        if (sketch.primitives.rxnArrows[i].id === arId) arObj = sketch.primitives.rxnArrows[i]
                    }
                }
                selectedAtom = null
                selectedBond = null
                selectedRxnArrow = arObj ? {
                    id: arId,
                    mode: arObj.mode || "filled-triangle",
                    conditionsAbove: (arObj.conditionsText && arObj.conditionsText.above) || "",
                    conditionsBelow: (arObj.conditionsText && arObj.conditionsText.below) || ""
                } : null
            } else {
                selectedAtom = null
                selectedBond = null
                selectedRxnArrow = null
            }
            
            isDirty = dirty
            canUndo = undoState
            canRedo = redoState
            
            _renderVersion++

            if (_needsCentering && sketch.primitives && sketch.primitives.bbox) {
                _needsCentering = false
                centerOnMolecule()
            }
        }
    }

    function refresh() {
        // Obsolete now that V8 updates reactively, but kept for compatibility 
        // with other parts of the code. We can optionally send an 'init' to trigger state.
    }

    function _refreshImpl() {
        // Deprecated
    }

    function setClean() {
        sketch.setDirty(false)
        isDirty = false
    }

    function normalizeStructure() {
        sketch.normalizeStructure()
        refresh()
    }

    function centerStructure() {
        sketch.centerStructure()
        refresh()
    }

    // The single QML-side entry point for every structure mutation — the
    // async request/response half of the same convention is requestSerialize(reqId)
    // paired with the catch-all onStructureReady(reqId, data) handler (MainWindow.qml,
    // ToolPanel.qml); no third mechanism should be introduced for either half.
    // Parameter shape: one value → pass it directly as val; two or more related
    // values → one object literal (e.g. {above, below}, {elements, notList}).
    function applyPropertyChange(type, id, val) {
        if (type === "atomLabel") {
            sketch.changeAtomLabel(id, val)
        } else if (type === "atomCharge") {
            sketch.changeAtomCharge(id, parseInt(val) || 0)
        } else if (type === "bondType") {
            sketch.changeBondType(id, parseInt(val) || 1)
        } else if (type === "rxnArrowMode") {
            sketch.setRxnArrowMode(id, val)
        } else if (type === "rxnArrowConditions") {
            sketch.setRxnArrowConditions(id, val.above || "", val.below || "")
        } else if (type === "atomQueryList") {
            if (val.elements && val.elements.trim().length > 0) sketch.setAtomQueryList(id, val.elements, !!val.notList)
            else sketch.clearAtomQueryList(id, "C")
        } else if (type === "atomProps") {
            if (val.changeIsotope === undefined || val.changeIsotope)
                sketch.changeAtomIsotope(id, val.isotope || 0)
            if (val.changeRadical === undefined || val.changeRadical)
                sketch.changeAtomRadical(id, val.radical || 0)
            if (val.changeValence === undefined || val.changeValence)
                sketch.changeAtomValence(id, val.valence !== undefined ? val.valence : -1)
        } else if (type === "rgroupDefine") {
            sketch.addRGroup(id)
        } else if (type === "rgroupDelete") {
            sketch.deleteRGroup(id)
        } else if (type === "rgroupLogic") {
            sketch.setRGroupLogic(id, val.range || "", !!val.resth, val.ifthen || 0)
        } else if (type === "rgroupAddMember") {
            sketch.addRGroupMember(id)
        } else if (type === "rgroupRemoveMember") {
            sketch.removeRGroupMember(id, val)
        } else if (type === "sgroupLabel") {
            sketch.sendCommand("renameSgroup", [id, val])
        }
        refresh()
    }

    function clearCanvas() {
        cancelInlineTextEdit()
        mouse.resetLocalGestureFlags()
        selectedImageId = -1
        selectedTextId = -1
        sketch.clearCanvas()
        scale = 1.0
        offsetX = root.width  / 2
        offsetY = root.height / 2
        refresh()
    }

    function undo() {
        commitInlineTextEdit()
        _commitNudge()
        mouse.resetLocalGestureFlags()
        sketch.undo()
        refresh()
    }

    function redo() {
        commitInlineTextEdit()
        _commitNudge()
        mouse.resetLocalGestureFlags()
        sketch.redo()
        refresh()
    }

    function _canPasteCopiedText() {
        const ct = TextFormatting.getCopiedTextAnnotation()
        return !clipboardPreview && !!ct && !!sketch &&
               sketch.getOsClipboardText() === String(ct.content || "")
    }

    function _pasteCopiedTextAt(pos) {
        const ct = TextFormatting.getCopiedTextAnnotation()
        if (!sketch || !ct) return false
        const style = {
            bold: !!ct.bold,
            italic: !!ct.italic,
            underline: !!ct.underline,
            color: ct.color || "",
            align: ct.align || "left"
        }
        if (ct.fontFamily && ct.fontFamily.length > 0) style.fontFamily = ct.fontFamily
        if (ct.fontSize && ct.fontSize > 0) style.fontSize = ct.fontSize
        const pastedId = sketch.addTextStyled(ct.content, pos.x, pos.y, style)
        if (pastedId >= 0) {
            mouse.resetLocalGestureFlags()
            selectedImageId = -1
            selectedTextId = pastedId
            sketch.selectItem(null, null)
            _overlayVersion++
            return true
        }
        return false
    }

    function copySelection() {
        commitInlineTextEdit()
        if (selectedTextId >= 0) {
            const t = findTextPrim(selectedTextId)
            if (t && sketch) {
                sketch.setOsClipboardText(t.content)
                TextFormatting.setCopiedTextAnnotation(t)
                clipboardPreview = null
            }
            return
        }
        TextFormatting.setCopiedTextAnnotation(null)
        sketch.copySelection()
        sketch.sendCommand("getClipboardPreview", [])
    }

    function cutSelection() {
        commitInlineTextEdit()
        if (selectedTextId >= 0) {
            const t = findTextPrim(selectedTextId)
            if (t && sketch) {
                sketch.setOsClipboardText(t.content)
                TextFormatting.setCopiedTextAnnotation(t)
                clipboardPreview = null
                sketch.deleteText(selectedTextId)
                selectedTextId = -1
            }
            refresh()
            return
        }
        TextFormatting.setCopiedTextAnnotation(null)
        sketch.cutSelection()
        sketch.sendCommand("getClipboardPreview", [])
        refresh()
    }

    function pasteSelection() {
        commitInlineTextEdit()
        const pos = _pastePosition()
        if (_canPasteCopiedText()) {
            _pasteCopiedTextAt(pos)
            refresh()
            return
        }
        sketch.pasteSelection(pos.x, pos.y)
        refresh()
    }

    function getStructure(fmt) {
        return sketch.getStructure(fmt)
    }

    function getMolfile() {
        return getStructure('mol')
    }

    // centerOnPage: recenter the loaded coordinates on the page origin in the
    // worker before display -- pass true for coordinate-less sources (SMILES/
    // InChI layout output), false/omit for placement-preserving write-backs.
    function loadMolfile(data, centerOnPage, preserveExtensions) {
        return loadStructure('mol', data, centerOnPage, preserveExtensions)
    }

    function loadStructure(fmt, data, centerOnPage, preserveExtensions) {
        _needsCentering = true
        const ok = sketch.loadStructure(fmt, data, !!centerOnPage, !!preserveExtensions)
        if (!ok) _needsCentering = false
        refresh()
        return ok
    }

    function serializeMol() {
        return sketch.serializeMol()
    }

    function deserializeMol(data) {
        sketch.deserializeMol(data)
        refresh()
    }

    // Resolve a hit atom ID: if it's a contracted sgroup prim, return its attachment atom ID instead
    function resolveHitAtom(id) {
        if (id === null || id === undefined || !sketch.primitives || !sketch.primitives.atomsById) return id
        const prim = sketch.primitives.atomsById[id.toString()]
        if (prim && prim.isSgroup && prim.attachAtomId !== null && prim.attachAtomId !== undefined)
            return prim.attachAtomId
        return id
    }

    function chemToCanvas(chemX, chemY) {
        if (typeof chemX === 'object' && chemX !== null) {
            chemY = chemX.y;
            chemX = chemX.x;
        }
        const f = root.chemScale
        return Qt.point(chemX * f + offsetX, chemY * f + offsetY)
    }

    function canvasToChem(cx, cy) {
        if (typeof cx === 'object' && cx !== null) {
            cy = cx.y;
            cx = cx.x;
        }
        const f = root.chemScale
        return Qt.point((cx - offsetX) / f, (cy - offsetY) / f)
    }

    // Canvas-space bounding box of the current selection, across every
    // selectable type (atoms, reaction arrows, rxn-plus signs, multitail
    // arrows -- mirrors moveSelection's own multi-type handling in
    // src/v8_worker.js), or null if fewer than 2 distinct points are present.
    // Drives the PowerPoint-style resize/rotate handles drawn on the selection.
    function selectionBBoxCanvas() {
        if (selectedImageId >= 0 && sketch && sketch.primitives && sketch.primitives.images) {
            for (let i = 0; i < sketch.primitives.images.length; i++) {
                const img = sketch.primitives.images[i]
                if (img.id === selectedImageId) {
                    const tp = chemToCanvas(img.x, img.y)
                    let pixelW = img.w * chemScale
                    let pixelH = img.h * chemScale
                    let x1 = tp.x
                    let y1 = tp.y
                    let x2 = tp.x + pixelW
                    let y2 = tp.y + pixelH
                    if (mouse.resizingSelection) {
                        const ax = mouse.resizeAnchorCanvasX
                        const ay = mouse.resizeAnchorCanvasY
                        x1 = ax + (x1 - ax) * mouse.currentResizeFactor
                        y1 = ay + (y1 - ay) * mouse.currentResizeFactor
                        x2 = ax + (x2 - ax) * mouse.currentResizeFactor
                        y2 = ay + (y2 - ay) * mouse.currentResizeFactor
                    } else if (mouse.movingImage) {
                        const dx = mouse.mouseX - mouse.pressX
                        const dy = mouse.mouseY - mouse.pressY
                        x1 += dx
                        y1 += dy
                        x2 += dx
                        y2 += dy
                    }
                    return {
                        minX: Math.min(x1, x2),
                        minY: Math.min(y1, y2),
                        maxX: Math.max(x1, x2),
                        maxY: Math.max(y1, y2)
                    }
                }
            }
        }
        if (!sketch || !sketch.selection || !sketch.primitives) return null
        let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity
        let count = 0
        function feed(cx, cy) {
            const p = chemToCanvas(cx, cy)
            if (p.x < minX) minX = p.x
            if (p.x > maxX) maxX = p.x
            if (p.y < minY) minY = p.y
            if (p.y > maxY) maxY = p.y
            count++
        }
        const atomIds = sketch.selection.atom_ids || []
        for (let i = 0; i < atomIds.length; ++i) {
            const a = sketch.primitives.atomsById ? sketch.primitives.atomsById[atomIds[i].toString()] : null
            if (a) feed(a.x, a.y)
        }
        const arrowIds = sketch.selection.rxnArrow_ids || []
        if (arrowIds.length > 0 && sketch.primitives.rxnArrows) {
            for (let i = 0; i < sketch.primitives.rxnArrows.length; ++i) {
                const ar = sketch.primitives.rxnArrows[i]
                if (arrowIds.indexOf(ar.id) < 0) continue
                if (ar.p1) feed(ar.p1.x, ar.p1.y)
                if (ar.p2) feed(ar.p2.x, ar.p2.y)
            }
        }
        const plusIds = sketch.selection.rxnPlus_ids || []
        if (plusIds.length > 0 && sketch.primitives.rxnPluses) {
            for (let i = 0; i < sketch.primitives.rxnPluses.length; ++i) {
                const pl = sketch.primitives.rxnPluses[i]
                if (plusIds.indexOf(pl.id) >= 0) feed(pl.x, pl.y)
            }
        }
        // C++ rotate/scale skip multitail arrows, so no handles for a selection that has one.
        const mtaIds = sketch.selection.multitailArrow_ids || []
        if (mtaIds.length > 0) return null
        if (count < 2) return null
        return { minX: minX, minY: minY, maxX: maxX, maxY: maxY }
    }

    // PowerPoint-style handle geometry for a selection bbox: 4 corner handles,
    // 4 edge-midpoint handles, and 1 rotate handle above the top edge. Each
    // resize handle carries its geometric opposite point ("anchor") -- the
    // point that stays fixed while dragging that handle -- since resize scales
    // about the opposite corner/edge, not the centroid (unlike rotate).
    function selectionHandles(bbox) {
        const cxm = (bbox.minX + bbox.maxX) / 2
        const cym = (bbox.minY + bbox.maxY) / 2
        return {
            rotate: { x: cxm, y: bbox.minY - 24 },
            resize: [
                { x: bbox.minX, y: bbox.minY, anchorX: bbox.maxX, anchorY: bbox.maxY, cursor: Qt.SizeFDiagCursor },
                { x: bbox.maxX, y: bbox.minY, anchorX: bbox.minX, anchorY: bbox.maxY, cursor: Qt.SizeBDiagCursor },
                { x: bbox.maxX, y: bbox.maxY, anchorX: bbox.minX, anchorY: bbox.minY, cursor: Qt.SizeFDiagCursor },
                { x: bbox.minX, y: bbox.maxY, anchorX: bbox.maxX, anchorY: bbox.minY, cursor: Qt.SizeBDiagCursor },
                { x: cxm, y: bbox.minY, anchorX: cxm, anchorY: bbox.maxY, cursor: Qt.SizeVerCursor },
                { x: cxm, y: bbox.maxY, anchorX: cxm, anchorY: bbox.minY, cursor: Qt.SizeVerCursor },
                { x: bbox.minX, y: cym, anchorX: bbox.maxX, anchorY: cym, cursor: Qt.SizeHorCursor },
                { x: bbox.maxX, y: cym, anchorX: bbox.minX, anchorY: cym, cursor: Qt.SizeHorCursor }
            ]
        }
    }

    function fitToMolecule() {
        const prims = sketch.primitives
        if (!prims || !prims.bbox) return
        const bb = prims.bbox
        const w = bb.maxX - bb.minX
        const h = bb.maxY - bb.minY
        let newScale
        if (w < 0.01 && h < 0.01) {
            newScale = 1.0
        } else {
            const pad = 0.70
            const sx = w > 0.01 ? (root.width  * pad) / (w * bondLength) : 999
            const sy = h > 0.01 ? (root.height * pad) / (h * bondLength) : 999
            // Ceiling 1.0: "fit" may shrink a large molecule to view, but must not
            // blow a small one up past 100% physical scale.
            // Floor 0.005: allow full ±5000 model-coordinate canvases to fit in view.
            newScale = Math.max(0.005, Math.min(1.0, Math.min(sx, sy)))
        }
        scale = newScale
        const chemCenterX = (bb.minX + bb.maxX) / 2
        const chemCenterY = (bb.minY + bb.maxY) / 2
        offsetX = root.width  / 2 - chemCenterX * root.chemScale
        offsetY = root.height / 2 - chemCenterY * root.chemScale
    }

    function centerOnMolecule() { fitToMolecule() }

    // Drawn by the export renderer, not grabbed from the window: the picture holds the whole
    // drawing, without selection or warning colours.
    function copyAsImage() {
        commitInlineTextEdit()
        _commitNudge()
        if (!sketch || !sketch.copyAsImage()) root.copyImageFailed()
    }

    function zoomAt(cx, cy, factor) {
        const chem = canvasToChem(cx, cy)
        scale = Math.max(0.005, Math.min(20.0, scale * factor))
        const fNew = root.chemScale
        offsetX = cx - chem.x * fNew
        offsetY = cy - chem.y * fNew
    }

    // Document-driven dot grid overlay
    // Only the visible (active) tab keeps this Canvas: every inactive tab used to hold
    // full-page Canvas backing stores + textures for each layer (~160-200 MiB per tab).
    // The Canvas repaints from document state, so recreating it on activation loses nothing.
    Loader {
        id: gridCanvasLoader
        anchors.fill: parent
        active: root.visible && root.gridVisible
        sourceComponent: Component {
            Canvas {
                id: gridCanvas
                Component.onCompleted: requestPaint()
                anchors.fill: parent
                visible: root.gridVisible
                antialiasing: true
                renderStrategy: Canvas.Threaded
                renderTarget: Canvas.FramebufferObject
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    if (!root.gridVisible) return
                    let gridSize = (root.gridSpacingMm / root.docModelToMm) * root.chemScale
                    if (!(gridSize > 0)) return
                    while (gridSize < 8) gridSize *= 2
                    const dotRadius = Math.max(0.8, 1.2 * root.scale)
                    ctx.fillStyle = Theme.canvasGridColor
                    ctx.globalAlpha = 0.25
                    const startX = ((root.offsetX % gridSize) + gridSize) % gridSize
                    const startY = ((root.offsetY % gridSize) + gridSize) % gridSize
                    ctx.beginPath()
                    for (let x = startX; x < width; x += gridSize) {
                        for (let y = startY; y < height; y += gridSize) {
                            ctx.moveTo(x + dotRadius, y)
                            ctx.arc(x, y, dotRadius, 0, Math.PI * 2)
                        }
                    }
                    ctx.fill()
                    ctx.globalAlpha = 1.0
                }
            }
        }
    }

    function _requestGridPaint() {
        const c = gridCanvasLoader.item as Canvas
        if (c) c.requestPaint()
    }

    Connections {
        target: root
        function onScaleChanged() { root._requestGridPaint() }
        function onOffsetXChanged() { root._requestGridPaint() }
        function onOffsetYChanged() { root._requestGridPaint() }
        function onWidthChanged() { root._requestGridPaint() }
        function onHeightChanged() { root._requestGridPaint() }
        function onGridVisibleChanged() { root._requestGridPaint() }
        function onGridSpacingMmChanged() { root._requestGridPaint() }
        function onDocModelToMmChanged() { root._requestGridPaint() }
    }

    Connections {
        target: Theme
        function onDarkCanvasActiveChanged() { root._requestGridPaint() }
        function onIsDarkChanged() { root._requestGridPaint() }
    }

    MoleculeLayer {
        id: moleculeLayer
        anchors.fill: parent
        scale: root.scale
        offsetX: root.offsetX
        offsetY: root.offsetY
        bondLength: root.bondLength
        canvas: root
        renderVersion: root._renderVersion
    }

    SelectionLayer {
        id: selectionLayer
        anchors.fill: parent
        scale: root.scale
        offsetX: root.offsetX
        offsetY: root.offsetY
        bondLength: root.bondLength
        canvas: root
        renderVersion: root._renderVersion
        overlayVersion: root._overlayVersion
    }

    LabelLayer {
        id: labelLayer
        anchors.fill: parent
        scale: root.scale
        offsetX: root.offsetX
        offsetY: root.offsetY
        bondLength: root.bondLength
        canvas: root
        renderVersion: root._renderVersion
    }

    ToolOverlay {
        id: toolOverlayItem
        anchors.fill: parent
        overlayVersion: root._overlayVersion
        canvas: root
        renderVersion: root._renderVersion
        scale: root.scale
        offsetX: root.offsetX
        offsetY: root.offsetY
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton

        function computeCursorShape() {
            if (mouse.panning) return Qt.ClosedHandCursor
            if (mouse.movingText) return Qt.SizeAllCursor
            if (rotatingSelection) return Qt.CrossCursor
            if (resizingSelection) return Qt.SizeAllCursor
            if (currentTool === "HAND") return Qt.OpenHandCursor
            if (currentTool === "TEXT" || currentTool === "TEXT_NUMBER") return Qt.IBeamCursor
            if (currentTool === "SELECT" || currentTool === "SELECT_FRAGMENT" || currentTool === "SELECT_RING" || currentTool === "SELECT_CHAIN") {
                const hb = selectionBBoxCanvas()
                if (hb) {
                    const handles = selectionHandles(hb)
                    const rdx = mouse.mouseX - handles.rotate.x, rdy = mouse.mouseY - handles.rotate.y
                    if (rdx * rdx + rdy * rdy <= 100) return Qt.CrossCursor
                    for (let hi = 0; hi < handles.resize.length; ++hi) {
                        const h = handles.resize[hi]
                        const hdx = mouse.mouseX - h.x, hdy = mouse.mouseY - h.y
                        if (hdx * hdx + hdy * hdy <= 64) return h.cursor
                    }
                }
                if (hitTestImage(mouse.mouseX, mouse.mouseY) === null &&
                    hitTestText(mouse.mouseX, mouse.mouseY) !== null &&
                    selectionLayer.hitTestAtom(mouse.mouseX, mouse.mouseY) === null &&
                    selectionLayer.hitTestBond(mouse.mouseX, mouse.mouseY) === null) {
                    return Qt.SizeAllCursor
                }
                return Qt.ArrowCursor
            }
            if (currentTool === "SELECT_LASSO") return Qt.ArrowCursor
            if (currentTool === "ERASE") return Qt.PointingHandCursor
            return Qt.CrossCursor
        }

        function refreshCursorShape() {
            if (!mouse._alive) return
            const next = computeCursorShape()
            if (mouse.cursorShape !== next) mouse.cursorShape = next
        }

        // Deferred cursor refresh. A child Timer (stopped on destruction) rather than
        // Qt.callLater: a callLater queued by the last mouse/viewport change before a tab
        // closes ran after the canvas's QML context was torn down ("invalid context",
        // "computeCursorShape is not a function").
        property bool _alive: true
        Timer {
            id: cursorRefreshTimer
            interval: 0
            repeat: false
            onTriggered: mouse.refreshCursorShape()
        }
        function scheduleCursorRefresh() {
            if (mouse._alive) cursorRefreshTimer.restart()
        }
        Component.onDestruction: {
            mouse._alive = false
            cursorRefreshTimer.stop()
        }

        onMouseXChanged: scheduleCursorRefresh()
        onMouseYChanged: scheduleCursorRefresh()
        onPanningChanged: refreshCursorShape()
        onMovingTextChanged: refreshCursorShape()
        onRotatingSelectionChanged: refreshCursorShape()
        onResizingSelectionChanged: refreshCursorShape()
        Component.onCompleted: refreshCursorShape()

        Connections {
            target: root
            function onCurrentToolChanged() { mouse.refreshCursorShape() }
            function onSelectedImageIdChanged() { mouse.refreshCursorShape() }
            function onSelectedTextIdChanged() { mouse.refreshCursorShape() }
            function onScaleChanged() { mouse.scheduleCursorRefresh() }
            function onOffsetXChanged() { mouse.scheduleCursorRefresh() }
            function onOffsetYChanged() { mouse.scheduleCursorRefresh() }
            function on_RenderVersionChanged() { mouse.scheduleCursorRefresh() }
        }

        property real pressX: 0
        property real pressY: 0
        property real startPressX: 0
        property real startPressY: 0
        property bool panning: false
        property bool isDragging: false
        property bool isAppControllerDragging: false
        property bool movingSelection: false
        property bool moveThresholdMet: false
        property bool shiftAtPress: false

        // Selection-handle rotate drag state (canvas-space center + unwrapped
        // accumulated angle, so a full-circle drag doesn't jump at the atan2
        // +-pi seam). Triggered by grabbing the bbox's rotate handle directly
        // in SELECT/SELECT_FRAGMENT mode -- no separate tool needed.
        property bool rotatingSelection: false
        property real rotateCenterX: 0
        property real rotateCenterY: 0
        property real rotateLastAngle: 0
        property real rotateRawTotal: 0
        property real rotateAppliedTotal: 0

        // Selection-handle resize drag state. The anchor (canvas-space at
        // press time, chem-space for the backend call) is the handle's
        // geometric opposite point and stays fixed for the whole drag.
        property bool resizingSelection: false
        property real resizeAnchorCanvasX: 0
        property real resizeAnchorCanvasY: 0
        property real resizeAnchorChemX: 0
        property real resizeAnchorChemY: 0
        property real resizeOrigDist: 0
        property bool movingImage: false
        property bool movingText: false
        property real currentResizeFactor: 1.0

        // Keep ancestors (the page ScrollView's Flickable) from taking over a drag.
        preventStealing: true

        // Another item took the pointer grab mid-gesture (a popup or dialog opened, the
        // window lost focus, ...). No onReleased will follow, so end every gesture here:
        // otherwise its flags stay set and later hover moves keep panning, rotating,
        // resizing or dragging a placement ghost. Move/rotate/resize edits the user can
        // already see are committed (one undo step, same as a release), including image
        // moves and resizes that only exist as a preview until release; other previews
        // (placement ghosts, chain previews, rubber bands) are dropped.
        property int activeButton: Qt.NoButton

        function resetLocalGestureFlags() {
            const neededRepaint = panning || rotatingSelection || resizingSelection || movingImage || movingText
            activeButton = Qt.NoButton
            panning = false
            _panningActive = false
            rotatingSelection = false
            resizingSelection = false
            currentResizeFactor = 1.0
            movingImage = false
            movingText = false
            textPreviewDx = 0
            textPreviewDy = 0
            if (isAppControllerDragging) {
                isAppControllerDragging = false
                AppController.cancelDrag()
            }
            if (isDragging && currentTool === "CHAIN")
                AppController.clearChainPreview()
            isDragging = false
            movingSelection = false
            moveThresholdMet = false
            setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null, lassoPath: null })
            if (neededRepaint)
                _renderVersion++
        }

        onCanceled: {
            activeButton = Qt.NoButton
            if (panning) {
                panning = false
                _panningActive = false
                _renderVersion++
            }
            if (rotatingSelection) {
                rotatingSelection = false
                if (selectedImageId < 0)
                    sketch.commitRotate()
            }
            if (resizingSelection) {
                resizingSelection = false
                if (selectedImageId >= 0) {
                    const factor = currentResizeFactor
                    if (Math.abs(factor - 1.0) >= 1e-3)
                        sketch.sendCommand("resizeImage", [selectedImageId, factor, resizeAnchorChemX, resizeAnchorChemY])
                } else {
                    sketch.commitScale()
                }
                currentResizeFactor = 1.0
                _renderVersion++
            }
            if (movingImage) {
                movingImage = false
                // Same displacement the preview shows (mouseX/Y - pressX/Y) and the same
                // 2 px no-op threshold as onReleased.
                const imgDx = mouseX - pressX
                const imgDy = mouseY - pressY
                if (selectedImageId >= 0 && imgDx * imgDx + imgDy * imgDy > 4)
                    sketch.sendCommand("moveImage", [selectedImageId, imgDx / root.chemScale, imgDy / root.chemScale])
                _renderVersion++
            }
            if (movingText) {
                movingText = false
                const tDx = mouseX - startPressX
                const tDy = mouseY - startPressY
                textPreviewDx = 0
                textPreviewDy = 0
                if (selectedTextId >= 0 && tDx * tDx + tDy * tDy > 4) {
                    const t = findTextPrim(selectedTextId)
                    if (t) sketch.moveText(selectedTextId, t.x + tDx / root.chemScale, t.y + tDy / root.chemScale)
                }
                _renderVersion++
                _overlayVersion++
            }
            if (isAppControllerDragging) {
                isAppControllerDragging = false
                AppController.cancelDrag()
            }
            if (movingSelection && moveThresholdMet)
                sketch.commitMove()
            if (isDragging && currentTool === "CHAIN")
                AppController.clearChainPreview()
            isDragging = false
            movingSelection = false
            moveThresholdMet = false
            setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null, lassoPath: null })
        }

        onWheel: (wheel) => {
            if (rotatingSelection || resizingSelection || movingImage || movingText) return
            const zoomBase = Math.max(1.05, Math.min(1.35, AppPreferencesService.wheelZoomFactor || 1.15))
            if (AppPreferencesService.wheelMode === "pan") {
                if (wheel.modifiers & Qt.ControlModifier) {
                    if (wheel.angleDelta.y === 0) return
                    const steps = Math.max(-3, Math.min(3, wheel.angleDelta.y / 120))
                    zoomAt(wheel.x, wheel.y, Math.pow(zoomBase, steps))
                } else {
                    let dx = (wheel.pixelDelta && wheel.pixelDelta.x !== 0)
                        ? wheel.pixelDelta.x : (wheel.angleDelta.x / 120) * 48
                    let dy = (wheel.pixelDelta && wheel.pixelDelta.y !== 0)
                        ? wheel.pixelDelta.y : (wheel.angleDelta.y / 120) * 48
                    if ((wheel.modifiers & Qt.ShiftModifier) && dx === 0 && dy !== 0) {
                        dx = dy
                        dy = 0
                    }
                    if (dx === 0 && dy === 0) return
                    root.offsetX += dx
                    root.offsetY += dy
                    const newAtom = selectionLayer.hitTestAtom(wheel.x, wheel.y)
                    const newBond = (newAtom === null) ? selectionLayer.hitTestBond(wheel.x, wheel.y) : null
                    const nextOverlay = Object.assign({}, sketch.overlayState || {})
                    nextOverlay.hoverAtomId = newAtom
                    nextOverlay.hoverBondId = newBond
                    setOverlayState(nextOverlay)
                }
                wheel.accepted = true
                return
            }
            if (wheel.angleDelta.y === 0) return
            const steps = Math.max(-3, Math.min(3, wheel.angleDelta.y / 120))
            zoomAt(wheel.x, wheel.y, Math.pow(zoomBase, steps))
            wheel.accepted = true
        }

        onPressed: (m) => {
            if (inlineTextEditor.active) root.commitInlineTextEdit()
            if (inlineFormulaEditor.active) root.cancelInlineFormulaEdit()
            root._commitNudge()
            root.forceActiveFocus()
            const hasActiveGesture = panning || isDragging || isAppControllerDragging ||
                                     movingSelection || rotatingSelection || resizingSelection || movingImage || movingText
            if (hasActiveGesture) {
                return
            }
            activeButton = m.button
            pressX = m.x
            pressY = m.y
            startPressX = m.x
            startPressY = m.y
            moveThresholdMet = false
            shiftAtPress = (m.modifiers & Qt.ShiftModifier) !== 0
            if (m.button === Qt.MiddleButton || (m.button === Qt.LeftButton && currentTool === "HAND")) {
                panning = true
                _panningActive = true
                return
            }
            if (m.button === Qt.RightButton) {
                const hitAtom = selectionLayer.hitTestAtom(m.x, m.y)
                const hitBond = (hitAtom === null) ? selectionLayer.hitTestBond(m.x, m.y) : null
                const hitText = (hitAtom === null && hitBond === null && root.hitTestImage(m.x, m.y) === null) ? root.hitTestText(m.x, m.y) : null
                if (hitText !== null) {
                    selectedImageId = -1
                    selectedTextId = hitText.id
                    sketch.selectItem(null, null)
                    _overlayVersion++
                    textContextMenu._hitText = hitText
                    textContextMenu.popup(m.x, m.y)
                } else if (hitAtom !== null) {
                    atomContextMenu._hitAtom = hitAtom
                    atomContextMenu.popup(m.x, m.y)
                } else if (hitBond !== null) {
                    bondContextMenu._hitBond = hitBond
                    bondContextMenu.popup(m.x, m.y)
                } else {
                    canvasContextMenu._clickX = m.x
                    canvasContextMenu._clickY = m.y
                    canvasContextMenu.popup(m.x, m.y)
                }
                return
            }
            if (m.button === Qt.LeftButton) {
                const hitAtom = selectionLayer.hitTestAtom(m.x, m.y)
                const hitBond = hitAtom === null ? selectionLayer.hitTestBond(m.x, m.y) : null
                const hitRxnArrow = (hitAtom === null && hitBond === null) ? selectionLayer.hitTestRxnArrow(m.x, m.y) : null
                const hitRxnPlus = (hitAtom === null && hitBond === null && hitRxnArrow === null) ? selectionLayer.hitTestRxnPlus(m.x, m.y) : null
                const hitMultitailArrow = (hitAtom === null && hitBond === null && hitRxnArrow === null && hitRxnPlus === null) ? selectionLayer.hitTestMultitailArrow(m.x, m.y) : null
                
                if (currentTool === "SELECT" || currentTool === "SELECT_FRAGMENT" || currentTool === "SELECT_RING" || currentTool === "SELECT_CHAIN") {
                    // PowerPoint-style selection handles take priority over the
                    // normal hit-test below since they're drawn on top and only
                    // exist when a qualifying selection is already present.
                    const handleBBox = selectionBBoxCanvas()
                    if (handleBBox) {
                        const handles = selectionHandles(handleBBox)
                        const rdx = m.x - handles.rotate.x, rdy = m.y - handles.rotate.y
                        if (rdx * rdx + rdy * rdy <= 100) {
                            if (selectedImageId >= 0) return
                            const cxm = (handleBBox.minX + handleBBox.maxX) / 2
                            const cym = (handleBBox.minY + handleBBox.maxY) / 2
                            rotatingSelection = true
                            rotateCenterX = cxm
                            rotateCenterY = cym
                            rotateLastAngle = Math.atan2(m.y - cym, m.x - cxm)
                            rotateRawTotal = 0
                            rotateAppliedTotal = 0
                            return
                        }
                        for (let hi = 0; hi < handles.resize.length; ++hi) {
                            const h = handles.resize[hi]
                            const hdx = m.x - h.x, hdy = m.y - h.y
                            if (hdx * hdx + hdy * hdy <= 64) {
                                const anchorChem = canvasToChem(h.anchorX, h.anchorY)
                                resizingSelection = true
                                resizeAnchorCanvasX = h.anchorX
                                resizeAnchorCanvasY = h.anchorY
                                resizeAnchorChemX = anchorChem.x
                                resizeAnchorChemY = anchorChem.y
                                resizeOrigDist = Math.sqrt((h.x - h.anchorX) * (h.x - h.anchorX) + (h.y - h.anchorY) * (h.y - h.anchorY))
                                currentResizeFactor = 1.0
                                return
                            }
                        }
                    }

                    if (hitAtom !== null || hitBond !== null || hitRxnArrow !== null || hitRxnPlus !== null || hitMultitailArrow !== null) {
                        selectedImageId = -1
                        selectedTextId = -1
                    }

                    const shiftHeld = (m.modifiers & Qt.ShiftModifier) !== 0
                    if (shiftHeld && hitAtom !== null) {
                        // Shift+click atom: toggle membership in selection
                        const alreadySel = sketch.selection.atom_ids && sketch.selection.atom_ids.indexOf(hitAtom) >= 0
                        if (alreadySel) {
                            sketch.removeItemFromSelection(hitAtom, null)
                        } else {
                            sketch.addItemToSelection(hitAtom, null)
                        }
                        isDragging = true
                        movingSelection = true
                        refresh()
                    } else if (shiftHeld && hitBond !== null) {
                        // Shift+click bond: toggle membership in selection
                        const alreadySel = sketch.selection.bond_ids && sketch.selection.bond_ids.indexOf(hitBond) >= 0
                        if (alreadySel) {
                            sketch.removeItemFromSelection(null, hitBond)
                        } else {
                            sketch.addItemToSelection(null, hitBond)
                        }
                        isDragging = true
                        movingSelection = false
                        refresh()
                    } else if (shiftHeld) {
                        // Shift+click empty space: start additive rubber band without clearing
                        isDragging = true
                        movingSelection = false
                        setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: Qt.rect(m.x, m.y, 0, 0), bondPreview: null })
                    } else if (hitAtom !== null && sketch.selection.atom_ids && sketch.selection.atom_ids.indexOf(hitAtom) !== -1) {
                        // Clicked an ALREADY selected atom -> prepare to move selection
                        isDragging = true
                        movingSelection = true
                    } else if (hitAtom !== null) {
                        if (currentTool === "SELECT_FRAGMENT") {
                            sketch.selectFragment(hitAtom, null)
                            isDragging = true
                            movingSelection = true
                        } else if (currentTool === "SELECT_RING") {
                            sketch.sendCommand("selectRing", [hitAtom, null])
                            isDragging = true
                            movingSelection = true
                        } else if (currentTool === "SELECT_CHAIN") {
                            sketch.sendCommand("selectChain", [hitAtom, null])
                            isDragging = true
                            movingSelection = true
                        } else {
                            const hitPrim = sketch.primitives.atomsById[hitAtom.toString()]
                            if (hitPrim && hitPrim.isSgroup) {
                                // Sgroup pill: select it and allow moving, no bond preview
                                sketch.selectItem(hitAtom, null)
                                isDragging = true
                                movingSelection = true
                                setOverlayState({ hoverAtomId: hitAtom, hoverBondId: null, dragRect: null, bondPreview: null })
                            } else {
                                // Dragging an unselected atom moves it (ChemDraw-style: drag always
                                // moves). Extending a structure by dragging out a bond is still
                                // available via the dedicated BOND_* tools.
                                sketch.selectItem(hitAtom, null)
                                isDragging = true
                                movingSelection = true
                                setOverlayState({ hoverAtomId: hitAtom, hoverBondId: null, dragRect: null, bondPreview: null })
                            }
                        }
                    } else if (hitBond !== null) {
                        if (currentTool === "SELECT_FRAGMENT") {
                            sketch.selectFragment(null, hitBond)
                            isDragging = true
                            movingSelection = true
                        } else if (currentTool === "SELECT_RING") {
                            sketch.sendCommand("selectRing", [null, hitBond])
                            isDragging = true
                            movingSelection = true
                        } else if (currentTool === "SELECT_CHAIN") {
                            sketch.sendCommand("selectChain", [null, hitBond])
                            isDragging = true
                            movingSelection = true
                        } else if (sketch.selection.bond_ids && sketch.selection.bond_ids.indexOf(hitBond) >= 0 &&
                                   sketch.selection.atom_ids && sketch.selection.atom_ids.length > 0) {
                            // Clicked an ALREADY selected bond (with atoms also selected) -> prepare to move selection
                            isDragging = true
                            movingSelection = true
                        } else {
                            // Dragging an unselected bond moves it (matches the atom case above).
                            sketch.selectItem(null, hitBond)
                            isDragging = true
                            movingSelection = true
                            setOverlayState({ hoverAtomId: null, hoverBondId: hitBond, dragRect: null, bondPreview: null })
                        }
                    } else if (hitRxnArrow !== null) {
                        sketch.selectItem(null, null, hitRxnArrow, null)
                        isDragging = true
                        movingSelection = true
                    } else if (hitRxnPlus !== null) {
                        sketch.selectItem(null, null, null, hitRxnPlus)
                        isDragging = true
                        movingSelection = true
                    } else if (hitMultitailArrow !== null) {
                        sketch.selectItem(null, null, null, null, hitMultitailArrow)
                        isDragging = true
                        movingSelection = true
                    } else {
                        // Nothing chemical hit. Check image hit first (images paint above text), then text hit.
                        const hitImg = hitTestImage(m.x, m.y)
                        const hitText = (hitImg === null) ? hitTestText(m.x, m.y) : null
                        if (clipboardPreview && currentTool === "SELECT" && !hitText && !hitImg) {
                            // Ghost preview is showing (copy/cut is armed) -- left click
                            // commits the paste exactly where the ghost was drawn, instead
                            // of starting a rubber-band selection. One-shot: clear the
                            // preview right after so the SELECT tool reverts to normal
                            // rubber-band selection on the next click (otherwise every
                            // future empty-canvas click would paste again forever, since
                            // clipboardPreview intentionally stays armed for Ctrl+V/right-
                            // click-Paste repeatability -- see ChemCanvas.qml clipboardPreview).
                            const pastePos = canvasToChem(m.x, m.y)
                            sketch.pasteSelection(pastePos.x, pastePos.y)
                            clipboardPreview = null
                            refresh()
                            return
                        }
                        if (hitImg) {
                            selectedTextId = -1
                            selectedImageId = hitImg.id
                            isDragging = true
                            movingImage = true
                            sketch.selectItem(null, null)
                            refresh()
                        } else if (hitText) {
                            selectedImageId = -1
                            selectedTextId = hitText.id
                            isDragging = true
                            movingText = true
                            textPreviewDx = 0
                            textPreviewDy = 0
                            sketch.selectItem(null, null)
                            setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null })
                            _overlayVersion++
                        } else {
                            selectedImageId = -1
                            selectedTextId = -1
                            sketch.selectItem(null, null)
                            isDragging = true
                            movingSelection = false
                            setOverlayState({
                                hoverAtomId: null,
                                hoverBondId: null,
                                dragRect: Qt.rect(m.x, m.y, 0, 0),
                                bondPreview: null
                            })
                        }
                    }
                } else if (currentTool === "ERASE") {
                    const hitImg = hitTestImage(m.x, m.y)
                    const hitText = (hitImg === null) ? hitTestText(m.x, m.y) : null
                    if (hitAtom !== null) {
                        sketch.deleteAtomById(hitAtom)
                        refresh()
                    } else if (hitBond !== null) {
                        sketch.deleteBondById(hitBond)
                        refresh()
                    } else if (hitRxnArrow !== null) {
                        sketch.sendCommand("deleteRxnArrow", [hitRxnArrow])
                        refresh()
                    } else if (hitRxnPlus !== null) {
                        sketch.sendCommand("deleteRxnPlus", [hitRxnPlus])
                        refresh()
                    } else if (hitMultitailArrow !== null) {
                        sketch.deleteMultitailArrow(hitMultitailArrow)
                        refresh()
                    } else if (hitImg !== null) {
                        if (selectedImageId === hitImg.id) selectedImageId = -1
                        sketch.deleteImage(hitImg.id)
                        refresh()
                    } else if (hitText !== null) {
                        sketch.deleteText(hitText.id)
                        refresh()
                    }
                } else if (currentTool.startsWith("BOND_")) {
                    if (hitBond !== null && hitAtom === null) {
                        isDragging = true
                        setOverlayState({
                            hoverAtomId: null,
                            hoverBondId: hitBond,
                            dragRect: null,
                            bondPreview: null
                        })
                        return
                    }
                    let startAtomId = resolveHitAtom(hitAtom)
                    const chemP = canvasToChem(m.x, m.y)
                    let startX = chemP.x
                    let startY = chemP.y
                    if (startAtomId !== null && sketch.primitives && sketch.primitives.atomsById) {
                        const startAtom = sketch.primitives.atomsById[String(startAtomId)]
                            || (hitAtom !== null ? sketch.primitives.atomsById[String(hitAtom)] : null)
                        if (startAtom) {
                            startX = startAtom.x
                            startY = startAtom.y
                        }
                    }
                    isDragging = true
                    setOverlayState({
                        hoverAtomId: hitAtom,
                        hoverBondId: hitBond,
                        dragRect: null,
                        bondPreview: {
                            startAtomId: startAtomId,
                            startX: startX,
                            startY: startY,
                            endX: m.x,
                            endY: m.y
                        }
                    })
                } else if (currentTool.startsWith("USER_")) {
                    const cP = canvasToChem(m.x, m.y)
                    const index = parseInt(currentTool.substring(5))
                    if (window._userTemplates && index >= 0 && index < window._userTemplates.length) {
                        sketch.importKetAtPosition(window._userTemplates[index].data, cP.x, cP.y)
                    }
                    refresh()
                } else if (currentTool.startsWith("ATOM_") || currentTool.startsWith("FG_") || currentTool.startsWith("SS_") || currentTool.startsWith("LIB_") || currentTool.startsWith("TEMPLATE_")) {
                    if (hitAtom !== null) {
                        const cP = canvasToChem(m.x, m.y)
                        // resolveHitAtom: hitAtom may be a contracted sgroup pill id here.
                        // The drag-end fallback path already resolves this (see
                        // resolveHitAtom(hid) below); without it here too, starting a drag
                        // on top of an existing pill grafts nothing and the new group lands
                        // as a disconnected fragment instead of bonding to it.
                        AppController.handleDragStart(currentTool, resolveHitAtom(hitAtom), m.x, m.y, cP.x, cP.y)
                        isAppControllerDragging = true
                    } else {
                        if (currentTool.startsWith("ATOM_")) {
                            const atomLabel = currentTool.split("_")[1]
                            const cP = canvasToChem(m.x, m.y)
                            sketch.addAtom(atomLabel, cP.x, cP.y, 0)
                            refresh()
                        } else if (currentTool.startsWith("FG_") || currentTool.startsWith("SS_")) {
                            const cP = canvasToChem(m.x, m.y)
                            sketch.insertFunctionalGroup(currentTool, cP.x, cP.y, -1, currentTool.startsWith("FG_") ? AppController.fgFullStructure : false)
                            refresh()
                        } else if (currentTool.startsWith("LIB_")) {
                            const cP = canvasToChem(m.x, m.y)
                            // Clicking directly on an existing bond fuses the template's
                            // designated ring edge onto it (library.sdf <bondid> metadata);
                            // the worker falls back to plain placement itself when the
                            // template has no fusion metadata, so no check needed here.
                            // Mirrors the TEMPLATE_ branch below, which already passes
                            // hitBond into getRingPreviewCoords the same way.
                            if (hitBond !== null)
                                sketch.insertLibraryTemplateFused(currentTool, cP.x, cP.y, hitBond)
                            else
                                sketch.insertFunctionalGroup(currentTool, cP.x, cP.y, -1, false)
                            refresh()
                        } else if (currentTool.startsWith("TEMPLATE_")) {
                            const cP2 = canvasToChem(m.x, m.y)
                            let ringSize = 6
                            if (currentTool === "TEMPLATE_BENZENE") {
                                ringSize = 6
                            } else {
                                const parsed = parseInt(currentTool.split("_")[1])
                                if (!isNaN(parsed)) ringSize = parsed
                            }
                            var coords = sketch.getRingPreviewCoords(
                                ringSize, cP2.x, cP2.y, hitAtom, hitBond
                            );
                            if (coords && coords.length > 0) {
                                const coordList = []
                                for (let i = 0; i < coords.length; i++) {
                                    coordList.push(coords[i].x);
                                    coordList.push(coords[i].y);
                                }
                                sketch.addRing(coordList, currentTool === "TEMPLATE_BENZENE")
                            }
                            refresh()
                        }
                    }
                } else if (currentTool === "CHAIN") {
                    // Drag lays a zig-zag carbon chain; the bond-preview line doubles
                    // as the drag feedback (same overlay the BOND tools use).
                    isDragging = true
                    setOverlayState({
                        hoverAtomId: null, hoverBondId: null, dragRect: null,
                        bondPreview: { startX: canvasToChem(m.x, m.y).x, startY: canvasToChem(m.x, m.y).y, endX: m.x, endY: m.y }
                    })
                } else if (currentTool === "TEXT" || currentTool === "TEXT_NUMBER") {
                    const hitText = hitTestText(m.x, m.y)
                    const cP = canvasToChem(m.x, m.y)
                    if (hitText !== null) {
                        root.startInlineTextEdit(hitText)
                    } else if (currentTool === "TEXT" && hitAtom !== null) {
                        root.startInlineFormulaEdit(hitAtom)
                    } else if (currentTool === "TEXT" && (m.modifiers & Qt.ShiftModifier) !== 0) {
                        root.startInlineFormulaAtPoint(cP.x, cP.y)
                    } else {
                        let defaultText = ""
                        let defBold = false
                        if (currentTool === "TEXT_NUMBER") {
                            defaultText = computeNextNumbering()
                            defBold = true
                        }
                        root.startNewInlineText(cP.x, cP.y, defaultText, defBold)
                    }
                } else if (currentTool === "IMAGE") {
                    const cP = canvasToChem(m.x, m.y)
                    imageInsertRequested(cP.x, cP.y)
                } else if (currentTool === "RXN_ARROW") {
                    const cP = canvasToChem(m.x, m.y)
                    sketch.addRxnArrow(cP.x, cP.y, currentArrowMode)
                    refresh()
                } else if (currentTool === "MULTITAIL_ARROW") {
                    const cP = canvasToChem(m.x, m.y)
                    sketch.addMultitailArrow(cP.x, cP.y)
                    refresh()
                } else if (currentTool === "RXN_PLUS") {
                    const cP = canvasToChem(m.x, m.y)
                    sketch.addRxnPlus(cP.x, cP.y)
                    refresh()
                } else if (currentTool.startsWith("CHARGE_")) {
                    if (hitAtom !== null) {
                        // resolveHitAtom: hitAtom may be a contracted sgroup pill id, which
                        // isn't a real entry in the backend's atom table -- changeAtomCharge
                        // would silently do nothing without this (same fix as resolveHitAtom's
                        // other callers, e.g. bond drawing).
                        const realAtomId = resolveHitAtom(hitAtom)
                        const atom = sketch.primitives.atomsById[realAtomId.toString()]
                        if (atom) {
                            const currentCharge = atom.charge || 0
                            const newCharge = currentTool === "CHARGE_PLUS" ? currentCharge + 1 : currentCharge - 1
                            sketch.changeAtomCharge(realAtomId, newCharge)
                            refresh()
                        }
                    }
                } else if (currentTool === "AAM") {
                    if (hitAtom !== null) {
                        const realAtomId = resolveHitAtom(hitAtom)
                        const atom = sketch.primitives.atomsById[realAtomId.toString()]
                        if (atom) {
                            const currentAam = atom.aam || 0
                            const newAam = (m.modifiers & Qt.ShiftModifier) ? 0 : (currentAam >= 99 ? 0 : currentAam + 1)
                            sketch.setAtomMapping(realAtomId, newAam)
                            refresh()
                        }
                    }
                } else if (currentTool === "SELECT_LASSO") {
                    isDragging = true
                    setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null, lassoPath: [Qt.point(m.x, m.y)] })
                }
            }
        }

        // Clear the hover when the pointer leaves, so letter keys typed
        // elsewhere do not relabel the atom that was last under it.
        onExited: {
            labelLayer.hideCheckWarningTip()
            if (pressed) return
            const o = sketch.overlayState
            if (o.hoverAtomId != null || o.hoverBondId != null || o.hoverRingSize)
                setOverlayState(Object.assign({}, o, { hoverAtomId: null, hoverBondId: null, hoverRingSize: null }))
        }
        onPositionChanged: (m) => {
            // This MouseArea is above LabelLayer and takes all hover events, so forward the
            // position for the check-warning badge tooltip (hidden while a button is held).
            if (pressed) labelLayer.hideCheckWarningTip()
            else labelLayer.updateCheckWarningHover(m.x, m.y)
            if (panning) {
                offsetX += m.x - pressX
                offsetY += m.y - pressY
                pressX = m.x
                pressY = m.y
                setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null })
                return
            }

            if (rotatingSelection) {
                const angleNow = Math.atan2(m.y - rotateCenterY, m.x - rotateCenterX)
                let d = angleNow - rotateLastAngle
                if (d > Math.PI) d -= 2 * Math.PI
                if (d < -Math.PI) d += 2 * Math.PI
                rotateRawTotal += d
                rotateLastAngle = angleNow
                const shiftHeld = (m.modifiers & Qt.ShiftModifier) !== 0
                const stepDeg = root.fixedAngleSnapDeg > 0 ? root.fixedAngleSnapDeg : 15.0
                const step = stepDeg * Math.PI / 180.0
                const desiredTotal = shiftHeld ? Math.round(rotateRawTotal / step) * step : rotateRawTotal
                const incremental = desiredTotal - rotateAppliedTotal
                if (incremental !== 0) {
                    sketch.rotateSelectionLive(incremental)
                    rotateAppliedTotal = desiredTotal
                    refresh()
                }
                return
            }

            if (resizingSelection) {
                const rdx = m.x - resizeAnchorCanvasX, rdy = m.y - resizeAnchorCanvasY
                const dist = Math.sqrt(rdx * rdx + rdy * rdy)
                if (resizeOrigDist > 0) {
                    const factor = Math.max(0.05, dist / resizeOrigDist)
                    if (selectedImageId >= 0) {
                        currentResizeFactor = factor
                        _renderVersion++
                    } else {
                        sketch.scaleSelectionLive(factor, resizeAnchorChemX, resizeAnchorChemY)
                        refresh()
                    }
                }
                return
            }

            const hoverAtomId = selectionLayer.hitTestAtom(m.x, m.y)
            const hoverBondId = hoverAtomId === null ? selectionLayer.hitTestBond(m.x, m.y) : null

            if (isAppControllerDragging) {
                // Was hardcoded (m.x, m.y, 1.0): the pixel-to-chemical conversion inside
                // PlacementPreviewManager::updatePreview used a stale hardcoded 37.8
                // instead of the actual zoom-aware chemScale (pixels per 1 chemical unit,
                // same value canvasToChem/chemToCanvas use), and the placement distance was
                // 1.0 chemical units instead of 1.5 (chem-core.js's StandardBondLength) --
                // together, every drag-placed atom/fragment landed at the wrong distance
                // from its neighbor, worse the more zoomed in/out you were.
                AppController.handleDrag(m.x, m.y, chemScale, docBondLength)
                return
            }

            if (isDragging) {
                if (!(m.buttons & Qt.LeftButton)) {
                    if (movingSelection && moveThresholdMet) sketch.commitMove()
                    resetLocalGestureFlags()
                    setOverlayState({ hoverAtomId: hoverAtomId, hoverBondId: hoverBondId, dragRect: null, bondPreview: null })
                    return
                }

                if (currentTool === "CHAIN") {
                    // Live zigzag ghost (matches what addChain will actually commit) via
                    // AppController/ChainPlacementEngine, published into overlayState.
                    // previewAtoms/previewBonds and rendered by ToolOverlay.qml. bondPreview
                    // itself is deliberately left frozen at its press-time value (a zero-length
                    // segment) rather than updated to the live mouse position, so the old plain
                    // rubber-band line this overlay used to draw for CHAIN doesn't render on
                    // top of the new zigzag ghost.
                    //
                    // Ordering matters here: setOverlayState() replaces sketch.overlayState
                    // wholesale (it's `sketch.overlayState = s`, not a merge), while
                    // AppController.updateChainPreview() does a proper C++-side read-modify-write
                    // that preserves whatever is already in overlayState. Calling
                    // updateChainPreview() AFTER setOverlayState() means its merge is the one
                    // that lands; doing it the other way around silently wiped out the
                    // previewAtoms/previewBonds it had just set, one JS tick before any repaint.
                    const bp = sketch.overlayState.bondPreview
                    if (bp) {
                        const curChem = canvasToChem(m.x, m.y)
                        setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: bp })
                        // Chain geometry lives in chem-coordinate space (bp.startX/startY and
                        // curChem are both canvasToChem output), so the divisor here must be
                        // v8_worker.js addChain's own chem-unit bond length (chem-core.js:
                        // StandardBondLength = MonomerSize(0.75) * 2 = 1.5) - NOT root.bondLength
                        // (Theme.baseBondLength, a PIXEL value used for canvas<->chem scaling
                        // elsewhere). Passing the pixel value here was the first attempt and
                        // produced a wildly oversized single-segment ghost: a chem-space distance
                        // of ~13 units divided by ~19 (pixels, wrong unit) rounds down to 1 bond,
                        // then that 1 bond's "length" gets stepped by 19 chem-units instead of
                        // 1.5, landing the second atom ~19x too far away.
                        AppController.updateChainPreview(bp.startX, bp.startY, curChem.x, curChem.y, docBondLength, root.chainAngleDeg)
                    }
                    return
                }

                if (currentTool === "SELECT_LASSO") {
                    const path = (sketch.overlayState.lassoPath || []).concat([Qt.point(m.x, m.y)])
                    setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null, lassoPath: path })
                    return
                }

                if (currentTool === "SELECT" || currentTool === "SELECT_FRAGMENT" || currentTool === "SELECT_RING" || currentTool === "SELECT_CHAIN") {
                    if (movingText) {
                        root.textPreviewDx = m.x - startPressX
                        root.textPreviewDy = m.y - startPressY
                        _renderVersion++
                        _overlayVersion++
                    } else if (movingImage) {
                        _renderVersion++
                    } else if (movingSelection) {
                        if (!moveThresholdMet) {
                            if (Math.abs(m.x - startPressX) < 5 && Math.abs(m.y - startPressY) < 5) {
                                return
                            }
                            moveThresholdMet = true
                            pressX = startPressX
                            pressY = startPressY
                        }
                        const dx = m.x - pressX
                        const dy = m.y - pressY
                        const chemDx = dx / root.chemScale
                        const chemDy = dy / root.chemScale
                        sketch.moveSelection(chemDx, chemDy)
                        refresh()
                        pressX = m.x
                        pressY = m.y
                    } else if (sketch.overlayState.bondPreview) {
                        // Smart drawing bond
                        let targetX = m.x
                        let targetY = m.y
                        if (hoverAtomId !== null && hoverAtomId !== sketch.overlayState.bondPreview.startAtomId) {
                            for (let i = 0; i < sketch.primitives.atoms.length; i++) {
                                if (sketch.primitives.atoms[i].id === hoverAtomId) {
                                    const aPos = chemToCanvas(sketch.primitives.atoms[i].x, sketch.primitives.atoms[i].y)
                                    targetX = aPos.x
                                    targetY = aPos.y
                                    break
                                }
                            }
                        } else {
                            const shiftHeld = (m.modifiers & Qt.ShiftModifier) !== 0
                            const endChem = root.computeBondDragEndChem(
                                sketch.overlayState.bondPreview.startX,
                                sketch.overlayState.bondPreview.startY,
                                targetX, targetY, shiftHeld)
                            const endPx = chemToCanvas(endChem.x, endChem.y)
                            targetX = endPx.x
                            targetY = endPx.y
                        }
                        setOverlayState({
                            hoverAtomId: hoverAtomId,
                            hoverBondId: hoverBondId,
                            dragRect: null,
                            bondPreview: {
                                startAtomId: sketch.overlayState.bondPreview.startAtomId,
                                startX: sketch.overlayState.bondPreview.startX,
                                startY: sketch.overlayState.bondPreview.startY,
                                endX: targetX,
                                endY: targetY
                            }
                        })
                    } else if (sketch.overlayState.dragRect !== null) {
                        const x = Math.min(pressX, m.x)
                        const y = Math.min(pressY, m.y)
                        const w = Math.abs(m.x - pressX)
                        const h = Math.abs(m.y - pressY)
                        setOverlayState({
                            hoverAtomId: hoverAtomId,
                            hoverBondId: hoverBondId,
                            dragRect: Qt.rect(x, y, w, h),
                            bondPreview: null
                        })
                    }
                    return
                } else if (currentTool.startsWith("BOND_") && sketch.overlayState.bondPreview) {
                    let targetX = m.x
                    let targetY = m.y
                    if (hoverAtomId !== null && hoverAtomId !== sketch.overlayState.bondPreview.startAtomId) {
                        // Snap to atom
                        for (let i = 0; i < sketch.primitives.atoms.length; i++) {
                            if (sketch.primitives.atoms[i].id === hoverAtomId) {
                                const aPos = chemToCanvas(sketch.primitives.atoms[i].x, sketch.primitives.atoms[i].y)
                                targetX = aPos.x
                                targetY = aPos.y
                                break
                            }
                        }
                    } else {
                        const shiftHeld = (m.modifiers & Qt.ShiftModifier) !== 0
                        const endChem = root.computeBondDragEndChem(
                            sketch.overlayState.bondPreview.startX,
                            sketch.overlayState.bondPreview.startY,
                            targetX, targetY, shiftHeld)
                        const endPx = chemToCanvas(endChem.x, endChem.y)
                        targetX = endPx.x
                        targetY = endPx.y
                    }
                    setOverlayState({
                        hoverAtomId: hoverAtomId,
                        hoverBondId: hoverBondId,
                        dragRect: null,
                        bondPreview: {
                            startAtomId: sketch.overlayState.bondPreview.startAtomId,
                            startX: sketch.overlayState.bondPreview.startX,
                            startY: sketch.overlayState.bondPreview.startY,
                            endX: targetX,
                            endY: targetY
                        }
                    })
                    return
                }
            }

            // Normal hover logic
            let hoverRingSize = null
            if (currentTool.startsWith("TEMPLATE_")) {
                // TEMPLATE_BENZENE has no numeric suffix; without the explicit 6 the
                // benzene tool gets no ring ghost at all.
                hoverRingSize = currentTool === "TEMPLATE_BENZENE" ? 6 : (parseInt(currentTool.split("_")[1]) || null);
            }
            if (hoverAtomId !== sketch.overlayState.hoverAtomId || hoverBondId !== sketch.overlayState.hoverBondId || hoverRingSize !== null) {
                setOverlayState({
                    hoverAtomId: hoverAtomId,
                    hoverBondId: hoverBondId,
                    dragRect: sketch.overlayState.dragRect,
                    bondPreview: sketch.overlayState.bondPreview,
                    hoverRingSize: hoverRingSize,
                    mouseX: m.x,
                    mouseY: m.y
                })
            }
        }

        onReleased: (m) => {
            if (activeButton !== Qt.NoButton && m.button !== activeButton) {
                return
            }
            activeButton = Qt.NoButton
            if (panning) {
                panning = false
                _panningActive = false
                _renderVersion++  // force full repaint of all layers
                return
            }
            if (rotatingSelection) {
                rotatingSelection = false
                if (selectedImageId >= 0) {
                    // Images are not rotatable, ignore
                } else {
                    sketch.commitRotate()
                }
                return
            }
            if (resizingSelection) {
                resizingSelection = false
                if (selectedImageId >= 0) {
                    const factor = currentResizeFactor
                    currentResizeFactor = 1.0
                    // A factor of ~1 is a no-op that would only add an empty undo step
                    if (Math.abs(factor - 1.0) >= 1e-3)
                        sketch.sendCommand("resizeImage", [selectedImageId, factor, resizeAnchorChemX, resizeAnchorChemY])
                    _renderVersion++
                    refresh()
                } else {
                    currentResizeFactor = 1.0
                    sketch.commitScale()
                }
                return
            }
            if (movingText) {
                movingText = false
                isDragging = false
                const dx = m.x - startPressX
                const dy = m.y - startPressY
                textPreviewDx = 0
                textPreviewDy = 0
                if (selectedTextId >= 0 && dx * dx + dy * dy > 4) {
                    const t = findTextPrim(selectedTextId)
                    if (t) sketch.moveText(selectedTextId, t.x + dx / root.chemScale, t.y + dy / root.chemScale)
                } else {
                    _renderVersion++
                    _overlayVersion++
                }
                return
            }
            if (movingImage) {
                movingImage = false
                isDragging = false
                const dx = m.x - startPressX
                const dy = m.y - startPressY
                const chemDx = dx / root.chemScale
                const chemDy = dy / root.chemScale
                if (dx * dx + dy * dy > 4) {
                    sketch.sendCommand("moveImage", [selectedImageId, chemDx, chemDy])
                } else {
                    _renderVersion++
                }
                refresh()
                return
            }
            if (isDragging && currentTool === "SELECT_LASSO") {
                isDragging = false
                const path = sketch.overlayState.lassoPath || []
                setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null, lassoPath: null })
                if (path.length >= 3) {
                    const flat = []
                    for (let i = 0; i < path.length; ++i) {
                        const cp = canvasToChem(path[i].x, path[i].y)
                        flat.push(cp.x); flat.push(cp.y)
                    }
                    sketch.selectByLasso(flat)
                }
                return
            }
            if (isDragging && currentTool === "CHAIN") {
                isDragging = false
                AppController.clearChainPreview()
                const bp = sketch.overlayState.bondPreview
                setOverlayState({ hoverAtomId: null, hoverBondId: null, dragRect: null, bondPreview: null })
                if (bp) {
                    const endChem = canvasToChem(m.x, m.y)
                    const dx = endChem.x - bp.startX, dy = endChem.y - bp.startY
                    if (dx * dx + dy * dy > 0.25) {  // ignore sub-half-bond accidental drags
                        sketch.addChain(bp.startX, bp.startY, endChem.x, endChem.y)
                        refresh()
                    }
                }
                return
            }
            if (isAppControllerDragging) {
                isAppControllerDragging = false
                let wasDrag = AppController.handleDragEnd()
                if (!wasDrag) {
                    // Fallback to click behavior
                    if (currentTool.startsWith("ATOM_")) {
                        const atomLabel = currentTool.split("_")[1]
                        if (sketch.overlayState.hoverAtomId !== null) {
                            sketch.changeAtomLabel(resolveHitAtom(sketch.overlayState.hoverAtomId), atomLabel)
                        }
                    } else if (currentTool.startsWith("FG_") || currentTool.startsWith("SS_") || currentTool.startsWith("LIB_")) {
                        if (sketch.overlayState.hoverAtomId !== null) {
                            const hid = sketch.overlayState.hoverAtomId
                            const atom = sketch.primitives.atomsById[hid.toString()]
                            const realTargetId = resolveHitAtom(hid)
                            sketch.insertFunctionalGroup(currentTool, atom.x, atom.y, realTargetId, currentTool.startsWith("FG_") ? AppController.fgFullStructure : false)
                        }
                    } else if (currentTool.startsWith("TEMPLATE_")) {
                        const cP2 = canvasToChem(m.x, m.y)
                        let ringSize = 6
                        if (currentTool === "TEMPLATE_BENZENE") { ringSize = 6 }
                        else { const parsed = parseInt(currentTool.split("_")[1]); if (!isNaN(parsed)) ringSize = parsed; }
                        
                        var coords = sketch.getRingPreviewCoords(
                            ringSize, cP2.x, cP2.y, sketch.overlayState.hoverAtomId, null
                        );
                        if (coords && coords.length > 0) {
                            const coordList = []
                            for (let i = 0; i < coords.length; i++) {
                                coordList.push(coords[i].x); coordList.push(coords[i].y);
                            }
                            sketch.addRing(coordList, currentTool === "TEMPLATE_BENZENE")
                        }
                    }
                }
                refresh()
                return
            }

            if (isDragging) {
                isDragging = false
                if (currentTool === "SELECT" || currentTool === "SELECT_FRAGMENT" || currentTool === "SELECT_RING" || currentTool === "SELECT_CHAIN") {
                    if (movingSelection) {
                        movingSelection = false
                        if (moveThresholdMet) {
                            moveThresholdMet = false
                            sketch.commitMove()
                        }
                    } else if (sketch.overlayState.bondPreview) {
                        const dx = m.x - startPressX
                        const dy = m.y - startPressY
                        if (Math.abs(dx) < 5 && Math.abs(dy) < 5) {
                            // Short click -> just select it
                            sketch.selectItem(sketch.overlayState.bondPreview.startAtomId, null)
                        } else {
                            // Drew a bond!
                            const endAtomId = resolveHitAtom(sketch.overlayState.hoverAtomId)
                            const startAtomId = sketch.overlayState.bondPreview.startAtomId
                            if (endAtomId === null) {
                                const shiftHeld = (m.modifiers & Qt.ShiftModifier) !== 0
                                const endChemP = root.computeBondDragEndChem(
                                    sketch.overlayState.bondPreview.startX,
                                    sketch.overlayState.bondPreview.startY,
                                    m.x, m.y, shiftHeld)
                                sketch.addBondAndAtom(startAtomId, "C", endChemP.x, endChemP.y, 1, 0)
                            } else if (startAtomId !== endAtomId) {
                                sketch.addBond(startAtomId, endAtomId, 1, 0)
                            }
                            refresh()
                        }
                    } else if (sketch.overlayState.dragRect !== null) {
                        const dx = m.x - startPressX
                        const dy = m.y - startPressY
                        if (Math.abs(dx) >= 5 || Math.abs(dy) >= 5) {
                            const r = sketch.overlayState.dragRect
                            const tl = canvasToChem(r.x, r.y)
                            const br = canvasToChem(r.x + r.width, r.y + r.height)
                            if (shiftAtPress) {
                                sketch.addSelectionByRect(tl.x, tl.y, br.x, br.y)
                            } else {
                                sketch.selectByRect(tl.x, tl.y, br.x, br.y)
                            }
                        } else if (sketch.overlayState.hoverBondId !== null && sketch.overlayState.hoverAtomId === null) {
                            // Short click on bond: select it (SELECT) or cycle type (if already selected)
                            const hitBond = sketch.overlayState.hoverBondId
                            const alreadySel = sketch.selection.bond_ids && sketch.selection.bond_ids.indexOf(hitBond) >= 0
                            if (alreadySel && currentTool === "SELECT") {
                                // Second click cycles bond type: 1→2→3→1
                                let bObj = null
                                for (let j = 0; j < sketch.primitives.bonds.length; j++) {
                                    if (sketch.primitives.bonds[j].id === hitBond) { bObj = sketch.primitives.bonds[j]; break; }
                                }
                                if (bObj) {
                                    sketch.changeBondType(hitBond, bObj.type === 1 ? 2 : (bObj.type === 2 ? 3 : 1), 0)
                                    refresh()
                                }
                            } else {
                                sketch.selectItem(null, hitBond)
                            }
                        } else {
                            // Short click on truly empty canvas (no atom/bond hit): deselect.
                            sketch.selectItem(null, null)
                        }
                    }
                } else if (currentTool.startsWith("BOND_")) {
                    if (sketch.overlayState.hoverBondId !== null && sketch.overlayState.bondPreview === null) {
                        const dx = m.x - pressX
                        const dy = m.y - pressY
                        if (Math.abs(dx) < 5 && Math.abs(dy) < 5) {
                            const targetBond = sketch.overlayState.hoverBondId
                            let newType = 1, newStereo = 0
                            if (currentTool === "BOND_UP") { newType = 1; newStereo = 1 }
                            else if (currentTool === "BOND_DOWN") { newType = 1; newStereo = 6 }
                            else if (currentTool === "BOND_UPDOWN") { newType = 1; newStereo = 4 }
                            else if (currentTool === "BOND_1") {
                                let bObj = null
                                for (let k=0; k<sketch.primitives.bonds.length; k++) {
                                    if (sketch.primitives.bonds[k].id === targetBond) { bObj = sketch.primitives.bonds[k]; break; }
                                }
                                if (bObj) {
                                    newType = bObj.type === 1 ? 2 : (bObj.type === 2 ? 3 : 1)
                                }
                            } else {
                                newType = parseInt(currentTool.split("_")[1]) || 1
                            }
                            sketch.changeBondType(targetBond, newType, newStereo)
                            refresh()
                        }
                    } else if (sketch.overlayState.bondPreview) {
                        let endAtomId = resolveHitAtom(sketch.overlayState.hoverAtomId)
                        const startAtomId = sketch.overlayState.bondPreview.startAtomId  // already resolved on press
                        const startX = sketch.overlayState.bondPreview.startX
                        const startY = sketch.overlayState.bondPreview.startY
                        let newType = 1, newStereo = 0
                        if (currentTool === "BOND_UP") { newType = 1; newStereo = 1 }
                        else if (currentTool === "BOND_DOWN") { newType = 1; newStereo = 6 }
                        else if (currentTool === "BOND_UPDOWN") { newType = 1; newStereo = 4 }
                        else { newType = parseInt(currentTool.split("_")[1]) || 1 }

                        // A plain click (no real drag) must still place a full standard-length
                        // bond, like ChemDraw and other professional editors -- not the raw,
                        // barely-moved mouse position, which put both atoms on top of each
                        // other (rendered as a zero-length overlapping stub). On empty canvas
                        // this is a simple horizontal default (1.5 = chem-core's
                        // StandardBondLength, already hardcoded the same way for the Chain tool
                        // above; angle-0 matches the old engine's own getLargestEmptyAngle
                        // no-neighbors default). Clicking on an existing atom instead asks
                        // suggestBondEndpoint to reuse AtomPlacementEngine's own
                        // existing-neighbor-aware angle snap (the same engine the ATOM_/FG_
                        // tools' click-to-extend gesture already uses), so the new bond doesn't
                        // land on top of one that's already there.
                        const clickDx = m.x - pressX, clickDy = m.y - pressY
                        let wasClick = (clickDx * clickDx + clickDy * clickDy) < 25
                        const shiftHeld = (m.modifiers & Qt.ShiftModifier) !== 0
                        let endChemP = wasClick
                            ? { x: startX + docBondLength, y: startY }
                            : root.computeBondDragEndChem(startX, startY, m.x, m.y, shiftHeld)
                        if (!wasClick) {
                            // Grid snap can pull a short drag's end back onto its start; a
                            // zero-length bond (two atoms at identical coordinates) is never
                            // wanted, so treat that drag as a click.
                            const snapDx = endChemP.x - startX, snapDy = endChemP.y - startY
                            if (snapDx * snapDx + snapDy * snapDy < 1e-6 * docBondLength * docBondLength) {
                                wasClick = true
                                endChemP = { x: startX + docBondLength, y: startY }
                            }
                        }
                        if (wasClick && startAtomId !== null) {
                            const suggested = sketch.suggestBondEndpoint(startAtomId, docBondLength)
                            if (suggested && suggested.x !== undefined) endChemP = suggested
                        }
                        if ((endAtomId === null || (wasClick && endAtomId === startAtomId)) && endChemP) {
                            const snappedCanvasP = root.chemToCanvas(endChemP.x, endChemP.y)
                            const snappedHit = selectionLayer.hitTestAtom(snappedCanvasP.x, snappedCanvasP.y)
                            if (snappedHit !== null) {
                                const resolvedSnap = resolveHitAtom(snappedHit)
                                if (resolvedSnap !== startAtomId) endAtomId = resolvedSnap
                            }
                        }
                        // A plain click landing back on the very atom the drag started from
                        // (mouse never really left it) must extend by one bond, exactly like
                        // landing on empty canvas -- not silently do nothing, which is what
                        // the startAtomId !== endAtomId check below would otherwise do.
                        const clickedOwnStart = wasClick && endAtomId === startAtomId

                        if (startAtomId === null) {
                            if (endAtomId === null) {
                                sketch.addBondBetweenCoords(startX, startY, endChemP.x, endChemP.y, newType, newStereo)
                            } else {
                                sketch.addBondAndAtom(endAtomId, "C", startX, startY, newType, newStereo)
                            }
                        } else {
                            if (endAtomId === null || clickedOwnStart) {
                                sketch.addBondAndAtom(startAtomId, "C", endChemP.x, endChemP.y, newType, newStereo)
                            } else if (startAtomId !== endAtomId) {
                                sketch.addBond(startAtomId, endAtomId, newType, newStereo)
                            }
                        }
                        refresh()
                    }
                }
                setOverlayState({
                    hoverAtomId: sketch.overlayState.hoverAtomId,
                    hoverBondId: sketch.overlayState.hoverBondId,
                    dragRect: null,
                    bondPreview: null
                })
            }
        }

        onDoubleClicked: (m) => {
            if (m.button !== Qt.LeftButton) return
            if (currentTool === "SELECT" || currentTool === "SELECT_FRAGMENT" || currentTool === "SELECT_RING" || currentTool === "SELECT_CHAIN") {
                const hitAtom = selectionLayer.hitTestAtom(m.x, m.y)
                if (hitAtom !== null) {
                    // Cancel drag from the second press so onReleased is a no-op
                    isDragging = false
                    movingSelection = false
                    setOverlayState({ hoverAtomId: hitAtom, hoverBondId: null, dragRect: null, bondPreview: null })
                    const prim = sketch.primitives.atomsById[hitAtom.toString()]
                    if (prim && prim.isSgroup) {
                        sketch.sendCommand("toggleSgroupExpanded", [hitAtom])
                    } else {
                        root.atomPropertiesRequested(hitAtom)
                    }
                    return
                }
                const hitText = (root.hitTestImage(m.x, m.y) === null) ? root.hitTestText(m.x, m.y) : null
                if (hitText !== null) {
                    isDragging = false
                    movingSelection = false
                    movingImage = false
                    movingText = false
                    textPreviewDx = 0
                    textPreviewDy = 0
                    root.startInlineTextEdit(hitText)
                }
            }
        }
    }

    Menu {
        id: atomContextMenu
        property var _hitAtom: null

        MenuItem {
            text: "Edit Atom / Formula\u2026"
            onTriggered: if (atomContextMenu._hitAtom !== null) root.startInlineFormulaEdit(atomContextMenu._hitAtom)
        }
        MenuItem {
            text: "Properties…"
            onTriggered: if (atomContextMenu._hitAtom !== null) sketch.requestAtomProperties(resolveHitAtom(atomContextMenu._hitAtom))
        }
        MenuItem {
            text: "Charge +"
            onTriggered: if (atomContextMenu._hitAtom !== null) {
                const realAtomId = resolveHitAtom(atomContextMenu._hitAtom)
                const atom = sketch.primitives.atomsById[realAtomId.toString()]
                if (atom) sketch.changeAtomCharge(realAtomId, (atom.charge || 0) + 1)
            }
        }
        MenuItem {
            text: "Charge −"
            onTriggered: if (atomContextMenu._hitAtom !== null) {
                const realAtomId = resolveHitAtom(atomContextMenu._hitAtom)
                const atom = sketch.primitives.atomsById[realAtomId.toString()]
                if (atom) sketch.changeAtomCharge(realAtomId, (atom.charge || 0) - 1)
            }
        }
        MenuItem {
            text: "Attachment Point 1"
            onTriggered: if (atomContextMenu._hitAtom !== null) sketch.setAttachmentPoint(resolveHitAtom(atomContextMenu._hitAtom), 1)
        }
        MenuItem {
            text: "Attachment Point 2"
            onTriggered: if (atomContextMenu._hitAtom !== null) sketch.setAttachmentPoint(resolveHitAtom(atomContextMenu._hitAtom), 2)
        }
        MenuItem {
            text: "Clear Attachment Point"
            onTriggered: if (atomContextMenu._hitAtom !== null) sketch.setAttachmentPoint(resolveHitAtom(atomContextMenu._hitAtom), 0)
        }
        MenuSeparator {}
        MenuItem {
            text: "Delete Atom"
            onTriggered: if (atomContextMenu._hitAtom !== null) { sketch.deleteAtomById(atomContextMenu._hitAtom); refresh() }
        }
    }

    Menu {
        id: bondContextMenu
        property var _hitBond: null

        MenuItem {
            text: "Single Bond"
            onTriggered: if (bondContextMenu._hitBond !== null) { sketch.changeBondType(bondContextMenu._hitBond, 1, 0); refresh() }
        }
        MenuItem {
            text: "Double Bond"
            onTriggered: if (bondContextMenu._hitBond !== null) { sketch.changeBondType(bondContextMenu._hitBond, 2, 0); refresh() }
        }
        MenuItem {
            text: "Triple Bond"
            onTriggered: if (bondContextMenu._hitBond !== null) { sketch.changeBondType(bondContextMenu._hitBond, 3, 0); refresh() }
        }
        MenuSeparator {}
        MenuItem {
            text: "Delete Bond"
            onTriggered: if (bondContextMenu._hitBond !== null) { sketch.deleteBondById(bondContextMenu._hitBond); refresh() }
        }
    }

    Menu {
        id: textContextMenu
        property var _hitText: null
        readonly property var _hitFormulaInfo: (_hitText !== null && sketch)
            ? sketch.identifyFormulaText(String(_hitText.content || ""), true)
            : ({ valid: false })

        MenuItem {
            text: "Edit Text"
            onTriggered: if (textContextMenu._hitText !== null) root.startInlineTextEdit(textContextMenu._hitText)
        }
        MenuItem {
            text: "Toggle Formula Subscripts"
            visible: !!(textContextMenu._hitFormulaInfo && textContextMenu._hitFormulaInfo.valid &&
                        textContextMenu._hitFormulaInfo.formattedDisplay !== textContextMenu._hitFormulaInfo.rawNormalized)
            height: visible ? implicitHeight : 0
            onTriggered: if (textContextMenu._hitText !== null) root.toggleFormulaTextFormatting(textContextMenu._hitText.id)
        }
        MenuItem {
            text: "Expand to 2D Structure"
            visible: !!(textContextMenu._hitFormulaInfo && textContextMenu._hitFormulaInfo.valid &&
                        textContextMenu._hitFormulaInfo.canExpand2D)
            height: visible ? implicitHeight : 0
            onTriggered: if (textContextMenu._hitText !== null) root.expandFormulaTextTo2D(textContextMenu._hitText.id)
        }
        MenuItem {
            text: "Copy Text"
            onTriggered: if (textContextMenu._hitText !== null) {
                sketch.setOsClipboardText(textContextMenu._hitText.content)
                TextFormatting.setCopiedTextAnnotation(textContextMenu._hitText)
                root.clipboardPreview = null
            }
        }
        MenuItem {
            text: "Duplicate Text"
            onTriggered: if (textContextMenu._hitText !== null) root.duplicateTextAnnotation(textContextMenu._hitText.id)
        }
        MenuSeparator {}
        MenuItem {
            text: "Delete Text"
            onTriggered: if (textContextMenu._hitText !== null) {
                const delId = textContextMenu._hitText.id
                sketch.deleteText(delId)
                if (root.selectedTextId === delId) root.selectedTextId = -1
            }
        }
    }

    Menu {
        id: canvasContextMenu
        property real _clickX: 0
        property real _clickY: 0

        MenuItem {
            text: "Paste"
            onTriggered: {
                const pos = canvasToChem(canvasContextMenu._clickX, canvasContextMenu._clickY)
                if (root._canPasteCopiedText()) {
                    root._pasteCopiedTextAt(pos)
                } else {
                    sketch.pasteSelection(pos.x, pos.y)
                }
                refresh()
            }
        }
        MenuItem {
            text: "Select All"
            onTriggered: { sketch.selectAll(); refresh() }
        }
        MenuSeparator {}
        MenuItem {
            text: "Clear Canvas"
            onTriggered: { sketch.clearCanvas(); refresh() }
        }
    }

    Rectangle {
        id: floatingToolbar
        
        property int _rv: root._renderVersion
        property bool _drag: mouse.isDragging || mouse.rotatingSelection || mouse.resizingSelection || mouse.panning
        
        property var tbBBox: {
            let dummy1 = _rv
            let dummy2 = _drag
            let dummy3 = root.scale
            let dummy4 = root.offsetX
            let dummy5 = root.offsetY
            if (_drag || !sketch || !sketch.selection || !sketch.primitives) return null
            
            let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity
            let count = 0
            function feed(cx, cy) {
                const p = chemToCanvas(cx, cy)
                if (p.x < minX) minX = p.x
                if (p.x > maxX) maxX = p.x
                if (p.y < minY) minY = p.y
                if (p.y > maxY) maxY = p.y
                count++
            }
            
            const atomIds = sketch.selection.atom_ids || []
            for (let i = 0; i < atomIds.length; ++i) {
                const a = sketch.primitives.atomsById ? sketch.primitives.atomsById[atomIds[i].toString()] : null
                if (a) feed(a.x, a.y)
            }
            
            const bondIds = sketch.selection.bond_ids || []
            if (bondIds.length > 0 && sketch.primitives.bonds && sketch.primitives.atomsById) {
                for (let i = 0; i < sketch.primitives.bonds.length; ++i) {
                    const b = sketch.primitives.bonds[i]
                    if (bondIds.indexOf(b.id) >= 0) {
                        const a1 = sketch.primitives.atomsById[b.begin.toString()]
                        const a2 = sketch.primitives.atomsById[b.end.toString()]
                        if (a1) feed(a1.x, a1.y)
                        if (a2) feed(a2.x, a2.y)
                    }
                }
            }
            
            if (count === 0) return null
            if (minX === maxX) { minX -= 10; maxX += 10 }
            if (minY === maxY) { minY -= 10; maxY += 10 }
            
            return { minX: minX, minY: minY, maxX: maxX, maxY: maxY }
        }
        
        property bool hasSelection: tbBBox !== null && root.currentTool.indexOf("SELECT") === 0
        visible: hasSelection
        
        x: tbBBox ? Math.max(4, Math.min(root.width - width - 4, (tbBBox.minX + tbBBox.maxX) / 2 - width / 2)) : 0
        y: {
            if (!tbBBox) return 0
            const maxY = Math.max(0, root.height - height)
            const upper = tbBBox.minY - height - 38
            const lower = tbBBox.maxY + 14
            if (upper > 4 && upper <= maxY) return upper
            if (lower >= 0 && lower <= maxY) return lower
            if (upper >= 0 && upper <= maxY) return upper
            return Math.max(0, Math.min(maxY, lower))
        }
        
        width: tbRow.width + 16
        height: tbRow.height + 16
        color: Theme.surface
        border.color: Theme.outline
        radius: 4
        
        // Add a MouseArea to prevent clicks on the toolbar from falling through to the canvas
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            // Do not propagate clicks
        }
        
        Row {
            id: tbRow
            anchors.centerIn: parent
            spacing: 8
            
            Button {
                text: "Delete"
                focusPolicy: Qt.NoFocus
                font.pixelSize: Theme.fontSizeLabel
                onClicked: { sketch.deleteSelection(); refresh() }
            }
            
            Button {
                text: "Charge +"
                focusPolicy: Qt.NoFocus
                font.pixelSize: Theme.fontSizeLabel
                visible: !!(sketch && sketch.selection && sketch.selection.atom_ids && sketch.selection.atom_ids.length > 0)
                onClicked: {
                    const seen = ({})
                    for (let i = 0; i < sketch.selection.atom_ids.length; i++) {
                        let id = resolveHitAtom(sketch.selection.atom_ids[i])
                        if (seen[id]) continue
                        seen[id] = true
                        let a = sketch.primitives.atomsById[id.toString()]
                        let currentCharge = a ? (a.charge || 0) : 0
                        applyPropertyChange("atomCharge", id, (currentCharge + 1).toString())
                    }
                }
            }
            
            Button {
                text: "Charge -"
                focusPolicy: Qt.NoFocus
                font.pixelSize: Theme.fontSizeLabel
                visible: !!(sketch && sketch.selection && sketch.selection.atom_ids && sketch.selection.atom_ids.length > 0)
                onClicked: {
                    const seen = ({})
                    for (let i = 0; i < sketch.selection.atom_ids.length; i++) {
                        let id = resolveHitAtom(sketch.selection.atom_ids[i])
                        if (seen[id]) continue
                        seen[id] = true
                        let a = sketch.primitives.atomsById[id.toString()]
                        let currentCharge = a ? (a.charge || 0) : 0
                        applyPropertyChange("atomCharge", id, (currentCharge - 1).toString())
                    }
                }
            }
            
            Button {
                text: "Wedge"
                focusPolicy: Qt.NoFocus
                font.pixelSize: Theme.fontSizeLabel
                visible: !!(sketch && sketch.selection && sketch.selection.bond_ids && sketch.selection.bond_ids.length === 1 && (!sketch.selection.atom_ids || sketch.selection.atom_ids.length === 0))
                onClicked: {
                    let bId = sketch.selection.bond_ids[0]
                    sketch.changeBondType(bId, 1, 1)
                    refresh()
                }
            }
            
            Button {
                text: "Dash"
                focusPolicy: Qt.NoFocus
                font.pixelSize: Theme.fontSizeLabel
                visible: !!(sketch && sketch.selection && sketch.selection.bond_ids && sketch.selection.bond_ids.length === 1 && (!sketch.selection.atom_ids || sketch.selection.atom_ids.length === 0))
                onClicked: {
                    let bId = sketch.selection.bond_ids[0]
                    sketch.changeBondType(bId, 1, 6)
                    refresh()
                }
            }

            Button {
                text: "Bracket"
                focusPolicy: Qt.NoFocus
                font.pixelSize: Theme.fontSizeLabel
                visible: !!(sketch && sketch.selection && sketch.selection.atom_ids && sketch.selection.atom_ids.length > 0)
                onClicked: {
                    sketch.sendCommand("addBracketSelection", [])
                    refresh()
                }
            }
        }
    }

    InlineTextEditor {
        id: inlineTextEditor
        canvas: root
        onCommitRequested: root.commitInlineTextEdit()
        onCancelRequested: root.cancelInlineTextEdit()
    }

    InlineFormulaEditor {
        id: inlineFormulaEditor
        canvas: root
        onApplied: {
            root.refresh()
            root.forceActiveFocus()
        }
        onCancelled: root.forceActiveFocus()
    }

    TextFormatBar {
        id: textFormatBar
        canvas: root
        inlineEditor: inlineTextEditor
    }
}










