import glob
import os
import re
import sys
import xml.etree.ElementTree as ET


def require(condition, message=""):
    """Fail the current check. Unlike assert, this still runs under python -O."""
    if not condition:
        raise AssertionError(message)

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RULES = []


def rule(fn):
    RULES.append(fn)
    return fn


def read(relpath):
    path = os.path.join(ROOT, relpath.replace("/", os.sep))
    with open(path, encoding="utf-8") as f:
        return f.read()


def all_qml_files():
    excluded = {"dist", "archive", "indigo", "imago", "zlib", "Testing"}
    out = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [
            d for d in dirnames
            if not d.startswith("build") and not d.startswith(".") and d not in excluded
        ]
        for fn in filenames:
            if fn.endswith(".qml"):
                rel = os.path.relpath(os.path.join(dirpath, fn), ROOT).replace("\\", "/")
                out.append(rel)
    return sorted(out)


@rule
def iconcell_exposes_checked_state():
    src = read("components/IconCell.qml")
    require("Accessible.checkable: true" in src and "Accessible.checked: root.selected" in src)


@rule
def native_text_rendering():
    require("setTextRenderType(QQuickWindow::NativeTextRendering)" in read("src/app/main.cpp"))


@rule
def no_press_scale_or_rest_opacity():
    require("scale:" not in read("components/IconCell.qml"))
    for rel in all_qml_files():
        src = read(rel)
        require("restOpacity" not in src and "hoverOpacity" not in src, f"stale opacity token in {rel}")


@rule
def icon_fills_uniform():
    bad = []
    for p in glob.glob(os.path.join(ROOT, "icons", "*.svg")):
        with open(p, encoding="utf-8") as f:
            if "#605e5c" in f.read().lower():
                bad.append(os.path.basename(p))
    require(not bad, f"light-fill icons remain: {bad}")


@rule
def toolpanel_has_no_text_icons():
    src = read("ToolPanel.qml")
    bad = [m for m in re.findall(r'icon:\s*"([^"]+)"', src) if not m.endswith(".svg")]
    require(not bad, f"text placeholders still used as icons: {bad}")
    require('glyph: "S&S"' not in src)


NEW_ICONS = [
    "select-ring.svg", "select-chain.svg", "text-numbering.svg", "pyridine.svg", "salts-solvents.svg",
    "align.svg", "distribute.svg", "iupac-name.svg", "name-to-structure.svg", "tautomers.svg",
    "invert-stereo.svg", "stereo-group.svg", "stereoisomers.svg", "check-balance.svg", "stoichiometry-table.svg",
]


@rule
def new_icons_follow_spec():
    # Only the icons this plan adds; legacy icons may use other viewBoxes.
    for name in NEW_ICONS:
        text = read("icons/" + name)
        root = ET.fromstring(text)
        require(root.attrib.get("viewBox") == "0 0 48 48", f"{name}: viewBox {root.attrib.get('viewBox')!r}")
        require("#605e5c" not in text.lower(), f"{name}: light fill")
        require("<text" not in text, f"{name}: uses <text>; draw glyphs as paths")


@rule
def reaction_tools_not_in_menu():
    require("RXN_ARROW" not in read("AppMenus.qml"))


@rule
def charge_not_in_status_bar():
    require("CHARGE_PLUS" not in read("MainWindow.qml"))


@rule
def query_menu_gone():
    src = read("AppMenus.qml")
    require('text: "Query"' not in src and 'ATOM_A"' not in src)


@rule
def status_bar_not_monospace():
    src = read("MainWindow.qml")
    require('"Tool: "' not in src and '"Atoms: "' not in src)


