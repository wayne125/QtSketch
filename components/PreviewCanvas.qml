import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Sketch.App

// Live WYSIWYG preview canvas for Document Settings.
// Renders either the active document primitives or a built-in representative
// sample (double bond, wedge, hash, heteroatoms, methyl, caption) when empty.
Canvas {
    id: root

    property var primitives: null
    property var draftStyle: null
    property real currentBondLength: 1.5
    // Mirrors the dialog's "Rescale existing structures": when off, Apply keeps the real
    // document's coordinates, so the preview must not grow/shrink them either.
    property bool rescaleExisting: true
    property real draftBondLength: 1.5
    property real draftLineWidth: 0.6
    property string draftFontFamily: "Arial"
    property int draftFontSize: 10
    property bool draftMonochrome: true

    property real previewScale: 2.0
    property real offsetX: 0
    property real offsetY: 0

    antialiasing: true

    function _samplePrimitives() {
        return {
            bbox: { minX: -2.0, minY: -1.4, maxX: 3.4, maxY: 1.6 },
            atoms: [
                { id: 1, x: -1.3, y: 0.75, element: "C", label: "C", degree: 1, implicitHCount: 2, hOnLeft: true, color: "#000000" },
                { id: 2, x: 0.0, y: 0.0, element: "C", label: "C", degree: 3, implicitHCount: 0, color: "#000000" },
                { id: 3, x: 1.3, y: 0.75, element: "C", label: "C", degree: 3, implicitHCount: 1, color: "#000000" },
                { id: 4, x: 1.3, y: -0.75, element: "O", label: "O", degree: 1, color: "#FF0D0D" },
                { id: 5, x: 2.6, y: 0.0, element: "N", label: "NH2", degree: 1, color: "#3050F8" },
                { id: 6, x: 0.0, y: -1.25, element: "C", label: "CH3", degree: 1, implicitHCount: 3, color: "#000000" }
            ],
            atomsById: {
                "1": { id: 1, x: -1.3, y: 0.75, element: "C", label: "C", degree: 1, implicitHCount: 2, hOnLeft: true, color: "#000000" },
                "2": { id: 2, x: 0.0, y: 0.0, element: "C", label: "C", degree: 3, implicitHCount: 0, color: "#000000" },
                "3": { id: 3, x: 1.3, y: 0.75, element: "C", label: "C", degree: 3, implicitHCount: 1, color: "#000000" },
                "4": { id: 4, x: 1.3, y: -0.75, element: "O", label: "O", degree: 1, color: "#FF0D0D" },
                "5": { id: 5, x: 2.6, y: 0.0, element: "N", label: "NH2", degree: 1, color: "#3050F8" },
                "6": { id: 6, x: 0.0, y: -1.25, element: "C", label: "CH3", degree: 1, implicitHCount: 3, color: "#000000" }
            },
            bonds: [
                { id: 1, begin: 1, end: 2, type: 2, stereo: 0 },
                { id: 2, begin: 2, end: 3, type: 1, stereo: 1 },
                { id: 3, begin: 3, end: 4, type: 1, stereo: 6 },
                { id: 4, begin: 3, end: 5, type: 1, stereo: 0 },
                { id: 5, begin: 2, end: 6, type: 1, stereo: 0 }
            ],
            texts: [
                { id: 1, x: -1.6, y: 1.25, content: "Sample caption", italic: false, align: "left" }
            ]
        }
    }

    // Bounding box of atoms, captions and the supplied bbox (model units), or null.
    function structureExtents(data) {
        if (!data) return null
        let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity
        function add(x, y) {
            if (x === undefined || y === undefined || isNaN(x) || isNaN(y)) return
            if (x < minX) minX = x
            if (x > maxX) maxX = x
            if (y < minY) minY = y
            if (y > maxY) maxY = y
        }
        if (data.bbox && data.bbox.minX !== undefined) {
            add(data.bbox.minX, data.bbox.minY)
            add(data.bbox.maxX, data.bbox.maxY)
        }
        const atoms = data.atoms || []
        for (let i = 0; i < atoms.length; i++) add(atoms[i].x, atoms[i].y)
        const texts = data.texts || []
        for (let i = 0; i < texts.length; i++) add(texts[i].x, texts[i].y)
        if (minX === Infinity) return null
        return { minX: minX, minY: minY, maxX: maxX, maxY: maxY }
    }

    // Zoom factor (<= 1) so a structure spanning spanX x spanY model units, drawn at
    // modelToPx with labels labelPx tall, fits availW x availH with marginPx on every side.
    function previewFitScale(spanX, spanY, modelToPx, labelPx, availW, availH, marginPx) {
        const needW = Math.max(0, spanX) * modelToPx + 2 * labelPx
        const needH = Math.max(0, spanY) * modelToPx + 2 * labelPx
        const roomW = Math.max(1, availW - 2 * marginPx)
        const roomH = Math.max(1, availH - 2 * marginPx)
        let fit = 1.0
        if (needW > roomW) fit = Math.min(fit, roomW / needW)
        if (needH > roomH) fit = Math.min(fit, roomH / needH)
        return fit > 0 ? fit : 1.0
    }

    onPaint: {
        const ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        const paperBg = Theme.canvasPaperColor.toString()
        ctx.fillStyle = paperBg
        ctx.fillRect(0, 0, width, height)
        ctx.strokeStyle = Theme.canvasPageBorderColor.toString()
        ctx.lineWidth = 1
        ctx.strokeRect(0.5, 0.5, Math.max(0, width - 1), Math.max(0, height - 1))

        const ds = root.draftStyle
        const hasReal = !!(primitives && (
            (primitives.atoms && primitives.atoms.length > 0) ||
            (primitives.bonds && primitives.bonds.length > 0) ||
            (primitives.texts && primitives.texts.length > 0)
        ))
        const data = hasReal ? primitives : _samplePrimitives()
        if (!data) return
        const atoms = data.atoms || []
        const bonds = data.bonds || []
        const atomsById = data.atomsById || ({})

        const centerX = width / 2
        const centerY = height / 2
        const bl = ds && ds.bondLength > 0 ? ds.bondLength : (draftBondLength > 0 ? draftBondLength : 1.5)
        const baseBondLen = (hasReal && currentBondLength > 0) ? currentBondLength : 1.5
        const modelToMm = (ds && ds.modelToMmScale > 0) ? ds.modelToMmScale : (5.08 / 1.5)
        const ptToModel = (25.4 / 72.0) / modelToMm
        // Geometry follows the bond-length change exactly as Apply will (coordinates scaled
        // by new/old only when rescaling). Point sizes are physical and never scale with the
        // bond ratio: Apply leaves pt-based widths/fonts untouched.
        const geomScale = (hasReal && !rescaleExisting) ? 1.0 : (bl / baseBondLen)

        // Structure extents (atoms, captions and any supplied bbox) in model units.
        const ext = structureExtents(data)
        const midX = ext ? (ext.minX + ext.maxX) / 2 : 0
        const midY = ext ? (ext.minY + ext.maxY) / 2 : 0
        // Shrink-to-fit: a structure larger than the preview at its nominal scale is zoomed
        // out uniformly (geometry, strokes and fonts together, so proportions stay WYSIWYG)
        // until its bounding box plus a label allowance fits with a margin on both axes.
        const atomPt = (ds && ds.atomFontSizePt > 0) ? ds.atomFontSizePt : draftFontSize
        const nominalBasePx = previewScale * 22.0
        const nominalPtPx = ptToModel * nominalBasePx
        const nominalAtomPx = Math.max(6, atomPt * nominalPtPx)
        const fit = ext ? previewFitScale(ext.maxX - ext.minX, ext.maxY - ext.minY,
                                          nominalBasePx * geomScale, nominalAtomPx, width, height, 12) : 1.0
        const basePx = nominalBasePx * fit
        const modelToPx = basePx * geomScale
        const ptPx = ptToModel * basePx

        const colorMode = ds && ds.colorMode ? ds.colorMode : (draftMonochrome ? "monochrome" : "cpk")
        const defaultStroke = Theme.canvasStrokeColor.toString()
        const rawCustomFg = (colorMode === "custom" && ds && ds.customForegroundHex) ? String(ds.customForegroundHex) : ""
        const fgColor = (rawCustomFg && !(Theme.darkCanvasActive && Theme.isDefaultBlackColor(rawCustomFg)))
            ? rawCustomFg
            : defaultStroke
        const lineW = Math.max(0.25, Math.max(0.4, (ds && ds.lineWidthPt > 0 ? ds.lineWidthPt : draftLineWidth) * nominalPtPx) * fit)
        const boldHalfW = Math.max(0.5, Math.max(1.0, (ds && ds.boldWidthPt > 0 ? ds.boldWidthPt : 2.0) * nominalPtPx) * fit)
        const spacingPct = (ds && ds.bondSpacingPct > 0) ? ds.bondSpacingPct : 18.0
        const hashSpacingPx = Math.max(0.5, Math.max(2.0, (ds && ds.hashSpacingPt > 0 ? ds.hashSpacingPt : 2.5) * nominalPtPx) * fit)
        const atomFam = (ds && ds.atomFontFamily) ? ds.atomFontFamily : (draftFontFamily || "Arial")
        const safeAtomFam = '"' + String(atomFam).replace(/["\\]/g, "") + '", sans-serif'
        const atomBold = !!(ds && ds.atomFontBold)
        const capFam = (ds && ds.captionFontFamily) ? ds.captionFontFamily : atomFam
        const safeCapFam = '"' + String(capFam).replace(/["\\]/g, "") + '", sans-serif'
        const capPt = (ds && ds.captionFontSizePt > 0) ? ds.captionFontSizePt : atomPt
        const capBold = !!(ds && ds.captionFontBold)
        const carbonMode = (ds && ds.carbonDisplay) ? ds.carbonDisplay : "skeletal"
        const showExpH = !!(ds && ds.showExplicitH)
        const showStereo = (!ds || ds.showStereoLabels !== false)
        const marginPadPx = Math.max(0.0, (ds && ds.marginWidthPt !== undefined ? ds.marginWidthPt : 1.6) * ptPx)

        function toX(x) { return centerX + (x - midX) * modelToPx }
        function toY(y) { return centerY + (y - midY) * modelToPx }

        // Pre-pass bonds so atom label visibility & bond-endpoint retraction know bonded
        // vertices and outgoing wedge/hash stereocenters before painting bonds.
        const bondedIds = {}
        const chiralBondDir = {}
        for (let bi = 0; bi < bonds.length; bi++) {
            const bb = bonds[bi]
            bondedIds[bb.begin] = true
            bondedIds[bb.end] = true
            if ((bb.stereo === 1 || bb.stereo === 6) && chiralBondDir[bb.begin] === undefined) {
                const beginA = atomsById[bb.begin.toString()] || atomsById[bb.begin]
                const endA = atomsById[bb.end.toString()] || atomsById[bb.end]
                if (beginA && endA) {
                    const bdx = toX(endA.x) - toX(beginA.x), bdy = toY(endA.y) - toY(beginA.y)
                    const blen = Math.sqrt(bdx * bdx + bdy * bdy)
                    if (blen > 0) chiralBondDir[bb.begin] = { x: bdx / blen, y: bdy / blen }
                }
            }
        }

        const displacedCipByAtomId = {}

        function atomPreviewLabel(a) {
            if (!a) return ""
            if (a.isSgroup) return String(a.label || a.element || "")
            const sym = a.element || a.label || ""
            const isC = sym === "C"
            const enhGroup = showStereo && (a.stereoType === 2 || a.stereoType === 3) ? (a.stereoLabel || "") : ""
            const cipDisplay = showStereo ? ((a.cipLabel && enhGroup) ? (a.cipLabel + " " + enhGroup) : (a.cipLabel || enhGroup)) : ""
            const hasChemMeta = ((a.charge || 0) !== 0) ||
                ((a.isotope || 0) > 0) ||
                ((a.radical || 0) > 0) ||
                (a.explicitValence !== undefined && a.explicitValence >= 0) ||
                ((a.attachmentPoints || 0) > 0)
            const carbonForced = !bondedIds[a.id] || showExpH || carbonMode === "all" || (carbonMode === "terminal" && a.degree === 1)
            if (isC && !carbonForced && !hasChemMeta && cipDisplay === "") return ""

            if (isC && !carbonForced && !hasChemMeta && cipDisplay !== "") {
                if ((a.implicitHCount || 0) === 0 && !showExpH && chiralBondDir[a.id]) {
                    displacedCipByAtomId[a.id] = cipDisplay
                    return ""
                }
                return "(" + cipDisplay + ")"
            }

            let text = a.label || sym
            if (isC && (a.implicitHCount || 0) > 0 && (carbonForced || hasChemMeta)) {
                const hPart = (a.implicitHCount === 1) ? "H" : ("H" + a.implicitHCount)
                text = a.hOnLeft ? (hPart + "C") : ("C" + hPart)
            }
            if ((a.isotope || 0) > 0 && text.indexOf(String(a.isotope)) !== 0) {
                text = String(a.isotope) + text
            }
            if ((a.charge || 0) !== 0) {
                const absQ = Math.abs(a.charge)
                const signCh = a.charge > 0 ? "+" : "-"
                text += (absQ === 1) ? signCh : (String(absQ) + signCh)
            }
            return text
        }

        const atomPx = Math.max(1, nominalAtomPx * fit)
        ctx.font = (atomBold ? "bold " : "") + atomPx + "px " + safeAtomFam
        const labelByAtomId = {}
        const retractHalfWByAtomId = {}
        const retractHalfHByAtomId = {}
        for (let ai = 0; ai < atoms.length; ai++) {
            const a = atoms[ai]
            const lbl = atomPreviewLabel(a)
            labelByAtomId[a.id] = lbl
            if (lbl.length > 0) {
                const halfW = ctx.measureText(lbl).width * 0.5
                retractHalfWByAtomId[a.id] = a.isSgroup ? (halfW + 5 * fit + marginPadPx) : (halfW + marginPadPx)
                retractHalfHByAtomId[a.id] = a.isSgroup ? (atomPx * 0.5 + 3 * fit + marginPadPx) : (atomPx * 0.38 + marginPadPx)
            } else {
                retractHalfWByAtomId[a.id] = 0
                retractHalfHByAtomId[a.id] = 0
            }
        }

        // Draw bonds (retracted around visible atom labels using marginWidthPt)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.strokeStyle = fgColor
        ctx.fillStyle = fgColor
        for (let i = 0; i < bonds.length; i++) {
            const b = bonds[i]
            const a1 = atomsById[b.begin.toString()] || atomsById[b.begin]
            const a2 = atomsById[b.end.toString()] || atomsById[b.end]
            if (!a1 || !a2) continue
            const rawX1 = toX(a1.x), rawY1 = toY(a1.y)
            const rawX2 = toX(a2.x), rawY2 = toY(a2.y)
            const rawDx = rawX2 - rawX1, rawDy = rawY2 - rawY1
            const rawLen = Math.sqrt(rawDx * rawDx + rawDy * rawDy)
            let x1 = rawX1, y1 = rawY1, x2 = rawX2, y2 = rawY2
            let t0 = 0, t1 = 0
            if (rawLen > 0) {
                const ux = rawDx / rawLen, uy = rawDy / rawLen
                const absUx = Math.abs(ux), absUy = Math.abs(uy)
                const hw1 = retractHalfWByAtomId[a1.id] || 0
                const hh1 = retractHalfHByAtomId[a1.id] || 0
                const hw2 = retractHalfWByAtomId[a2.id] || 0
                const hh2 = retractHalfHByAtomId[a2.id] || 0
                let r1 = (hw1 > 0) ? Math.min(absUx > 1e-6 ? hw1 / absUx : 1e9, absUy > 1e-6 ? hh1 / absUy : 1e9) : 0
                let r2 = (hw2 > 0) ? Math.min(absUx > 1e-6 ? hw2 / absUx : 1e9, absUy > 1e-6 ? hh2 / absUy : 1e9) : 0
                const maxTotalRetract = rawLen * 0.6
                const totalRetract = r1 + r2
                if (totalRetract > maxTotalRetract && totalRetract > 0) {
                    const factor = maxTotalRetract / totalRetract
                    r1 *= factor
                    r2 *= factor
                }
                t0 = r1 / rawLen
                t1 = r2 / rawLen
                if (r1 > 0) { x1 = rawX1 + rawDx * t0; y1 = rawY1 + rawDy * t0 }
                if (r2 > 0) { x2 = rawX2 - rawDx * t1; y2 = rawY2 - rawDy * t1 }
            }
            const dx = x2 - x1, dy = y2 - y1
            const len = Math.sqrt(dx * dx + dy * dy)
            if (b.stereo === 1 && len > 0) {
                const w = Math.min(boldHalfW, 0.4 * len)
                const nx = (dy / len) * w, ny = (-dx / len) * w
                ctx.beginPath()
                ctx.moveTo(x1, y1)
                ctx.lineTo(x2 + nx, y2 + ny)
                ctx.lineTo(x2 - nx, y2 - ny)
                ctx.closePath()
                ctx.fill()
            } else if (b.stereo === 6 && len > 0) {
                const maxW = Math.min(boldHalfW, 0.4 * len)
                const count = Math.max(2, Math.min(100, Math.round(len / hashSpacingPx)))
                ctx.lineWidth = lineW
                ctx.beginPath()
                for (let j = 1; j <= count; j++) {
                    const t = j / count
                    const hw = t * maxW
                    const cx = x1 + dx * t, cy = y1 + dy * t
                    const nx = (dy / len) * hw, ny = (-dx / len) * hw
                    ctx.moveTo(cx + nx, cy + ny)
                    ctx.lineTo(cx - nx, cy - ny)
                }
                ctx.stroke()
            } else {
                ctx.lineWidth = lineW
                ctx.beginPath()
                ctx.moveTo(x1, y1)
                ctx.lineTo(x2, y2)
                ctx.stroke()
                if ((b.type === 2 || b.type === 3) && len > 0) {
                    const off = Math.max(0.5, bl * nominalBasePx * (spacingPct / 100.0)) * fit
                    const perpX = -dy / len, perpY = dx / len
                    let sign = 1
                    if (b.type === 2 && b.ringCenterX !== undefined && b.ringCenterY !== undefined) {
                        const ringCx = toX(b.ringCenterX)
                        const ringCy = toY(b.ringCenterY)
                        const midBx = (x1 + x2) / 2
                        const midBy = (y1 + y2) / 2
                        const dot = (ringCx - midBx) * perpX + (ringCy - midBy) * perpY
                        sign = dot >= 0 ? 1 : -1
                    }
                    const nx = perpX * off * sign, ny = perpY * off * sign
                    ctx.beginPath()
                    if (b.type === 2) {
                        let innerT0 = Math.max(t0, 0.15)
                        let innerT1 = Math.max(t1, 0.15)
                        if (innerT0 + innerT1 >= 0.85) {
                            innerT0 = t0
                            innerT1 = t1
                        }
                        ctx.moveTo(rawX1 + rawDx * innerT0 + nx, rawY1 + rawDy * innerT0 + ny)
                        ctx.lineTo(rawX1 + rawDx * (1.0 - innerT1) + nx, rawY1 + rawDy * (1.0 - innerT1) + ny)
                    } else {
                        ctx.moveTo(x1 + nx, y1 + ny)
                        ctx.lineTo(x2 + nx, y2 + ny)
                        ctx.moveTo(x1 - nx, y1 - ny)
                        ctx.lineTo(x2 - nx, y2 - ny)
                    }
                    ctx.stroke()
                }
            }
        }

        // Draw atoms
        ctx.font = (atomBold ? "bold " : "") + atomPx + "px " + safeAtomFam
        ctx.textAlign = "center"
        ctx.textBaseline = "middle"
        for (let i = 0; i < atoms.length; i++) {
            const a = atoms[i]
            const text = labelByAtomId[a.id] || ""
            if (text.length === 0) continue
            const sym = a.element || a.label || ""
            const x = toX(a.x), y = toY(a.y)
            if (a.isSgroup) {
                const tw = ctx.measureText(text).width
                ctx.fillStyle = paperBg
                ctx.fillRect(x - tw * 0.5 - 4 * fit, y - atomPx * 0.55, tw + 8 * fit, atomPx * 1.1)
            }
            ctx.fillStyle = (colorMode === "cpk") ? Theme.getCanvasElementColor(sym, a.color) : fgColor
            ctx.fillText(text, x, y)
        }

        // Draw displaced CIP labels beside outgoing wedge/hash bonds for skeletal bare chiral carbons
        const cipPx = Math.max(1, Math.round(Math.max(7, nominalAtomPx * 0.78) * fit))
        ctx.font = "bold " + cipPx + "px " + safeAtomFam
        ctx.textAlign = "center"
        ctx.textBaseline = "middle"
        ctx.fillStyle = (colorMode === "cpk") ? Theme.canvasAccentColor.toString() : fgColor
        for (let i = 0; i < atoms.length; i++) {
            const a = atoms[i]
            const dispCip = displacedCipByAtomId[a.id]
            const dir = dispCip ? chiralBondDir[a.id] : null
            if (!dispCip || !dir) continue
            const perpX = -dir.y, perpY = dir.x
            const cipW = ctx.measureText(dispCip).width
            const cipOff = Math.max(7, nominalAtomPx * 0.75) * fit + Math.max(0, (cipW - cipPx) * 0.45)
            ctx.fillText(dispCip, toX(a.x) + perpX * cipOff, toY(a.y) + perpY * cipOff)
        }

        // Draw caption text
        if (data.texts && data.texts.length > 0) {
            ctx.textBaseline = "top"
            for (let ti = 0; ti < data.texts.length; ti++) {
                const t = data.texts[ti]
                const fam = (t.fontFamily && t.fontFamily.length > 0) ? ('"' + String(t.fontFamily).replace(/["\\]/g, "") + '", sans-serif') : safeCapFam
                const pt = (t.fontSize && t.fontSize > 0) ? t.fontSize : capPt
                const nominalCapPx = Math.max(6, pt * nominalPtPx)
                const px = Math.max(1, nominalCapPx * fit)
                const isB = (t.bold !== undefined) ? !!t.bold : capBold
                ctx.font = (t.italic ? "italic " : "") + (isB ? "bold " : "") + px + "px " + fam
                const rawTextCol = (t.color && String(t.color).length > 0) ? String(t.color) : ""
                const cpkTextCol = (!rawTextCol || (Theme.darkCanvasActive && Theme.isDefaultBlackColor(rawTextCol)))
                    ? defaultStroke
                    : rawTextCol
                const col = (colorMode === "cpk") ? cpkTextCol : fgColor
                ctx.fillStyle = col
                ctx.strokeStyle = col
                ctx.textAlign = "left"
                const tx = toX(t.x)
                const ty = toY(t.y)
                const lines = String(t.content).split("\n")
                let maxW = 0
                const widths = []
                for (let li = 0; li < lines.length; li++) {
                    const lw = ctx.measureText(lines[li]).width
                    widths.push(lw)
                    if (lw > maxW) maxW = lw
                }
                for (let li = 0; li < lines.length; li++) {
                    const lw = widths[li]
                    let lx = tx
                    if (t.align === "center") lx = tx + (maxW - lw) * 0.5
                    else if (t.align === "right") lx = tx + (maxW - lw)
                    const ly = ty + li * px * 1.25
                    ctx.fillText(lines[li], lx, ly)
                    if (t.underline && lw > 0) {
                        ctx.lineWidth = Math.max(0.5, Math.max(1, nominalCapPx * 0.07) * fit)
                        ctx.beginPath()
                        ctx.moveTo(lx, ly + px * 1.08)
                        ctx.lineTo(lx + lw, ly + px * 1.08)
                        ctx.stroke()
                    }
                }
            }
        }
    }

    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPrimitivesChanged: requestPaint()
    onDraftStyleChanged: requestPaint()
    onCurrentBondLengthChanged: requestPaint()
    onRescaleExistingChanged: requestPaint()
    onDraftBondLengthChanged: requestPaint()
    onDraftLineWidthChanged: requestPaint()
    onDraftFontFamilyChanged: requestPaint()
    onDraftFontSizeChanged: requestPaint()
    onDraftMonochromeChanged: requestPaint()
    onPreviewScaleChanged: requestPaint()

    Connections {
        target: Theme
        function onIsDarkChanged() { root.requestPaint() }
        function onKeepCanvasPaperWhiteInDarkModeChanged() { root.requestPaint() }
    }
}
