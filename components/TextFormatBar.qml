import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import Sketch.App
import "../js/TextFormatting.js" as TextFormatting

Rectangle {
    id: root
    z: 25

    required property Item canvas
    required property Item inlineEditor

    readonly property var targetPrim: (canvas && !canvas.isEditingText && canvas.selectedTextId >= 0)
        ? canvas.findTextPrim(canvas.selectedTextId)
        : null
    readonly property bool editing: !!(canvas && canvas.isEditingText)
    readonly property bool hasTarget: editing || targetPrim !== null
    readonly property string docFamily: (canvas && canvas.sketch && canvas.sketch.docFontFamily)
        ? canvas.sketch.docFontFamily
        : Theme.fontFamily
    readonly property real docSize: (canvas && canvas.sketch && canvas.sketch.docFontSize > 0)
        ? canvas.sketch.docFontSize
        : 10

    readonly property string curFontFamily: editing
        ? inlineEditor.fontFamily
        : TextFormatting.effectiveFontFamily(targetPrim, docFamily, Theme.fontFamily)
    readonly property real curFontSize: editing
        ? inlineEditor.fontSizePt
        : TextFormatting.effectiveFontSizePt(targetPrim, docSize)
    readonly property bool curBold: editing ? inlineEditor.isBold : !!(targetPrim && targetPrim.bold)
    readonly property bool curItalic: editing ? inlineEditor.isItalic : !!(targetPrim && targetPrim.italic)
    readonly property bool curUnderline: editing ? inlineEditor.isUnderline : !!(targetPrim && targetPrim.underline)
    readonly property string curColor: editing ? inlineEditor.textColor : ((targetPrim && targetPrim.color) ? targetPrim.color : "")
    readonly property string curAlign: editing ? inlineEditor.textAlign : ((targetPrim && targetPrim.align) ? targetPrim.align : "left")

    readonly property var availableFonts: TextFormatting.curatedFontList(SettingsService.getAvailableFonts())
    readonly property var sizePresets: TextFormatting.fontSizePresets()
    readonly property var targetFormulaInfo: {
        if (!hasTarget || !canvas || !canvas.sketch) return ({ valid: false })
        const txt = editing ? String(inlineEditor.currentText || "") : (targetPrim ? String(targetPrim.content || "") : "")
        if (txt.trim().length === 0) return ({ valid: false })
        return canvas.sketch.identifyFormulaText(txt, true)
    }

    readonly property var targetBBox: {
        if (!canvas || !hasTarget) return null
        if (editing) {
            // The editor's own clamped x/y/width/height, snapshotted by the editor in
            // change handlers; binding to its size bindings here looped per keystroke.
            const r = inlineEditor.geometryRect
            return {
                minX: r.x,
                minY: r.y,
                maxX: r.x + r.width,
                maxY: r.y + r.height
            }
        }
        return canvas.textBBoxCanvas(targetPrim)
    }

    visible: hasTarget && !!(canvas && (editing || (canvas.currentTool.indexOf("SELECT") === 0 && !canvas.textGestureActive)))

    width: Math.min(canvas ? Math.max(48, canvas.width - 8) : 640, barRow.implicitWidth + 12)
    height: barRow.implicitHeight + 10
    color: Theme.surface
    border.color: Theme.outline
    border.width: 1
    radius: 6

    x: {
        if (!canvas || !targetBBox) return 4
        const desired = (targetBBox.minX + targetBBox.maxX) / 2 - width / 2
        return Math.max(4, Math.min(canvas.width - width - 4, desired))
    }
    y: {
        if (!canvas || !targetBBox) return 4
        const upper = targetBBox.minY - height - 8
        const lower = targetBBox.maxY + 8
        if (upper >= 4) return upper
        if (lower + height <= canvas.height - 4) return lower
        return Math.max(4, Math.min(canvas.height - height - 4, lower))
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    function _stepSize(delta) {
        const cur = Math.round(root.curFontSize)
        const next = Math.max(6, Math.min(72, cur + delta))
        if (root.editing) {
            root.inlineEditor.setFontSizePt(next)
            root.inlineEditor.restoreFocus()
        } else if (root.canvas) {
            root.canvas.applyTextStylePatch({ fontSize: next })
        }
    }

    function _setAlign(alignName) {
        if (root.editing) {
            root.inlineEditor.textAlign = alignName
            root.inlineEditor.restoreFocus()
        } else if (root.canvas) {
            root.canvas.applyTextStylePatch({ align: alignName })
        }
    }

    function _setColor(hex) {
        if (root.editing) {
            root.inlineEditor.textColor = hex
            root.inlineEditor.restoreFocus()
        } else if (root.canvas) {
            root.canvas.applyTextStylePatch({ color: hex })
        }
    }

    component BarButton: Button {
        id: bb
        property bool activeState: false
        property bool isIconGlyph: false
        focusPolicy: Qt.NoFocus
        implicitWidth: 26
        implicitHeight: 24
        padding: 2
        Accessible.name: bb.ToolTip.text !== "" ? bb.ToolTip.text : bb.text
        font.family: bb.isIconGlyph ? Theme.fontIcons : Theme.fontFamily
        font.pixelSize: bb.isIconGlyph ? 13 : Theme.fontSizeCaption
        background: Rectangle {
            radius: 3
            color: bb.activeState ? Theme.accentLight : (bb.hovered ? Theme.hover : "transparent")
            border.color: bb.activeState ? Theme.accent : "transparent"
            border.width: bb.activeState ? 1 : 0
        }
        contentItem: Text {
            text: bb.text
            font: bb.font
            color: bb.activeState ? Theme.accent : Theme.textPrimary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    Flickable {
        id: barFlick
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        clip: true
        contentWidth: barRow.implicitWidth
        contentHeight: height
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        onWidthChanged: contentX = Math.max(0, Math.min(contentX, Math.max(0, contentWidth - width)))
        onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, Math.max(0, contentWidth - width)))

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            enabled: barFlick.contentWidth > barFlick.width
            onWheel: function(event) {
                const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                barFlick.contentX = Math.max(0, Math.min(barFlick.contentWidth - barFlick.width, barFlick.contentX - delta))
            }
        }

        Row {
            id: barRow
            x: Math.max(0, (barFlick.width - width) / 2)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3

        BarButton {
            text: root.editing ? "Done" : "Edit"
            implicitWidth: 40
            activeState: root.editing
            ToolTip.visible: hovered
            ToolTip.text: root.editing ? "Finish editing (Ctrl+Enter)" : "Edit text (Enter / Double-click)"
            onClicked: {
                if (!root.canvas) return
                if (root.editing) root.canvas.commitInlineTextEdit()
                else if (root.targetPrim) root.canvas.startInlineTextEdit(root.targetPrim)
            }
        }

        Rectangle { width: 1; height: 18; color: Theme.outline; anchors.verticalCenter: parent.verticalCenter }

        ComboBox {
            id: fontFamilyCombo
            width: 122
            height: 24
            font.pixelSize: Theme.fontSizeCaption
            focusPolicy: Qt.NoFocus
            model: root.availableFonts
            displayText: root.curFontFamily
            onActivated: {
                if (root.editing) {
                    root.inlineEditor.setFontFamily(currentText)
                    root.inlineEditor.restoreFocus()
                } else if (root.canvas) {
                    root.canvas.applyTextStylePatch({ fontFamily: currentText })
                }
            }
            Binding on currentIndex {
                value: fontFamilyCombo.find(root.curFontFamily)
                restoreMode: Binding.RestoreNone
            }
        }

        ComboBox {
            id: fontSizeCombo
            width: 58
            height: 24
            font.pixelSize: Theme.fontSizeCaption
            focusPolicy: Qt.NoFocus
            model: root.sizePresets
            displayText: TextFormatting.formatFontSizePt(root.curFontSize) + " pt"
            onActivated: {
                const sz = Number(currentText)
                if (!isNaN(sz) && sz > 0) {
                    if (root.editing) {
                        root.inlineEditor.setFontSizePt(sz)
                        root.inlineEditor.restoreFocus()
                    } else if (root.canvas) {
                        root.canvas.applyTextStylePatch({ fontSize: sz })
                    }
                }
            }
            Binding on currentIndex {
                value: Math.max(0, root.sizePresets.indexOf(Math.round(root.curFontSize)))
                restoreMode: Binding.RestoreNone
            }
        }

        BarButton {
            text: "A\u2212"
            ToolTip.visible: hovered
            ToolTip.text: "Decrease font size"
            onClicked: root._stepSize(-1)
        }
        BarButton {
            text: "A+"
            ToolTip.visible: hovered
            ToolTip.text: "Increase font size"
            onClicked: root._stepSize(1)
        }

        Rectangle { width: 1; height: 18; color: Theme.outline; anchors.verticalCenter: parent.verticalCenter }

        BarButton {
            text: "B"
            font.bold: true
            activeState: root.curBold
            ToolTip.visible: hovered
            ToolTip.text: "Bold (Ctrl+B)"
            onClicked: if (root.canvas) root.canvas.toggleSelectedOrEditingStyle("bold")
        }
        BarButton {
            text: "I"
            font.italic: true
            activeState: root.curItalic
            ToolTip.visible: hovered
            ToolTip.text: "Italic (Ctrl+I)"
            onClicked: if (root.canvas) root.canvas.toggleSelectedOrEditingStyle("italic")
        }
        BarButton {
            text: "U"
            font.underline: true
            activeState: root.curUnderline
            ToolTip.visible: hovered
            ToolTip.text: "Underline (Ctrl+U)"
            onClicked: if (root.canvas) root.canvas.toggleSelectedOrEditingStyle("underline")
        }

        Rectangle { width: 1; height: 18; color: Theme.outline; anchors.verticalCenter: parent.verticalCenter }

        BarButton {
            text: "X\u2082"
            activeState: !!(root.targetFormulaInfo && root.targetFormulaInfo.valid &&
                            (root.editing
                                ? root.inlineEditor.autoFormatFormula
                                : (root.targetPrim && root.targetPrim.content === root.targetFormulaInfo.formattedDisplay)))
            ToolTip.visible: hovered
            ToolTip.text: (root.targetFormulaInfo && root.targetFormulaInfo.valid)
                ? "Toggle formatted chemical formula / raw text (Ctrl+=)"
                : "Subscript / toggle formula subscripts (Ctrl+=)"
            onClicked: {
                if (root.editing) {
                    root.inlineEditor.toggleFormulaFormat()
                } else if (root.canvas && root.targetPrim) {
                    root.canvas.toggleFormulaTextFormatting(root.targetPrim.id)
                }
            }
        }
        BarButton {
            text: "2D"
            implicitWidth: 28
            visible: !root.editing && root.targetPrim !== null &&
                     !!(root.targetFormulaInfo && root.targetFormulaInfo.valid && root.targetFormulaInfo.canExpand2D)
            ToolTip.visible: hovered
            ToolTip.text: "Expand formula text to 2D structure"
            onClicked: if (root.canvas && root.targetPrim) root.canvas.expandFormulaTextTo2D(root.targetPrim.id)
        }
        BarButton {
            text: "X\u00B2"
            ToolTip.visible: hovered
            ToolTip.text: "Superscript selection (Ctrl+Shift+=)"
            onClicked: {
                if (root.editing) {
                    root.inlineEditor.applySuperscript()
                } else if (root.canvas && root.targetPrim) {
                    root.canvas.startInlineTextEdit(root.targetPrim)
                }
            }
        }
        BarButton {
            id: symBtn
            text: "\u03A9"
            ToolTip.visible: hovered
            ToolTip.text: "Insert chemical symbol"
            onClicked: symbolPopup.opened ? symbolPopup.close() : symbolPopup.open()

            Popup {
                id: symbolPopup
                y: symBtn.height + 4
                x: -60
                margins: 4
                padding: 6
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                background: Rectangle {
                    color: Theme.surface
                    border.color: Theme.outline
                    border.width: 1
                    radius: 6
                }
                contentItem: Grid {
                    columns: 5
                    spacing: 3
                    Repeater {
                        model: TextFormatting.chemSymbols()
                        delegate: BarButton {
                            required property string modelData
                            text: modelData
                            implicitWidth: 28
                            implicitHeight: 26
                            onClicked: {
                                symbolPopup.close()
                                if (root.editing) {
                                    root.inlineEditor.insertSymbol(modelData)
                                } else if (root.canvas && root.targetPrim) {
                                    const nextText = String(root.targetPrim.content || "") + modelData
                                    if (root.canvas.sketch) root.canvas.sketch.updateTextStyled(root.targetPrim.id, nextText, {})
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle { width: 1; height: 18; color: Theme.outline; anchors.verticalCenter: parent.verticalCenter }

        BarButton {
            text: Theme.icon(0xE8E4, 0xF0262)
            isIconGlyph: true
            activeState: root.curAlign === "left"
            ToolTip.visible: hovered
            ToolTip.text: "Align left"
            onClicked: root._setAlign("left")
        }
        BarButton {
            text: Theme.icon(0xE8E3, 0xF0260)
            isIconGlyph: true
            activeState: root.curAlign === "center"
            ToolTip.visible: hovered
            ToolTip.text: "Align center"
            onClicked: root._setAlign("center")
        }
        BarButton {
            text: Theme.icon(0xE8E2, 0xF0263)
            isIconGlyph: true
            activeState: root.curAlign === "right"
            ToolTip.visible: hovered
            ToolTip.text: "Align right"
            onClicked: root._setAlign("right")
        }

        Rectangle { width: 1; height: 18; color: Theme.outline; anchors.verticalCenter: parent.verticalCenter }

        T.AbstractButton {
            id: colorBtn
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            implicitWidth: 26
            implicitHeight: 24
            ToolTip.visible: hovered
            ToolTip.text: "Text color"
            onClicked: colorPopup.opened ? colorPopup.close() : colorPopup.open()
            background: Rectangle {
                radius: 3
                color: colorBtn.hovered ? Theme.hover : "transparent"
            }
            contentItem: Item {
                Text {
                    text: "A"
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.top: parent.top
                    anchors.topMargin: 1
                    font.pixelSize: 11
                    font.bold: true
                    color: Theme.textPrimary
                }
                Rectangle {
                    width: 14
                    height: 3
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 2
                    color: (root.curColor && root.curColor.length > 0) ? root.curColor : Theme.textPrimary
                }
            }

            Popup {
                id: colorPopup
                y: colorBtn.height + 4
                x: -70
                margins: 4
                padding: 6
                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
                background: Rectangle {
                    color: Theme.surface
                    border.color: Theme.outline
                    border.width: 1
                    radius: 6
                }
                contentItem: Grid {
                    columns: 5
                    spacing: 4
                    Repeater {
                        model: TextFormatting.colorSwatches()
                        delegate: Rectangle {
                            required property var modelData
                            width: 22
                            height: 22
                            radius: 3
                            color: modelData.hex === "" ? Theme.textPrimary : modelData.hex
                            border.color: root.curColor === modelData.hex ? Theme.accent : Theme.outline
                            border.width: root.curColor === modelData.hex ? 2 : 1
                            ToolTip.visible: swMouse.containsMouse
                            ToolTip.text: modelData.label
                            MouseArea {
                                id: swMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    colorPopup.close()
                                    root._setColor(modelData.hex)
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle { width: 1; height: 18; color: Theme.outline; anchors.verticalCenter: parent.verticalCenter }

        BarButton {
            text: Theme.icon(0xE8C8, 0xF018F)
            isIconGlyph: true
            ToolTip.visible: hovered
            ToolTip.text: "Copy text"
            onClicked: {
                if (!root.canvas || !root.canvas.sketch) return
                const content = root.editing ? root.inlineEditor.text : (root.targetPrim ? root.targetPrim.content : "")
                if (content) root.canvas.sketch.setOsClipboardText(content)
                if (!root.editing && root.targetPrim) {
                    TextFormatting.setCopiedTextAnnotation(root.targetPrim)
                } else {
                    TextFormatting.setCopiedTextAnnotation(null)
                }
                root.canvas.clipboardPreview = null
                if (root.editing) root.inlineEditor.restoreFocus()
            }
        }
        BarButton {
            text: Theme.icon(0xE74D, 0xF01B4)
            isIconGlyph: true
            ToolTip.visible: hovered
            ToolTip.text: "Delete text"
            onClicked: {
                if (!root.canvas || !root.canvas.sketch) return
                const delId = root.editing ? root.inlineEditor.textId : (root.targetPrim ? root.targetPrim.id : -1)
                if (root.editing) root.canvas.cancelInlineTextEdit()
                if (delId >= 0) {
                    root.canvas.sketch.deleteText(delId)
                    root.canvas.selectedTextId = -1
                }
            }
        }
        }
    }
}