@rule
def document_settings_and_iupac_in_ribbon():
    rb = read("RibbonBar.qml")
    pp = read("PropertyPanel.qml")
    for token in ("drawingStyleCombo", "stereoFlagCombo", "pageSizeCombo", '"iupac_name"'):
        require(token in rb, f"missing {token} in RibbonBar.qml")
    for token in ("drawingStyleCombo", "stereoFlagCombo", "pageSizeCombo", "IUPAC Name (beta)"):
        require(token not in pp, f"stale {token} still in PropertyPanel.qml")
    require("pageSizeCombo" not in read("MainWindow.qml"))


@rule
def palette_names_match_menus():
    src = read("CommandPalette.qml")
    require('"Copy:' not in src and '"Tools: Compare Similarity' in src)


@rule
def menubar_popup_closes_on_item_click():
    menu_item = read("components/AppMenuBarItem.qml")
    require("function close() { popup.close() }" in menu_item)
    tool_panel = read("ToolPanel.qml")
    require("function close() { templatesPopup.close() }" in tool_panel)


@rule
def property_panel_body_is_scrollable():
    panel = read("PropertyPanel.qml")
    require("ScrollView {" in panel and "id: propScroll" in panel)


def qml_block(src, start):
    """Text from `start` to the brace that closes its first block."""
    i = src.index(start)
    depth = 0
    for j in range(src.index("{", i), len(src)):
        depth += {"{": 1, "}": -1}.get(src[j], 0)
        if depth == 0:
            return src[i:j + 1]
    raise AssertionError(f"unclosed block: {start}")


@rule
def tab_switch_disarms_paste():
    # A click on the canvas after a tab switch must not paste (KNOWN_ISSUES 2.2 until 12/2026).
    body = qml_block(read("MainWindow.qml"), "onActiveCanvasChanged:")
    require("activeCanvas.clipboardPreview = null" in body)
    require('sendCommand("getClipboardPreview"' not in body)


@rule
def page_size_belongs_to_the_document():
    # Rulers, page and size box read the document's page; a user change is one undo step.
    win = read("MainWindow.qml")
    require(win.count("uiSettings.pageSize") == 2, "only initPageSettings and choosePageSize use the stored default")
    require("setPageSettings(" in qml_block(win, "function commitPageSettings()"))
    require("commitPageSettings()" in qml_block(win, "function choosePageSize(name)"))
    require("syncUiFromDocumentPageSettings" in qml_block(win, "function onStateUpdated("))
    require("uiSettings.pageSize" not in read("PropertyPanel.qml"))
    # A reply that arrives while a margin is dragged leaves the dragged margin alone
    # unless the document's own page settings changed from the pre-drag base.
    require("!window._marginDragActive" in qml_block(win, "function onStateUpdated("))
    require("window.pageSettingsChangedFromDragBase(" in qml_block(win, "function onStateUpdated("))
    require(win.count("window._marginDragActive = true") == 4 and win.count("window.captureMarginDragBase()") == 4
            and win.count("window.endMarginDrag(true)") == 4
            and win.count("window.endMarginDrag(false)") == 4, "all four margin handles mark and snapshot the drag")


@rule
def copy_as_image_uses_the_export_renderer():
    src = read("ChemCanvas.qml")
    require("grabToImage" not in src)
    require("sketch.copyAsImage()" in qml_block(src, "function copyAsImage()"))
    require("RenderScene scene" in read("src/v8_process.cpp").split("bool V8Process::copyAsImage()")[1])


def qml_enclosing_block(src, marker):
    """Text of the QML object block enclosing `marker`."""
    idx = src.index(marker)
    depth = 0
    start = -1
    for j in range(idx - 1, -1, -1):
        c = src[j]
        if c == "}":
            depth += 1
        elif c == "{":
            if depth == 0:
                start = j
                break
            depth -= 1
    require(start >= 0, f"no enclosing block for {marker}")
    depth = 0
    for j in range(start, len(src)):
        depth += {"{": 1, "}": -1}.get(src[j], 0)
        if depth == 0:
            return src[start:j + 1]
    raise AssertionError(f"unclosed enclosing block for {marker}")


