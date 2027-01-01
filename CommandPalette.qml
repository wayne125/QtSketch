import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "js/Selection.js" as Selection

Popup {
    id: root
    width: 440
    padding: 0
    topPadding: 0
    bottomPadding: 0
    leftPadding: 0
    rightPadding: 0
    height: Math.min(520, 68 + Math.max(1, filteredCommands.length) * 30)
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? Math.max(24, Math.round(parent.height * 0.14)) : 24
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    font.family: Theme.fontFamily
    font.pixelSize: 13

    palette.window: Theme.surface
    palette.windowText: Theme.textPrimary
    palette.base: Theme.surface
    palette.alternateBase: Theme.paneBackground
    palette.text: Theme.textPrimary
    palette.button: Theme.paneBackground
    palette.buttonText: Theme.textPrimary
    palette.brightText: Theme.textPrimary
    palette.placeholderText: Theme.textTertiary
    palette.light: Theme.hover
    palette.mid: Theme.outline
    palette.dark: Theme.outline
    palette.accent: Theme.accent
    palette.highlight: Theme.accent
    palette.highlightedText: Theme.isDark ? "#0F1419" : "#FFFFFF"
    
    required property var window

    property var commandRegistry: [
        { name: "File: New Document", action: function() { window.addDocumentFlushed() } },
        { name: "File: Open…", action: function() { window.openDialog.open() } },
        { name: "File: Save", action: function() { window.saveActive(false) } },
        { name: "File: Save As…", action: function() { window.saveActive(true) } },
        { name: "File: Load from SMILES…", action: function() { window.smilesDialog.open() } },
        { name: "File: Load from InChI…", action: function() { window.inchiLoadDialog.open() } },
        { name: "File: Name / Formula \u2192 Structure\u2026", action: function() { window.openNameToStructure() } },
        { name: "File: Biopolymer Workspace", action: function() { window.openBiopolymerWorkspace("import") } },
        { name: "File: Export as PDF…", action: function() { window.printToPdf() } },
        { name: "File: Export Reaction Scheme (Grid)…", action: function() { window.gridSaveDialog.open() } },
        { name: "File: Options\u2026", action: function() { window.openAppOptions(0) } },
        { name: "File: Clear Canvas", action: function() { if (window.activeCanvas) window.activeCanvas.clearCanvas() } },
        
        { name: "Edit: Undo", action: function() { if (window.activeCanvas && window.activeCanvas.canUndo) window.activeCanvas.undo() } },
        { name: "Edit: Redo", action: function() { if (window.activeCanvas && window.activeCanvas.canRedo) window.activeCanvas.redo() } },
        { name: "Edit: Cut", action: function() { if (window.activeCanvas) window.activeCanvas.cutSelection() } },
        { name: "Edit: Copy", action: function() { if (window.activeCanvas) window.activeCanvas.copySelection() } },
        { name: "Edit: Paste", action: function() { if (window.activeCanvas) window.activeCanvas.pasteSelection() } },
        { name: "Edit: Copy as Image", action: function() { if (window.activeCanvas) window.activeCanvas.copyAsImage() } },
        
        { name: "Structure: Layout", action: function() { window.executeStructureOp("layout") } },
        { name: "Structure: Layout Selected", action: function() { window.executeStructureOp("layoutSelected") } },
        { name: "Structure: Clean 2D", scopeable: true, action: function() { window.executeStructureOp("clean2d") } },
        { name: "Structure: Aromatize", scopeable: true, action: function() { window.executeStructureOp("aromatize") } },
        { name: "Structure: Dearomatize", scopeable: true, action: function() { window.executeStructureOp("dearomatize") } },
        { name: "Structure: Add Explicit H", scopeable: true, action: function() { window.executeStructureOp("unfoldH") } },
        { name: "Structure: Remove Explicit H", scopeable: true, action: function() { window.executeStructureOp("foldH") } },
        { name: "Structure: Normalize", scopeable: true, action: function() { window.executeStructureOp("normalize") } },
        { name: "Structure: Standardize", scopeable: true, action: function() { window.executeStructureOp("standardize") } },
        { name: "Structure: Enumerate Tautomers…", scopeable: true, action: function() { window.executeStructureOp("enumerate_tautomers") } },
        { name: "Structure: Canonical Tautomer", scopeable: true, action: function() { window.executeStructureOp("canonical_tautomer") } },
        { name: "Structure: Invert Stereo", scopeable: true, action: function() { window.executeStructureOp("invert_stereo") } },
        { name: "Structure: Stereo Group — Absolute (ABS)", scopeable: true, action: function() { window.applyStereoGroup("abs", 0) } },
        { name: "Structure: Stereo Group — AND (&1)", scopeable: true, action: function() { window.applyStereoGroup("and", 1) } },
        { name: "Structure: Stereo Group — AND (&2)", scopeable: true, action: function() { window.applyStereoGroup("and", 2) } },
        { name: "Structure: Stereo Group — OR (or1)", scopeable: true, action: function() { window.applyStereoGroup("or", 1) } },
        { name: "Structure: Stereo Group — OR (or2)", scopeable: true, action: function() { window.applyStereoGroup("or", 2) } },
        { name: "Structure: Enumerate Stereoisomers\u2026", scopeable: true, action: function() { window.executeStructureOp("enumerate_stereoisomers") } },
        { name: "Structure: Ionize at pH…", scopeable: true, action: function() { window.ionizeDialog.open() } },
        { name: "Structure: Validate", scopeable: true, action: function() { window.executeStructureOp("check") } },
        { name: "Structure: Generate IUPAC Name", scopeable: true, action: function() { window.executeStructureOp("iupac_name") } },
        { name: "Structure: Name / Formula \u2192 Structure\u2026", action: function() { window.openNameToStructure() } },
        { name: "Structure: Search Substructure (SMARTS)…", action: function() { window.executeStructureOp("smartsSearch") } },
        { name: "Structure: R-Groups…", action: function() { window.executeStructureOp("rgroups") } },
        
        { name: "Reaction: Auto-map Reaction", action: function() { if (window.activeSketch && window.beginJob()) window.activeSketch.requestSerialize("automap") } },
        { name: "Reaction: Clear Mapping", action: function() { if (window.activeSketch && window.beginJob()) window.activeSketch.requestSerialize("clear_mapping") } },
        { name: "Reaction: Correct Reacting Centers", action: function() { if (window.activeSketch && window.beginJob()) window.activeSketch.requestSerialize("correct_reacting_centers") } },
        { name: "Reaction: Check Balance", action: function() { window.checkReactionBalance() } },
        { name: "Reaction: Stoichiometry Table", action: function() { window.stoichiometryPanelVisible = !window.stoichiometryPanelVisible } },
        
        { name: "Edit: Copy SMILES", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("smiles") } },
        { name: "Edit: Copy Canonical SMILES", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("canonical_smiles") } },
        { name: "Edit: Copy InChI", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("inchi") } },
        { name: "Edit: Copy InChIKey", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("inchikey") } },
        { name: "Edit: Copy Hash", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("hash") } },
        { name: "Edit: Copy Mass Composition", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("mass_composition") } },
        { name: "Edit: Copy pKa Values", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("pka_values") } },
        { name: "Edit: Copy as MOL", scopeable: true, action: function() { if (window.activeSketch) window.activeSketch.requestSerialize("copy_mol") } },

        { name: "View: Fit to Screen", action: function() { if (window.activeCanvas) window.activeCanvas.fitToMolecule() } },
        { name: "View: Zoom In", action: function() { window.zoomLevel = Math.min(3.0, window.zoomLevel + 0.1) } },
        { name: "View: Zoom Out", action: function() { window.zoomLevel = Math.max(0.1, window.zoomLevel - 0.1) } },
        { name: "View: Reset (100%)", action: function() { window.zoomLevel = 1.0 } },
        { name: "View: Toggle CPK Atom Colors", action: function() { window.toggleDocumentCpkColors() } },
        { name: "View: Toggle Single-Line Ribbon", action: function() {
            window.setRibbonMode(window.uiSettings.ribbonMode === "simplified" ? "classic" : "simplified")
        } },

        { name: "Tools: Template Window…", action: function() { window.openTemplateBrowser("") } },
        { name: "Tools: Compare Similarity…", action: function() { window.similarityDialog.open() } },
        { name: "Tools: Spectrum Viewer", action: function() { window.msPanelVisible = !window.msPanelVisible } },
        { name: "Tools: Drawing Settings…", action: function() { window.settingsDialogsGroup.settingsDialog.open() } },
        { name: "Help: Keyboard Shortcuts…", action: function() { window.openAppOptions(4) } }
    ]

    property var filteredCommands: commandRegistry

    property bool _hasChemSel: false
    function displayNameFor(cmd) {
        return cmd.name + ((cmd.scopeable && root._hasChemSel) ? " (selection)" : "")
    }

    onOpened: {
        root._hasChemSel = Selection.hasChemistry(window.activeSketch)
        searchInput.text = ""
        searchInput.forceActiveFocus()
        filteredCommands = commandRegistry
        listView.currentIndex = 0
    }

    function executeSelected() {
        if (listView.currentIndex >= 0 && listView.currentIndex < filteredCommands.length) {
            var cmd = filteredCommands[listView.currentIndex]
            root.close()
            cmd.action()
        }
    }

    background: Rectangle {
        color: Theme.surface
        border.color: Theme.outline
        radius: 8
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        TextField {
            id: searchInput
            Layout.fillWidth: true
            implicitHeight: 30
            topPadding: 3
            bottomPadding: 3
            placeholderText: "Search commands..."
            font { pixelSize: Theme.fontSizeBody; family: Theme.fontFamily }
            
            onTextEdited: {
                var query = text.toLowerCase()
                var res = []
                for (var i = 0; i < commandRegistry.length; i++) {
                    if (root.displayNameFor(commandRegistry[i]).toLowerCase().indexOf(query) !== -1) {
                        res.push(commandRegistry[i])
                    }
                }
                filteredCommands = res
                listView.currentIndex = res.length > 0 ? 0 : -1
            }

            Keys.onUpPressed: {
                if (listView.currentIndex > 0) {
                    listView.currentIndex--
                    listView.positionViewAtIndex(listView.currentIndex, ListView.Contain)
                }
            }
            Keys.onDownPressed: {
                if (listView.currentIndex < filteredCommands.length - 1) {
                    listView.currentIndex++
                    listView.positionViewAtIndex(listView.currentIndex, ListView.Contain)
                }
            }
            Keys.onReturnPressed: {
                root.executeSelected()
            }
            Keys.onEnterPressed: {
                root.executeSelected()
            }
        }

        ListView {
            id: listView
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: root.filteredCommands
            
            delegate: Rectangle {
                required property int index
                required property var modelData
                width: listView.width
                height: 30
                color: ListView.isCurrentItem ? Theme.selected : (mouseArea.containsMouse ? Theme.hover : "transparent")
                radius: 4

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    text: root.displayNameFor(modelData)
                    color: (ListView.isCurrentItem || mouseArea.containsMouse) ? Theme.accent : Theme.textPrimary
                    font { pixelSize: Theme.fontSizeBody; family: Theme.fontFamily }
                }

                MouseArea {
                    id: mouseArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        listView.currentIndex = index
                        root.executeSelected()
                    }
                }
            }
        }
    }
}
