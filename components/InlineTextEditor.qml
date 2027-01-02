import QtQuick
import QtQuick.Controls
import Sketch.App
import "../js/TextFormatting.js" as TextFormatting

Item {
    id: root
    visible: active
    z: 20

    property Item canvas: null
    property bool active: false
    property int textId: -1
    property real chemX: 0
    property real chemY: 0
    property string explicitFontFamily: ""
    property real explicitFontSizePt: 0
    property bool fontFamilyTouched: false
    property bool fontSizeTouched: false
    property string fallbackDocFamily: "Arial"
    property real fallbackDocSizePt: 10
    readonly property string effectiveDocFamily: (canvas && canvas.sketch && canvas.sketch.docFontFamily && canvas.sketch.docFontFamily.length > 0)
        ? canvas.sketch.docFontFamily
        : (fallbackDocFamily.length > 0 ? fallbackDocFamily : Theme.fontFamily)
    readonly property real effectiveDocSizePt: (canvas && canvas.sketch && canvas.sketch.docFontSize > 0)
        ? canvas.sketch.docFontSize
        : (fallbackDocSizePt > 0 ? fallbackDocSizePt : 10)
    readonly property string fontFamily: explicitFontFamily.length > 0 ? explicitFontFamily : effectiveDocFamily
    readonly property real fontSizePt: explicitFontSizePt > 0 ? explicitFontSizePt : effectiveDocSizePt
    property bool isBold: false
    property bool isItalic: false
    property bool isUnderline: false
    property string textColor: ""
    property string textAlign: "left"
    property bool autoFormatFormula: true
    property var _toggleSnap: ({ active: false, preText: "", preAuto: true, postText: "", postAuto: true, steps: [], cursor: 0, lastText: "" })
    property bool _inProgrammaticToggle: false
    property int _pendingHistoryDir: 0
    property alias text: editorArea.text
    readonly property string currentText: editorArea.text
    readonly property var formulaInfo: (root.active && canvas && canvas.sketch && editorArea.text.trim().length > 0)
        ? canvas.sketch.identifyFormulaText(editorArea.text, true)
        : ({ valid: false })

    signal commitRequested()
    signal cancelRequested()

    readonly property real pixelFontSize: canvas
        ? Math.max(1, fontSizePt * canvas.ptToCanvasPx)
        : TextFormatting.effectivePixelSize(fontSizePt, Theme.baseFontSize, 1.0, Theme.fontSizeMin, Theme.fontSizeMax)

    readonly property point anchorCanvas: canvas ? canvas.chemToCanvas(chemX, chemY) : Qt.point(0, 0)

    readonly property real maxEditorWidth: canvas ? Math.max(80, canvas.width - 16) : 480
    readonly property real maxEditorHeight: canvas ? Math.max(48, canvas.height - 16) : 360

    x: canvas ? Math.max(4, Math.min(Math.max(4, canvas.width - width - 4), anchorCanvas.x - 6)) : 0
    y: canvas ? Math.max(4, Math.min(Math.max(4, canvas.height - height - 4), anchorCanvas.y - 4)) : 0
    width: Math.min(maxEditorWidth, Math.max(140, Math.ceil(sizeProbe.implicitWidth) + 28))
    height: Math.min(maxEditorHeight, Math.max(Math.ceil(pixelFontSize * 1.5 + 12), Math.ceil(sizeProbe.implicitHeight) + 18))

    // Plain (non-binding) snapshot of this editor's canvas-space geometry, refreshed
    // from change handlers. TextFormatBar positions itself from this instead of
    // binding to width/height directly: reading the lazily evaluated size bindings
    // from inside its own binding re-entered it on every keystroke (binding loop).
    property rect geometryRect: Qt.rect(0, 0, 0, 0)
    function _syncGeometryRect() {
        geometryRect = Qt.rect(x, y, width, height)
    }
    onXChanged: _syncGeometryRect()
    onYChanged: _syncGeometryRect()
    onWidthChanged: _syncGeometryRect()
    onHeightChanged: _syncGeometryRect()
    Component.onCompleted: _syncGeometryRect()

    Text {
        id: sizeProbe
        visible: false
        textFormat: Text.PlainText
        font: editorArea.font
        text: (editorArea.preeditText && editorArea.preeditText.length > 0)
            ? TextFormatting.composeProbeText(editorArea.text, editorArea.preeditText, editorArea.cursorPosition)
            : (editorArea.text.length > 0 ? (editorArea.text + " ") : "M")
    }

    function setFontFamily(fam) {
        explicitFontFamily = String(fam || "")
        fontFamilyTouched = true
    }

    function setFontSizePt(sz) {
        const n = Number(sz)
        explicitFontSizePt = (!isNaN(n) && n > 0) ? n : 0
        fontSizeTouched = true
    }

    function openForExisting(t, docFamily, docSize) {
        textId = t.id
        chemX = t.x
        chemY = t.y
        fallbackDocFamily = docFamily || Theme.fontFamily
        fallbackDocSizePt = (docSize && docSize > 0) ? docSize : 10
        explicitFontFamily = (t && t.fontFamily) ? String(t.fontFamily) : ""
        explicitFontSizePt = (t && t.fontSize && t.fontSize > 0) ? Number(t.fontSize) : 0
        fontFamilyTouched = false
        fontSizeTouched = false
        isBold = !!t.bold
        isItalic = !!t.italic
        isUnderline = !!t.underline
        textColor = t.color || ""
        textAlign = t.align || "left"
        const existingContent = String(t.content || "")
        const fInfo = (canvas && canvas.sketch && existingContent.trim().length > 0)
            ? canvas.sketch.identifyFormulaText(existingContent, true)
            : null
        autoFormatFormula = !(fInfo && fInfo.valid &&
                              existingContent.trim() !== fInfo.formattedDisplay)
        _toggleSnap = _idleToggleSnap(existingContent, autoFormatFormula)
        _inProgrammaticToggle = false
        _pendingHistoryDir = 0
        editorArea.text = existingContent
        editorFlick.contentX = 0
        editorFlick.contentY = 0
        active = true
        Qt.callLater(function() {
            if (!root.active) return
            editorArea.forceActiveFocus()
            editorArea.selectAll()
        })
    }

    function openForNew(cx, cy, initialText, initialBold, docFamily, docSize) {
        textId = -1
        chemX = cx
        chemY = cy
        fallbackDocFamily = docFamily || Theme.fontFamily
        fallbackDocSizePt = (docSize && docSize > 0) ? docSize : 10
        explicitFontFamily = ""
        explicitFontSizePt = 0
        fontFamilyTouched = false
        fontSizeTouched = false
        isBold = !!initialBold
        isItalic = false
        isUnderline = false
        textColor = ""
        textAlign = "left"
        autoFormatFormula = true
        const initStr = String(initialText || "")
        _toggleSnap = _idleToggleSnap(initStr, true)
        _inProgrammaticToggle = false
        _pendingHistoryDir = 0
        editorArea.text = initStr
        editorFlick.contentX = 0
        editorFlick.contentY = 0
        active = true
        Qt.callLater(function() {
            if (!root.active) return
            editorArea.forceActiveFocus()
            if (editorArea.text.length > 0) editorArea.selectAll()
            else editorArea.cursorPosition = 0
        })
    }

    function restoreFocus() {
        if (!active) return
        Qt.callLater(function() {
            if (root.active) editorArea.forceActiveFocus()
        })
    }

    function _replaceRange(start, end, replacement) {
        const s = Math.min(start, end)
        const e = Math.max(start, end)
        if (editorArea.textDocument) {
            AppController.replaceTextRange(editorArea.textDocument, s, e, replacement)
            return
        }
        if (e > s) editorArea.remove(s, e)
        if (replacement.length > 0) editorArea.insert(s, replacement)
    }

    function _idleToggleSnap(text, autoVal) {
        return {
            active: false,
            preText: "",
            preAuto: !!autoVal,
            postText: "",
            postAuto: !!autoVal,
            steps: [],
            cursor: 0,
            lastText: String(text || ""),
            autoFormat: !!autoVal
        }
    }

    function _preserveToggleSnap(text, autoVal) {
        if (_toggleSnap && _toggleSnap.active) {
            return {
                active: true,
                preText: _toggleSnap.preText,
                preAuto: _toggleSnap.preAuto,
                postText: _toggleSnap.postText,
                postAuto: _toggleSnap.postAuto,
                steps: _toggleSnap.steps || [],
                cursor: (_toggleSnap.cursor !== undefined && _toggleSnap.cursor !== null) ? _toggleSnap.cursor : (_toggleSnap.steps ? _toggleSnap.steps.length : 1),
                lastText: String(text || ""),
                autoFormat: !!autoVal
            }
        }
        return _idleToggleSnap(text, autoVal)
    }

    function effectiveAutoFormatForCommit() {
        return autoFormatFormula
    }

    function toggleFormulaFormat() {
        if (!active) return
        const s = Math.min(editorArea.selectionStart, editorArea.selectionEnd)
        const e = Math.max(editorArea.selectionStart, editorArea.selectionEnd)
        if (e > s && (s > 0 || e < editorArea.text.length)) {
            applySubscript()
            return
        }
        const info = root.formulaInfo
        if (!info || !info.valid) {
            applySubscript()
            return
        }
        const beforeText = editorArea.text
        const prevAuto = autoFormatFormula
        const nextAuto = !prevAuto
        const targetText = nextAuto
            ? String(info.formattedDisplay || info.rawNormalized || "")
            : String(info.rawNormalized || "")
        autoFormatFormula = nextAuto
        if (targetText.length > 0 && targetText !== beforeText) {
            _toggleSnap = TextFormatting.recordFormulaToggleState(_toggleSnap, beforeText, prevAuto, targetText, nextAuto)
            _inProgrammaticToggle = true
            _replaceRange(0, beforeText.length, targetText)
            _inProgrammaticToggle = false
            editorArea.cursorPosition = targetText.length
        } else {
            _toggleSnap = _preserveToggleSnap(beforeText, nextAuto)
        }
        editorArea.forceActiveFocus()
    }

    function applySubscript() {
        if (!active) return
        const s = Math.min(editorArea.selectionStart, editorArea.selectionEnd)
        const e = Math.max(editorArea.selectionStart, editorArea.selectionEnd)
        if (s === e) {
            const cur = editorArea.text
            const next = TextFormatting.toggleFormulaSubscripts(cur)
            if (next !== cur) {
                let p = 0
                const minLen = Math.min(cur.length, next.length)
                while (p < minLen && cur.charAt(p) === next.charAt(p)) p++
                let cs = cur.length
                let ns = next.length
                while (cs > p && ns > p && cur.charAt(cs - 1) === next.charAt(ns - 1)) {
                    cs--
                    ns--
                }
                _replaceRange(p, cs, next.slice(p, ns))
                editorArea.cursorPosition = Math.min(next.length, s)
            }
        } else {
            const beforeText = editorArea.text
            const isPartial = (s > 0 || e < beforeText.length)
            const prevAuto = autoFormatFormula
            const res = TextFormatting.toggleSubscript(beforeText, s, e)
            const inserted = res.text.slice(res.selStart, res.selEnd)
            if (isPartial) {
                autoFormatFormula = false
                _toggleSnap = (res.text !== beforeText)
                    ? TextFormatting.recordFormulaToggleState(_toggleSnap, beforeText, prevAuto, res.text, false)
                    : _preserveToggleSnap(beforeText, false)
            }
            if (res.text !== beforeText) {
                _inProgrammaticToggle = isPartial
                _replaceRange(s, e, inserted)
                _inProgrammaticToggle = false
                editorArea.select(res.selStart, res.selEnd)
            }
        }
        editorArea.forceActiveFocus()
    }

    function applySuperscript() {
        if (!active) return
        const s = Math.min(editorArea.selectionStart, editorArea.selectionEnd)
        const e = Math.max(editorArea.selectionStart, editorArea.selectionEnd)
        if (s === e) return
        const beforeText = editorArea.text
        const prevAuto = autoFormatFormula
        const res = TextFormatting.toggleSuperscript(beforeText, s, e)
        const inserted = res.text.slice(res.selStart, res.selEnd)
        autoFormatFormula = false
        if (res.text !== beforeText) {
            _toggleSnap = TextFormatting.recordFormulaToggleState(_toggleSnap, beforeText, prevAuto, res.text, false)
            _inProgrammaticToggle = true
            _replaceRange(s, e, inserted)
            _inProgrammaticToggle = false
            editorArea.select(res.selStart, res.selEnd)
        } else {
            _toggleSnap = _preserveToggleSnap(beforeText, false)
        }
        editorArea.forceActiveFocus()
    }

    function insertSymbol(snippet) {
        if (!active) return
        const s = Math.min(editorArea.selectionStart, editorArea.selectionEnd)
        const e = Math.max(editorArea.selectionStart, editorArea.selectionEnd)
        _replaceRange(s, e, snippet)
        editorArea.cursorPosition = s + snippet.length
        editorArea.forceActiveFocus()
    }

    function currentStyleMap() {
        const style = {
            bold: isBold,
            italic: isItalic,
            underline: isUnderline,
            color: textColor,
            align: textAlign
        }
        if (fontFamilyTouched) style.fontFamily = explicitFontFamily
        if (fontSizeTouched) style.fontSize = explicitFontSizePt
        return style
    }

    function close() {
        active = false
        textId = -1
        explicitFontFamily = ""
        explicitFontSizePt = 0
        fontFamilyTouched = false
        fontSizeTouched = false
        _toggleSnap = _idleToggleSnap("", true)
        _inProgrammaticToggle = false
        _pendingHistoryDir = 0
        editorArea.text = ""
        editorFlick.contentX = 0
        editorFlick.contentY = 0
    }

    // Live non-blocking chemical formula identification badge (positioned outside
    // root's width/height/geometryRect so it never perturbs TextFormatBar positioning).
    Rectangle {
        id: formulaHintPill
        z: 25
        visible: root.active && !!(root.formulaInfo && root.formulaInfo.valid)
        readonly property real _pW: root.canvas ? root.canvas.width : 640
        readonly property real _pH: root.canvas ? root.canvas.height : 480
        readonly property rect _ed: root.geometryRect
        readonly property bool _barAbove: _ed.y >= 46
        readonly property real _barClearance: 46
        width: Math.min(Math.max(120, _pW - 8), formulaHintText.implicitWidth + 14)
        height: formulaHintText.implicitHeight + 6
        x: Math.max(4 - _ed.x, Math.min(_pW - width - 4 - _ed.x, 0))
        y: {
            const belowY = _barAbove ? (_ed.height + 4) : (_ed.height + _barClearance + 4)
            const aboveY = _barAbove ? (-height - _barClearance - 4) : (-height - 4)
            const minY = 4 - _ed.y
            const maxY = _pH - height - 4 - _ed.y
            if (_ed.y + belowY + height <= _pH - 4) return belowY
            if (_ed.y + aboveY >= 4) return aboveY
            return Math.max(minY, Math.min(maxY, belowY))
        }
        radius: 4
        color: Theme.surface
        border.color: Theme.accent
        border.width: 1

        Text {
            id: formulaHintText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, Math.max(80, formulaHintPill.width - 14))
            elide: Text.ElideRight
            textFormat: Text.PlainText
            font { family: Theme.fontFamily; pixelSize: 11 }
            color: Theme.accent
            text: {
                const info = root.formulaInfo
                if (!info || !info.valid) return ""
                const titlePart = (info.title && info.title.length > 0) ? (String(info.title) + " \u00B7 ") : ""
                const hillPart = TextFormatting.toggleFormulaSubscripts(String(info.hillFormula || ""))
                const mwNum = Number(info.mw || 0)
                const mwPart = mwNum > 0 ? (" \u00B7 " + mwNum.toFixed(2) + " g/mol") : ""
                const modePart = root.autoFormatFormula ? "" : " (raw)"
                return "\u2713 " + titlePart + hillPart + mwPart + modePart
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.canvasPaperColor
        border.color: Theme.canvasAccentColor
        border.width: 1.5
        radius: 4
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: (mouse) => {
            mouse.accepted = false
        }
    }

    Flickable {
        id: editorFlick
        anchors.fill: parent
        anchors.leftMargin: 4
        anchors.rightMargin: 4
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        clip: true
        contentWidth: Math.max(width, editorArea.contentWidth + 8)
        contentHeight: Math.max(height, editorArea.contentHeight + 8)
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height || contentWidth > width

        ScrollBar.vertical: ScrollBar {
            policy: editorFlick.contentHeight > editorFlick.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }
        ScrollBar.horizontal: ScrollBar {
            policy: editorFlick.contentWidth > editorFlick.width ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        function ensureCursorVisible(r) {
            if (!r) return
            const margin = 4
            if (contentY > r.y - margin) {
                contentY = Math.max(0, r.y - margin)
            } else if (contentY + height < r.y + r.height + margin) {
                contentY = Math.min(Math.max(0, contentHeight - height), r.y + r.height + margin - height)
            }
            if (contentX > r.x - margin) {
                contentX = Math.max(0, r.x - margin)
            } else if (contentX + width < r.x + r.width + margin) {
                contentX = Math.min(Math.max(0, contentWidth - width), r.x + r.width + margin - width)
            }
        }

        TextArea {
            id: editorArea
            width: Math.max(editorFlick.width, contentWidth + 8)
            height: Math.max(editorFlick.height, contentHeight + 8)
            padding: 2
            background: Item {}
            selectByMouse: true
            wrapMode: TextArea.NoWrap
            onTextChanged: {
                const dir = root._pendingHistoryDir
                root._pendingHistoryDir = 0
                if (!root._inProgrammaticToggle && root._toggleSnap && root._toggleSnap.active) {
                    const next = TextFormatting.syncFormulaToggleState(root._toggleSnap, editorArea.text, root.autoFormatFormula, dir)
                    root._toggleSnap = next
                    root.autoFormatFormula = next.autoFormat
                }
            }
            onCursorRectangleChanged: editorFlick.ensureCursorVisible(cursorRectangle)
        color: {
            const raw = String(root.textColor || "").trim()
            if (!raw || (Theme.darkCanvasActive && Theme.isDefaultBlackColor(raw))) {
                return Theme.canvasStrokeColor
            }
            return raw
        }
        selectionColor: Theme.accentLight
        selectedTextColor: Theme.textPrimary
        font.family: root.fontFamily
        font.pixelSize: Math.max(1, Math.round(root.pixelFontSize))
        font.bold: root.isBold
        font.italic: root.isItalic
        font.underline: root.isUnderline
        horizontalAlignment: root.textAlign === "center"
            ? TextEdit.AlignHCenter
            : (root.textAlign === "right" ? TextEdit.AlignRight : TextEdit.AlignLeft)
        placeholderText: "Type text\u2026"

        Keys.onShortcutOverride: (event) => {
            const k = event.key
            const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
            if (k === Qt.Key_Escape || k === Qt.Key_Backspace || k === Qt.Key_Delete ||
                k === Qt.Key_Left || k === Qt.Key_Right || k === Qt.Key_Up || k === Qt.Key_Down ||
                k === Qt.Key_Home || k === Qt.Key_End || k === Qt.Key_Return || k === Qt.Key_Enter) {
                event.accepted = true
                return
            }
            if (ctrl && (k === Qt.Key_B || k === Qt.Key_I || k === Qt.Key_U ||
                         k === Qt.Key_A || k === Qt.Key_C || k === Qt.Key_X ||
                         k === Qt.Key_V || k === Qt.Key_Z || k === Qt.Key_Y ||
                         k === Qt.Key_Equal || k === Qt.Key_Plus)) {
                event.accepted = true
                return
            }
            if (!ctrl && k >= Qt.Key_Space && k <= Qt.Key_AsciiTilde) {
                event.accepted = true
            }
        }

        Keys.onPressed: (event) => {
            root._pendingHistoryDir = 0
            const k = event.key
            const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
            const shift = (event.modifiers & Qt.ShiftModifier) !== 0
            if (event.matches(StandardKey.Redo) || (ctrl && !shift && k === Qt.Key_Y) || (ctrl && shift && k === Qt.Key_Z)) {
                root._pendingHistoryDir = editorArea.canRedo ? 1 : 0
                return
            }
            if (event.matches(StandardKey.Undo) || (ctrl && !shift && k === Qt.Key_Z)) {
                root._pendingHistoryDir = editorArea.canUndo ? -1 : 0
                return
            }
            if (k === Qt.Key_Escape) {
                event.accepted = true
                root.cancelRequested()
                return
            }
            if ((k === Qt.Key_Return || k === Qt.Key_Enter) && ctrl) {
                event.accepted = true
                root.commitRequested()
                return
            }
            if (ctrl && k === Qt.Key_B) {
                event.accepted = true
                root.isBold = !root.isBold
                return
            }
            if (ctrl && k === Qt.Key_I) {
                event.accepted = true
                root.isItalic = !root.isItalic
                return
            }
            if (ctrl && k === Qt.Key_U) {
                event.accepted = true
                root.isUnderline = !root.isUnderline
                return
            }
            if (ctrl && (k === Qt.Key_Plus || (k === Qt.Key_Equal && shift))) {
                event.accepted = true
                root.applySuperscript()
                return
            }
            if (ctrl && k === Qt.Key_Equal) {
                event.accepted = true
                root.toggleFormulaFormat()
                return
            }
        }
        }
    }
}