@rule
def ribbon_focus_and_popup_accessibility():
    rb = read("RibbonBar.qml")
    popup = qml_enclosing_block(rb, "id: filePopup")
    require("focus: true" in popup, "filePopup must set focus: true so Escape closes it")
    for btn_id in ("id: fileTabBtn", "id: tabBtn", "id: overflowBtn", "id: collapseBtn"):
        block = qml_enclosing_block(rb, btn_id)
        require("FocusRing {" in block, f"{btn_id} missing FocusRing")


@rule
def left_rail_flyouts_not_covered_by_scrollbar():
    win = read("MainWindow.qml")
    rail = qml_enclosing_block(win, "id: leftRailScroll")
    require("leftRailVBar.visible ? leftRailVBar.width : 0" in rail,
            "leftRailScroll must reserve a right gutter for leftRailVBar when visible")
    flyout = read("components/FlyoutToolButton.qml")
    require("id: cornerMouse" in flyout, "FlyoutToolButton.qml must define dedicated cornerMouse hit zone")


@rule
def tool_labels_cover_all_palette_tools():
    labels_js = read("js/ToolLabels.js")
    declared = set(re.findall(r"^\s*([A-Za-z0-9_]+)\s*:", labels_js, flags=re.MULTILINE))
    for qml in ("ToolPanel.qml", "AtomBar.qml"):
        src = read(qml)
        for tool_id in re.findall(r'\{\s*id:\s*"([^"]+)"', src):
            if tool_id.startswith("ATOM_R"):
                continue
            require(tool_id in declared, f"{qml} tool {tool_id!r} missing from js/ToolLabels.js")


@rule
def canvas_text_editing_and_formatting_wired():
    cc = read("ChemCanvas.qml")
    for token in ("InlineTextEditor {", "TextFormatBar {", "selectedTextId", "startInlineTextEdit(", "moveText("):
        require(token in cc, f"missing {token} in ChemCanvas.qml")
    rb = read("RibbonBar.qml")
    for token in ("ribbonFontFamilyCombo", "ribbonFontSizeCombo"):
        require(token in rb, f"missing {token} in RibbonBar.qml")
    mw = read("MainWindow.qml")
    require("isEditingText" in mw and "selectedTextId" in mw, "MainWindow.qml must guard Ctrl+B/Ctrl+I when editing/selecting text")


@rule
def fluent_ribbon_modes_and_split_buttons_wired():
    rb = read("RibbonBar.qml")
    for token in ("property string ribbonMode", '"classic"', '"simplified"', '"minimized"', "isSplit: true", '"A+"', '"\\u03A9"'):
        require(token in rb, f"missing {token} in RibbonBar.qml")
    require("Layout.preferredHeight: implicitHeight" in rb, "RibbonBar root must bind Layout.preferredHeight to implicitHeight")
    tab_block = qml_enclosing_block(rb, "id: tabStrip")
    card_block = qml_enclosing_block(rb, "id: cardWrapper")
    require("anchors {" in tab_block and "anchors {" in card_block, "tabStrip and cardWrapper must use anchored layout (no ColumnLayout height override)")
    for rel in all_qml_files():
        require(not re.search(r"pixelSize\s*:\s*[^;\r\n}]*\b\d+\.\d+\b", read(rel)),
                f"fractional font.pixelSize literal in {rel} (QML requires int)")


