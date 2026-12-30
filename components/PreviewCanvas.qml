import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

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

    onPaint: {
        const ctx = getContext("2d")
        ctx.clearRect(0, 0, width, height)
        ctx.fillStyle = "#FFFFFF"
        ctx.fillRect(0, 0, width, height)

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
        const basePx = previewScale * 22.0
        // Geometry follows the bond-length change exactly as Apply will (coordinates scaled
        // by new/old only when rescaling). Point sizes are physical and never scale with the
        // bond ratio: Apply leaves pt-based widths/fonts untouched.
        const geomScale = (hasReal && !rescaleExisting) ? 1.0 : (bl / baseBondLen)
        const modelToPx = basePx * geomScale
        const ptPx = ptToModel * basePx

        let midX = 0
        let midY = 0
        if (data.bbox && data.bbox.minX !== undefined) {
            midX = (data.bbox.minX + data.bbox.maxX) / 2
            midY = (data.bbox.minY + data.bbox.maxY) / 2
        } else if (data.texts && data.texts.length > 0) {
            let minX = data.texts[0].x, maxX = data.texts[0].x
            let minY = data.texts[0].y, maxY = data.texts[0].y
            for (let i = 1; i < data.texts.length; i++) {
                const tx = data.texts[i].x, ty = data.texts[i].y
                if (tx < minX) minX = tx
                if (tx > maxX) maxX = tx
                if (ty < minY) minY = ty
                if (ty > maxY) maxY = ty
            }
            midX = (minX + maxX) / 2
            midY = (minY + maxY) / 2
        }

        const colorMode = ds && ds.colorMode ? ds.colorMode : (draftMonochrome ? "monochrome" : "cpk")
        const fgColor = (colorMode === "custom" && ds && ds.customForegroundHex) ? ds.customForegroundHex : "#000000"
        const lineW = Math.max(0.4, (ds && ds.lineWidthPt > 0 ? ds.lineWidthPt : draftLineWidth) * ptPx)
        const boldHalfW = Math.max(1.0, (ds && ds.boldWidthPt > 0 ? ds.boldWidthPt : 2.0) * ptPx)
        const spacingPct = (ds && ds.bondSpacingPct > 0) ? ds.bondSpacingPct : 18.0
        const hashSpacingPx = Math.max(2.0, (ds && ds.hashSpacingPt > 0 ? ds.hashSpacingPt : 2.5) * ptPx)
        const atomFam = (ds && ds.atomFontFamily) ? ds.atomFontFamily : (draftFontFamily || "Arial")
        const safeAtomFam = '"' + String(atomFam).replace(/["\\]/g, "") + '", sans-serif'
        const atomPt = (ds && ds.atomFontSizePt > 0) ? ds.atomFontSizePt : draftFontSize
        const atomBold = !!(ds && ds.atomFontBold)
        const capFam = (ds && ds.captionFontFamily) ? ds.captionFontFamily : atomFam
        const safeCapFam = '"' + String(capFam).replace(/["\\]/g, "") + '", sans-serif'
        const capPt = (ds && ds.captionFontSizePt > 0) ? ds.captionFontSizePt : atomPt
        const capBold = !!(ds && ds.captionFontBold)
        const carbonMode = (ds && ds.carbonDisplay) ? ds.carbonDisplay : "skeletal"
        const showExpH = !!(ds && ds.showExplicitH)

        function toX(x) { return centerX + (x - midX) * modelToPx }
        function toY(y) { return centerY + (y - midY) * modelToPx }

        // Draw bonds
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.strokeStyle = fgColor
        ctx.fillStyle = fgColor
        const bondedIds = {}
        for (let i = 0; i < bonds.length; i++) {
            const b = bonds[i]
            bondedIds[b.begin] = true
            bondedIds[b.end] = true
            const a1 = atomsById[b.begin.toString()] || atomsById[b.begin]
            const a2 = atomsById[b.end.toString()] || atomsById[b.end]
            if (!a1 || !a2) continue
            const x1 = toX(a1.x), y1 = toY(a1.y)
            const x2 = toX(a2.x), y2 = toY(a2.y)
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
                    const off = Math.max(0.5, bl * basePx * (spacingPct / 100.0))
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
                    const sh = (b.type === 2) ? 0.15 : 0.0
                    ctx.beginPath()
                    ctx.moveTo(x1 + nx + dx * sh, y1 + ny + dy * sh)
                    ctx.lineTo(x2 + nx - dx * sh, y2 + ny - dy * sh)
                    if (b.type === 3) {
                        ctx.moveTo(x1 - nx, y1 - ny)
                        ctx.lineTo(x2 - nx, y2 - ny)
                    }
                    ctx.stroke()
                }
            }
        }

        // Draw atoms
        const atomPx = Math.max(6, atomPt * ptPx)
        ctx.font = (atomBold ? "bold " : "") + atomPx + "px " + safeAtomFam
        ctx.textAlign = "center"
        ctx.textBaseline = "middle"
        for (let i = 0; i < atoms.length; i++) {
            const a = atoms[i]
            const sym = a.element || a.label || ""
            const isC = sym === "C"
            const showC = isC && (!bondedIds[a.id] || showExpH || carbonMode === "all" || (carbonMode === "terminal" && a.degree === 1))
            if (isC && !showC) continue
            let text = a.label || sym
            if (isC && (a.implicitHCount || 0) > 0 && (showExpH || carbonMode !== "skeletal")) {
                const hPart = (a.implicitHCount === 1) ? "H" : ("H" + a.implicitHCount)
                text = a.hOnLeft ? (hPart + "C") : ("C" + hPart)
            }
            const x = toX(a.x), y = toY(a.y)
            const tw = ctx.measureText(text).width
            ctx.fillStyle = "#FFFFFF"
            ctx.fillRect(x - tw * 0.5 - 2, y - atomPx * 0.5, tw + 4, atomPx)
            ctx.fillStyle = (colorMode === "cpk") ? (a.color || "#000000") : fgColor
            ctx.fillText(text, x, y)
        }

        // Draw caption text
        if (data.texts && data.texts.length > 0) {
            ctx.textBaseline = "top"
            for (let ti = 0; ti < data.texts.length; ti++) {
                const t = data.texts[ti]
                const fam = (t.fontFamily && t.fontFamily.length > 0) ? ('"' + String(t.fontFamily).replace(/["\\]/g, "") + '", sans-serif') : safeCapFam
                const pt = (t.fontSize && t.fontSize > 0) ? t.fontSize : capPt
                const px = Math.max(6, pt * ptPx)
                const isB = (t.bold !== undefined) ? !!t.bold : capBold
                ctx.font = (t.italic ? "italic " : "") + (isB ? "bold " : "") + px + "px " + fam
                const col = (colorMode === "cpk" && t.color) ? t.color : fgColor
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
                        ctx.lineWidth = Math.max(1, px * 0.07)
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
}
