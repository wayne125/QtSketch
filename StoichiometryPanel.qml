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

    property var _statesByDocId: ({})
    property var _tableTextIdByDocId: ({})
    property int _activeDocId: -1
    property int _analysisDocId: -1
    readonly property int currentDocId: (typeof DocumentManager !== "undefined" && DocumentManager) ? DocumentManager.activeDocId : -1
    property int _lastEditRev: -1
    property Item _activeEditor: null

    ListModel {
        id: rowsModel
    }

    function commitActiveEditor(endEdit) {
        const ed = root._activeEditor
        if (ed && typeof ed.commit === "function") {
            ed.commit()
        }
        if (endEdit && ed) {
            ed.focus = false
            if (root._activeEditor === ed) root._activeEditor = null
        }
    }

    function syncRowsModel(rows) {
        const list = rows || []
        const makeItem = function(r) {
            return {
                key: String(r.key || ""),
                index: r.index !== undefined ? r.index : 0,
                role: String(r.role || "Reactant"),
                name: String(r.name || ""),
                formula: String(r.formula || ""),
                mw: Number(r.mw || 0),
                isLimiting: !!r.isLimiting,
                equiv: Number(r.equiv || 0),
                mmol: Number(r.mmol || 0),
                massMg: Number(r.massMg || 0),
                spec: String(r.spec || ""),
                specInvalid: !!r.specInvalid,
                hasVol: r.volMl !== null && r.volMl !== undefined,
                volMl: (r.volMl !== null && r.volMl !== undefined) ? Number(r.volMl) : 0,
                actualMg: String(r.actualMg || ""),
                hasYield: r.yieldPct !== null && r.yieldPct !== undefined,
                yieldPct: (r.yieldPct !== null && r.yieldPct !== undefined) ? Number(r.yieldPct) : 0
            }
        }
        let keysMatch = (rowsModel.count === list.length)
        if (keysMatch) {
            for (let i = 0; i < list.length; ++i) {
                if (rowsModel.get(i).key !== String(list[i].key || "")) {
                    keysMatch = false
                    break
                }
            }
        }
        if (keysMatch) {
            for (let i = 0; i < list.length; ++i) {
                rowsModel.set(i, makeItem(list[i]))
            }
        } else {
            // End any active edit before row keys change or delegates are rebuilt so
            // a focused field never writes stale text into a different row or document.
            if (root._activeEditor) {
                const ed = root._activeEditor
                root._activeEditor = null
                ed.focus = false
            }
            rowsModel.clear()
            for (let i = 0; i < list.length; ++i) {
                rowsModel.append(makeItem(list[i]))
            }
        }
    }

    function _syncDocState() {
        const nextId = root.currentDocId
        if (nextId === root._activeDocId) return
        root.commitActiveEditor(true)
        root._activeDocId = nextId
        root.userState = (nextId >= 0 && root._statesByDocId[nextId])
            ? root._statesByDocId[nextId]
            : Stoichiometry.createDefaultState()
        root._lastEditRev = -1
        if (root.visible) root.refreshAnalysis()
    }

    function ensureFreshAnalysis() {
        if (refreshDebounce.running || (root.sketch && root.sketch.editRevision() !== root._lastEditRev)) {
            refreshDebounce.stop()
            root.refreshAnalysis()
        }
    }

    function refreshAnalysis() {
        if (!root.sketch) {
            root.analysis = { valid: false, error: "No active document.", balanced: false, summary: "", detail: "", components: [], bbox: null }
            root.calcResult = { limitingKey: "", baseMmol: 10.0, rows: [] }
            root._analysisDocId = -1
            root.syncRowsModel([])
            return
        }
        // During a tab switch, currentDocId and sketch update in separate notifications.
        // Wait until both refer to the same document before reconciling or saving state.
        if (typeof DocumentManager !== "undefined" && DocumentManager) {
            if (root._activeDocId < 0 || DocumentManager.documentFor(root._activeDocId) !== root.sketch) {
                return
            }
        }
        root.commitActiveEditor(false)
        const raw = root.sketch.analyzeReactionJson()
        let parsed = null
        try {
            parsed = raw ? JSON.parse(raw) : null
        } catch (e) {
            parsed = null
        }
        if (!parsed) {
            const deactivated = Stoichiometry.deactivateEntries(root.userState)
            root.userState = deactivated
            if (root._activeDocId >= 0) {
                const mapCopy = Object.assign({}, root._statesByDocId)
                mapCopy[root._activeDocId] = deactivated
                root._statesByDocId = mapCopy
            }
            root.analysis = { valid: false, error: "Could not analyze reaction.", balanced: false, summary: "", detail: "", components: [], bbox: null }
            root.calcResult = { limitingKey: "", baseMmol: 10.0, rows: [] }
            root._analysisDocId = -1
            root.syncRowsModel([])
            return
        }
        root.analysis = parsed
        if (parsed.valid && parsed.components) {
            const reconciled = Stoichiometry.reconcileState(parsed.components, root.userState)
            root.userState = reconciled
            if (root._activeDocId >= 0) {
                const mapCopy = Object.assign({}, root._statesByDocId)
                mapCopy[root._activeDocId] = reconciled
                root._statesByDocId = mapCopy
            }
            root.calcResult = Stoichiometry.recalculate(parsed.components, reconciled)
            root.syncRowsModel(root.calcResult.rows)
        } else {
            const deactivated = Stoichiometry.deactivateEntries(root.userState)
            root.userState = deactivated
            if (root._activeDocId >= 0) {
                const mapCopy = Object.assign({}, root._statesByDocId)
                mapCopy[root._activeDocId] = deactivated
                root._statesByDocId = mapCopy
            }
            root.calcResult = { limitingKey: "", baseMmol: 10.0, rows: [] }
            root.syncRowsModel([])
        }
        root._lastEditRev = root.sketch.editRevision()
        root._analysisDocId = root._activeDocId
    }

    function applyUserState(nextState) {
        root.userState = nextState
        if (root._activeDocId >= 0) {
            const mapCopy = Object.assign({}, root._statesByDocId)
            mapCopy[root._activeDocId] = nextState
            root._statesByDocId = mapCopy
        }
        if (root._analysisDocId === root._activeDocId && root.analysis && root.analysis.valid && root.analysis.components) {
            root.calcResult = Stoichiometry.recalculate(root.analysis.components, root.userState)
            root.syncRowsModel(root.calcResult.rows)
        }
    }

    function placeTableOnCanvas() {
        root.commitActiveEditor(false)
        root.ensureFreshAnalysis()
        if (!root.sketch || !root.analysis.valid || root.calcRows.length === 0) return
        const summary = root.analysis && root.analysis.summary ? root.analysis.summary : ""
        const text = Stoichiometry.toCanvasText(root.calcResult, summary)
        const docId = root._activeDocId
        const texts = (root.sketch.primitives && root.sketch.primitives.texts) ? root.sketch.primitives.texts : []
        if (docId >= 0 && Object.prototype.hasOwnProperty.call(root._tableTextIdByDocId, docId)) {
            const ownedId = root._tableTextIdByDocId[docId]
            for (let i = 0; i < texts.length; ++i) {
                const t = texts[i]
                if (t && t.id === ownedId) {
                    root.sketch.updateText(t.id, text, !!t.bold, !!t.italic)
                    return
                }
            }
        }
        const beforeIds = {}
        for (let i = 0; i < texts.length; ++i) {
            if (texts[i]) beforeIds[texts[i].id] = true
        }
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
        if (docId >= 0) {
            const afterTexts = (root.sketch.primitives && root.sketch.primitives.texts) ? root.sketch.primitives.texts : []
            for (let i = 0; i < afterTexts.length; ++i) {
                const t = afterTexts[i]
                if (t && !beforeIds[t.id]) {
                    const tMap = Object.assign({}, root._tableTextIdByDocId)
                    tMap[docId] = t.id
                    root._tableTextIdByDocId = tMap
                    break
                }
            }
        }
    }

    function exportCsv() {
        root.commitActiveEditor(false)
        root.ensureFreshAnalysis()
        if (!root.win || !root.win.fileDialogsGroup || !root.sketch || !root.analysis.valid || root.calcRows.length === 0) return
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

    Component.onCompleted: root._syncDocState()

    onCurrentDocIdChanged: root._syncDocState()

    onSketchChanged: {
        root._syncDocState()
        root._lastEditRev = -1
        if (root.visible) root.refreshAnalysis()
    }

    onVisibleChanged: {
        if (root.visible) root.refreshAnalysis()
    }

    Connections {
        target: (typeof DocumentManager !== "undefined") ? DocumentManager : null
        function onDocIdsChanged() {
            const ids = DocumentManager.docIds || []
            const keep = {}
            for (let i = 0; i < ids.length; ++i) keep[String(ids[i])] = true
            const cur = root._statesByDocId
            const pruned = {}
            let changed = false
            const keys = Object.keys(cur)
            for (let j = 0; j < keys.length; ++j) {
                const k = keys[j]
                if (keep[k]) pruned[k] = cur[k]
                else changed = true
            }
            if (changed) root._statesByDocId = pruned
            const tCur = root._tableTextIdByDocId
            const tPruned = {}
            let tChanged = false
            const tKeys = Object.keys(tCur)
            for (let j = 0; j < tKeys.length; ++j) {
                const k = tKeys[j]
                if (keep[k]) tPruned[k] = tCur[k]
                else tChanged = true
            }
            if (tChanged) root._tableTextIdByDocId = tPruned
        }
    }

    Connections {
        target: root.sketch
        function onStateUpdated(state, selection, isDirty, canUndo, canRedo, result) {
            if (!root.visible || !root.sketch) return
            if (result === "selectionOnly" || result === "stereoUpdated" || result === "checkUpdated") return
            if (root.sketch.editRevision() !== root._lastEditRev) {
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
                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                    color: Theme.textPrimary
                }

                Rectangle {
                    radius: 4
                    color: !root.analysis.valid ? Theme.surface
                           : (root.analysis.balanced
                              ? (Theme.isDark ? "#1B3B24" : "#E6F4EA")
                              : (Theme.isDark ? "#442226" : "#FCE8E6"))
                    border.color: !root.analysis.valid ? Theme.outline
                                  : (root.analysis.balanced
                                     ? (Theme.isDark ? "#6CCB5F" : "#107C10")
                                     : Theme.error)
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
                               : (root.analysis.balanced
                                  ? (Theme.isDark ? "#6CCB5F" : "#107C10")
                                  : Theme.error)
                    }
                }

                Item { Layout.fillWidth: true }

                Button {
                    text: "Refresh"
                    implicitHeight: 26
                    font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                    onClicked: { root.commitActiveEditor(false); root.refreshAnalysis() }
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
                    leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                    text: Theme.icon(0xE8BB, 0xF0156)
                    font { family: Theme.fontIcons; pixelSize: 10 }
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
                contentWidth: tableColumn.width
                contentHeight: height
                interactive: false
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

                WheelHandler {
                    orientation: Qt.Horizontal
                    enabled: tableHScroll.contentWidth > tableHScroll.width
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: function(event) {
                        const dx = event.pixelDelta.x !== 0 ? event.pixelDelta.x : event.angleDelta.x
                        if (dx !== 0) {
                            tableHScroll.contentX = Math.max(0, Math.min(tableHScroll.contentWidth - tableHScroll.width, tableHScroll.contentX - dx))
                            event.accepted = true
                        }
                    }
                }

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
                            model: rowsModel
                            boundsBehavior: Flickable.StopAtBounds

                            delegate: Rectangle {
                                id: rowRect
                                required property int index
                                required property string key
                                required property string role
                                required property string name
                                required property string formula
                                required property real mw
                                required property bool isLimiting
                                required property real equiv
                                required property real mmol
                                required property real massMg
                                required property string spec
                                required property bool specInvalid
                                required property bool hasVol
                                required property real volMl
                                required property string actualMg
                                required property bool hasYield
                                required property real yieldPct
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
                                            text: rowRect.name
                                            textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption; bold: rowRect.isLimiting }
                                            color: Theme.textPrimary
                                        }
                                        Text {
                                            text: rowRect.formula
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
                                        color: rowRect.role === "Product"
                                               ? (Theme.isDark ? "#1E3A5F" : "#E8F0FE")
                                               : (rowRect.role === "Catalyst"
                                                  ? (Theme.isDark ? "#3F3518" : "#FFF4CE")
                                                  : Theme.background)
                                        border.color: Theme.outline
                                        border.width: 1
                                        Text {
                                            anchors.centerIn: parent
                                            text: rowRect.role
                                            textFormat: Text.PlainText
                                            font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                                            color: rowRect.role === "Product" ? Theme.accent : Theme.textPrimary
                                        }
                                    }

                                    // MW
                                    Text {
                                        Layout.preferredWidth: 68
                                        horizontalAlignment: Text.AlignRight
                                        text: rowRect.mw.toFixed(2)
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        color: Theme.textPrimary
                                    }

                                    // Limiting radio
                                    Item {
                                        Layout.preferredWidth: 38
                                        Layout.fillHeight: true
                                        RadioButton {
                                            id: limRadio
                                            anchors.centerIn: parent
                                            visible: rowRect.role === "Reactant"
                                            autoExclusive: false
                                            padding: 0
                                            Binding on checked {
                                                value: rowRect.isLimiting
                                                restoreMode: Binding.RestoreNone
                                            }
                                            onClicked: {
                                                root.commitActiveEditor(false)
                                                root.applyUserState(Stoichiometry.setLimiting(root.analysis.components, root.userState, rowRect.key))
                                            }
                                            Accessible.name: "Set " + rowRect.name + " as limiting reagent"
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
                                        readOnly: rowRect.isLimiting
                                        selectByMouse: true
                                        property bool _edited: false
                                        onTextEdited: _edited = true
                                        function commit() {
                                            if (readOnly || !_edited) return
                                            _edited = false
                                            const v = Number(text.trim().replace(",", "."))
                                            if (v > 0 && isFinite(v)) {
                                                root.applyUserState(Stoichiometry.setEquiv(root.analysis.components, root.userState, rowRect.key, v))
                                            } else {
                                                text = rowRect.equiv.toFixed(2)
                                            }
                                        }
                                        onActiveFocusChanged: {
                                            if (activeFocus) {
                                                _edited = false
                                                root._activeEditor = equivField
                                            } else if (root._activeEditor === equivField) {
                                                root._activeEditor = null
                                            }
                                        }
                                        Component.onDestruction: if (root._activeEditor === equivField) root._activeEditor = null
                                        Binding on text {
                                            when: !equivField.activeFocus
                                            value: rowRect.equiv.toFixed(2)
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: commit()
                                    }

                                    // mmol
                                    TextField {
                                        id: mmolField
                                        Layout.preferredWidth: 72
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        readOnly: rowRect.role === "Product"
                                        selectByMouse: true
                                        property bool _edited: false
                                        onTextEdited: _edited = true
                                        function commit() {
                                            if (readOnly || !_edited) return
                                            _edited = false
                                            const v = Number(text.trim().replace(",", "."))
                                            if (v > 0 && isFinite(v)) {
                                                root.applyUserState(Stoichiometry.setMmol(root.analysis.components, root.userState, rowRect.key, v))
                                            } else {
                                                text = rowRect.mmol.toFixed(2)
                                            }
                                        }
                                        onActiveFocusChanged: {
                                            if (activeFocus) {
                                                _edited = false
                                                root._activeEditor = mmolField
                                            } else if (root._activeEditor === mmolField) {
                                                root._activeEditor = null
                                            }
                                        }
                                        Component.onDestruction: if (root._activeEditor === mmolField) root._activeEditor = null
                                        Binding on text {
                                            when: !mmolField.activeFocus
                                            value: rowRect.mmol.toFixed(2)
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: commit()
                                    }

                                    // Mass / Theoretical Yield (mg)
                                    TextField {
                                        id: massField
                                        Layout.preferredWidth: 112
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        readOnly: rowRect.role === "Product" || !(rowRect.mw > 0)
                                        selectByMouse: true
                                        property bool _edited: false
                                        onTextEdited: _edited = true
                                        function commit() {
                                            if (readOnly || !_edited) return
                                            _edited = false
                                            const v = Number(text.trim().replace(",", "."))
                                            if (v > 0 && isFinite(v)) {
                                                root.applyUserState(Stoichiometry.setMassMg(root.analysis.components, root.userState, rowRect.key, rowRect.mw, v))
                                            } else {
                                                text = rowRect.massMg.toFixed(1)
                                            }
                                        }
                                        onActiveFocusChanged: {
                                            if (activeFocus) {
                                                _edited = false
                                                root._activeEditor = massField
                                            } else if (root._activeEditor === massField) {
                                                root._activeEditor = null
                                            }
                                        }
                                        Component.onDestruction: if (root._activeEditor === massField) root._activeEditor = null
                                        Binding on text {
                                            when: !massField.activeFocus
                                            value: rowRect.massMg.toFixed(1)
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: commit()
                                    }

                                    // Density / Molarity spec
                                    TextField {
                                        id: specField
                                        Layout.preferredWidth: 96
                                        implicitHeight: 26
                                        padding: 4
                                        horizontalAlignment: Text.AlignRight
                                        placeholderText: "g/mL or M"
                                        enabled: rowRect.role !== "Product"
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        color: rowRect.specInvalid ? Theme.error : Theme.textPrimary
                                        selectByMouse: true
                                        ToolTip.visible: hovered && rowRect.specInvalid
                                        ToolTip.text: "Enter density (e.g. 1.08 g/mL) or molarity (e.g. 2.0 M)"
                                        function commit() {
                                            root.applyUserState(Stoichiometry.setSpec(root.userState, rowRect.key, text))
                                        }
                                        onActiveFocusChanged: {
                                            if (activeFocus) root._activeEditor = specField
                                            else if (root._activeEditor === specField) root._activeEditor = null
                                        }
                                        Component.onDestruction: if (root._activeEditor === specField) root._activeEditor = null
                                        Binding on text {
                                            when: !specField.activeFocus
                                            value: rowRect.spec
                                            restoreMode: Binding.RestoreBinding
                                        }
                                        onEditingFinished: commit()
                                    }

                                    // Computed volume (mL)
                                    Text {
                                        Layout.preferredWidth: 72
                                        horizontalAlignment: Text.AlignRight
                                        text: rowRect.hasVol ? rowRect.volMl.toFixed(2) + " mL" : "\u2014"
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        color: rowRect.hasVol ? Theme.textPrimary : Theme.textSecondary
                                    }

                                    // Actual mass (mg) for products
                                    Item {
                                        Layout.preferredWidth: 84
                                        implicitHeight: 26
                                        TextField {
                                            id: actualField
                                            anchors.fill: parent
                                            visible: rowRect.role === "Product"
                                            padding: 4
                                            horizontalAlignment: Text.AlignRight
                                            placeholderText: "mg"
                                            font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                            selectByMouse: true
                                            function commit() {
                                                const s = text.trim().replace(",", ".")
                                                if (s === "" || (!isNaN(Number(s)) && isFinite(Number(s)) && Number(s) >= 0)) {
                                                    root.applyUserState(Stoichiometry.setActualMg(root.userState, rowRect.key, s))
                                                } else {
                                                    text = rowRect.actualMg
                                                }
                                            }
                                            onActiveFocusChanged: {
                                                if (activeFocus) root._activeEditor = actualField
                                                else if (root._activeEditor === actualField) root._activeEditor = null
                                            }
                                            Component.onDestruction: if (root._activeEditor === actualField) root._activeEditor = null
                                            Binding on text {
                                                when: !actualField.activeFocus
                                                value: rowRect.actualMg
                                                restoreMode: Binding.RestoreBinding
                                            }
                                            onEditingFinished: commit()
                                        }
                                        Text {
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: rowRect.role !== "Product"
                                            text: "\u2014"
                                            color: Theme.textSecondary
                                            font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption }
                                        }
                                    }

                                    // Yield %
                                    Text {
                                        Layout.preferredWidth: 64
                                        horizontalAlignment: Text.AlignRight
                                        text: (rowRect.role === "Product" && rowRect.hasYield)
                                              ? rowRect.yieldPct.toFixed(1) + "%"
                                              : "\u2014"
                                        font { family: Theme.fontMono; pixelSize: Theme.fontSizeCaption; bold: rowRect.hasYield }
                                        color: (rowRect.role === "Product" && rowRect.hasYield)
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