@rule
def biopolymer_m4_workspace_and_m6_quarantine():
    seq_view_path = os.path.join(ROOT, "BiopolymerSequenceView.qml")
    require(not os.path.exists(seq_view_path), "BiopolymerSequenceView.qml must be retired")
    mw = read("MainWindow.qml")
    require("BiopolymerSequenceView" not in mw and "biopolymerSeqView" not in mw,
            "MainWindow.qml still references retired BiopolymerSequenceView")
    require(os.path.exists(os.path.join(ROOT, "BiopolymerWorkspacePane.qml")),
            "BiopolymerWorkspacePane.qml missing")
    require(os.path.exists(os.path.join(ROOT, "components", "BiopolymerImportExportDrawer.qml")),
            "components/BiopolymerImportExportDrawer.qml missing")
    require("BiopolymerWorkspacePane {" in mw,
            "BiopolymerWorkspacePane must be instantiated in MainWindow.qml")
    pane = read("BiopolymerWorkspacePane.qml")
    for token in ("FocusRing {", "reuseItems: true", "BiopolymerUi.isSameRowAdjacent"):
        require(token in pane, f"missing {token} in BiopolymerWorkspacePane.qml")
    for label in ("Terminals", "Mods", "S-S"):
        require(re.search(rf'text:\s*"{re.escape(label)}"[^\r\n}}]*enabled:\s*false[ \t]*(?:[;\r\n}}]|$)', pane),
                f"M6 control {label!r} must remain disabled in Release 1")
    drawer = read("components/BiopolymerImportExportDrawer.qml")
    for token in ('"Schematic SVG"', '"Schematic PDF"'):
        require(token in drawer, f"missing {token} in components/BiopolymerImportExportDrawer.qml")
    for token in ("Theme.effectiveDurationFast", "Theme.selectionFeedbackDuration"):
        require(token in pane, f"missing {token} in BiopolymerWorkspacePane.qml")
    mw = read("MainWindow.qml")
    require("flushPendingCanvasEdits(" in mw, "MainWindow.qml missing flushPendingCanvasEdits")
    cp = read("CommandPalette.qml")
    require("window.setRibbonMode(" in cp, "CommandPalette.qml must use window.setRibbonMode")
    cc = read("ChemCanvas.qml")
    require(re.search(r"if\s*\([^)]*movingImage\s*\|\|\s*movingText\s*\)\s*return", cc),
            "ChemCanvas.qml onWheel must block zoom during movingText")
    sp = read("StoichiometryPanel.qml")
    require(sp.count("property bool _edited: false") >= 3,
            "StoichiometryPanel.qml numeric editors must track _edited before committing")
    require('enabled: rowRect.role !== "Product"\n' not in sp.split("// mmol")[0],
            "StoichiometryPanel.qml Product equivField must remain enabled")


@rule
def phase1a_wysiwyg_document_settings_wired():
    require(not os.path.exists(os.path.join(ROOT, "StyleSheets.qml")),
            "StyleSheets.qml must be retired")
    for rel in ("Theme.qml", "ChemCanvas.qml", "MoleculeLayer.qml", "LabelLayer.qml", "RibbonBar.qml"):
        require("StyleSheets" not in read(rel), f"stale StyleSheets reference in {rel}")
    sd = read("dialogs/SettingsDialogs.qml")
    for token in ("cbUnit", "rescaleExisting", "exportStyleToFile", "importStyleFromFile", "PreviewCanvas {"):
        require(token in sd, f"missing {token} in dialogs/SettingsDialogs.qml")
    rb = read("RibbonBar.qml")
    for token in ("SettingsService.presetNames", "matchingPresetName", "applyDrawingStyleWithRescale"):
        require(token in rb, f"missing {token} in RibbonBar.qml")
    mw = read("MainWindow.qml")
    for token in ("canvasMode", "infinite", "toggleDocumentCpkColors"):
        require(token in mw, f"missing {token} in MainWindow.qml")


