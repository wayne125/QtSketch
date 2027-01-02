import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App
import "../js/TextFormatting.js" as TextFormatting

Item {
    id: root
    visible: active
    z: 22

    property Item canvas: null
    property bool active: false
    property int targetId: -1
    property real chemX: 0
    property real chemY: 0
    property bool expandGroup: AppController.fgFullStructure
    property bool _expandUserTouched: false
    property string initialText: ""
    property bool placeAsText: false
    property bool _placeAsTextUserTouched: false
    property var previewInfo: ({ valid: false, summary: "", formula: "", mw: 0, textSummary: "", textFormula: "", textMw: 0, canContract: false, canPlace2D: false, canPlaceText: false, preferText: false, error: "" })
    property var suggestions: []
    property int highlightedIdx: -1
    property string submitError: ""

    readonly property bool showingTextMetrics:
        root.targetId < 0 && root.placeAsText && !!(root.previewInfo && root.previewInfo.canPlaceText)
    readonly property string effectivePreviewSummary: {
        if (!root.previewInfo || !root.previewInfo.valid) return ""
        if (root.showingTextMetrics && root.previewInfo.textSummary) return String(root.previewInfo.textSummary)
        return String(root.previewInfo.summary || "")
    }
    readonly property real effectivePreviewMw: {
        if (!root.previewInfo || !root.previewInfo.valid) return 0
        if (root.showingTextMetrics && root.previewInfo.textMw !== undefined) return Number(root.previewInfo.textMw || 0)
        return Number(root.previewInfo.mw || 0)
    }

    signal applied()
    signal cancelled()

    readonly property point anchorCanvas: canvas ? canvas.chemToCanvas(chemX, chemY) : Qt.point(0, 0)
    readonly property rect visibleCanvasBounds: {
        if (!canvas) return Qt.rect(0, 0, 320, 240)
        const _sx = canvas.viewportScrollX
        const _sy = canvas.viewportScrollY
        const _zm = canvas.viewportZoom
        const vp = canvas.viewportItem
        if (!vp || vp.width <= 0 || vp.height <= 0) {
            return Qt.rect(0, 0, canvas.width, canvas.height)
        }
        const vw = (vp.availableWidth > 0) ? vp.availableWidth : vp.width
        const vh = (vp.availableHeight > 0) ? vp.availableHeight : vp.height
        const tl = vp.mapToItem(canvas, 0, 0)
        const br = vp.mapToItem(canvas, vw, vh)
        const x0 = Math.max(0, Math.min(canvas.width, Math.min(tl.x, br.x)))
        const y0 = Math.max(0, Math.min(canvas.height, Math.min(tl.y, br.y)))
        const x1 = Math.max(x0, Math.min(canvas.width, Math.max(tl.x, br.x)))
        const y1 = Math.max(y0, Math.min(canvas.height, Math.max(tl.y, br.y)))
        return Qt.rect(x0, y0, x1 - x0, y1 - y0)
    }
    readonly property int cardWidth: Math.min(Math.max(160, Math.floor(visibleCanvasBounds.width - 12)), 290)

    x: {
        const minX = visibleCanvasBounds.x + 6
        const maxX = Math.max(minX, visibleCanvasBounds.x + visibleCanvasBounds.width - width - 6)
        return Math.max(minX, Math.min(maxX, anchorCanvas.x - 24))
    }
    y: {
        const minY = visibleCanvasBounds.y + 6
        const maxY = Math.max(minY, visibleCanvasBounds.y + visibleCanvasBounds.height - height - 6)
        return Math.max(minY, Math.min(maxY, anchorCanvas.y - 18))
    }
    width: cardWidth
    height: cardCol.implicitHeight + 16

    function _targetPrim() {
        if (targetId < 0) return null
        if (!canvas || !canvas.sketch || !canvas.sketch.primitives || !canvas.sketch.primitives.atomsById) {
            return null
        }
        return canvas.sketch.primitives.atomsById[String(targetId)] || null
    }

    function _targetExists() {
        return targetId < 0 || !!_targetPrim()
    }

    Connections {
        target: root.canvas
        enabled: root.active && root.targetId >= 0
        function on_RenderVersionChanged() {
            if (!root.active || root.targetId < 0) return
            const prim = root._targetPrim()
            if (!prim) {
                root.close()
                root.cancelled()
                return
            }
            root.chemX = prim.x
            root.chemY = prim.y
            root.initialText = String(TextFormatting.formatInitialAtomFormula(prim) || "").trim()
            root._refreshEvaluation()
        }
    }

    function openForAtom(id, cx, cy, initialTextArg) {
        targetId = id
        chemX = cx
        chemY = cy
        expandGroup = AppController.fgFullStructure
        _expandUserTouched = false
        initialText = String(initialTextArg || "").trim()
        placeAsText = false
        _placeAsTextUserTouched = false
        highlightedIdx = -1
        submitError = ""
        formulaInput.text = String(initialTextArg || "")
        active = true
        _refreshEvaluation()
        Qt.callLater(function() {
            if (!root.active) return
            formulaInput.forceActiveFocus()
            if (formulaInput.text.length > 0) formulaInput.selectAll()
            else formulaInput.cursorPosition = 0
        })
    }

    function openAtPoint(cx, cy) {
        openForAtom(-1, cx, cy, "")
    }

    function close() {
        active = false
        _expandUserTouched = false
        initialText = ""
        placeAsText = false
        _placeAsTextUserTouched = false
        highlightedIdx = -1
        submitError = ""
        suggestions = []
        previewInfo = ({ valid: false, summary: "", formula: "", mw: 0, textSummary: "", textFormula: "", textMw: 0, canContract: false, canPlace2D: false, canPlaceText: false, preferText: false, error: "" })
    }

    function _refreshEvaluation() {
        if (!active || !canvas || !canvas.sketch) return
        const txt = formulaInput.text.trim()
        submitError = ""
        if (txt.length === 0) {
            previewInfo = ({ valid: false, summary: "", formula: "", mw: 0, textSummary: "", textFormula: "", textMw: 0, canContract: false, canPlace2D: false, canPlaceText: false, preferText: false, error: "" })
            suggestions = []
            highlightedIdx = -1
            if (targetId < 0 && !_placeAsTextUserTouched) placeAsText = false
            return
        }
        previewInfo = canvas.sketch.previewTypedFormula(targetId, txt)
        if (targetId < 0 && previewInfo && previewInfo.valid) {
            if (!previewInfo.canPlace2D && previewInfo.canPlaceText) {
                placeAsText = true
            } else if (previewInfo.canPlace2D && !previewInfo.canPlaceText) {
                placeAsText = false
            } else if (!_placeAsTextUserTouched) {
                placeAsText = !!previewInfo.preferText
            }
        }
        suggestions = canvas.sketch.suggestTypedFormulas(targetId, txt)
        if (highlightedIdx >= suggestions.length) highlightedIdx = -1
    }

    function commitFormula(overrideText) {
        if (!active || !canvas || !canvas.sketch) return
        if (targetId >= 0 && !_targetExists()) {
            close()
            cancelled()
            return
        }
        let txt = (overrideText !== undefined) ? String(overrideText).trim() : formulaInput.text.trim()
        if (overrideText === undefined && highlightedIdx >= 0 && highlightedIdx < suggestions.length) {
            txt = String(suggestions[highlightedIdx].token || "").trim()
        }
        if (txt.length === 0) {
            close()
            cancelled()
            return
        }
        const explicitPickOrToggle = (overrideText !== undefined) || (highlightedIdx >= 0) || _expandUserTouched
        if (TextFormatting.isNoOpAtomFormulaCommit(targetId, initialText, txt, explicitPickOrToggle)) {
            close()
            cancelled()
            return
        }
        if (targetId < 0) {
            const curEval = canvas.sketch.previewTypedFormula(-1, txt)
            const useText = !!(curEval && curEval.valid && curEval.canPlaceText &&
                (!curEval.canPlace2D || (root._placeAsTextUserTouched ? root.placeAsText : !!curEval.preferText)))
            if (useText) {
                const textRes = canvas.sketch.applyTypedFormulaAsText(txt, chemX, chemY, true)
                if (textRes && textRes.ok) {
                    canvas.selectedTextId = textRes.textId
                    close()
                    applied()
                } else {
                    submitError = (textRes && textRes.error) ? String(textRes.error) : "Invalid chemical formula."
                    formulaInput.forceActiveFocus()
                }
                return
            }
        }
        const res = canvas.sketch.applyTypedFormula(targetId, txt, chemX, chemY, expandGroup)
        if (res && res.ok) {
            close()
            applied()
        } else {
            submitError = (res && res.error) ? String(res.error) : "Invalid chemical formula."
            formulaInput.forceActiveFocus()
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 6
        color: Theme.surface
        border.color: (submitError.length > 0 || (formulaInput.text.trim().length > 0 && !previewInfo.valid))
                      ? Theme.error
                      : Theme.accent
        border.width: 2

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            preventStealing: true
            onPressed: (mouse) => {
                mouse.accepted = true
                formulaInput.forceActiveFocus()
            }
            onWheel: (wheel) => { wheel.accepted = true }
        }

        ColumnLayout {
            id: cardCol
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                TextField {
                    id: formulaInput
                    Layout.fillWidth: true
                    implicitHeight: 28
                    topPadding: 3
                    bottomPadding: 3
                    font { family: Theme.fontFamily; pixelSize: 13 }
                    placeholderText: root.targetId >= 0
                        ? "Atom / group (COOH, CF3, Fe2+)…"
                        : "Formula (K2CO3, Pd(PPh3)4, CH3CH2OH)…"
                    selectByMouse: true
                    onTextChanged: {
                        root.highlightedIdx = -1
                        root._refreshEvaluation()
                    }
                    Keys.onEscapePressed: (ev) => {
                        ev.accepted = true
                        root.close()
                        root.cancelled()
                    }
                    Keys.onReturnPressed: (ev) => {
                        ev.accepted = true
                        root.commitFormula()
                    }
                    Keys.onEnterPressed: (ev) => {
                        ev.accepted = true
                        root.commitFormula()
                    }
                    Keys.onDownPressed: (ev) => {
                        if (root.suggestions.length > 0) {
                            root.highlightedIdx = (root.highlightedIdx + 1) % root.suggestions.length
                            ev.accepted = true
                        }
                    }
                    Keys.onUpPressed: (ev) => {
                        if (root.suggestions.length > 0) {
                            root.highlightedIdx = (root.highlightedIdx <= 0)
                                ? (root.suggestions.length - 1)
                                : (root.highlightedIdx - 1)
                            ev.accepted = true
                        }
                    }
                    Keys.onTabPressed: (ev) => {
                        if (root.suggestions.length > 0) {
                            const pick = root.highlightedIdx >= 0 ? root.highlightedIdx : 0
                            formulaInput.text = String(root.suggestions[pick].token || "")
                            formulaInput.cursorPosition = formulaInput.text.length
                            root.highlightedIdx = -1
                            ev.accepted = true
                        }
                    }
                }

                ToolButton {
                    id: placementModeBtn
                    visible: root.targetId < 0 && !!(root.previewInfo && root.previewInfo.valid && root.previewInfo.canPlaceText)
                    enabled: !!(root.previewInfo && root.previewInfo.canPlace2D)
                    implicitHeight: 28
                    implicitWidth: 44
                    leftPadding: 4; rightPadding: 4; topPadding: 0; bottomPadding: 0
                    checkable: true
                    checked: root.placeAsText
                    text: root.placeAsText ? "Text" : "2D"
                    font.pixelSize: Theme.fontSizeCaption
                    Accessible.name: "Toggle formula text or 2D structure placement"
                    ToolTip.visible: hovered
                    ToolTip.text: enabled
                        ? (root.placeAsText ? "Insert as identified formula text (click for 2D structure)" : "Insert as 2D structure (click for formula text)")
                        : "Insert as identified chemical formula text"
                    onToggled: {
                        root._placeAsTextUserTouched = true
                        root.placeAsText = checked
                        formulaInput.forceActiveFocus()
                    }
                }

                ToolButton {
                    id: expandToggleBtn
                    visible: !!(root.previewInfo && root.previewInfo.canContract) && !(root.targetId < 0 && root.placeAsText)
                    implicitHeight: 28
                    implicitWidth: 52
                    leftPadding: 4; rightPadding: 4; topPadding: 0; bottomPadding: 0
                    checkable: true
                    checked: root.expandGroup
                    text: checked ? "Expand" : "Abbrev"
                    font.pixelSize: Theme.fontSizeCaption
                    Accessible.name: "Toggle expanded or abbreviated chemical group"
                    ToolTip.visible: hovered
                    ToolTip.text: checked ? "Insert expanded 2D atoms" : "Insert contracted formula abbreviation"
                    onToggled: {
                        root._expandUserTouched = true
                        root.expandGroup = checked
                        formulaInput.forceActiveFocus()
                    }
                }
            }

            // Live chemical identification feedback line
            Text {
                Layout.fillWidth: true
                visible: root.submitError.length > 0 || formulaInput.text.trim().length > 0
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                color: {
                    if (root.submitError.length > 0) return Theme.error
                    if (root.previewInfo && root.previewInfo.valid) return Theme.accent
                    return Theme.caution
                }
                text: {
                    if (root.submitError.length > 0) return root.submitError
                    if (root.previewInfo && root.previewInfo.valid) {
                        const mwNum = root.effectivePreviewMw
                        const mwPart = mwNum > 0 ? (" · " + mwNum.toFixed(2) + " g/mol") : ""
                        return "\u2713 " + root.effectivePreviewSummary + mwPart
                    }
                    return String((root.previewInfo && root.previewInfo.error) || "Keep typing a formula or element…")
                }
            }

            // Autocomplete suggestions list
            Rectangle {
                Layout.fillWidth: true
                visible: root.suggestions.length > 0
                implicitHeight: suggCol.implicitHeight + 4
                radius: 4
                color: Theme.background
                border.color: Theme.outline
                border.width: 1

                ColumnLayout {
                    id: suggCol
                    anchors { left: parent.left; right: parent.right; top: parent.top; margins: 2 }
                    spacing: 1

                    Repeater {
                        model: root.suggestions
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            implicitHeight: 24
                            radius: 3
                            color: (index === root.highlightedIdx || rowMouse.containsMouse)
                                   ? Theme.accentLight
                                   : "transparent"

                            RowLayout {
                                anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
                                spacing: 6
                                Text {
                                    text: TextFormatting.toggleFormulaSubscripts(String(modelData.token || ""))
                                    textFormat: Text.PlainText
                                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeLabel; weight: Font.DemiBold }
                                    color: Theme.textPrimary
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: String(modelData.title || "")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                                    color: Theme.textSecondary
                                }
                                Text {
                                    text: String(modelData.category || "")
                                    textFormat: Text.PlainText
                                    font { family: Theme.fontFamily; pixelSize: 10 }
                                    color: Theme.accent
                                }
                            }

                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.commitFormula(modelData.token)
                            }
                        }
                    }
                }
            }
        }
    }
}
