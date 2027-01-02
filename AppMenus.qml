import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import "js/Selection.js" as Selection
import "js/RecentFiles.js" as RecentFiles

// Extracted from MainWindow.qml (was the inline AppMenuBar{...} instance). Takes
// the root ApplicationWindow via `win` (a required property, not an id lookup) —
// every reference to window state/functions/dialogs below is qualified through
// `win.` rather than bare, since bare names declared on `window` are not
// resolvable here across this new file boundary the same way they aren't
// resolvable across the AppMenuBarItem Popup-reparenting boundary that caused
// the earlier executeStructureOp ReferenceError bug (see window.executeStructureOp's
// own comment in MainWindow.qml for the full explanation of why qmlsc AOT needs
// qualified paths here).
AppMenuBar {
    id: root
    required property var win

    function _sc(actionId) {
        return ShortcutRegistry.revision >= 0 ? ShortcutRegistry.sequenceFor(actionId) : ""
    }

    AppMenuBarItem {
        text: "File"
        MenuItemRow { text: "New Document"; shortcutHint: root._sc("app.new_doc"); onTriggered: root.win.addDocumentFlushed() }
        MenuItemRow { text: "Open…"; iconSource: "open.svg"; shortcutHint: root._sc("app.open"); onTriggered: root.win.openDialog.open() }
        MenuItemRow { text: "Save"; iconSource: "save.svg"; shortcutHint: root._sc("app.save"); onTriggered: root.win.saveActive(false) }
        MenuItemRow { text: "Save As…"; iconSource: "save.svg"; shortcutHint: root._sc("app.save_as"); onTriggered: root.win.saveActive(true) }

        // Recent Files
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6; visible: recentFilesRepeater.count > 0 }
        Repeater {
            id: recentFilesRepeater
            model: RecentFiles.parse(root.win.uiSettings.recentFiles)
            MenuItemRow {
                text: RecentFiles.displayName(modelData)
                iconSource: "open.svg"
                onTriggered: root.win.loadFromFile(Qt.url(modelData))
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Load from SMILES…"; iconSource: "smiles_in.svg"; onTriggered: root.win.smilesDialog.open() }
        MenuItemRow { text: "Load from InChI…"; iconSource: "smiles_in.svg"; onTriggered: root.win.inchiLoadDialog.open() }
        MenuItemRow { text: "Name / Formula \u2192 Structure\u2026"; iconSource: "name-to-structure.svg"; onTriggered: root.win.openNameToStructure() }
        MenuItemRow { text: "Biopolymer Workspace"; iconSource: "biopolymer.svg"; onTriggered: root.win.openBiopolymerWorkspace("import") }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Export as PDF…"; iconSource: "file-thumbnail.svg"; onTriggered: root.win.printToPdf() }
        MenuItemRow { text: "Export Reaction Scheme (Grid)…"; iconSource: "file-thumbnail.svg"; onTriggered: root.win.gridSaveDialog.open() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Options\u2026"; shortcutHint: root._sc("app.options"); onTriggered: root.win.openAppOptions(0) }
        MenuItemRow { text: "Clear Canvas"; iconSource: "clear.svg"; enabled: !!root.win.activeCanvas; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.clearCanvas() }
    }
    AppMenuBarItem {
        text: "Edit"
        MenuItemRow { text: "Undo"; iconSource: "undo.svg"; shortcutHint: root._sc("app.undo"); enabled: !!(root.win.activeCanvas && root.win.activeCanvas.canUndo); onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.undo() }
        MenuItemRow { text: "Redo"; iconSource: "redo.svg"; shortcutHint: root._sc("app.redo"); enabled: !!(root.win.activeCanvas && root.win.activeCanvas.canRedo); onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.redo() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Cut"; iconSource: "cut.svg"; shortcutHint: root._sc("app.cut"); enabled: !!root.win.activeCanvas; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.cutSelection() }
        MenuItemRow { text: "Copy"; iconSource: "copy.svg"; shortcutHint: root._sc("app.copy"); enabled: !!root.win.activeCanvas; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.copySelection() }
        MenuItemRow { text: "Paste"; iconSource: "paste.svg"; shortcutHint: root._sc("app.paste"); enabled: !!root.win.activeCanvas; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.pasteSelection() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Copy as Image"; iconSource: "copy_image.svg"; shortcutHint: root._sc("app.copy_image"); enabled: !!root.win.activeCanvas; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.copyAsImage() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        Text {
            textFormat: Text.PlainText
            text: "Copy as"
            color: Theme.textSecondary
            leftPadding: 10
            font { pixelSize: Theme.fontSizeCaption; weight: Font.DemiBold; family: Theme.fontFamily }
        }
        MenuItemRow { text: "Copy SMILES" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("smiles") }
        MenuItemRow { text: "Copy Canonical SMILES" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("canonical_smiles") }
        MenuItemRow { text: "Copy InChI" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("inchi") }
        MenuItemRow { text: "Copy InChIKey" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("inchikey") }
        MenuItemRow { text: "Copy Hash" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("hash") }
        MenuItemRow { text: "Copy Mass Composition" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("mass_composition") }
        MenuItemRow { text: "Copy pKa Values" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("pka_values") }
        MenuItemRow { text: "Copy as MOL" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); onTriggered: if (root.win.activeSketch) root.win.activeSketch.requestSerialize("copy_mol") }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Save Selection as Template…"; iconSource: "copy.svg"; enabled: Selection.hasAtoms(root.win.activeSketch, 1); onTriggered: root.win.saveSelectionAsTemplate() }
    }
    AppMenuBarItem {
        text: "View"
        MenuItemRow { text: "Fit to Screen"; iconSource: "fit.svg"; shortcutHint: root._sc("app.fit_screen"); enabled: !!root.win.activeCanvas; onTriggered: if (root.win.activeCanvas) root.win.activeCanvas.fitToMolecule() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Zoom In"; iconSource: "zoom-in.svg"; onTriggered: root.win.zoomLevel = Math.min(3.0, root.win.zoomLevel + 0.1) }
        MenuItemRow { text: "Zoom Out"; iconSource: "zoom-out.svg"; onTriggered: root.win.zoomLevel = Math.max(0.1, root.win.zoomLevel - 0.1) }
        MenuItemRow { text: "Reset (100%)"; onTriggered: root.win.zoomLevel = 1.0 }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow {
            text: ((root.win.activeSketch ? !root.win.activeSketch.docMonochrome : root.win.uiSettings.cpkColorsEnabled) ? "☑ " : "☐ ") + "CPK Atom Colors"
            onTriggered: root.win.toggleDocumentCpkColors()
        }
        MenuItemRow {
            text: (root.win.rulersVisible ? "☑ " : "☐ ") + "Rulers"
            onTriggered: root.win.rulersVisible = !root.win.rulersVisible
        }
    }
    AppMenuBarItem {
        text: "Structure"
        MenuItemRow { text: "Layout"; iconSource: "layout.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("layout") }
        MenuItemRow { text: "Layout Selected"; iconSource: "layout.svg"; enabled: Selection.hasAtoms(root.win.activeSketch, 1) && !root.win.isProcessing; onTriggered: root.win.executeStructureOp("layoutSelected") }
        MenuItemRow { text: "Clean 2D" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "layout.svg"; shortcutHint: root._sc("app.clean_2d"); enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("clean2d") }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Aromatize" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "arom.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("aromatize") }
        MenuItemRow { text: "Dearomatize" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "dearom.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("dearomatize") }
        MenuItemRow { text: "Add Explicit H" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "explicit-hydrogens.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("unfoldH") }
        MenuItemRow { text: "Remove Explicit H" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "explicit-hydrogens.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("foldH") }
        MenuItemRow { text: "Normalize" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "clean.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("normalize") }
        MenuItemRow { text: "Standardize" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "analyse.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("standardize") }
        MenuItemRow { text: "Ionize at pH…" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "analyse.svg"; enabled: !root.win.isProcessing; onTriggered: root.win.ionizeDialog.open() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Validate" + (Selection.hasChemistry(root.win.activeSketch) ? " (selection)" : ""); iconSource: "check.svg"; shortcutHint: root._sc("app.validate"); enabled: !root.win.isProcessing; onTriggered: root.win.executeStructureOp("check") }
        MenuItemRow { text: "Search Substructure (SMARTS)…"; iconSource: "search.svg"; onTriggered: root.win.executeStructureOp("smartsSearch") }
        MenuItemRow { text: "R-Groups…"; iconSource: "rgroup-label.svg"; shortcutHint: root._sc("app.rgroups"); onTriggered: root.win.executeStructureOp("rgroups") }
    }
    AppMenuBarItem {
        id: reactionsMenuTrigger
        text: "Reaction"
        ColumnLayout {
            width: 210
            spacing: 6

            Text {
                text: "Arrow style"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; weight: Font.DemiBold; family: Theme.fontFamily }
            }
            Repeater {
                model: [
                    { mode: "filled-triangle", label: "Filled Triangle", icon: "reaction-arrow-filled-triangle.svg" },
                    { mode: "open-angle", label: "Open Angle", icon: "reaction-arrow-open-angle.svg" },
                    { mode: "retrosynthetic", label: "Retrosynthetic", icon: "reaction-arrow-retrosynthetic-arrow.svg" },
                    { mode: "equilibrium-FF", label: "Equilibrium (↔)", icon: "reaction-arrow-equilibrium-filled-triangle.svg" },
                    { mode: "equilibrium-FH", label: "Equilibrium (⇌)", icon: "reaction-arrow-equilibrium-filled-half-bow.svg" },
                    { mode: "curved-mechanism", label: "Curved Mechanism", icon: "reaction-arrow-elliptical-arc-arrow-filled-triangle.svg" }
                ]
                delegate: Rectangle {
                    id: amRow
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 24
                    radius: 3
                    color: !!(root.win.activeCanvas && root.win.activeCanvas.currentArrowMode === amRow.modelData.mode) ? Theme.selected : (amRowMouse.containsMouse ? Theme.hover : "transparent")
                    Behavior on color { ColorAnimation { duration: 150 } }
                    Image {
                        id: amRowIcon
                        anchors { left: parent ? parent.left : undefined; leftMargin: 6; verticalCenter: parent ? parent.verticalCenter : undefined }
                        visible: !Theme.isDark
                        source: "icons/" + amRow.modelData.icon
                        width: 18
                        height: 18
                        sourceSize: Qt.size(18, 18)
                        onStatusChanged: {
                            if (status === Image.Error) {
                                console.warn("Failed to load icon:", amRow.modelData.icon)
                            }
                        }
                    }
                    MultiEffect {
                        anchors.fill: amRowIcon
                        visible: Theme.isDark
                        source: amRowIcon
                        brightness: 1.0
                        colorization: 1.0
                        colorizationColor: !!(root.win.activeCanvas && root.win.activeCanvas.currentArrowMode === amRow.modelData.mode) ? Theme.accent : Theme.textPrimary
                    }
                    Text {
                        anchors { left: amRowIcon.right; leftMargin: 6; verticalCenter: parent ? parent.verticalCenter : undefined }
                        text: amRow.modelData.label
                        color: !!(root.win.activeCanvas && root.win.activeCanvas.currentArrowMode === amRow.modelData.mode) ? Theme.accent : Theme.textPrimary
                        font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                    }
                    MouseArea {
                        id: amRowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.win.activeCanvas) root.win.activeCanvas.currentArrowMode = amRow.modelData.mode
                            reactionsMenuTrigger.close()
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline }
            Text {
                text: "Atom mapping"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; weight: Font.DemiBold; family: Theme.fontFamily }
            }
            MenuItemRow {
                Layout.fillWidth: true
                text: "Auto-map Reaction"
                iconSource: "reaction-map.svg"
                enabled: !root.win.isProcessing
                onTriggered: {
                    if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("automap")
                    reactionsMenuTrigger.close()
                }
            }
            MenuItemRow {
                Layout.fillWidth: true
                text: "Clear Mapping"
                iconSource: "reaction-map.svg"
                enabled: !root.win.isProcessing
                onTriggered: {
                    if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("clear_mapping")
                    reactionsMenuTrigger.close()
                }
            }
            MenuItemRow {
                Layout.fillWidth: true
                text: "Correct Reacting Centers"
                iconSource: "reaction-map.svg"
                enabled: !root.win.isProcessing
                onTriggered: {
                    if (root.win.activeSketch && root.win.beginJob()) root.win.activeSketch.requestSerialize("correct_reacting_centers")
                    reactionsMenuTrigger.close()
                }
            }
        }
    }
    AppMenuBarItem {
        text: "Tools"
        MenuItemRow {
            text: (root.win.msPanelVisible ? "☑ " : "☐ ") + "Spectrum Viewer"
            iconSource: "analyse.svg"
            shortcutHint: root._sc("app.spectrum_viewer")
            onTriggered: root.win.msPanelVisible = !root.win.msPanelVisible
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow {
            text: "Import Spectrum (mzML / MGF / DTA / MSP)…"
            iconSource: "open.svg"
            enabled: !(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.busy)
            onTriggered: root.win.fileDialogsGroup.msOpenDialog.open()
        }
        MenuItemRow {
            text: "Export mzML…"
            iconSource: "save.svg"
            enabled: !!(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.hasExperiment && !root.win.activeSketch.ms.busy)
            onTriggered: root.win.fileDialogsGroup.msExportDialog.open()
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow {
            text: "Clear Spectrum Data"
            iconSource: "clear.svg"
            enabled: !!(root.win.activeSketch && root.win.activeSketch.ms && root.win.activeSketch.ms.hasExperiment && !root.win.activeSketch.ms.busy)
            onTriggered: if (root.win.activeSketch && root.win.activeSketch.ms) root.win.activeSketch.ms.clearExperiment()
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Compare Similarity…"; onTriggered: root.win.similarityDialog.open() }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.6 }
        MenuItemRow { text: "Drawing Settings…"; onTriggered: root.win.settingsDialogsGroup.settingsDialog.open() }
    }
    AppMenuBarItem {
        text: "Help"
        MenuItemRow { text: "Keyboard Shortcuts"; onTriggered: root.win.taskDialogsGroup.shortcutsDialog.open() }
    }
}