@rule
def pr32_settings_review_fixes():
    sd = read("dialogs/SettingsDialogs.qml")
    applied = sd.split("onApplied:", 1)[1].split("onRejected:", 1)[0]
    require("doc.applyDocumentSettings(" in applied,
            "Settings Apply must use the single-undo-step applyDocumentSettings")
    require("doc.setPageSettings(" not in applied and "doc.applyDrawingStyleWithRescale(" not in applied,
            "Settings Apply must not issue separate style and page commands")
    require("Q_PROPERTY(double docFontSize " in read("src/v8_process.h"), "docFontSize property must preserve fractional pt")
    require("double V8Process::docFontSize() const" in read("src/v8_process.cpp"), "docFontSize getter must return double")
    require("rescaleExisting: settingsDialog.rescaleExisting" in sd,
            "PreviewCanvas must follow the dialog's rescaleExisting flag")
    require("_unitMax(20.0)" not in sd and "_unitMax(6.0)" in sd,
            "line-width validator must match DrawingStyle's 6 pt clamp")
    require("_unitMax(40.0)" not in sd and "_unitMax(12.0)" in sd,
            "bold-width validator must match DrawingStyle's 12 pt clamp")
    pc = read("components/PreviewCanvas.qml")
    require("const ptPx = ptToModel * basePx" in pc,
            "preview pt sizes must not scale with the bond-length ratio")
    require("(hasReal && !rescaleExisting) ? 1.0" in pc,
            "preview must not rescale real geometry when rescaleExisting is off")
    for rel in ("LabelLayer.qml", "MoleculeLayer.qml"):
        src = read(rel)
        require("atomPt * ptPx" in src, f"{rel} atom font must use ptToCanvasPx (canvas/export parity)")
        require("Theme.clampFontSize(Theme.baseFontSize, root.scale) * (atomPt" not in src,
                f"stale zoom-clamped atom font formula in {rel}")
    cc = read("ChemCanvas.qml")
    require(re.search(r"snapDx \* snapDx \+ snapDy \* snapDy < [^\n]*\n\s*wasClick = true", cc),
            "ChemCanvas bond drag must treat a grid-snapped zero-length drag as a click")


@rule
def phase1b_chemdraw_style_import_wired():
    sd = read("dialogs/SettingsDialogs.qml")
    for token in ("importChemDrawStyleFromFile", "importChemDrawStyleDialog", "*.cdxml *.cds *.cdx"):
        require(token in sd, f"missing {token} in dialogs/SettingsDialogs.qml")


@rule
def phase2_app_options_and_dark_mode_wired():
    require(os.path.exists(os.path.join(ROOT, "dialogs", "AppOptionsDialog.qml")),
            "dialogs/AppOptionsDialog.qml missing")
    opt = read("dialogs/AppOptionsDialog.qml")
    for token in ("AppPreferencesService", "keepCanvasPaperWhiteInDarkMode", "strictOfflineMode",
                  "exportPreferencesToFile", "importPreferencesFromFile", "resetToFactoryDefaults"):
        require(token in opt, f"missing {token} in dialogs/AppOptionsDialog.qml")
    theme = read("Theme.qml")
    for token in ("isDark", "darkCanvasActive", "canvasPaperColor", "canvasStrokeColor",
                  "darkCpkColorMap", "#7EA6FF", "#FF6B6B"):
        require(token in theme, f"missing {token} in Theme.qml")
    ml = read("MoleculeLayer.qml")
    require("Theme.canvasStrokeColor" in ml, "MoleculeLayer.qml must use Theme.canvasStrokeColor")
    ll = read("LabelLayer.qml")
    for token in ("Theme.canvasStrokeColor", "Theme.canvasPaperColor", "Theme.getCanvasElementColor"):
        require(token in ll, f"missing {token} in LabelLayer.qml")
    td = read("dialogs/TaskDialogs.qml") + "\n" + read("dialogs/NameToStructureDialog.qml")
    require("Disabled by Strict Offline Mode in Options" in td,
            "dialogs/TaskDialogs.qml or dialogs/NameToStructureDialog.qml missing Strict Offline helper text")
    mw = read("MainWindow.qml")
    for token in ("AppOptionsDialog {", '"Ctrl+,"', '"Strict Offline"'):
        require(token in mw, f"missing {token} in MainWindow.qml")


