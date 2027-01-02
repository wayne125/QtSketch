import glob
import os
import re

from static_checks_common import (
    ROOT,
    RULES,
    all_qml_files,
    qml_block,
    qml_enclosing_block,
    read,
    require,
    rule,
)

CANVAS_LAYER_FILES = (
    "ChemCanvas.qml",
    "MoleculeLayer.qml",
    "LabelLayer.qml",
    "SelectionLayer.qml",
    "ToolOverlay.qml",
)


def _theme_qml_declared_names():
    src = read("Theme.qml")
    names = set(re.findall(r"^\s*(?:readonly\s+)?property\s+[\w<>.]+\s+(\w+)", src, re.MULTILINE))
    names |= set(re.findall(r"^\s*function\s+(\w+)", src, re.MULTILINE))
    names |= set(re.findall(r"^\s*signal\s+(\w+)", src, re.MULTILINE))
    return names


def _collect_bad_theme_refs(rel, declared):
    bad = []
    for i, line in enumerate(read(rel).splitlines(), 1):
        for name in re.findall(r"\bTheme\.(\w+)", line):
            if name not in declared and not name.startswith("on"):
                bad.append(f"{rel}:{i}: Theme.{name}")
    return bad


@rule
def chemical_formula_typing_wired():
    ife = read("components/InlineFormulaEditor.qml")
    for token in ("previewTypedFormula(", "suggestTypedFormulas(", "applyTypedFormula(",
                  "effectivePreviewSummary", "effectivePreviewMw",
                  'Accessible.name: "Toggle expanded or abbreviated chemical group"'):
        require(token in ife, f"missing {token} in components/InlineFormulaEditor.qml")
    require("root._refreshEvaluation()" in qml_block(ife, "        function on_RenderVersionChanged()"),
            "InlineFormulaEditor.on_RenderVersionChanged must refresh evaluation when surviving atom changes")
    ntsd = read("dialogs/NameToStructureDialog.qml")
    for token in ("identifyNameOrFormula(", "layoutCandidateSmiles(", "classifyNameOrFormulaInput(",
                  "retainTransientDepiction(", "releaseTransientDepictions("):
        require(token in ntsd, f"missing {token} in dialogs/NameToStructureDialog.qml")
    cc = read("ChemCanvas.qml")
    for token in ("isEditingFormula", "startInlineFormulaEdit(", "InlineFormulaEditor {",
                  "inlineTextEditor.toggleFormulaFormat()"):
        require(token in cc, f"missing {token} in ChemCanvas.qml")
    require("sketch.selectItem(null, null)" in qml_block(cc, "    function startInlineFormulaAtPoint("),
            "startInlineFormulaAtPoint must clear chemical selection before standalone placement")
    ite = read("components/InlineTextEditor.qml")
    require("autoFormatFormula = false" in qml_block(ite, "    function applySuperscript()"),
            "InlineTextEditor.applySuperscript must disable autoFormatFormula")
    mw = read("MainWindow.qml")
    require("function onNameOrFormulaIdentified(" in mw,
            "MainWindow.qml missing onNameOrFormulaIdentified handler")
    pp = read("PropertyPanel.qml")
    require("hasTickedFormulaProps" in pp and "enabled: root.hasTickedFormulaProps" in pp,
            "PropertyPanel Formula Copy to canvas must gate on hasTickedFormulaProps")


@rule
def text_format_bar_has_no_binding_loop():
    bar = read("components/TextFormatBar.qml")
    bbox = qml_block(bar, "readonly property var targetBBox:")
    for token in ("inlineEditor.width", "inlineEditor.height", "inlineEditor.anchorCanvas"):
        require(token not in bbox, f"TextFormatBar.targetBBox still binds to {token}")
    require("inlineEditor.geometryRect" in bbox,
            "TextFormatBar.targetBBox must use the editor's geometryRect snapshot")
    ed = read("components/InlineTextEditor.qml")
    require("property rect geometryRect" in ed, "InlineTextEditor must expose geometryRect")
    for handler in ("onXChanged: _syncGeometryRect()", "onYChanged: _syncGeometryRect()",
                    "onWidthChanged: _syncGeometryRect()", "onHeightChanged: _syncGeometryRect()"):
        require(handler in ed, f"InlineTextEditor missing {handler}")
    require("_ed: root.geometryRect" in ed and "root.toggleFormulaFormat()" in ed,
            "InlineTextEditor formulaHintPill must use geometryRect and route Ctrl+= to toggleFormulaFormat")
    cc = read("ChemCanvas.qml")
    require("TextMetrics" not in cc, "ChemCanvas must not mutate a QML TextMetrics item inside bindings")
    require("AppController.maxTextLineWidthPx(" in qml_block(cc, "    function textBBoxCanvas("),
            "ChemCanvas.textBBoxCanvas must measure line widths via stateless AppController.maxTextLineWidthPx")


