import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import QtCore
import "../js/Selection.js" as Selection
import "../components"
import ".."

Item {
    id: root
    // See dialogs/FileDialogs.qml's identical comment -- without this, root
    // stayed at its default 0x0 size at (0,0), pinning every TaskDialog inside
    // to the window's top-left corner instead of its real center.
    anchors.fill: parent
    required property var win

    property alias renameDialog: renameDialog
    property alias textDialog: textDialog
    property alias checkResultDialog: checkResultDialog
    property alias smilesDialog: smilesDialog
    property alias similarityDialog: similarityDialog
    property alias ionizeDialog: ionizeDialog
    property alias inchiLoadDialog: inchiLoadDialog
    property alias nameToStructureDialog: nameToStructureDialog
    property alias shortcutsDialog: shortcutsDialog
    property alias rgroupPerMoleculeResultsDialog: rgroupPerMoleculeResultsDialog

    TaskDialog {
        id: renameDialog
        title: "Rename Tab"
        width: Theme.dialogWidthSmall
        standardButtons: Dialog.Ok | Dialog.Cancel

        property int docId: -1

        TextField {
            id: renameInput
            width: parent.width
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            Keys.onReturnPressed: renameDialog.accept()
        }
        onOpened: {
            renameInput.text = win.titleFor(renameDialog.docId)
            renameInput.selectAll()
            renameInput.forceActiveFocus()
        }
        onAccepted: {
            const name = renameInput.text.trim()
            if (name.length > 0 && docId >= 0) {
                win.docTitles[docId] = name
                win.titleRev++
            }
        }
    }

    TaskDialog {
        id: textDialog
        title: textId >= 0 ? "Edit Text" : "Add Text"
        width: Theme.dialogWidthSmall
        standardButtons: Dialog.Ok | Dialog.Cancel

        property int textId: -1
        property real chemX: 0
        property real chemY: 0
        property string inputText: ""
        property bool isBold: false
        property bool isItalic: false
        property bool isUnderline: false
        property string fontFamily: ""
        property real fontSize: 0
        property string textColor: ""
        property string textAlign: "left"

        ColumnLayout {
            width: parent.width
            spacing: 6

            RowLayout {
                spacing: 6
                Button {
                    text: "B"
                    font.bold: true
                    checkable: true
                    Binding on checked {
                        value: textDialog.isBold
                        restoreMode: Binding.RestoreNone
                    }
                    onToggled: textDialog.isBold = checked
                    implicitWidth: 30
                    implicitHeight: 28
                    topPadding: 2
                    bottomPadding: 2
                }
                Button {
                    text: "I"
                    font.italic: true
                    checkable: true
                    Binding on checked {
                        value: textDialog.isItalic
                        restoreMode: Binding.RestoreNone
                    }
                    onToggled: textDialog.isItalic = checked
                    implicitWidth: 30
                    implicitHeight: 28
                    topPadding: 2
                    bottomPadding: 2
                }
                Button {
                    text: "U"
                    font.underline: true
                    checkable: true
                    Binding on checked {
                        value: textDialog.isUnderline
                        restoreMode: Binding.RestoreNone
                    }
                    onToggled: textDialog.isUnderline = checked
                    implicitWidth: 30
                    implicitHeight: 28
                    topPadding: 2
                    bottomPadding: 2
                }
            }

            TextArea {
                id: textDialogInput
                Layout.fillWidth: true
                Layout.preferredHeight: 76
                wrapMode: TextArea.Wrap
                placeholderText: "Annotation text…"
            }
            Button {
                text: "Delete Text"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                visible: textDialog.textId >= 0
                onClicked: {
                    const sk = (textDialog.targetDocId >= 0 ? DocumentManager.documentFor(textDialog.targetDocId) : null) || win.activeSketch
                    if (sk) sk.deleteText(textDialog.textId)
                    textDialog.close()
                }
            }
        }

        property int targetDocId: -1

        onOpened: {
            targetDocId = DocumentManager.activeDocId
            textDialogInput.text = inputText
            textDialogInput.forceActiveFocus()
        }
        onAccepted: {
            const sk = (targetDocId >= 0 ? DocumentManager.documentFor(targetDocId) : null) || win.activeSketch
            if (!sk) return
            const content = textDialogInput.text.trim()
            const style = {
                bold: isBold,
                italic: isItalic,
                underline: isUnderline,
                color: textColor,
                align: textAlign || "left"
            }
            if (textId >= 0 || fontFamily.length > 0) style.fontFamily = fontFamily
            if (textId >= 0 || fontSize > 0) style.fontSize = fontSize
            if (textId >= 0) {
                if (content.length > 0) sk.updateTextStyled(textId, content, style)
                else sk.deleteText(textId)
            } else if (content.length > 0) {
                sk.addTextStyled(content, chemX, chemY, style)
            }
        }
        onClosed: {
            textId = -1
            chemX = 0
            chemY = 0
            inputText = ""
            isBold = false
            isItalic = false
            isUnderline = false
            fontFamily = ""
            fontSize = 0
            textColor = ""
            textAlign = "left"
        }
    }

    TaskDialog {
        id: checkResultDialog
        title: "Structure Validation"
        standardButtons: Dialog.Ok
        width: Theme.dialogWidthLarge

        property string reportText: ""

        ScrollView {
            width: parent.width
            height: Math.min(300, Math.max(44, checkResultContent.implicitHeight + 16))
            clip: true
            contentWidth: availableWidth

            Text {
                id: checkResultContent
                width: parent.width
                text: {
                    const r = checkResultDialog.reportText
                    if (!r || r === "{}") return "No issues found."
                    try {
                        const obj = JSON.parse(r)
                        const keys = Object.keys(obj)
                        if (keys.length === 0) return "No issues found."
                        return keys.map(function(k) {
                            const v = obj[k]
                            if (Array.isArray(v))
                                return v.map(function(e) { return (e.text || e) }).join("\n")
                            return String(v)
                        }).join("\n\n")
                    } catch (_) {
                        return r
                    }
                }
                color: Theme.textPrimary
                font { pixelSize: Theme.fontSizeBody; family: Theme.fontFamily }
                wrapMode: Text.WordWrap
            }
        }
    }

    TaskDialog {
        id: smilesDialog
        title: "Load from SMILES"
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Theme.dialogWidthSmall

        TextField {
            id: smilesInput
            width: parent.width
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            placeholderText: "e.g. c1ccccc1 or CC(=O)Oc1ccccc1C(=O)O"
            Keys.onReturnPressed: smilesDialog.accept()
        }

        onOpened: { smilesInput.text = ""; smilesInput.forceActiveFocus() }
        onAccepted: {
            const smi = smilesInput.text.trim()
            if (smi && win.beginJob()) {
                const isRxn = smi.startsWith("$RXN") || (smi.split(">").length - 1) === 2
                if (isRxn && win.activeSketch) {
                    const ok = win.activeSketch.replaceWithReaction(smi)
                    win.isProcessing = false
                    if (ok) {
                        if (typeof win.clearDocSaveAssociation === "function")
                            win.clearDocSaveAssociation(DocumentManager.activeDocId)
                        if (win.activeCanvas) win.activeCanvas.fitToMolecule()
                        win.centerViewOnPage()
                    } else {
                        win.messageDialogsGroup.workerErrorDialog.errorText = "Load from SMILES: the text does not describe a valid reaction. The canvas was left unchanged."
                        win.messageDialogsGroup.workerErrorDialog.severe = false
                        win.messageDialogsGroup.workerErrorDialog.open()
                    }
                } else {
                    win._loadInputLabel = "Load from SMILES"
                    win.tagAsync("load_input")
                    win.indigoSvc.layout(smi)
                }
            }
        }
    }

    TaskDialog {
        id: similarityDialog
        title: "Compare Similarity"
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Theme.dialogWidthSmall

        TextField {
            id: similarityRefInput
            width: parent.width
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            placeholderText: "Reference SMILES, e.g. c1ccccc1"
            Keys.onReturnPressed: similarityDialog.accept()
        }

        onOpened: { similarityRefInput.text = ""; similarityRefInput.forceActiveFocus() }
        onAccepted: {
            const ref = similarityRefInput.text.trim()
            if (ref && win.activeSketch) {
                win.pendingSimilarityRef = ref
                win.activeSketch.requestSerialize("similarity")
            }
        }
    }

    TaskDialog {
        id: ionizeDialog
        title: "Ionize at pH" + (Selection.hasChemistry(win.activeSketch) ? " (selection)" : "")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Theme.dialogWidthSmall

        TextField {
            id: ionizePhInput
            width: parent.width
            implicitHeight: 28
            topPadding: 3
            bottomPadding: 3
            placeholderText: "pH, e.g. 7.4"
            validator: DoubleValidator { bottom: 0; top: 14; decimals: 2 }
            Keys.onReturnPressed: ionizeDialog.accept()
        }

        onOpened: { ionizePhInput.text = "7.4"; ionizePhInput.forceActiveFocus() }
        onAccepted: {
            // Accept a comma decimal separator ("7,4").
            const pH = parseFloat(ionizePhInput.text.replace(",", "."))
            if (!isNaN(pH) && win.activeSketch && !win.refuseIfBusy()) {
                win.pendingIonizePh = pH
                win.activeSketch.requestSerialize("ionize")
            }
        }
    }

    TaskDialog {
        id: inchiLoadDialog
        title: "Load from InChI"
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Theme.dialogWidthMedium

        ColumnLayout {
            width: parent.width
            spacing: 4

            TextField {
                Layout.fillWidth: true
                id: inchiLoadInput
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                placeholderText: "InChI=1S/C6H6/c1-2-4-6-5-3-1/h1-6H"
                Keys.onReturnPressed: inchiLoadDialog.accept()
            }

            // InChIKey (the 27-char hash, e.g. UHOVQNZJYSORNB-UHFFFAOYSA-N) is a
            // one-way hash of an InChI -- there is no algorithm that reverses it
            // back into a structure, unlike the full InChI string. This is exactly
            // the mix-up this dialog exists to prevent, so it's flagged live
            // rather than only after a confusing load failure.
            Text {
                visible: /^[A-Z]{14}-[A-Z]{10}-[A-Z]$/.test(inchiLoadInput.text.trim())
                text: "That looks like an InChIKey, not a full InChI — InChIKey is a one-way hash and can't be loaded back into a structure. Paste the full \"InChI=1S/...\" string instead."
                color: Theme.error
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                font.pixelSize: Theme.fontSizeCaption
            }
        }

        onOpened: { inchiLoadInput.text = ""; inchiLoadInput.forceActiveFocus() }
        onAccepted: {
            // Indigo's generic loader auto-detects and parses InChI directly
            // (confirmed: no separate indigo-inchi-plugin call needed for this
            // direction, unlike generating an InChI/InChIKey from a structure,
            // which does need the plugin) -- same layout() call "Load from
            // SMILES" already uses. InChI carries no 2D coordinates, so the
            // layout step here isn't optional the way it might seem.
            const txt = inchiLoadInput.text.trim()
            if (txt && win.beginJob()) {
                win._loadInputLabel = "Load from InChI"
                win.tagAsync("load_input")
                win.indigoSvc.layout(txt)
            }
        }
    }

    NameToStructureDialog {
        id: nameToStructureDialog
        win: root.win
    }

    TaskDialog {
        id: shortcutsDialog
        title: "Keyboard Shortcuts"
        standardButtons: Dialog.Ok
        width: 460
        height: 480

        ColumnLayout {
            anchors.fill: parent
            spacing: 8

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth
                ScrollBar.vertical.policy: ScrollBar.AsNeeded

                Grid {
                    id: shortcutsGrid
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 3

                    Repeater {
                        model: {
                            const rev = ShortcutRegistry.revision
                            const arr = []
                            const appList = ShortcutRegistry.entriesForTable("app", "")
                            for (let i = 0; i < appList.length; i++) {
                                if (!appList[i].sequence) continue
                                arr.push({ isKey: true, val: Theme.formatShortcut(appList[i].sequence) })
                                arr.push({ isKey: false, val: appList[i].label })
                            }
                            const chemList = ShortcutRegistry.entriesForTable("chem", "")
                            for (let j = 0; j < chemList.length; j++) {
                                if (!chemList[j].sequence) continue
                                arr.push({ isKey: true, val: Theme.formatShortcut(chemList[j].sequence) })
                                arr.push({ isKey: false, val: chemList[j].label + " (" + chemList[j].scopeBadge + ")" })
                            }
                            arr.push({ isKey: true, val: "Delete / Backspace" })
                            arr.push({ isKey: false, val: "Delete selection" })
                            arr.push({ isKey: true, val: "Escape" })
                            arr.push({ isKey: false, val: "Select tool / cancel" })
                            arr.push({ isKey: true, val: "Arrows (Shift)" })
                            arr.push({ isKey: false, val: "Nudge selection (1 px)" })
                            void rev
                            return arr
                        }
                        delegate: Text {
                            required property var modelData
                            text: modelData.val
                            textFormat: Text.PlainText
                            color: modelData.isKey ? Theme.textSecondary : Theme.textPrimary
                            font {
                                pixelSize: Theme.fontSizeLabel
                                family: modelData.isKey ? Theme.fontMono : Theme.fontFamily
                            }
                        }
                    }
                }
            }

            Button {
                text: "Customize in Options\u2026"
                implicitHeight: 28
                topPadding: 3
                bottomPadding: 3
                onClicked: {
                    shortcutsDialog.close()
                    win.openAppOptions(4)
                }
            }
        }
    }

    TaskDialog {
        id: rgroupPerMoleculeResultsDialog
        title: "R-Group Results (Per-Molecule)"
        standardButtons: Dialog.Close
        width: Theme.dialogWidthLarge
        height: 380

        // Load a result into the active tab, but only if it is still the tab that ran the job.
        function loadResult(molfile) {
            if (!win.activeCanvas || !molfile) return false
            if (DocumentManager.activeDocId !== win._rgroupResultsDocId) {
                win.messageDialogsGroup.workerErrorDialog.errorText =
                    "Result not loaded: another tab is now active. Switch back to the tab that ran the job."
                win.messageDialogsGroup.workerErrorDialog.severe = false
                win.messageDialogsGroup.workerErrorDialog.open()
                return false
            }
            win.activeCanvas.loadMolfile(molfile)
            win.centerViewOnPage()
            return true
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: DocumentManager.activeDocId !== win._rgroupResultsDocId

                Label {
                    Layout.fillWidth: true
                    text: "Another tab is active. Switch back to load a result."
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                    wrapMode: Text.WordWrap
                }

                Button {
                    text: "Switch to Source Tab"
                    implicitHeight: 28
                    topPadding: 3
                    bottomPadding: 3
                    enabled: !!DocumentManager.documentFor(win._rgroupResultsDocId)
                    onClicked: DocumentManager.activeDocId = win._rgroupResultsDocId
                }
            }

            ListView {
                id: rgroupResultsList
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: win._rgroupPerMoleculeResults || []
                spacing: 3
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 34
                    color: mouseArea.containsMouse ? Theme.hover : Theme.surface
                    border.color: Theme.outline
                    border.width: 1
                    radius: 4

                    MouseArea {
                        id: mouseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            if (rgroupPerMoleculeResultsDialog.loadResult(modelData.molfile))
                                rgroupPerMoleculeResultsDialog.close()
                        }
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 6
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: modelData.label || ("Record " + ((modelData.index !== undefined) ? (modelData.index + 1) : (index + 1)))
                            color: Theme.textPrimary
                            font { pixelSize: Theme.fontSizeBody; family: Theme.fontFamily }
                            elide: Text.ElideRight
                        }

                        Button {
                            text: "Load"
                            implicitHeight: 24
                            topPadding: 2
                            bottomPadding: 2
                            onClicked: {
                                if (rgroupPerMoleculeResultsDialog.loadResult(modelData.molfile))
                                    rgroupPerMoleculeResultsDialog.close()
                            }
                        }
                    }
                }
            }
        }
    }

}