@rule
def pr34_review_followups_wired():
    mw = read("MainWindow.qml")
    require("function onLastErrorChanged()" in mw and "_reportPrefsError" in mw,
            "MainWindow.qml must surface AppPreferencesService.lastError from ordinary setters")
    require("suppressPrefsErrorPopup" in read("dialogs/AppOptionsDialog.qml"),
            "AppOptionsDialog export/import must suppress the duplicate global error popup")
    for fn in ("function loadUserTemplates()", "function saveUserTemplates()"):
        body = mw[mw.index(fn):mw.index(fn) + 600]
        require("customTemplatesDir" not in body.split("\n    }\n")[0],
                f"{fn} must keep user_templates.json in AppData, independent of customTemplatesDir")
    tbd = read("dialogs/TemplateBrowserDialog.qml")
    require("onTemplateLibraryReloaded" in tbd and "refreshCatalog()" in tbd,
            "TemplateBrowserDialog.qml must refresh template catalog on templateLibraryReloaded")
    dm = read("src/app/DocumentManager.cpp")
    require("bytes.size() > ProjectFile::MaxProjectFileBytes" in dm,
            "DocumentManager::saveDocumentProject must enforce ProjectFile::MaxProjectFileBytes before writing")
    fd = read("dialogs/FileDialogs.qml")
    require("DocumentManager.saveDocumentProject(" in fd and "activeSketch.saveProject(" not in fd,
            "Save As .qtsketch must use DocumentManager.saveDocumentProject lock")
    require("insertLibraryTemplateFused(currentTool," in read("ChemCanvas.qml"),
            "ChemCanvas must pass full tool id to insertLibraryTemplateFused")


@rule
def phase3_shortcuts_checks_and_clipboard_wired():
    require(os.path.exists(os.path.join(ROOT, "components", "ShortcutOptionsPane.qml")),
            "components/ShortcutOptionsPane.qml missing")
    pane = read("components/ShortcutOptionsPane.qml")
    for token in ("ShortcutRegistry", "exportKeymapToFile", "importKeymapFromFile", "Reassign"):
        require(token in pane, f"missing {token} in components/ShortcutOptionsPane.qml")
    opt = read("dialogs/AppOptionsDialog.qml")
    for token in ("ShortcutOptionsPane {", "undoMaxSteps", "undoMaxMemoryMiB", "wheelMode",
                  "wheelZoomFactor", "atomSnapRadiusPx", "validationMode",
                  "clipboardCopyPng", "clipboardCopySvg", "clipboardCopyMolfile", "clipboardCopySmiles"):
        require(token in opt, f"missing {token} in dialogs/AppOptionsDialog.qml")
    # Undo limits are staged: no live per-step write, and trimming history needs confirmation.
    for live in ("onValueModified: AppPreferencesService.undoMaxSteps",
                 "onValueModified: AppPreferencesService.undoMaxMemoryMiB"):
        require(live not in opt, f"undo limit spinbox applies live in dialogs/AppOptionsDialog.qml: {live}")
    for token in ("function applyUndoLimits(", "DocumentManager.undoEntriesLostWithLimits(",
                  "undoTrimConfirmDialog"):
        require(token in opt, f"missing {token} in dialogs/AppOptionsDialog.qml")
    mw = read("MainWindow.qml")
    for bare in ('Shortcut { sequence: "S"', 'Shortcut { sequence: "E"', 'Shortcut { sequence: "B"', 'Shortcut { sequence: "R"'):
        require(bare not in mw, f"bare-letter tool Shortcut still shadows hover keys in MainWindow.qml: {bare}")
    require('AppPreferencesService.validationMode === "live"' in mw,
            "MainWindow.qml must guard live checkStructure on validationMode === 'live'")
    for stale in ('"Save (Ctrl+S)"', '"Options (Ctrl+,)"', 'shortcutHint: "Ctrl+S"', 'shortcutHint: "Ctrl+,"'):
        require(stale not in mw and stale not in read("RibbonBar.qml"), f"hardcoded shortcut hint {stale}")
    cc = read("ChemCanvas.qml")
    for token in ("ShortcutRegistry.resolveCanvasKey(", 'AppPreferencesService.wheelMode === "pan"',
                  "AppPreferencesService.wheelZoomFactor"):
        require(token in cc, f"missing {token} in ChemCanvas.qml")
    sl = read("SelectionLayer.qml")
    require("AppPreferencesService.atomSnapRadiusPx" in sl,
            "SelectionLayer.qml must use AppPreferencesService.atomSnapRadiusPx")
    ml = read("MoleculeLayer.qml")
    require("AppPreferencesService.checkStereo" in ml and "onCheckStereoChanged" in ml,
            "MoleculeLayer.qml must gate invalidStereo on AppPreferencesService.checkStereo and repaint on change")
    require("checkStereoOn && activeSketch.primitives.bonds[j].invalidStereo" in mw,
            "MainWindow.qml statusIssueBadge must gate invalidStereo on AppPreferencesService.checkStereo")


