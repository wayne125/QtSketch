import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore
import Sketch.App

// Collapses a family of related drawing tools (bonds, rings, arrows, ...) into
// one palette slot. Main click activates activeVariant; corner press,
// pressAndHold, or Down opens a flyout grid of all variants.
IconCell {
    id: root

    property var variants: []
    property string currentTool: ""
    property bool openLeft: false
    required property string settingsKey

    signal toolSelected(string toolId)

    Settings {
        id: flyoutSettings
        category: "toolFlyouts"
    }

    property string rememberedId: ""
    Component.onCompleted: rememberedId = String(flyoutSettings.value(root.settingsKey, "") || "")

    property bool _suppressNextClick: false
    property bool _returnFocusOnClose: false

    function _isSvg(icon) {
        return typeof icon === "string" && icon.endsWith(".svg")
    }

    readonly property var activeVariant: {
        const list = root.variants || []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === root.currentTool) return list[i]
        }
        if (root.rememberedId !== "") {
            for (let i = 0; i < list.length; ++i) {
                if (list[i].id === root.rememberedId) return list[i]
            }
        }
        return list.length > 0 ? list[0] : ({ id: "", icon: "", tip: "" })
    }

    iconSource: _isSvg(activeVariant.icon) ? ("icons/" + activeVariant.icon) : ""
    glyph: _isSvg(activeVariant.icon) ? "" : (activeVariant.icon || "")
    hasGlyphColorOverride: activeVariant.color !== undefined
    glyphColor: activeVariant.color !== undefined ? activeVariant.color : Theme.textPrimary
    tip: activeVariant.tip || ""
    selected: {
        const list = root.variants || []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === root.currentTool) return true
        }
        return false
    }

    onPressed: _suppressNextClick = false
    onPressAndHold: {
        _suppressNextClick = true
        _returnFocusOnClose = false
        flyoutPopup.open()
    }
    onCanceled: _suppressNextClick = false
    onClicked: {
        if (_suppressNextClick) {
            _suppressNextClick = false
            return
        }
        if (activeVariant.id) root.toolSelected(activeVariant.id)
    }

    Keys.onDownPressed: (event) => {
        event.accepted = true
        _returnFocusOnClose = true
        flyoutPopup.open()
    }

    // Dedicated bottom-right corner hit zone so the entire drawn cue triangle
    // (plus small padding) opens the flyout without stealing center icon clicks.
    MouseArea {
        id: cornerMouse
        anchors.fill: parent
        z: 3
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        onPressed: (mouse) => {
            const dx = width - mouse.x
            const dy = height - mouse.y
            const box = Math.max(10, Math.round(Math.min(width, height) * 0.42))
            if (dx >= 0 && dy >= 0 && dx <= box && dy <= box && (dx + dy) <= Math.round(box * 1.5)) {
                mouse.accepted = true
                root._returnFocusOnClose = false
                if (flyoutPopup.opened) {
                    flyoutPopup.close()
                } else {
                    flyoutPopup.open()
                }
            } else {
                mouse.accepted = false
            }
        }
    }

    // 6x6 bottom-right flyout cue triangle.
    Canvas {
        id: flyoutCueTriangle
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: 1.5
        anchors.bottomMargin: 1.5
        width: 6
        height: 6
        z: 2
        opacity: root.enabled ? 1.0 : Theme.disabledOpacity
        Connections {
            target: Theme
            function onIsDarkChanged() { flyoutCueTriangle.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.fillStyle = Theme.textSecondary.toString()
            ctx.beginPath()
            ctx.moveTo(width, 0)
            ctx.lineTo(width, height)
            ctx.lineTo(0, height)
            ctx.closePath()
            ctx.fill()
        }
    }

    Popup {
        id: flyoutPopup
        parent: root
        popupType: Popup.Item
        margins: 4
        x: root.openLeft
           ? -flyoutPopup.implicitWidth - 4
           : root.width + 4
        y: 0
        padding: Theme.marginSmall
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

        background: Rectangle {
            color: Theme.surface
            border.color: Theme.outline
            border.width: 1
            radius: Theme.radiusSurface
        }

        onOpened: {
            if (!root._returnFocusOnClose) return
            const list = root.variants || []
            let activeIdx = 0
            for (let i = 0; i < list.length; ++i) {
                if (list[i].id === root.activeVariant.id) {
                    activeIdx = i
                    break
                }
            }
            const target = variantRepeater.itemAt(activeIdx)
            if (target) target.forceActiveFocus()
        }

        onClosed: {
            if (root._returnFocusOnClose) {
                root._returnFocusOnClose = false
                root.forceActiveFocus()
            }
        }

        contentItem: GridLayout {
            id: variantGrid
            columns: Math.min(4, Math.max(1, root.variants ? root.variants.length : 1))
            columnSpacing: Theme.toolGridGap
            rowSpacing: Theme.toolGridGap

            Repeater {
                id: variantRepeater
                model: root.variants

                delegate: IconCell {
                    id: variantCell
                    required property var modelData
                    required property int index

                    iconSource: root._isSvg(modelData.icon) ? ("icons/" + modelData.icon) : ""
                    glyph: root._isSvg(modelData.icon) ? "" : (modelData.icon || "")
                    hasGlyphColorOverride: modelData.color !== undefined
                    glyphColor: modelData.color !== undefined ? modelData.color : Theme.textPrimary
                    tip: modelData.tip || ""
                    selected: root.currentTool === modelData.id

                    function _pick() {
                        root.rememberedId = modelData.id
                        flyoutSettings.setValue(root.settingsKey, modelData.id)
                        flyoutSettings.sync()
                        if (modelData.id !== root.currentTool) {
                            root.toolSelected(modelData.id)
                        }
                        flyoutPopup.close()
                    }

                    onClicked: _pick()

                    function _focusIdx(idx) {
                        const item = variantRepeater.itemAt(idx)
                        if (item) item.forceActiveFocus()
                    }

                    Keys.onRightPressed: (event) => {
                        event.accepted = true
                        const n = variantRepeater.count
                        if (n > 0) _focusIdx((index + 1) % n)
                    }
                    Keys.onLeftPressed: (event) => {
                        event.accepted = true
                        const n = variantRepeater.count
                        if (n > 0) _focusIdx((index - 1 + n) % n)
                    }
                    Keys.onDownPressed: (event) => {
                        event.accepted = true
                        const next = index + variantGrid.columns
                        if (next < variantRepeater.count) _focusIdx(next)
                    }
                    Keys.onUpPressed: (event) => {
                        event.accepted = true
                        const prev = index - variantGrid.columns
                        if (prev >= 0) _focusIdx(prev)
                    }
                }
            }
        }
    }
}
