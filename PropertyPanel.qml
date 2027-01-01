import QtQuick
import QtQuick.Controls
import QtQuick.Templates as T
import QtQuick.Layouts
import "js/PageSizes.js" as PageSizes

Rectangle {
    id: root

    component PropCheck: T.CheckBox {
        id: cb
        implicitWidth: 16
        implicitHeight: 16
        padding: 0
        hoverEnabled: true
        focusPolicy: Qt.TabFocus
        Layout.alignment: Qt.AlignVCenter

        indicator: Rectangle {
            width: 14
            height: 14
            anchors.centerIn: parent
            radius: 3
            color: cb.checked
                   ? (cb.down ? Qt.darker(Theme.accent, 1.15) : (cb.hovered ? Qt.lighter(Theme.accent, 1.1) : Theme.accent))
                   : (cb.hovered ? Theme.hover : "transparent")
            border.color: cb.checked ? Theme.accent : (cb.hovered ? Theme.textSecondary : Theme.outline)
            border.width: 1

            Text {
                visible: cb.checked
                anchors.centerIn: parent
                text: "\u2713"
                textFormat: Text.PlainText
                color: "#FFFFFF"
                font { family: Theme.fontFamily; pixelSize: 10; bold: true }
            }
        }

        FocusRing {
            anchors.fill: parent
            visible: cb.activeFocus
            radius: 3
        }

        ToolTip.visible: cb.hovered && ToolTip.text.length > 0
        ToolTip.delay: 500
    }
    property Item canvas
    property var win: null
    // Set true only on the instance living inside floatingPropertyWindow
    // (MainWindow.qml). Purely cosmetic -- swaps which icon/tooltip/target-
    // state this panel's float/dock button shows; both instances otherwise
    // behave identically.
    property bool isFloating: false
    // Null-safe accessors: `canvas` is bound to activeCanvas, which is null for a
    // moment at startup before the per-document Repeater instantiates. Every binding
    // below reads these instead of dereferencing canvas directly.
    readonly property var selAtom: canvas ? canvas.selectedAtom : null
    readonly property var selBond: canvas ? canvas.selectedBond : null
    readonly property var selArrow: canvas ? canvas.selectedRxnArrow : null

    readonly property bool hasMultiSelection: {
        if (!canvas || !canvas.sketch) return false
        let atomCount = canvas.sketch.selection.atom_ids ? canvas.sketch.selection.atom_ids.length : 0
        let bondCount = canvas.sketch.selection.bond_ids ? canvas.sketch.selection.bond_ids.length : 0
        return (atomCount + bondCount) > 1
    }
    readonly property bool hasContextSelection: selAtom !== null || selBond !== null || selArrow !== null || hasMultiSelection
    readonly property var activeFormulaText: {
        if (!canvas || !canvas.sketch) return null
        const _rv = canvas._renderVersion
        if (canvas.isEditingText) {
            const txt = String(canvas.inlineEditorText || "").trim()
            if (txt.length === 0) return null
            const info = canvas.sketch.identifyFormulaText(txt, true)
            return (info && info.valid) ? { info: info, textId: canvas.editingTextId, count: 1, explicit: true } : null
        }
        if (canvas.selectedTextId >= 0) {
            const t = canvas.findTextPrim(canvas.selectedTextId)
            if (!t) return null
            const info = canvas.sketch.identifyFormulaText(String(t.content || ""), true)
            return (info && info.valid) ? { info: info, textId: t.id, count: 1, explicit: true } : null
        }
        if (root.molAtoms === 0 && !root.hasContextSelection && canvas.sketch.primitives && canvas.sketch.primitives.texts) {
            const texts = canvas.sketch.primitives.texts
            const found = []
            for (let i = 0; i < texts.length; ++i) {
                const ti = texts[i]
                if (!ti || !ti.content) continue
                const info = canvas.sketch.identifyFormulaText(String(ti.content), true)
                if (info && info.valid) found.push({ info: info, textId: ti.id })
            }
            if (found.length === 1) {
                return { info: found[0].info, textId: found[0].textId, count: 1, explicit: false }
            }
            if (found.length > 1) {
                let mwSum = 0, exactSum = 0, atomsSum = 0, heavySum = 0, chgSum = 0
                for (let k = 0; k < found.length; ++k) {
                    mwSum += Number(found[k].info.mw || 0)
                    exactSum += Number(found[k].info.exactMass || 0)
                    atomsSum += Number(found[k].info.totalAtoms || 0)
                    heavySum += Number(found[k].info.heavyAtoms || 0)
                    chgSum += Number(found[k].info.netCharge || 0)
                }
                return {
                    info: {
                        valid: true,
                        rawNormalized: "",
                        formattedDisplay: found.length + " formula labels",
                        hillFormula: "",
                        title: found.length + " identified formula labels",
                        netCharge: chgSum,
                        totalAtoms: atomsSum,
                        heavyAtoms: heavySum,
                        mw: mwSum,
                        exactMass: exactSum,
                        canExpand2D: false
                    },
                    textId: -1,
                    count: found.length,
                    explicit: false
                }
            }
        }
        return null
    }
    readonly property bool showingExplicitFormulaText: !!(root.activeFormulaText && root.activeFormulaText.explicit)
    readonly property var matchedRing: {
        if (!canvas || !canvas.sketch || !canvas.sketch.primitives || !canvas.sketch.primitives.rings) return null
        if (!canvas.sketch.selection || !canvas.sketch.selection.atom_ids) return null
        let selAtoms = canvas.sketch.selection.atom_ids
        let selBonds = canvas.sketch.selection.bond_ids || []
        if (selAtoms.length < 3) return null
        let selSet = {}
        for (let i = 0; i < selAtoms.length; i++) selSet[selAtoms[i]] = true
        let rings = canvas.sketch.primitives.rings
        for (let r = 0; r < rings.length; r++) {
            let ring = rings[r]
            if (!ring.atoms || ring.atoms.length !== selAtoms.length) continue
            if (selBonds.length !== ring.atoms.length) continue
            let match = true
            for (let j = 0; j < ring.atoms.length; j++) {
                if (!selSet[ring.atoms[j]]) { match = false; break }
            }
            if (match) return ring
        }
        return null
    }
    property bool calculatedPropertiesExpanded: true
    property alias drugPropertiesExpanded: root.calculatedPropertiesExpanded
    property bool propertiesExpanded: true
    property int  selectedStructureCount: 0

    property string molName: ""
    property var sdfProps: ({})
    property double molMW:       0
    property double molMono:     0
    property string molFormula:  ""
    property int    molAtoms:    0
    property int    molBonds:    0
    property double molTPSA:     0
    property double molLogP:     0
    property double molMolarRefractivity: 0
    property double molPka: 0
    property int    molHeavyAtoms: 0
    property bool   molIsChiral: false
    property double molMostAbundantMass: 0
    property int    molFragmentCount: 0
    property int    molRingCount: 0
    property int    molHBA:      0
    property int    molHBD:      0
    property int    molRotBonds: 0

    property string iupacError:   ""
    property bool   iupacLoading: false
    property bool   copyBusy:     false

    readonly property var tickedPropKeys: {
        const raw = (root.win && root.win.uiSettings && root.win.uiSettings.copyToCanvasProps)
            ? root.win.uiSettings.copyToCanvasProps : "[\"formula\",\"mw\"]"
        try {
            const parsed = JSON.parse(raw)
            return Array.isArray(parsed) ? parsed : ["formula", "mw"]
        } catch (e) {
            return ["formula", "mw"]
        }
    }
    readonly property bool hasTickedFormulaProps: {
        const supported = ["formula", "mw", "exact", "atoms", "heavyAtoms"]
        for (let i = 0; i < supported.length; ++i) {
            if (root.tickedPropKeys.indexOf(supported[i]) !== -1) return true
        }
        return false
    }
    function isPropTicked(key) { return root.tickedPropKeys.indexOf(key) !== -1 }
    function setPropTicked(key, checked) {
        if (!root.win || !root.win.uiSettings) return
        const next = root.tickedPropKeys.filter((k) => k !== key)
        if (checked) next.push(key)
        root.win.uiSettings.copyToCanvasProps = JSON.stringify(next)
    }
    function hasChemSelection() {
        if (!root.canvas || !root.canvas.sketch || !root.canvas.sketch.selection) return false
        const sel = root.canvas.sketch.selection
        return (sel.atom_ids && sel.atom_ids.length > 0) || (sel.bond_ids && sel.bond_ids.length > 0)
    }

    // This panel is a single window-global instance shared across every open
    // document -- without this, switching tabs left the previous document's
    // generated error/state showing under the newly-active (different) molecule.
    onCanvasChanged: {
        iupacError = ""
        const activeBatch = (root.win && root.win._annotationBatch) ? root.win._annotationBatch : null
        iupacLoading = !!(activeBatch && activeBatch.kind === "name")
        copyBusy = !!(activeBatch && activeBatch.kind === "properties")
        selectedStructureCount = 0
        const atomList = (canvas && canvas.sketch && canvas.sketch.primitives && canvas.sketch.primitives.atoms) ? canvas.sketch.primitives.atoms : []
        const bondList = (canvas && canvas.sketch && canvas.sketch.primitives && canvas.sketch.primitives.bonds) ? canvas.sketch.primitives.bonds : []
        molName = ""
        sdfProps = ({})
        molMW = 0
        molMono = 0
        molFormula = ""
        molAtoms = atomList.length
        molBonds = bondList.length
        molTPSA = 0
        molLogP = 0
        molMolarRefractivity = 0
        molPka = 0
        molHeavyAtoms = 0
        molIsChiral = false
        molMostAbundantMass = 0
        molFragmentCount = 0
        molRingCount = 0
        molHBA = 0
        molHBD = 0
        molRotBonds = 0
    }

    // Indigo's C API returns exactly -1 as a sentinel when a scalar property
    // calculation fails internally. Failures can be PARTIAL within one
    // calcProperties batch -- observed live with an invalid-valence structure:
    // MW came back 196.21 (computed from the formula) while Exact mass, TPSA,
    // MolRef, pKa and HBD all returned -1 simultaneously. So a whole-batch
    // check on MW alone misses real failures. Exact (monoisotopic) mass can
    // never legitimately be negative, so molMW/molMono double as the batch
    // signal; every field that cannot be negative is additionally guarded
    // per-value. LogP and pKa CAN be legitimately negative (caffeine LogP is
    // -1.03), so they rely on the batch signal only.
    readonly property bool calcFailed: root.molMW < 0 || root.molMono < 0

    function fmtNumFor(failed, v, decimals, suffix, canBeNegative) {
        if (failed || isNaN(v) || (!canBeNegative && v < 0)) return "—"
        return v.toFixed(decimals) + (suffix || "")
    }
    function fmtIntFor(failed, v) { return (failed || v < 0) ? "—" : v.toString() }
    function _fmtNum(v, decimals, suffix, canBeNegative) {
        return fmtNumFor(root.calcFailed, v, decimals, suffix, canBeNegative)
    }
    function _fmtInt(v) { return fmtIntFor(root.calcFailed, v) }
    function formatTickedProperties(keys, vals) {
        if (!vals || vals.mw < 0 || vals.mono < 0) {
            return { ok: false, text: "" }
        }
        const rows = [
            { key: "formula",      label: "Formula",       val: vals.mf || "—" },
            { key: "mw",           label: "MW",            val: fmtNumFor(false, vals.mw, 3, " g/mol") },
            { key: "exact",        label: "Exact",         val: fmtNumFor(false, vals.mono, 4, " Da") },
            { key: "atoms",        label: "Atoms",         val: fmtIntFor(false, vals.atoms) },
            { key: "bonds",        label: "Bonds",         val: fmtIntFor(false, vals.bonds) },
            { key: "tpsa",         label: "TPSA",          val: fmtNumFor(false, vals.tpsa, 2, " Å²") },
            { key: "logp",         label: "LogP",          val: fmtNumFor(false, vals.logp, 2, "", true) },
            { key: "hba",          label: "HBA",           val: fmtIntFor(false, vals.hba) },
            { key: "hbd",          label: "HBD",           val: fmtIntFor(false, vals.hbd) },
            { key: "rotb",         label: "RotB",          val: fmtIntFor(false, vals.rotBonds) },
            { key: "molref",       label: "MolRef",        val: fmtNumFor(false, vals.molarRefractivity, 2) },
            { key: "pka",          label: "pKa",           val: fmtNumFor(false, vals.pka, 2, "", true) },
            { key: "heavyAtoms",   label: "Heavy Atoms",   val: fmtIntFor(false, vals.heavyAtoms) },
            { key: "chiral",       label: "Chiral",        val: vals.isChiral ? "Yes" : "No" },
            { key: "abundantMass", label: "Abundant Mass", val: fmtNumFor(false, vals.mostAbundantMass, 3, " g/mol") },
            { key: "fragments",    label: "Fragments",     val: fmtIntFor(false, vals.fragmentCount) },
            { key: "rings",        label: "Rings (SSSR)",  val: fmtIntFor(false, vals.ringCount) }
        ]
        const lines = []
        for (let i = 0; i < rows.length; i++) {
            if (keys.indexOf(rows[i].key) !== -1) lines.push(rows[i].label + ": " + rows[i].val)
        }
        return { ok: true, text: lines.join("\n") }
    }
    function _formulaHtml(f) { return f.replace(/([0-9]+)/g, "<sub>$1</sub>") }
    function _signedChargeText(q) {
        if (!q) return "0"
        return q > 0 ? ("+" + q) : String(q)
    }
    function copyFormulaTextPropsToCanvas(textId, info) {
        if (!root.canvas || !root.canvas.sketch || !info || !info.valid) return
        const t = (textId >= 0) ? root.canvas.findTextPrim(textId) : null
        const keys = root.tickedPropKeys
        const rows = [
            { key: "formula",    label: "Formula",     val: String(info.hillFormula || "—") },
            { key: "mw",         label: "MW",          val: Number(info.mw || 0).toFixed(3) + " g/mol" },
            { key: "exact",      label: "Exact",       val: Number(info.exactMass || 0).toFixed(4) + " Da" },
            { key: "atoms",      label: "Atoms",       val: String(info.totalAtoms || 0) },
            { key: "heavyAtoms", label: "Heavy Atoms", val: String(info.heavyAtoms || 0) }
        ]
        const lines = []
        for (let i = 0; i < rows.length; ++i) {
            if (keys.indexOf(rows[i].key) !== -1) lines.push(rows[i].label + ": " + rows[i].val)
        }
        if (lines.length === 0) return
        const bl = (root.canvas.docBondLength > 0) ? root.canvas.docBondLength : 1.5
        const px = t ? t.x : 0
        const py = t ? (t.y + bl * 0.9) : 0
        root.canvas.sketch.addTextStyled(lines.join("\n"), px, py, {})
        root.canvas.refresh()
    }
    function _panelTitle() {
        if (root.showingExplicitFormulaText) return "Formula \u00b7 " + String(root.activeFormulaText.info.formattedDisplay || root.activeFormulaText.info.rawNormalized || "")
        if (root.selAtom !== null) return "Atom \u00b7 " + (root.selAtom.label || "?") + root.selAtom.id
        if (root.selBond !== null) return "Bond \u00b7 #" + root.selBond.id
        if (root.selArrow !== null) return "Reaction"
        if (root.matchedRing !== null) return "Ring \u00b7 " + root.matchedRing.atoms.length + "-membered"
        if (root.hasMultiSelection) {
            let atomCount = (root.canvas && root.canvas.sketch && root.canvas.sketch.selection.atom_ids) ? root.canvas.sketch.selection.atom_ids.length : 0
            let bondCount = (root.canvas && root.canvas.sketch && root.canvas.sketch.selection.bond_ids) ? root.canvas.sketch.selection.bond_ids.length : 0
            return "Selection \u00b7 " + (atomCount + bondCount) + " objects"
        }
        if (root.molAtoms > 0) return "Properties"
        return "Properties"
    }

    // Indigo reports check types as raw keys ("ambiguous_h", "overlap_atom").
    // Shown verbatim they read as defects in the drawing rather than what they
    // are, which cost the whole checker credibility -- "ambiguous h" on a
    // correctly drawn caffeine is Indigo saying the aromatic ring form leaves
    // the implicit-H count undetermined, not that the structure is wrong.
    readonly property var _issueLabels: ({
        "ambiguous_h":  "implicit H count undetermined (aromatic form)",
        "valence":      "unusual valence",
        "radical":      "radical centre",
        "pseudoatom":   "pseudoatom",
        "stereo":       "stereo descriptor problem",
        "3d_coord":     "has 3D coordinates",
        "overlap_atom": "overlapping atoms",
        "overlap_bond": "overlapping bonds",
        "query":        "query feature",
        "chirality":    "chiral flag inconsistent",
        "chiral_flag":  "chiral flag inconsistent"
    })
    function _issueText(w) { return root._issueLabels[w] || w.replace(/_/g, " ") }

    color: Theme.paneBackground
    clip: true

    ColumnLayout {
        anchors {
            fill: parent
            margins: Theme.marginMedium
        }
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSmall

            Text {
                textFormat: Text.PlainText
                text: root._panelTitle()
                color: Theme.textPrimary
                font {
                    pixelSize: 15
                    weight: Font.DemiBold
                    family: Theme.fontFamily
                }
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
            }

            // Collapse: reclaims this panel's full width back to the canvas.
            // Re-expand happens via the slim tab MainWindow shows in its place
            // (Step 3) or the bottom bar's issue badge (Task 2).
            ToolButton {
                // FluentWinUI3 ToolButton sets explicit 11px/8px side paddings,
                // which override padding: 0 and shrink a 28-32px square button's
                // IconLabel below the glyph advance width so Text.ElideRight blanks it.
                // Zeroing all four side paddings restores crisp Theme.fontIcons glyphs.
                leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                text: Theme.icon(0xE76C, 0xF0142)
                font { family: Theme.fontIcons; pixelSize: 12 }
                implicitWidth: Theme.controlHeight
                implicitHeight: Theme.controlHeight
                Accessible.name: "Collapse properties panel"
                ToolTip.text: "Collapse"
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: if (root.win && root.win.uiSettings) root.win.uiSettings.panelState = "collapsed"
                visible: !root.isFloating
            }
            // Float: detaches this panel's content into its own draggable
            // window (floatingPropertyWindow in MainWindow.qml). The SAME
            // button, shown in BOTH the docked and floating instances, docks
            // back when clicked while already floating -- root.isFloating
            // (set by MainWindow when instantiating the floating instance)
            // tells each instance which state to toggle TO on click.
            ToolButton {
                leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                text: root.isFloating ? Theme.icon(0xE744, 0xF006D) : Theme.icon(0xE8A7, 0xF03CC)
                font { family: Theme.fontIcons; pixelSize: 13 }
                implicitWidth: Theme.controlHeight
                implicitHeight: Theme.controlHeight
                Accessible.name: root.isFloating ? "Dock properties panel" : "Float properties panel"
                ToolTip.text: root.isFloating ? "Dock" : "Float"
                ToolTip.visible: hovered
                ToolTip.delay: 500
                onClicked: if (root.win && root.win.uiSettings) root.win.uiSettings.panelState = root.isFloating ? "docked" : "floating"
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.outline
        }

        ScrollView {
            id: propScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                width: propScroll.availableWidth
                spacing: 8

        // Identified Chemical Formula Text Annotation Properties
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.activeFormulaText !== null
            spacing: 4

            Text {
                textFormat: Text.PlainText
                visible: !!(root.activeFormulaText && root.activeFormulaText.info.title && root.activeFormulaText.info.title.length > 0)
                text: root.activeFormulaText ? String(root.activeFormulaText.info.title || "") : ""
                color: Theme.textPrimary
                wrapMode: Text.WordWrap
                font { pixelSize: Theme.fontSizeLabel; weight: Font.DemiBold; family: Theme.fontFamily }
                Layout.fillWidth: true
            }

            Text {
                textFormat: Text.PlainText
                text: "Formula Identification"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; weight: Font.DemiBold; family: Theme.fontFamily }
                Layout.fillWidth: true
            }

            GridLayout {
                columns: 3
                columnSpacing: 6
                rowSpacing: 1
                Layout.fillWidth: true

                PropCheck { checked: root.isPropTicked("formula"); onToggled: root.setPropTicked("formula", checked); Accessible.name: "Include formula when copying to canvas" }
                Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Formula"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text {
                    textFormat: Text.StyledText
                    lineHeight: 1.0
                    text: root.activeFormulaText && root.activeFormulaText.info.hillFormula
                        ? root._formulaHtml(String(root.activeFormulaText.info.hillFormula))
                        : "—"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                PropCheck { checked: root.isPropTicked("mw"); onToggled: root.setPropTicked("mw", checked); Accessible.name: "Include molecular weight when copying to canvas" }
                Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "MW"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text {
                    textFormat: Text.PlainText
                    lineHeight: 1.0
                    text: root.activeFormulaText ? (Number(root.activeFormulaText.info.mw || 0).toFixed(3) + " g/mol") : "—"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                PropCheck { checked: root.isPropTicked("exact"); onToggled: root.setPropTicked("exact", checked); Accessible.name: "Include exact mass when copying to canvas" }
                Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Exact"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text {
                    textFormat: Text.PlainText
                    lineHeight: 1.0
                    text: root.activeFormulaText ? (Number(root.activeFormulaText.info.exactMass || 0).toFixed(4) + " Da") : "—"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                PropCheck { checked: root.isPropTicked("atoms"); onToggled: root.setPropTicked("atoms", checked); Accessible.name: "Include atom count when copying to canvas" }
                Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Atoms"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text {
                    textFormat: Text.PlainText
                    lineHeight: 1.0
                    text: root.activeFormulaText ? String(root.activeFormulaText.info.totalAtoms || 0) : "—"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                PropCheck { checked: root.isPropTicked("heavyAtoms"); onToggled: root.setPropTicked("heavyAtoms", checked); Accessible.name: "Include heavy atom count when copying to canvas" }
                Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Heavy Atoms"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text {
                    textFormat: Text.PlainText
                    lineHeight: 1.0
                    text: root.activeFormulaText ? String(root.activeFormulaText.info.heavyAtoms || 0) : "—"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }

                Item { implicitWidth: 16; implicitHeight: 16; visible: !!(root.activeFormulaText && root.activeFormulaText.info.netCharge !== 0) }
                Text {
                    visible: !!(root.activeFormulaText && root.activeFormulaText.info.netCharge !== 0)
                    textFormat: Text.PlainText
                    lineHeight: 1.0
                    text: "Net Charge"
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                }
                Text {
                    visible: !!(root.activeFormulaText && root.activeFormulaText.info.netCharge !== 0)
                    textFormat: Text.PlainText
                    lineHeight: 1.0
                    text: root.activeFormulaText ? root._signedChargeText(root.activeFormulaText.info.netCharge) : "0"
                    color: Theme.textPrimary
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                visible: !!(root.activeFormulaText && root.activeFormulaText.textId >= 0 && root.canvas && !root.canvas.isEditingText)

                Button {
                    text: "Expand to 2D"
                    visible: !!(root.activeFormulaText && root.activeFormulaText.info.canExpand2D)
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    ToolTip.visible: hovered
                    ToolTip.text: "Replace formula text with a 2D chemical structure"
                    onClicked: if (root.canvas && root.activeFormulaText) root.canvas.expandFormulaTextTo2D(root.activeFormulaText.textId)
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: "Copy to canvas"
                    enabled: root.hasTickedFormulaProps
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    ToolTip.visible: hovered
                    ToolTip.text: "Place ticked properties below this formula label"
                    onClicked: if (root.activeFormulaText) root.copyFormulaTextPropsToCanvas(root.activeFormulaText.textId, root.activeFormulaText.info)
                }
            }
        }

        // Molecular Properties (auto-updated)
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.molAtoms > 0 && !root.hasContextSelection && !root.showingExplicitFormulaText
            spacing: 4

            TextField {
                id: molNameInput
                Layout.fillWidth: true
                placeholderText: "Untitled"
                font { pixelSize: Theme.fontSizeBody; family: Theme.fontFamily }
                onEditingFinished: {
                    if (root.canvas && root.canvas.sketch) {
                        root.canvas.sketch.sendCommand("setMoleculeName", [text])
                    }
                    focus = false
                }
                Keys.onEscapePressed: {
                    text = root.molName
                    focus = false
                }
                Binding on text {
                    value: root.molName
                    when: !molNameInput.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.molAtoms > 0 && !root.showingExplicitFormulaText
            spacing: 4

            Item {
                Layout.fillWidth: true
                implicitHeight: propsHeaderRow.implicitHeight

                RowLayout {
                    id: propsHeaderRow
                    anchors.fill: parent
                    spacing: 4

                    Text {
                        textFormat: Text.PlainText
                        text: "Properties"
                        color: Theme.textPrimary
                        font { pixelSize: Theme.fontSizeLabel; weight: Font.DemiBold; family: Theme.fontFamily }
                        Layout.fillWidth: true
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: root.propertiesExpanded ? "\u25be" : "\u25b8"
                        color: Theme.textSecondary
                        font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.propertiesExpanded = !root.propertiesExpanded
                }
            }

            Text {
                textFormat: Text.PlainText
                visible: root.propertiesExpanded && root.selectedStructureCount > 1
                text: root.selectedStructureCount + " structures selected"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; italic: true; family: Theme.fontFamily }
                Layout.fillWidth: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.propertiesExpanded
                spacing: 4

                GridLayout {
                    columns: 3
                    columnSpacing: 6
                    rowSpacing: 1
                    Layout.fillWidth: true

                    PropCheck {
                        checked: root.isPropTicked("formula")
                        onToggled: root.setPropTicked("formula", checked)
                        Accessible.name: "Include formula when copying to canvas"
                        ToolTip.text: "Include Formula when copying to canvas"
                    }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Formula";   color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.StyledText; lineHeight: 1.0; text: root._formulaHtml(root.molFormula || "—"); color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } Layout.fillWidth: true; elide: Text.ElideRight }
                    PropCheck { checked: root.isPropTicked("mw");    onToggled: root.setPropTicked("mw", checked); Accessible.name: "Include molecular weight when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "MW";        color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molMW, 3, " g/mol"); color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }
                    PropCheck { checked: root.isPropTicked("exact"); onToggled: root.setPropTicked("exact", checked); Accessible.name: "Include exact mass when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Exact";     color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molMono, 4, " Da");   color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }
                    PropCheck { checked: root.isPropTicked("atoms"); onToggled: root.setPropTicked("atoms", checked); Accessible.name: "Include atom count when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Atoms";     color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root.molAtoms.toString();                 color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }
                    PropCheck { checked: root.isPropTicked("bonds"); onToggled: root.setPropTicked("bonds", checked); Accessible.name: "Include bond count when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Bonds";     color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root.molBonds.toString();                 color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }
                }

                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.5 }

                // MouseArea kept outside the RowLayout: anchors don't apply to layout children.
                Item {
                    Layout.fillWidth: true
                    implicitHeight: calcHeaderRow.implicitHeight

                    RowLayout {
                        id: calcHeaderRow
                        anchors.fill: parent
                        spacing: 4

                        Text {
                            textFormat: Text.PlainText
                            text: "Calculated Properties"
                            color: Theme.textPrimary
                            font { pixelSize: Theme.fontSizeLabel; weight: Font.DemiBold; family: Theme.fontFamily }
                            Layout.fillWidth: true
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: root.calculatedPropertiesExpanded ? "\u25be" : "\u25b8"
                            color: Theme.textSecondary
                            font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.calculatedPropertiesExpanded = !root.calculatedPropertiesExpanded
                    }
                }

                GridLayout {
                    columns: 3
                    columnSpacing: 6
                    rowSpacing: 1
                    Layout.fillWidth: true
                    visible: root.calculatedPropertiesExpanded

                    PropCheck { checked: root.isPropTicked("tpsa");         onToggled: root.setPropTicked("tpsa", checked); Accessible.name: "Include TPSA when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "TPSA";          color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molTPSA, 2, " Å²");  color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("logp");         onToggled: root.setPropTicked("logp", checked); Accessible.name: "Include LogP when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "LogP";          color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molLogP, 2, "", true);  color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("hba");          onToggled: root.setPropTicked("hba", checked); Accessible.name: "Include hydrogen bond acceptors when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "HBA";           color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtInt(root.molHBA);                color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("hbd");          onToggled: root.setPropTicked("hbd", checked); Accessible.name: "Include hydrogen bond donors when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "HBD";           color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtInt(root.molHBD);                color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("rotb");         onToggled: root.setPropTicked("rotb", checked); Accessible.name: "Include rotatable bonds when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "RotB";          color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtInt(root.molRotBonds);           color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("molref");       onToggled: root.setPropTicked("molref", checked); Accessible.name: "Include molar refractivity when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "MolRef";        color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molMolarRefractivity, 2);  color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("pka");          onToggled: root.setPropTicked("pka", checked); Accessible.name: "Include pKa when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "pKa";           color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molPka, 2, "", true);  color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("heavyAtoms");   onToggled: root.setPropTicked("heavyAtoms", checked); Accessible.name: "Include heavy atom count when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Heavy Atoms";   color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtInt(root.molHeavyAtoms); color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("chiral");       onToggled: root.setPropTicked("chiral", checked); Accessible.name: "Include chirality when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Chiral";        color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root.molIsChiral ? "Yes" : "No"; color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("abundantMass"); onToggled: root.setPropTicked("abundantMass", checked); Accessible.name: "Include most abundant mass when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Abundant Mass"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root._fmtNum(root.molMostAbundantMass, 3, " g/mol"); color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("fragments");    onToggled: root.setPropTicked("fragments", checked); Accessible.name: "Include fragment count when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Fragments";     color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root.molFragmentCount.toString(); color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }

                    PropCheck { checked: root.isPropTicked("rings");        onToggled: root.setPropTicked("rings", checked); Accessible.name: "Include SSSR ring count when copying to canvas" }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: "Rings (SSSR)";  color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                    Text { textFormat: Text.PlainText; lineHeight: 1.0; text: root.molRingCount.toString(); color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } Layout.fillWidth: true; elide: Text.ElideRight }
                }

                Button {
                    Layout.alignment: Qt.AlignRight
                    text: root.copyBusy ? "Copying…" : "Copy to canvas"
                    enabled: !root.copyBusy && !root.iupacLoading && !(root.win && root.win.isProcessing) && root.tickedPropKeys.length > 0 && root.molAtoms > 0
                    font { pixelSize: Theme.fontSizeCaption; family: Theme.fontFamily }
                    ToolTip.visible: hovered && !root.copyBusy
                    ToolTip.text: root.hasChemSelection() ? "Place ticked properties under the selected structure(s)" : "Place ticked properties under each structure"
                    onClicked: if (root.win) root.win.startAnnotationBatch("properties")
                }
            }
        }

        // SDF Data Fields (read-only)
        ColumnLayout {
            Layout.fillWidth: true
            visible: Object.keys(root.sdfProps).length > 0
            spacing: 6

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.5 }

            Text {
                textFormat: Text.PlainText
                text: "SDF Data Fields"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }

            GridLayout {
                columns: 2
                columnSpacing: 8
                rowSpacing: 1
                Layout.fillWidth: true

                Repeater {
                    model: {
                        var keys = Object.keys(root.sdfProps);
                        var arr = [];
                        for (var i = 0; i < keys.length; i++) {
                            arr.push({ isKey: true, val: keys[i] });
                            arr.push({ isKey: false, val: root.sdfProps[keys[i]] });
                        }
                        return arr;
                    }
                    delegate: Text {
                        textFormat: Text.PlainText
                        text: modelData.val
                        color: modelData.isKey ? Theme.textSecondary : Theme.textPrimary
                        Layout.fillWidth: !modelData.isKey
                        Layout.maximumWidth: modelData.isKey ? Math.max(60, propScroll.availableWidth * 0.45) : -1
                        elide: modelData.isKey ? Text.ElideRight : Text.ElideNone
                        wrapMode: modelData.isKey ? Text.NoWrap : Text.WrapAnywhere
                        font {
                            pixelSize: Theme.fontSizeLabel
                            family: modelData.isKey ? Theme.fontDisplay : Theme.fontMono
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.outline
            visible: root.molAtoms > 0
        }

        // Multi-select summary
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.hasMultiSelection && root.matchedRing === null
            spacing: Theme.spacingMedium

            Text {
                textFormat: Text.PlainText
                text: "Selection Summary"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            Text {
                textFormat: Text.PlainText
                text: {
                    if (!root.canvas || !root.canvas.sketch) return "";
                    let atomCount = root.canvas.sketch.selection.atom_ids ? root.canvas.sketch.selection.atom_ids.length : 0;
                    let bondCount = root.canvas.sketch.selection.bond_ids ? root.canvas.sketch.selection.bond_ids.length : 0;
                    let parts = [];
                    if (atomCount > 0) parts.push(atomCount + (atomCount === 1 ? " atom" : " atoms"));
                    if (bondCount > 0) parts.push(bondCount + (bondCount === 1 ? " bond" : " bonds"));
                    return parts.join(", ") + " selected";
                }
                color: Theme.textPrimary
                font { pixelSize: Theme.fontSizeBody; family: Theme.fontFamily }
            }
        }

        // Ring Properties
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.matchedRing !== null
            spacing: Theme.spacingMedium

            Text {
                textFormat: Text.PlainText
                text: "Ring"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }

            Grid {
                columns: 2
                columnSpacing: 12
                rowSpacing: 1
                Layout.fillWidth: true

                Text { textFormat: Text.PlainText; text: "Size";     color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text { textFormat: Text.PlainText; text: root.matchedRing ? (root.matchedRing.atoms.length + "-membered") : ""; color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } }

                Text { textFormat: Text.PlainText; text: "Aromatic"; color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text { textFormat: Text.PlainText; text: (root.matchedRing && root.matchedRing.isAromatic) ? "Yes" : "No"; color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } }

                Text { textFormat: Text.PlainText; text: "Atoms";    color: Theme.textSecondary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily } }
                Text { textFormat: Text.PlainText; text: root.matchedRing ? root.matchedRing.atoms.length.toString() : ""; color: Theme.textPrimary; font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono } }
            }
        }

        // Check Issues Section
        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingMedium

            property var issuesList: {
                if (!root.canvas || !root.canvas.sketch || !root.canvas.sketch.primitives) return []
                var prims = root.canvas.sketch.primitives
                var lst = []
                if (prims.atoms) {
                    for (var i = 0; i < prims.atoms.length; i++) {
                        if (prims.atoms[i].checkWarning) {
                            lst.push({ type: "atom", id: prims.atoms[i].id, warning: prims.atoms[i].checkWarning })
                        }
                    }
                }
                if (prims.bonds) {
                    for (var j = 0; j < prims.bonds.length; j++) {
                        if (prims.bonds[j].checkWarning) {
                            lst.push({ type: "bond", id: prims.bonds[j].id, warning: prims.bonds[j].checkWarning })
                        }
                    }
                }
                return lst
            }

            visible: issuesList.length > 0

            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.outline; opacity: 0.5 }

            RowLayout {
                Layout.fillWidth: true
                Text {
                    textFormat: Text.PlainText
                    text: "Check Issues"
                    color: Theme.textSecondary
                    font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
                    Layout.fillWidth: true
                }
                Text {
                    text: parent.parent.issuesList.length.toString()
                    color: Theme.error
                    font { pixelSize: Theme.fontSizeCaption; bold: true; family: Theme.fontFamily }
                }
            }

            ListView {
                Layout.fillWidth: true
                implicitHeight: Math.min(200, parent.issuesList.length * 28)
                clip: true
                model: parent.issuesList
                spacing: 4
                delegate: Rectangle {
                    width: ListView.view.width
                    height: 24
                    color: mouseArea.containsMouse ? Theme.hover : "transparent"
                    radius: 4

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 4
                        anchors.right: parent.right
                        text: (modelData.type === "atom" ? "Atom " : "Bond ") + modelData.id + ": " + root._issueText(modelData.warning)
                        color: Theme.error
                        font { pixelSize: Theme.fontSizeLabel; family: Theme.fontFamily }
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        id: mouseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (root.canvas && root.canvas.sketch) {
                                // Commit a half-typed panel field to its own atom before the selection moves.
                                root.canvas.forceActiveFocus()
                                // set before selectItem(), which updates the canvas synchronously
                                root.canvas._needsCentering = true
                                if (modelData.type === "atom") {
                                    root.canvas.sketch.selectItem(modelData.id, null)
                                } else {
                                    root.canvas.sketch.selectItem(null, modelData.id)
                                }
                            }
                        }
                    }
                }
            }
        }

        // Sgroup (contracted abbreviation) info
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.selAtom !== null && root.selAtom.isSgroup
            spacing: Theme.spacingMedium

            Text {
                textFormat: Text.PlainText
                text: "Abbreviation"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            TextField {
                id: sgroupLabelInput
                Layout.fillWidth: true
                font { pixelSize: Theme.fontSizeHeadline; bold: true; family: Theme.fontFamily }
                onEditingFinished: {
                    if (root.selAtom && root.selAtom.isSgroup) {
                        canvas.applyPropertyChange("sgroupLabel", root.selAtom.id, text)
                    }
                    focus = false
                }
                Keys.onEscapePressed: {
                    text = root.selAtom ? root.selAtom.label : ""
                    focus = false
                }
                Binding on text {
                    value: root.selAtom ? root.selAtom.label : ""
                    when: !sgroupLabelInput.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }
        }

        // Atom Properties (real atoms only)
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.selAtom !== null && !root.selAtom.isSgroup
            spacing: Theme.spacingMedium

            Text {
                textFormat: Text.PlainText
                text: "Atom Label"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            TextField {
                id: atomLabelInput
                Layout.fillWidth: true
                font { pixelSize: Theme.fontSizeBody; family: Theme.fontMono }
                onEditingFinished: {
                    if (root.selAtom && !root.selAtom.isSgroup) {
                        canvas.applyPropertyChange("atomLabel", root.selAtom.id, text)
                    }
                    focus = false
                }
                Keys.onEscapePressed: {
                    text = root.selAtom ? root.selAtom.label : ""
                    focus = false
                }
                Binding on text {
                    value: root.selAtom ? root.selAtom.label : ""
                    when: !atomLabelInput.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }

            Text {
                textFormat: Text.PlainText
                text: "Charge"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            TextField {
                id: atomChargeInput
                Layout.fillWidth: true
                font { pixelSize: Theme.fontSizeBody; family: Theme.fontMono }
                validator: IntValidator { bottom: -3; top: 3 }
                onEditingFinished: {
                    // A partial entry such as "-" or "" can still reach here on focus loss;
                    // applyPropertyChange would turn it into charge 0, so restore instead.
                    if (!acceptableInput) {
                        text = root.selAtom ? (root.selAtom.charge > 0 ? "+" + root.selAtom.charge : root.selAtom.charge.toString()) : "0"
                    } else if (root.selAtom && !root.selAtom.isSgroup) {
                        canvas.applyPropertyChange("atomCharge", root.selAtom.id, text)
                    }
                    focus = false
                }
                Keys.onEscapePressed: {
                    text = root.selAtom ? (root.selAtom.charge > 0 ? "+" + root.selAtom.charge : root.selAtom.charge.toString()) : "0"
                    focus = false
                }
                Binding on text {
                    value: root.selAtom ? (root.selAtom.charge > 0 ? "+" + root.selAtom.charge : root.selAtom.charge.toString()) : "0"
                    when: !atomChargeInput.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }

            Text {
                textFormat: Text.PlainText
                text: "Atom List (e.g. C,N,O)"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            RowLayout {
                Layout.fillWidth: true
                TextField {
                    id: atomListInput
                    Layout.fillWidth: true
                    placeholderText: "leave empty to clear"
                    font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                    onEditingFinished: {
                        if (root.selAtom && !root.selAtom.isSgroup) {
                            canvas.applyPropertyChange("atomQueryList", root.selAtom.id,
                                { elements: text, notList: atomListNotCheck.checked })
                        }
                        focus = false
                    }
                    Keys.onEscapePressed: {
                        text = root.selAtom ? root.selAtom.atomListElements : ""
                        focus = false
                    }
                    Binding on text {
                        value: root.selAtom ? root.selAtom.atomListElements : ""
                        when: !atomListInput.activeFocus
                        restoreMode: Binding.RestoreNone
                    }
                }
                CheckBox {
                    id: atomListNotCheck
                    text: "NOT"
                    onToggled: {
                        if (root.selAtom && !root.selAtom.isSgroup && atomListInput.text.trim().length > 0) {
                            canvas.applyPropertyChange("atomQueryList", root.selAtom.id,
                                { elements: atomListInput.text, notList: checked })
                        }
                    }
                    Binding on checked {
                        value: root.selAtom ? root.selAtom.atomListNot : false
                        restoreMode: Binding.RestoreBindingOrValue
                    }
                }
            }
        }

        // Bond Properties
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.selBond !== null
            spacing: Theme.spacingMedium

            Text {
                textFormat: Text.PlainText
                text: "Bond Type"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            ComboBox {
                id: bondTypeCombo
                Layout.fillWidth: true
                model: ["Single", "Double", "Triple", "Aromatic"]
                onActivated: {
                    if (root.selBond) {
                        canvas.applyPropertyChange("bondType", root.selBond.id, currentIndex === 3 ? 4 : (currentIndex + 1))
                    }
                }
                Binding on currentIndex {
                    value: root.selBond ? (root.selBond.type === 4 ? 3 : Math.max(0, Math.min(2, root.selBond.type - 1))) : 0
                    restoreMode: Binding.RestoreBinding
                }
            }
        }

        // Reaction Arrow Properties
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.selArrow !== null
            spacing: Theme.spacingMedium

            Text {
                textFormat: Text.PlainText
                text: "Arrow Mode"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            ComboBox {
                id: arrowModeCombo
                Layout.fillWidth: true
                model: ["Filled Triangle", "Open Angle", "Retrosynthetic", "Equilibrium (↔)", "Equilibrium (⇌)", "Curved Mechanism"]
                onActivated: {
                    if (root.selArrow) {
                        const modes = ["filled-triangle", "open-angle", "retrosynthetic", "equilibrium-FF", "equilibrium-FH", "curved-mechanism"]
                        canvas.applyPropertyChange("rxnArrowMode", root.selArrow.id, modes[currentIndex])
                    }
                }
                Binding on currentIndex {
                    value: {
                        if (!root.selArrow) return 0
                        const map = {"filled-triangle":0, "open-angle":1, "retrosynthetic":2, "equilibrium-FF":3, "equilibrium-FH":4, "curved-mechanism":5}
                        return map[root.selArrow.mode] !== undefined ? map[root.selArrow.mode] : 0
                    }
                    restoreMode: Binding.RestoreBinding
                }
            }

            Text {
                textFormat: Text.PlainText
                text: "Conditions Above"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            TextField {
                id: condAboveField
                Layout.fillWidth: true
                placeholderText: "e.g. 25°C, Pd/C"
                font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                onEditingFinished: {
                    if (root.selArrow) {
                        canvas.applyPropertyChange("rxnArrowConditions", root.selArrow.id, {above: text, below: condBelowField.text})
                    }
                    focus = false
                }
                Keys.onEscapePressed: {
                    text = root.selArrow ? root.selArrow.conditionsAbove : ""
                    focus = false
                }
                Binding on text {
                    value: root.selArrow ? root.selArrow.conditionsAbove : ""
                    when: !condAboveField.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }

            Text {
                textFormat: Text.PlainText
                text: "Conditions Below"
                color: Theme.textSecondary
                font { pixelSize: Theme.fontSizeCaption; bold: true; letterSpacing: 1; family: Theme.fontFamily }
            }
            TextField {
                id: condBelowField
                Layout.fillWidth: true
                placeholderText: "e.g. EtOH, 12h"
                font { pixelSize: Theme.fontSizeLabel; family: Theme.fontMono }
                onEditingFinished: {
                    if (root.selArrow) {
                        canvas.applyPropertyChange("rxnArrowConditions", root.selArrow.id, {above: condAboveField.text, below: text})
                    }
                    focus = false
                }
                Keys.onEscapePressed: {
                    text = root.selArrow ? root.selArrow.conditionsBelow : ""
                    focus = false
                }
                Binding on text {
                    value: root.selArrow ? root.selArrow.conditionsBelow : ""
                    when: !condBelowField.activeFocus
                    restoreMode: Binding.RestoreNone
                }
            }
        }

        // Empty state — centered in whatever space remains, matching the
        // canvas's own "Empty Canvas" placeholder convention. Previously this
        // was top-anchored followed by a bare filler Item, which left the rest
        // of the panel (up to ~700px when no molecule is loaded) as dead blank
        // space rather than an intentional empty state.
        Item {
            visible: !root.hasContextSelection && root.molAtoms === 0 && root.activeFormulaText === null
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(emptyPlaceholder.implicitHeight + 24,
                                             propScroll.availableHeight - Theme.spacingLarge)
            StatusPlaceholder {
                id: emptyPlaceholder
                anchors.centerIn: parent
                visible: !root.hasContextSelection && root.molAtoms === 0 && root.activeFormulaText === null
                mode: "empty"
                message: "Nothing selected"
                detail: "Click an atom, bond, or arrow\nto edit its properties"
            }
        }
            } // end propScroll ColumnLayout
        } // end propScroll ScrollView
    }
}
