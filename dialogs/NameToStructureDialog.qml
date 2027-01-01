import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App
import "../components"
import "../js/TextFormatting.js" as TextFormatting

TaskDialog {
    id: root
    title: "Name / Formula \u2192 Structure"
    standardButtons: Dialog.NoButton
    width: candidatesModel.length > 1 ? Theme.dialogWidthLarge : 484

    required property var win

    property var candidatesModel: []
    property int selectedIndex: -1
    property bool searching: false
    property string statusError: ""
    property string statusInfo: ""
    property var _retainedDepictionKeys: []
    property int _reqSeq: 0
    property int _activeReqId: 0

    function isActiveRequest(reqId) {
        return reqId > 0 && reqId === _activeReqId
    }

    function cancelActiveRequest() {
        const prevId = _activeReqId
        _activeReqId = 0
        ++_reqSeq
        const wasSearching = searching
        searching = false
        if (wasSearching && win) {
            if (win.indigoSvc) win.indigoSvc.cancelActiveNameLookups()
            const t = win._asyncTags ? win._asyncTags["load_input"] : null
            if (t && t.ntsReqId === prevId) {
                win._asyncTags["load_input"] = null
                win.isProcessing = false
            }
        }
    }

    function _releaseDepictions() {
        const old = _retainedDepictionKeys
        _retainedDepictionKeys = []
        candidatesModel = []
        selectedIndex = -1
        if (old && old.length > 0) DocumentManager.releaseTransientDepictions(old)
    }

    function _setCandidates(rawList) {
        const oldKeys = _retainedDepictionKeys
        const newKeys = []
        const sk = win ? win.activeSketch : null
        const items = []
        for (let i = 0; i < rawList.length; ++i) {
            const c = rawList[i]
            let imgKey = ""
            if (c.smiles) {
                const key = DocumentManager.retainTransientDepiction(String(c.smiles))
                if (key && key.length > 0) {
                    newKeys.push(key)
                    imgKey = key
                }
            }
            items.push({
                title: String(c.title || ""),
                smiles: String(c.smiles || ""),
                formula: String(c.formula || ""),
                mw: Number(c.mw || 0),
                source: String(c.source || ""),
                imgKey: imgKey
            })
        }
        _retainedDepictionKeys = newKeys
        candidatesModel = items
        selectedIndex = items.length > 0 ? 0 : -1
        if (oldKeys && oldKeys.length > 0) DocumentManager.releaseTransientDepictions(oldKeys)
    }

    function _triggerIdentify() {
        const q = queryInput.text.trim()
        if (q.length === 0 || searching || !win || !win.indigoSvc) return
        if (!win.beginJob()) return
        const reqId = ++_reqSeq
        _activeReqId = reqId
        searching = true
        statusError = ""
        statusInfo = ""
        win._loadInputLabel = "Name / Formula \u2192 Structure"
        win.tagAsync("load_input")
        if (win._asyncTags && win._asyncTags["load_input"]) win._asyncTags["load_input"].ntsReqId = reqId
        win.indigoSvc.identifyNameOrFormula(q, AppPreferencesService.effectiveOnlineLookupAllowed, reqId)
    }

    function _loadSelectedCandidate() {
        if (searching || selectedIndex < 0 || selectedIndex >= candidatesModel.length) return
        if (!win || !win.indigoSvc || !win.beginJob()) return
        const c = candidatesModel[selectedIndex]
        const reqId = ++_reqSeq
        _activeReqId = reqId
        searching = true
        statusError = ""
        win._loadInputLabel = "Name / Formula \u2192 Structure"
        win.tagAsync("load_input")
        if (win._asyncTags && win._asyncTags["load_input"]) win._asyncTags["load_input"].ntsReqId = reqId
        win.indigoSvc.layoutCandidateSmiles(c.smiles, c.title, reqId)
    }

    function handleIdentificationResult(candidates, directMolfile, resolvedTitle, source, error, requestId) {
        if (!isActiveRequest(requestId)) return
        _activeReqId = 0
        searching = false
        if (directMolfile && directMolfile.length > 0) {
            root.close()
            win.isProcessing = false
            win.applyJobResult("load_input", "Name / Formula \u2192 Structure", directMolfile)
            win._asyncTags["load_input"] = null
            if (resolvedTitle && resolvedTitle.length > 0 && typeof win.showNote === "function") {
                win.showNote("Identified", resolvedTitle)
            }
            return
        }
        win.isProcessing = false
        win._asyncTags["load_input"] = null
        if (candidates && candidates.length > 0) {
            _setCandidates(candidates)
            statusError = ""
            statusInfo = candidates.length + " matching compound" + (candidates.length === 1 ? "" : "s") +
                         " identified for " + TextFormatting.toggleFormulaSubscripts(resolvedTitle || queryInput.text.trim()) +
                         ". Select one to place on canvas."
        } else {
            _releaseDepictions()
            statusInfo = ""
            statusError = error || "Could not identify chemical name or formula."
            queryInput.forceActiveFocus()
        }
    }

    function handleDirectFinish(succeeded, error, requestId) {
        if (!isActiveRequest(requestId)) return
        _activeReqId = 0
        searching = false
        if (succeeded) {
            root.close()
        } else if (error && error.length > 0) {
            statusError = error
            queryInput.forceActiveFocus()
        }
    }

    onOpened: {
        cancelActiveRequest()
        _releaseDepictions()
        statusError = ""
        statusInfo = ""
        queryInput.text = ""
        pubchemFallbackCheck.checked = !AppPreferencesService.strictOfflineMode && AppPreferencesService.allowPubChemNameLookup
        queryInput.forceActiveFocus()
    }

    onClosed: {
        cancelActiveRequest()
        _releaseDepictions()
    }

    Component.onDestruction: _releaseDepictions()

    ColumnLayout {
        width: parent.width
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            TextField {
                id: queryInput
                Layout.fillWidth: true
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                placeholderText: "e.g. aspirin, CH3CH2COOH, (CH3)3COH, C9H8O4, C2H6O, CaCO3"
                enabled: !root.searching
                Keys.onReturnPressed: root._triggerIdentify()
                Keys.onEnterPressed: root._triggerIdentify()
                Keys.onDownPressed: (event) => {
                    if (root.candidatesModel.length > 1) {
                        if (root.selectedIndex < 0) root.selectedIndex = 0
                        candList.currentIndex = root.selectedIndex
                        candList.forceActiveFocus()
                        event.accepted = true
                    }
                }
            }

            Button {
                text: root.searching ? "Searching\u2026" : "Identify"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                enabled: !root.searching && queryInput.text.trim().length > 0
                onClicked: root._triggerIdentify()
            }
        }

        // Live input kind detection badge
        Text {
            Layout.fillWidth: true
            readonly property string detectedKind: (win && win.indigoSvc && queryInput.text.trim().length > 0)
                ? win.indigoSvc.classifyNameOrFormulaInput(queryInput.text.trim())
                : ""
            visible: detectedKind.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontSizeCaption
            color: Theme.accent
            text: {
                if (detectedKind === "molecular_formula")
                    return "Detected: Molecular formula \u2014 identifies matching compounds & isomers"
                if (detectedKind === "condensed_formula")
                    return "Detected: Condensed structural formula \u2014 parsed offline to 2D structure"
                return "Detected: Chemical name or abbreviation"
            }
        }

        CheckBox {
            id: pubchemFallbackCheck
            Layout.fillWidth: true
            implicitHeight: 24
            topPadding: 1
            bottomPadding: 1
            text: "Allow online PubChem lookup (names & molecular formula isomers)"
            enabled: !AppPreferencesService.strictOfflineMode && !root.searching
            checked: !AppPreferencesService.strictOfflineMode && AppPreferencesService.allowPubChemNameLookup
            onToggled: {
                AppPreferencesService.allowPubChemNameLookup = checked
                if (win && win.uiSettings) win.uiSettings.allowPubChemNameLookup = checked
            }
        }

        Text {
            Layout.fillWidth: true
            visible: AppPreferencesService.strictOfflineMode
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            text: "Disabled by Strict Offline Mode in Options"
            color: Theme.caution
            font.pixelSize: Theme.fontSizeCaption
        }

        Text {
            Layout.fillWidth: true
            visible: root.statusError.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            text: root.statusError
            color: Theme.error
            font.pixelSize: Theme.fontSizeCaption
        }

        Text {
            Layout.fillWidth: true
            visible: root.statusInfo.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            text: root.statusInfo
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeCaption
        }

        // Multi-isomer candidate picker
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(260, Math.max(120, root.candidatesModel.length * 64 + 8))
            visible: root.candidatesModel.length > 1
            radius: 5
            color: Theme.background
            border.color: candList.activeFocus ? Theme.accent : Theme.outline
            border.width: 1
            clip: true

            ListView {
                id: candList
                anchors.fill: parent
                anchors.margins: 4
                spacing: 4
                model: root.candidatesModel
                clip: true
                focus: true
                activeFocusOnTab: root.candidatesModel.length > 1
                keyNavigationEnabled: true
                currentIndex: root.selectedIndex
                onCurrentIndexChanged: {
                    if (currentIndex !== root.selectedIndex &&
                        currentIndex >= 0 && currentIndex < root.candidatesModel.length) {
                        root.selectedIndex = currentIndex
                    }
                }
                Keys.onReturnPressed: root._loadSelectedCandidate()
                Keys.onEnterPressed: root._loadSelectedCandidate()
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: candList.width - 8
                    height: 58
                    radius: 4
                    color: (index === root.selectedIndex)
                           ? Theme.accentLight
                           : (candMouse.containsMouse ? Theme.hover : Theme.surface)
                    border.color: (index === root.selectedIndex) ? Theme.accent : Theme.outline
                    border.width: (index === root.selectedIndex) ? 2 : 1

                    RowLayout {
                        anchors { fill: parent; margins: 5 }
                        spacing: 10

                        Rectangle {
                            Layout.preferredWidth: 72
                            Layout.preferredHeight: 46
                            radius: 3
                            color: Theme.canvasPaperColor
                            border.color: Theme.outline
                            border.width: 1
                            clip: true

                            Image {
                                anchors.fill: parent
                                anchors.margins: 2
                                source: modelData.imgKey
                                        ? ("image://chem/" + modelData.imgKey + "?dark=" + (Theme.darkCanvasActive ? "1" : "0"))
                                        : ""
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                cache: false
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Text {
                                Layout.fillWidth: true
                                text: modelData.title
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font { family: Theme.fontFamily; pixelSize: Theme.fontSizeBody; weight: Font.DemiBold }
                                color: Theme.textPrimary
                            }

                            Text {
                                Layout.fillWidth: true
                                text: TextFormatting.toggleFormulaSubscripts(modelData.formula) +
                                      (modelData.mw > 0 ? ("  \u00B7  " + modelData.mw.toFixed(2) + " g/mol") : "")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font { family: Theme.fontFamily; pixelSize: Theme.fontSizeCaption }
                                color: Theme.textSecondary
                            }
                        }

                        Rectangle {
                            radius: 3
                            color: Theme.background
                            border.color: Theme.outline
                            implicitWidth: srcLbl.implicitWidth + 10
                            implicitHeight: 20

                            Text {
                                id: srcLbl
                                anchors.centerIn: parent
                                text: modelData.source === "pubchem"
                                      ? "PubChem"
                                      : (modelData.source === "template" ? "Template" : "Offline")
                                textFormat: Text.PlainText
                                font.pixelSize: 10
                                color: Theme.textSecondary
                            }
                        }
                    }

                    MouseArea {
                        id: candMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            root.selectedIndex = index
                            candList.currentIndex = index
                            candList.forceActiveFocus()
                        }
                        onDoubleClicked: {
                            root.selectedIndex = index
                            candList.currentIndex = index
                            root._loadSelectedCandidate()
                        }
                    }
                }
            }
        }

        Text {
            Layout.fillWidth: true
            visible: root.candidatesModel.length <= 1
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            text: "Supports chemical names, condensed formulas (CH3CH2COOH, (CH3)3COH), and molecular formulas (C9H8O4, C2H6O) via offline parser + index, with opt-in PubChem lookup."
            color: Theme.textSecondary
            font.pixelSize: Theme.fontSizeCaption
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }

            Button {
                text: "Load Selected"
                highlighted: true
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                visible: root.candidatesModel.length > 1
                enabled: !root.searching && root.selectedIndex >= 0
                onClicked: root._loadSelectedCandidate()
            }

            Button {
                text: "Cancel"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                onClicked: {
                    root.cancelActiveRequest()
                    root.close()
                }
            }
        }
    }
}
