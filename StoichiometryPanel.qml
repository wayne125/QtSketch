import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App
import "js/Stoichiometry.js" as Stoichiometry

Rectangle {
    id: root
    color: Theme.surface

    property var sketch: null
    property var win: null

    signal closeRequested()

    property var analysis: ({ valid: false, error: "Draw a reaction with an arrow to calculate stoichiometry.", balanced: false, summary: "", detail: "", components: [], bbox: null })
    property var userState: Stoichiometry.createDefaultState()
    property var calcResult: ({ limitingKey: "", baseMmol: 10.0, rows: [] })
    readonly property var calcRows: calcResult && calcResult.rows ? calcResult.rows : []

    property double _lastChemRev: -1
    property int _lastArrowCount: -1

    function refreshAnalysis() {
        if (!root.sketch) {
            root.analysis = { valid: false, error: "No active document.", balanced: false, summary: "", detail: "", components: [], bbox: null }
            root.calcResult = { limitingKey: "", baseMmol: 10.0, rows: [] }
            return
        }
        const raw = root.sketch.analyzeReactionJson()
        let parsed = null
        try {
            parsed = raw ? JSON.parse(raw) : null
        } catch (e) {
            parsed = null
        }
        if (!parsed) {
            root.analysis = { valid: false, error: "Could not analyze reaction.", balanced: false, summary: "", detail: "", components: [], bbox: null }
            root.calcResult = { limitingKey: "", baseMmol: 10.0, rows: [] }
            return
        }
        root.analysis = parsed
        root.calcResult = parsed.valid && parsed.components
            ? Stoichiometry.recalculate(parsed.components, root.userState)
            : { limitingKey: "", baseMmol: 10.0, rows: [] }
        root._lastChemRev = root.sketch.chemistryRevision()
        const prims = root.sketch.primitives
        root._lastArrowCount = (prims && prims.rxnArrows) ? prims.rxnArrows.length : 0
    }

    function applyUserState(nextState) {
        root.userState = nextState
        if (root.analysis && root.analysis.valid && root.analysis.components) {
            root.calcResult = Stoichiometry.recalculate(root.analysis.components, root.userState)
        }
    }

    function placeTableOnCanvas() {
        if (!root.sketch || root.calcRows.length === 0) return
        const summary = root.analysis && root.analysis.summary ? root.analysis.summary : ""
        const text = Stoichiometry.toCanvasText(root.calcResult, summary)
        const bl = (root.win && root.win.activeCanvas && root.win.activeCanvas.bondLength > 0)
            ? root.win.activeCanvas.bondLength
            : Theme.baseBondLength
        let x = 0
        let y = 0
        const bbox = root.analysis ? root.analysis.bbox : null
        if (bbox) {
            const m = (root.win && root.win.measureAnnotationText) ? root.win.measureAnnotationText(text, bl) : { width: 8.0, lineHeight: 0.6 }
            x = bbox.centerX - (m.width / 2.0)
            y = bbox.bottom + 1.4
        }
        root.sketch.addText(text, x, y, false, false)
    }

    function exportCsv() {
        if (!root.win || !root.win.fileDialogsGroup || root.calcRows.length === 0) return
        const summary = root.analysis && root.analysis.summary ? root.analysis.summary : ""
        const csvText = Stoichiometry.toCsv(root.calcResult, summary)
        root.win.fileDialogsGroup.stoichiometryCsvSaveDialog.pendingCsvText = csvText
        root.win.fileDialogsGroup.stoichiometryCsvSaveDialog.open()
    }

    Timer {
        id: refreshDebounce
        interval: 100
        repeat: false
        onTriggered: if (root.visible) root.refreshAnalysis()
    }

    onSketchChanged: {
        root._lastChemRev = -1
        root._lastArrowCount = -1
        if (root.visible) root.refreshAnalysis()
    }

    onVisibleChanged: {
        if (root.visible) root.refreshAnalysis()
    }

    Connections {
        target: root.sketch
        function onStateUpdated(state, selection, isDirty, canUndo, canRedo, result) {
            if (!root.visible || !root.sketch) return
            const chemRev = root.sketch.chemistryRevision()
            const arrows = (state && state.rxnArrows) ? state.rxnArrows.length : 0
            if (chemRev !== root._lastChemRev || arrows !== root._lastArrowCount) {
                refreshDebounce.restart()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Header toolbar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            color: Theme.background

            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.outline
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 8
                spacing: 8

                Text {
                    text: "Reaction Stoichiometry"
                    textFormat: Text.PlainText
                    font { family: Theme.fontDisplay; pixelSize: Theme.fontSizeBody; bold: true }
                    color: Theme.textPrimary
                }

                Rectangle {
                    radius: 4
                    color: !root.analysis.valid ? Theme.surface
                           : (root.analysis.balanced ? "#E6F4EA" : "#FCE8E6")
                    border.color: !root.analysis.valid ? Theme.outline
                                  : (root.analysis.balanced ? "#107C10" : Theme.error)
                    border.width: 1
                    Layout.maximumWidth: 460
                    implicitWidth: Math.min(460, statusBadgeText.implicitWidth + 16)
                    implicitHeight: 22

                    Text {
                        id: statusBadgeText
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: !root.analysis.valid
                              ? (root.analysis.error || "Draw a reaction with an arrow")
                              : ((root.analysis.balanced ? "\u2713 " : "\u26A0 ") + root.analysis.summary)
                        font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                        color: !root.analysis.valid ? Theme.textSecondary
                               : (root.analysis.balanced ? "#107C10" : Theme.error)
                    }
                }

                Item { Layout.fillWidth: true }

                Button {
                    text: "Refresh"
                    implicitHeight: 26
                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                    onClicked: root.refreshAnalysis()
                }

                Button {
                    text: "Place Table on Canvas"
                    implicitHeight: 26
                    enabled: root.calcRows.length > 0
                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                    onClicked: root.placeTableOnCanvas()
                }

                Button {
                    text: "Export CSV"
                    implicitHeight: 26
                    enabled: root.calcRows.length > 0
                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                    onClicked: root.exportCsv()
                }

                ToolButton {
                    text: "\u2715"
                    implicitWidth: 26
                    implicitHeight: 26
                    Accessible.name: "Close stoichiometry panel"
                    onClicked: root.closeRequested()
                    ToolTip.visible: hovered
                    ToolTip.text: "Close"
                }
            }
        }

        // Empty / invalid state
        Item {
            visible: !root.analysis.valid
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: root.analysis.error || "No reaction arrow on canvas. Draw a reaction arrow between reactants and products first."
                color: Theme.textSecondary
                font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody }
            }
        }

        // Table header + scrollable rows
        Item {
            visible: root.analysis.valid
            Layout.fillWidth: true
            Layout.fillHeight: true

            Flickable {
                id: tableHScroll
                anchors.fill: parent
                clip: true
                contentWidth: Math.max(width, tableColumn.implicitWidth)
                contentHeight: height
                boundsBehavior: Flickable.StopAtBounds

                ColumnLayout {
                    id: tableColumn
                    width: Math.max(tableHScroll.width, 980)
                    height: tableHScroll.height
                    spacing: 0

                    // Column headers
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        color: Theme.paneBackground

                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: 1
                            color: Theme.outline
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 6

                            Text { text: "Compound"; Layout.preferredWidth: 165; Layout.fillWidth: true; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Role"; Layout.preferredWidth: 74; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "MW"; Layout.preferredWidth: 68; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Lim."; Layout.preferredWidth: 38; horizontalAlignment: Text.AlignHCenter; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Equiv"; Layout.preferredWidth: 62; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "mmol"; Layout.preferredWidth: 72; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Mass / Theor. (mg)"; Layout.preferredWidth: 112; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Density / M"; Layout.preferredWidth: 96; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Vol (mL)"; Layout.preferredWidth: 72; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Actual (mg)"; Layout.preferredWidth: 84; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                            Text { text: "Yield"; Layout.preferredWidth: 64; horizontalAlignment: Text.AlignRight; font.family: Theme.fontFamily; font.pixelSize: Theme.fontSizeCaption; font.bold: true; color: Theme.textSecondary }
                        }
                    }

                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        ListView {
                            id: stoichList
                            model: root.calcRows
                            boundsBehavior: Flickable.StopAtBounds

                            delegate: Rectangle {
                                id: rowRect
                                required property var modelData
                                required property int index
                                width: stoichList.width
                                height: 34
                                color: (index % 2 === 1) ? Theme.paneBackground : Theme.surface

                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: 1
                                    color: Theme.outline
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 6

                                    // Compound name + formula
                                    RowLayout {
                                        Layout.preferredWidth: 165
                                        Layout.fillWidth: true
                                        spacing: 6
                                        Text {
                                            text: rowRect.modelData.name
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption; bold: rowRect.modelData.isLimiting }
                                            color: Theme.textPrimary
                                        }
                                        Text {
                                            text: rowRect.modelData.formula
                                            textFormat: Text.PlainText
                                            font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                            color: Theme.textSecondary
                                        }
                                    }

                                    // Role pill
                                    Rectangle {
                                        Layout.preferredWidth: 74
                                        implicitHeight: 20
                                        radius: 3
                                        color: rowRect.modelData.role === "Product" ? "#E8F0FE"
                                               : (rowRect.modelData.role === "Catalyst" ? "#FFF4CE" : Theme.background)
                                        border.color: Theme.outline
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: rowRect.modelData.role
                                            textFormat: Text.PlainText
                                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                                            color: rowRect.modelData.role === "Product" ? Theme.accent : Theme.textPrimary
                                        }
                                    }

                                    // MW
                                    Text {
                                        Layout.preferredWidth: 68
                                        horizontalAlignment: Text.AlignRight
                                        text: rowRect.modelData.mw.toFixed(2)
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        color: Theme.textPrimary
                                    }

                                    // Limiting radio
                                    Item {
                                        Layout.preferredWidth: 38
                                        Layout.fillHeight: true
                                        RadioButton {
                                            anchors.centerIn: parent
                                            visible: rowRect.modelData.role === "Reactant"
                                            checked: rowRect.modelData.isLimiting
                                            padding: 0
                                            onClicked: root.applyUserState(Stoichiometry.setLimiting(root.analysis.components, root.userState, rowRect.modelData.key))
                                            Accessible.name: "Set " + rowRect.modelData.name + " as limiting reagent"
                                        }
                                    }

                                    // Equiv
                                    TextField {
                                        id: equivField
                                        Layout.preferredWidth: 62
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        readOnly: rowRect.modelData.isLimiting
                                        enabled: rowRect.modelData.role !== "Product"
                                        selectByMouse: true
                                        Binding on text {
                                            when: !equivField.activeFocus
                                            value: rowRect.modelData.equiv.toFixed(2)
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: {
                                            const v = Number(text)
                                            if (v > 0 && isFinite(v)) {
                                                root.applyUserState(Stoichiometry.setEquiv(root.analysis.components, root.userState, rowRect.modelData.key, v))
                                            }
                                        }
                                    }

                                    // mmol
                                    TextField {
                                        id: mmolField
                                        Layout.preferredWidth: 72
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        readOnly: rowRect.modelData.role === "Product"
                                        selectByMouse: true
                                        Binding on text {
                                            when: !mmolField.activeFocus
                                            value: rowRect.modelData.mmol.toFixed(2)
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: {
                                            if (readOnly) return
                                            const v = Number(text)
                                            if (v > 0 && isFinite(v)) {
                                                root.applyUserState(Stoichiometry.setMmol(root.analysis.components, root.userState, rowRect.modelData.key, v))
                                            }
                                        }
                                    }

                                    // Mass / Theoretical Yield (mg)
                                    TextField {
                                        id: massField
                                        Layout.preferredWidth: 112
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        readOnly: rowRect.modelData.role === "Product"
                                        selectByMouse: true
                                        Binding on text {
                                            when: !massField.activeFocus
                                            value: rowRect.modelData.massMg.toFixed(1)
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: {
                                            if (readOnly) return
                                            const v = Number(text)
                                            if (v > 0 && isFinite(v)) {
                                                root.applyUserState(Stoichiometry.setMassMg(root.analysis.components, root.userState, rowRect.modelData.key, rowRect.modelData.mw, v))
                                            }
                                        }
                                    }

                                    // Density / Molarity spec
                                    TextField {
                                        id: specField
                                        Layout.preferredWidth: 96
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        placeholderText: "g/mL or M"
                                        enabled: rowRect.modelData.role !== "Product"
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        selectByMouse: true
                                        Binding on text {
                                            when: !specField.activeFocus
                                            value: rowRect.modelData.spec
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: root.applyUserState(Stoichiometry.setSpec(root.userState, rowRect.modelData.key, text))
                                    }

                                    // Computed volume (mL)
                                    Text {
                                        Layout.preferredWidth: 72
                                        horizontalAlignment: Text.AlignRight
                                        text: rowRect.modelData.volMl !== null ? rowRect.modelData.volMl.toFixed(2) + " mL" : "\u2014"
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        color: rowRect.modelData.volMl !== null ? Theme.textPrimary : Theme.textSecondary
                                    }

                                    // Actual mass (mg) for products
                                    Item {
                                        Layout.preferredWidth: 84
                                        implicitHeight: 26
                                        TextField {
                                            id: actualField
                                            anchors.fill: parent
                                            visible: rowRect.modelData.role === "Product"
                                            padding: 4
                                            horizontalAlignment: Text.AlignRight
                                            placeholderText: "mg"
                                            font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                            selectByMouse: true
                                            Binding on text {
                                                when: !actualField.activeFocus
                                                value: rowRect.modelData.actualMg
                                                restoreMode: Binding.RestoreBinding
                                            }
                                            onEditingFinished: root.applyUserState(Stoichiometry.setActualMg(root.userState, rowRect.modelData.key, text))
                                        }
                                        Text {
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: rowRect.modelData.role !== "Product"
                                            text: "\u2014"
                                            color: Theme.textSecondary
                                            font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        }
                                    }

                                    // Yield %
                                    Text {
                                        Layout.preferredWidth: 64
                                        horizontalAlignment: Text.AlignRight
                                        text: (rowRect.modelData.role === "Product" && rowRect.modelData.yieldPct !== null)
                                              ? rowRect.modelData.yieldPct.toFixed(1) + "%"
                                              : "\u2014"
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption; bold: rowRect.modelData.yieldPct !== null }
                                        color: (rowRect.modelData.role === "Product" && rowRect.modelData.yieldPct !== null)
                                               ? "#107C10"
                                               : Theme.textSecondary
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