@rule
def theme_references_exist():
    declared = _theme_qml_declared_names()
    files = all_qml_files() + [
        os.path.relpath(p, ROOT).replace("\\", "/")
        for p in glob.glob(os.path.join(ROOT, "js", "*.js"))
    ]
    bad = []
    for rel in files:
        if rel != "Theme.qml":
            bad.extend(_collect_bad_theme_refs(rel, declared))
    require(not bad, f"undeclared Theme properties: {bad}")


@rule
def canvas_layers_have_no_deferred_calls_after_teardown():
    for rel in CANVAS_LAYER_FILES:
        require("Qt.callLater(" not in read(rel), f"{rel} uses Qt.callLater")
    cc = read("ChemCanvas.qml")
    require("cursorRefreshTimer.stop()" in qml_block(cc, "Component.onDestruction:"),
            "ChemCanvas mouse area must stop its cursor-refresh timer on destruction")
    ll = read("LabelLayer.qml")
    require("hoverRecheckTimer.stop()" in qml_block(ll, "Component.onDestruction:"),
            "LabelLayer must stop its hover re-check timer on destruction")


@rule
def document_settings_escape_cancels_and_preview_fits():
    sd = read("dialogs/SettingsDialogs.qml")
    dlg = qml_block(sd, "    TaskDialog {")
    require('sequence: "Escape"' in dlg, "Escape Shortcut must live inside modal settingsDialog")
    sc = qml_enclosing_block(dlg, 'sequence: "Escape"')
    require("Qt.ApplicationShortcut" in sc and "settingsDialog.handleEscape()" in sc and
            "enabled: settingsDialog.opened" in sc,
            "Document Settings needs an ApplicationShortcut Escape handler inside settingsDialog")
    require("reject()" in qml_block(sd, "function handleEscape()"), "handleEscape must reject() like Cancel")
    require("onRejected: SettingsService.cancel()" in sd)
    pc = read("components/PreviewCanvas.qml")
    require("function previewFitScale(" in pc and "const basePx = nominalBasePx * fit" in pc and
            "const nominalPtPx = ptToModel * nominalBasePx" in pc,
            "PreviewCanvas must scale to fit proportionally in nominal space")


@rule
def inactive_tabs_do_not_keep_canvas_backing_stores():
    for rel in ("MoleculeLayer.qml", "LabelLayer.qml", "SelectionLayer.qml", "ToolOverlay.qml"):
        src = read(rel)
        loader = qml_block(src, "    Loader {")
        require("active: root.visible" in loader and "Canvas {" in loader,
                f"{rel}: the layer Canvas must live in a Loader that is active only while visible")
    cc = read("ChemCanvas.qml")
    require("active: root.visible && root.gridVisible" in qml_block(cc, "    Loader {\n        id: gridCanvasLoader"),
            "ChemCanvas grid Canvas must be loaded only while visible and enabled")


@rule
def split_ribbon_button_label_stays_on_one_line():
    rb = read("components/RibbonButton.qml")
    require("text: root.showSplit\n                    ? root.label" in rb.replace("\r\n", "\n"),
            "large split RibbonButton labels must not be wrapped")


@rule
def biopolymer_drawer_grows_for_validation_issues():
    dr = read("components/BiopolymerImportExportDrawer.qml")
    require("implicitHeight: drawerCol.implicitHeight" in dr and
            "id: drawerFlick" in dr and
            "Math.max(drawerFlick.height, drawerCol.implicitHeight)" in dr,
            "BiopolymerImportExportDrawer must expose implicitHeight and scroll drawerCol at small heights")
    pane = read("BiopolymerWorkspacePane.qml")
    require("clip: true" in pane and
            "Layout.preferredHeight: root.drawerOpen ? Math.max(220, ioDrawer.implicitHeight) : 0" in pane and
            "Layout.minimumHeight: root.drawerOpen ? 84 : 0" in pane and
            "Layout.minimumHeight: 36" in pane,
            "BiopolymerWorkspacePane must clip and use compatible small-height minimums for sequence and drawer")
    mw = read("MainWindow.qml")
    require("biopolymerWorkspacePane.implicitHeight" in mw,
            "MainWindow must expand biopolymerWorkspacePane dynamically when drawerOpen")


def register_formula_checks():
    return len(RULES)