@rule
def chemical_formula_typing_wired():
    ife = read("components/InlineFormulaEditor.qml")
    for token in ("previewTypedFormula(", "suggestTypedFormulas(", "applyTypedFormula(",
                  'Accessible.name: "Toggle expanded or abbreviated chemical group"'):
        require(token in ife, f"missing {token} in components/InlineFormulaEditor.qml")
    ntsd = read("dialogs/NameToStructureDialog.qml")
    for token in ("identifyNameOrFormula(", "layoutCandidateSmiles(", "classifyNameOrFormulaInput(",
                  "retainTransientDepiction(", "releaseTransientDepictions("):
        require(token in ntsd, f"missing {token} in dialogs/NameToStructureDialog.qml")
    cc = read("ChemCanvas.qml")
    for token in ("isEditingFormula", "startInlineFormulaEdit(", "InlineFormulaEditor {"):
        require(token in cc, f"missing {token} in ChemCanvas.qml")
    mw = read("MainWindow.qml")
    require("function onNameOrFormulaIdentified(" in mw,
            "MainWindow.qml missing onNameOrFormulaIdentified handler")


@rule
def text_format_bar_has_no_binding_loop():
    # N1: TextFormatBar.targetBBox bound to the inline editor's lazily evaluated size
    # bindings and re-entered itself on every keystroke ("Binding loop detected").
    bar = read("components/TextFormatBar.qml")
    bbox = qml_block(bar, "readonly property var targetBBox:")
    for token in ("inlineEditor.width", "inlineEditor.height", "inlineEditor.anchorCanvas"):
        require(token not in bbox, f"TextFormatBar.targetBBox still binds to {token}")
    require("inlineEditor.geometryRect" in bbox, "TextFormatBar.targetBBox must use the editor's geometryRect snapshot")
    ed = read("components/InlineTextEditor.qml")
    require("property rect geometryRect" in ed, "InlineTextEditor must expose geometryRect")
    for handler in ("onXChanged: _syncGeometryRect()", "onYChanged: _syncGeometryRect()",
                    "onWidthChanged: _syncGeometryRect()", "onHeightChanged: _syncGeometryRect()"):
        require(handler in ed, f"InlineTextEditor missing {handler}")
    cc = read("ChemCanvas.qml")
    require("TextMetrics" not in cc, "ChemCanvas must not mutate a QML TextMetrics item inside bindings")
    require("AppController.maxTextLineWidthPx(" in qml_block(cc, "    function textBBoxCanvas("),
            "ChemCanvas.textBBoxCanvas must measure line widths via stateless AppController.maxTextLineWidthPx")


def theme_qml_declared_names():
    src = read("Theme.qml")
    names = set(re.findall(r"^\s*(?:readonly\s+)?property\s+[\w<>.]+\s+(\w+)", src, re.MULTILINE))
    names |= set(re.findall(r"^\s*function\s+(\w+)", src, re.MULTILINE))
    names |= set(re.findall(r"^\s*signal\s+(\w+)", src, re.MULTILINE))
    return names


