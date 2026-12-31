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
    property var previewInfo: ({ valid: false, summary: "", formula: "", mw: 0, canContract: false, error: "" })
    property var suggestions: []
    property int highlightedIdx: -1
    property string submitError: ""

    signal applied()
    signal cancelled()

    readonly property point anchorCanvas: canvas ? canvas.chemToCanvas(chemX, chemY) : Qt.point(0, 0)
    readonly property int cardWidth: Math.min(canvas ? Math.max(220, canvas.width - 16) : 320, 290)

    x: canvas ? Math.max(6, Math.min(Math.max(6, canvas.width - width - 6), anchorCanvas.x - 24)) : 0
    y: canvas ? Math.max(6, Math.min(Math.max(6, canvas.height - height - 6), anchorCanvas.y - 18)) : 0
    width: cardWidth
    height: cardCol.implicitHeight + 16

    function openForAtom(id, cx, cy, initialText) {
        targetId = id
        chemX = cx
        chemY = cy
        expandGroup = AppController.fgFullStructure
        highlightedIdx = -1
        submitError = ""
        formulaInput.text = String(initialText || "")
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
        highlightedIdx = -1
        submitError = ""
        suggestions = []
        previewInfo = ({ valid: false, summary: "", formula: "", mw: 0, canContract: false, error: "" })
    }

    function _refreshEvaluation() {
        if (!active || !canvas || !canvas.sketch) return
        const txt = formulaInput.text.trim()
        submitError = ""
        if (txt.length === 0) {
            previewInfo = ({ valid: false, summary: "", formula: "", mw: 0, canContract: false, error: "" })
            suggestions = []
            highlightedIdx = -1
            return
        }
        previewInfo = canvas.sketch.previewTypedFormula(targetId, txt)
        suggestions = canvas.sketch.suggestTypedFormulas(targetId, txt)
        if (highlightedIdx >= suggestions.length) highlightedIdx = -1
    }

    function commitFormula(overrideText) {
        if (!active || !canvas || !canvas.sketch) return
        let txt = (overrideText !== undefined) ? String(overrideText).trim() : formulaInput.text.trim()
        if (overrideText === undefined && highlightedIdx >= 0 && highlightedIdx < suggestions.length) {
            txt = String(suggestions[highlightedIdx].token || "").trim()
        }
        if (txt.length === 0) {
            close()
            cancelled()
            return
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
                    font { family: Theme.fontDisplay; pixelSize: 13 }
                    placeholderText: root.targetId >= 0
                        ? "Atom / group (COOH, CF3, Fe2+)…"
                        : "Formula (CH3CH2OH, H2SO4, Boc)…"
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
                    id: expandToggleBtn
                    visible: !!(root.previewInfo && root.previewInfo.canContract)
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
                font { family: Theme.fontDisplay; pixelSize: Theme.fontSizeCaption }
                color: {
                    if (root.submitError.length > 0) return Theme.error
                    if (root.previewInfo && root.previewInfo.valid) return Theme.accent
                    return Theme.caution
                }
                text: {
                    if (root.submitError.length > 0) return root.submitError
                    if (root.previewInfo && root.previewInfo.valid) {
                        const mwNum = Number(root.previewInfo.mw || 0)
                        const mwPart = mwNum > 0 ? (" · " + mwNum.toFixed(2) + " g/mol") : ""
                        return "\u2713 " + String(root.previewInfo.summary || "") + mwPart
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
                                    font { family: Theme.fontDisplay; pixelSize: Theme.fontSizeLabel; bold: true }
                                    color: Theme.textPrimary
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: String(modelData.title || "")
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font { family: Theme.fontDisplay; pixelSize: Theme.fontSizeCaption }
                                    color: Theme.textSecondary
                                }
                                Text {
                                    text: String(modelData.category || "")
                                    textFormat: Text.PlainText
                                    font { family: Theme.fontDisplay; pixelSize: 10 }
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