@rule
def theme_references_exist():
    # N2: Theme.surfaceHover / Theme.canvasPaper did not exist and silently evaluated
    # to undefined. Every Theme.<name> used in QML/JS must be declared in Theme.qml.
    declared = theme_qml_declared_names()
    files = all_qml_files() + [os.path.relpath(p, ROOT).replace("\\", "/")
                               for p in glob.glob(os.path.join(ROOT, "js", "*.js"))]
    bad = []
    for rel in files:
        if rel == "Theme.qml":
            continue
        for i, line in enumerate(read(rel).splitlines(), 1):
            for name in re.findall(r"\bTheme\.(\w+)", line):
                if name not in declared and not name.startswith("on"):
                    bad.append(f"{rel}:{i}: Theme.{name}")
    require(not bad, f"undeclared Theme properties: {bad}")


CANVAS_LAYER_FILES = ["ChemCanvas.qml", "MoleculeLayer.qml", "LabelLayer.qml", "SelectionLayer.qml", "ToolOverlay.qml"]


@rule
def canvas_layers_have_no_deferred_calls_after_teardown():
    # N3: Qt.callLater queued by the last mouse/viewport change ran after a closed tab's
    # canvas context was torn down. Deferred work uses child Timers stopped on destruction.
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
    # N5: Escape closes Document Settings through the same path as Cancel, and the live
    # preview zooms out so a large structure is not clipped.
    sd = read("dialogs/SettingsDialogs.qml")
    dlg = qml_block(sd, "    TaskDialog {")
    require('sequence: "Escape"' in dlg, "Escape Shortcut must live inside modal settingsDialog")
    sc = qml_enclosing_block(dlg, 'sequence: "Escape"')
    require("Qt.ApplicationShortcut" in sc and "settingsDialog.handleEscape()" in sc and "enabled: settingsDialog.opened" in sc,
            "Document Settings needs an ApplicationShortcut Escape handler inside settingsDialog")
    require("reject()" in qml_block(sd, "function handleEscape()"), "handleEscape must reject() like Cancel")
    require("onRejected: SettingsService.cancel()" in sd)
    pc = read("components/PreviewCanvas.qml")
    require("function previewFitScale(" in pc and "const basePx = nominalBasePx * fit" in pc,
            "PreviewCanvas must scale to fit the structure bounding box")


@rule
def inactive_tabs_do_not_keep_canvas_backing_stores():
    # N6: every tab kept full-page Canvas backing stores for every layer while hidden.
    for rel in ["MoleculeLayer.qml", "LabelLayer.qml", "SelectionLayer.qml", "ToolOverlay.qml"]:
        src = read(rel)
        loader = qml_block(src, "    Loader {")
        require("active: root.visible" in loader and "Canvas {" in loader,
                f"{rel}: the layer Canvas must live in a Loader that is active only while visible")
    cc = read("ChemCanvas.qml")
    require("active: root.visible && root.gridVisible" in qml_block(cc, "    Loader {\n        id: gridCanvasLoader"),
            "ChemCanvas grid Canvas must be loaded only while visible and enabled")


@rule
def split_ribbon_button_label_stays_on_one_line():
    # N7c: "Explicit H" wrapped onto two lines and was clipped by the split caret.
    rb = read("components/RibbonButton.qml")
    require("text: root.showSplit\n                    ? root.label" in rb.replace("\r\n", "\n"),
            "large split RibbonButton labels must not be wrapped")


def main():
    failed = 0
    for fn in RULES:
        try:
            fn()
            print(f"PASS {fn.__name__}")
        except (AssertionError, OSError, ValueError, re.error) as e:
            print(f"FAIL {fn.__name__} - {e}")
            failed += 1
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
