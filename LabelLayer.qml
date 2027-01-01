import QtQuick
import QtQuick.Controls
import "js/TextFormatting.js" as TextFormatting
Item {
    id: root
    anchors.fill: parent

    property real scale: 1.0
    property real offsetX: 0
    property real offsetY: 0
    property real bondLength: 40
    property Item canvas
    property int renderVersion: 0

    // Populated by labelCanvas.onPaint each repaint -- one entry per drawn
    // check-warning badge, since the badge itself is raster-painted rather
    // than a discrete hoverable Item. checkHoverArea below hit-tests against
    // this list to show the underlying issue text as a tooltip.
    property var checkWarningHotspots: []

    // a.checkWarning carries Indigo's raw check-type code (see IndigoService.cpp's
    // atomChecks set) -- readable text for the ones we know; anything else falls
    // back to the code itself with underscores turned to spaces rather than
    // showing nothing.
    readonly property var _checkTypeLabels: ({
        valence: "Valence error",
        radical: "Unusual radical state",
        pseudoatom: "Pseudoatom",
        stereo: "Ambiguous stereochemistry",
        ambiguous_h: "Ambiguous hydrogen count",
        "3d_coord": "Non-planar (3D) coordinates",
        overlap_atom: "Overlapping atoms",
        overlap_bond: "Overlapping bonds"
    })
    function checkTypeLabel(code) {
        return root._checkTypeLabels[code] || code.replace(/_/g, " ")
    }

    // ctx.measureText is re-run for every label component on every repaint; cache by
    // (font, text) since results don't change unless the font string does (scale/style).
    property var _measureCache: ({})
    function measureCached(ctx, text) {
        const key = ctx.font + "|" + text
        var v = _measureCache[key]
        if (v === undefined) {
            if (Object.keys(_measureCache).length > 5000) _measureCache = ({})
            v = ctx.measureText(text).width
            _measureCache[key] = v
        }
        return v
    }

    // Only the visible (active) tab keeps this Canvas: every inactive tab used to hold
    // full-page Canvas backing stores + textures for each layer (~160-200 MiB per tab).
    // The Canvas repaints from document state, so recreating it on activation loses nothing.
    Loader {
        id: labelCanvasLoader
        anchors.fill: parent
        active: root.visible
        sourceComponent: Component {
            Canvas {
                id: labelCanvas
                Component.onCompleted: requestPaint()
                anchors.fill: parent
                antialiasing: true

                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()

                function drawRoundedRect(ctx, x, y, w, h, r) {
                    ctx.moveTo(x + r, y)
                    ctx.lineTo(x + w - r, y)
                    ctx.arcTo(x + w, y, x + w, y + r, r)
                    ctx.lineTo(x + w, y + h - r)
                    ctx.arcTo(x + w, y + h, x + w - r, y + h, r)
                    ctx.lineTo(x + r, y + h)
                    ctx.arcTo(x, y + h, x, y + h - r, r)
                    ctx.lineTo(x, y + r)
                    ctx.arcTo(x, y, x + r, y, r)
                }

                // Atom-map number: white digits on a small orange disc.
                function drawMapBadge(ctx, number, cx, cy, radius) {
                    ctx.fillStyle = Theme.badgeAam
                    ctx.beginPath()
                    ctx.arc(cx, cy, radius, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.fillStyle = Theme.badgeText
                    ctx.font = "bold " + Math.max(7, 9 * root.scale) + "px " + Theme.fontFamilyCss
                    ctx.textAlign = "center"
                    ctx.textBaseline = "middle"
                    ctx.fillText(number.toString(), cx, cy)
                }

                function drawCheckBadge(ctx, cx, cy, halfW, halfH, atomIdx, warningCode, hotspots, pickCenter) {
                    const warnR = Math.max(5, 7 * root.scale)
                    const warnCenter = pickCenter(cx, cy, halfW, halfH, warnR, atomIdx)
                    ctx.fillStyle = Theme.error
                    ctx.beginPath()
                    ctx.arc(warnCenter.x, warnCenter.y, warnR, 0, Math.PI * 2)
                    ctx.fill()
                    ctx.fillStyle = Theme.badgeText
                    ctx.font = "bold " + Math.max(8, 10 * root.scale) + "px " + Theme.fontFamilyCss
                    ctx.textAlign = "center"
                    ctx.textBaseline = "middle"
                    ctx.fillText("!", warnCenter.x, warnCenter.y)
                    hotspots.push({
                        x: warnCenter.x,
                        y: warnCenter.y,
                        r: warnR + 2 * root.scale,
                        text: root.checkTypeLabel(warningCode)
                    })
                }

                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)

                    const newHotspots = []
                    root.checkWarningHotspots = newHotspots
                    // The hotspot list is rebuilt below; once this paint finishes, re-check the last
                    // hover position so a tooltip whose badge disappeared (e.g. atom deleted from the
                    // keyboard with the pointer still) is hidden or updated instead of lingering.
                    hoverRecheckTimer.restart()

                    if (!canvas || !canvas.sketch) return
                    if (!canvas.sketch.primitives || !canvas.sketch.primitives.atoms) return

                    const ds = canvas.docStyle || ({})
                    const ptPx = canvas.ptToCanvasPx
                    const colorMode = ds.colorMode || (canvas.sketch.docMonochrome ? "monochrome" : "cpk")
                    const rawCustomFg = (colorMode === "custom" && ds.customForegroundHex) ? ds.customForegroundHex : ""
                    const fgColor = (rawCustomFg && !(Theme.darkCanvasActive && Theme.isDefaultBlackColor(rawCustomFg)))
                        ? rawCustomFg
                        : Theme.canvasStrokeColor
                    const carbonDisplay = ds.carbonDisplay || "skeletal"
                    const docShowH = !!(ds.showExplicitH !== undefined ? ds.showExplicitH : canvas.showExplicitH)
                    const atomFamily = (ds.atomFontFamily && ds.atomFontFamily.length > 0) ? ds.atomFontFamily : Theme.fontFamily
                    const atomFamilyCss = '"' + String(atomFamily).replace(/["\\]/g, "") + '", sans-serif'
                    const atomPt = (ds.atomFontSizePt > 0) ? ds.atomFontSizePt : 10.0
                    const atomFontWeight = ds.atomFontBold ? "bold " : ""
                    const showStereo = (ds.showStereoLabels !== false)
                    const showCheckBadges = (ds.showCheckWarningBadges !== false)

                    // Physical size, same pt->px factor as strokes and the exporter, so the
                    // label-to-bond ratio on canvas matches export at every zoom level.
                    const fontSize = Math.max(1, Math.min(400, atomPt * ptPx))
                    const superSize = Math.max(1, fontSize * 0.72)
                    const subSize   = Math.max(1, fontSize * 0.72)

                    function atomCipDisplay(atom) {
                        if (!showStereo) return ""
                        const enh = (atom.stereoType === 2 || atom.stereoType === 3) ? (atom.stereoLabel || "") : ""
                        return (atom.cipLabel && enh) ? (atom.cipLabel + " " + enh) : (atom.cipLabel || enh || "")
                    }

                    // Chiral-center CIP labels (R/S) are drawn beside their own wedge/hash
                    // bond rather than centered on the atom -- map atomId -> unit direction
                    // of that bond (the stereocenter is always the narrow/begin end).
                    const chiralBondDir = {}
                    if (canvas.sketch.primitives.bonds && canvas.sketch.primitives.atomsById) {
                        const bondsList = canvas.sketch.primitives.bonds
                        for (let bi = 0; bi < bondsList.length; bi++) {
                            const bb = bondsList[bi]
                            if (bb.stereo !== 1 && bb.stereo !== 6) continue
                            if (chiralBondDir[bb.begin] !== undefined) continue
                            const beginA = canvas.sketch.primitives.atomsById[bb.begin.toString()]
                            const endA = canvas.sketch.primitives.atomsById[bb.end.toString()]
                            if (!beginA || !endA) continue
                            const bp1 = canvas.chemToCanvas(beginA.x, beginA.y)
                            const bp2 = canvas.chemToCanvas(endA.x, endA.y)
                            const bdx = bp2.x - bp1.x, bdy = bp2.y - bp1.y
                            const blen = Math.sqrt(bdx * bdx + bdy * bdy)
                            if (blen > 0) chiralBondDir[bb.begin] = { x: bdx / blen, y: bdy / blen }
                        }
                    }

                    // Canvas-space bond angles at each atom, for placing a CIP descriptor of a
                    // labelled atom into the widest bond gap beside (never inside) its label box.
                    const atomBondAngles = {}
                    if (showStereo && canvas.sketch.primitives.bonds && canvas.sketch.primitives.atomsById) {
                        const bondsAll = canvas.sketch.primitives.bonds
                        for (let bi = 0; bi < bondsAll.length; bi++) {
                            const bb = bondsAll[bi]
                            const beginA = canvas.sketch.primitives.atomsById[bb.begin.toString()]
                            const endA = canvas.sketch.primitives.atomsById[bb.end.toString()]
                            if (!beginA || !endA) continue
                            const bp1 = canvas.chemToCanvas(beginA.x, beginA.y)
                            const bp2 = canvas.chemToCanvas(endA.x, endA.y)
                            if (!atomBondAngles[bb.begin]) atomBondAngles[bb.begin] = []
                            if (!atomBondAngles[bb.end]) atomBondAngles[bb.end] = []
                            atomBondAngles[bb.begin].push(Math.atan2(bp2.y - bp1.y, bp2.x - bp1.x))
                            atomBondAngles[bb.end].push(Math.atan2(bp1.y - bp2.y, bp1.x - bp2.x))
                        }
                    }
                    // Where a labelled atom's CIP descriptor goes: beside the label pill
                    // (implicit-H text included), clear of it. Returns the text centre.
                    function floatingCipCenter(atomId, px, py, pillHalfW, pillHalfH, cipW) {
                        return TextFormatting.floatingMarkCenter(px, py, pillHalfW, pillHalfH,
                                cipW / 2, subSize * 0.6, atomBondAngles[atomId] || [], 1 * root.scale)
                    }

                    // Pre-pass: measured canvas position + pill half-extents for every
                    // drawn atom or contracted group pill, plus decorative badges
                    // (floating CIP labels and atom-map discs), used to steer
                    // check-warning badges away from overlapping labels, map numbers,
                    // CIP letters, or previously placed warning hotspots.
                    const atomPillH = fontSize * 1.1 + 8 * root.scale
                    function measureAtomLabelWidth(aa, isChiralC, cip) {
                        const impH = aa.implicitHCount || 0
                        const chg = aa.charge || 0
                        ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                        let w = isChiralC ? 0 : root.measureCached(ctx, aa.element)
                        if (impH > 0) w += root.measureCached(ctx, "H")
                        ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                        if (impH > 1) w += root.measureCached(ctx, impH.toString())
                        if (aa.explicitValence !== undefined && aa.explicitValence >= 0) {
                            w += root.measureCached(ctx, "(" + aa.explicitValence + ")")
                        }
                        if (cip) {
                            ctx.font = "bold " + subSize + "px " + atomFamilyCss
                            w += root.measureCached(ctx, isChiralC ? cip : " " + cip)
                        }
                        ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                        if (aa.isotope && aa.isotope > 0) w += root.measureCached(ctx, aa.isotope.toString())
                        if (chg !== 0) {
                            const chgTxt = chg === 1 ? "+" : (chg === -1 ? "–" : (chg > 1 ? chg + "+" : Math.abs(chg) + "–"))
                            w += root.measureCached(ctx, chgTxt)
                        }
                        if (aa.attachmentPoints && aa.attachmentPoints > 0) {
                            w += root.measureCached(ctx, "*" + aa.attachmentPoints)
                        }
                        return w
                    }
                    const atomOccupancy = []
                    const decorObstacles = []
                    const preMapR = Math.max(6, 8 * root.scale)
                    for (let ai = 0; ai < canvas.sketch.primitives.atoms.length; ai++) {
                        const aa = canvas.sketch.primitives.atoms[ai]
                        if (aa.isSgroup) {
                            const sp = canvas.chemToCanvas(aa.x, aa.y)
                            ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                            const sTw = root.measureCached(ctx, aa.label)
                            atomOccupancy.push({
                                x: sp.x,
                                y: sp.y,
                                halfW: sTw / 2 + 5 * root.scale,
                                halfH: fontSize / 2 + 3 * root.scale
                            })
                            continue
                        }
                        const ap = canvas.chemToCanvas(aa.x, aa.y)
                        const aaHasIso = aa.isotope && aa.isotope > 0
                        const aaHasRad = aa.radical && aa.radical > 0
                        const aaHasVal = aa.explicitValence !== undefined && aa.explicitValence >= 0
                        const aaHasAtt = aa.attachmentPoints && aa.attachmentPoints > 0
                        const aaImpH   = aa.implicitHCount || 0
                        const aaCip    = atomCipDisplay(aa)
                        const aaChiralCarbon = aa.element === "C" && (aa.charge || 0) === 0 && !aaHasIso &&
                                !aaHasRad && !aaHasVal && !aaHasAtt && aaCip !== "" &&
                                carbonDisplay !== "all" && !(carbonDisplay === "terminal" && aa.degree === 1)
                        const aaBareChiral = aaChiralCarbon &&
                                aaImpH === 0 && !docShowH && chiralBondDir[aa.id]
                        if (aaBareChiral) {
                            const cDir = chiralBondDir[aa.id]
                            const cipFs = Math.max(9, 11 * root.scale)
                            ctx.font = "bold " + cipFs + "px " + atomFamilyCss
                            const preCipW = root.measureCached(ctx, aaCip)
                            const cipOff = 10 * root.scale + Math.max(0, (preCipW - cipFs) * 0.45)
                            decorObstacles.push({
                                x: ap.x - cDir.y * cipOff,
                                y: ap.y + cDir.x * cipOff,
                                r: Math.max(cipFs, preCipW) * 0.55
                            })
                            if (aa.aam > 0) {
                                decorObstacles.push({ x: ap.x + preMapR, y: ap.y - preMapR - 2 * root.scale, r: preMapR })
                            }
                            atomOccupancy.push(null)
                            continue
                        }
                        const hasVisibleLabel = aa.element !== "C" || (aa.charge || 0) !== 0 ||
                                aaCip !== "" || docShowH ||
                                carbonDisplay === "all" || (carbonDisplay === "terminal" && aa.degree === 1) ||
                                aaHasIso || aaHasRad || aaHasVal || aaHasAtt ||
                                (aaImpH > 0 && aa.label !== "C")
                        if (!hasVisibleLabel) {
                            if (aa.aam > 0) {
                                decorObstacles.push({ x: ap.x + preMapR, y: ap.y - preMapR - 2 * root.scale, r: preMapR })
                            }
                            atomOccupancy.push(null)
                            continue
                        }
                        // A CIP descriptor floats beside the label when there is other label text
                        // (e.g. the H of a CH stereocentre); otherwise it is the label itself.
                        const preLabelW = measureAtomLabelWidth(aa, aaChiralCarbon, "")
                        const aaCipFloats = aaCip !== "" && preLabelW > 0
                        const prePillHalfW = measureAtomLabelWidth(aa, aaChiralCarbon, aaCipFloats ? "" : aaCip) / 2 + 4 * root.scale
                        const prePillHalfH = atomPillH / 2
                        if (aaCipFloats) {
                            ctx.font = "bold " + subSize + "px " + atomFamilyCss
                            const preFloatCipW = root.measureCached(ctx, aaCip)
                            const fc = floatingCipCenter(aa.id, ap.x, ap.y, prePillHalfW, prePillHalfH, preFloatCipW)
                            decorObstacles.push({ x: fc.x, y: fc.y, r: Math.max(preFloatCipW / 2, subSize * 0.6) })
                        }
                        if (aa.aam > 0) {
                            decorObstacles.push({
                                x: ap.x + prePillHalfW + preMapR,
                                y: ap.y - prePillHalfH - preMapR - 1 * root.scale,
                                r: preMapR
                            })
                        }
                        atomOccupancy.push({ x: ap.x, y: ap.y, halfW: prePillHalfW, halfH: prePillHalfH })
                    }

                    // Given a flagged atom's own canvas position and pill half-extents,
                    // pick the closest-to-original badge center (searching 8 compass
                    // directions across two radial rings, preferring upper-left) that
                    // avoids atom pills, atom-map discs, floating CIP letters, and
                    // previously placed warning hotspots.
                    function pickBadgeCenter(px, py, pillHalfW, pillHalfH, warnR, selfIdx) {
                        const baseDist = Math.max(pillHalfW, pillHalfH) + warnR + 2 * root.scale
                        const radii = [baseDist, baseDist + warnR * 1.8]
                        const angles = [225, 180, 270, 135, 315, 90, 0, 45] // degrees; 225 = up-left (original)
                        let fallback = null
                        for (let ri = 0; ri < radii.length; ri++) {
                            const dist = radii[ri]
                            for (let k = 0; k < angles.length; k++) {
                                const rad = angles[k] * Math.PI / 180
                                const cx = px + dist * Math.cos(rad)
                                const cy = py + dist * Math.sin(rad)
                                if (ri === 0 && k === 0) fallback = { x: cx, y: cy }
                                let collides = false
                                for (let oi = 0; oi < atomOccupancy.length; oi++) {
                                    if (oi === selfIdx) continue
                                    const occ = atomOccupancy[oi]
                                    if (!occ) continue
                                    const cr = Math.min(occ.halfW, occ.halfH)
                                    const qx = Math.max(0, Math.abs(cx - occ.x) - (occ.halfW - cr))
                                    const qy = Math.max(0, Math.abs(cy - occ.y) - (occ.halfH - cr))
                                    const minDist = cr + warnR + 2 * root.scale
                                    if (qx * qx + qy * qy < minDist * minDist) { collides = true; break }
                                }
                                if (!collides) {
                                    for (let di = 0; di < decorObstacles.length; di++) {
                                        const dec = decorObstacles[di]
                                        const ddx = cx - dec.x, ddy = cy - dec.y
                                        const minDist = dec.r + warnR
                                        if (ddx * ddx + ddy * ddy < minDist * minDist) { collides = true; break }
                                    }
                                }
                                if (!collides) {
                                    for (let hi = 0; hi < newHotspots.length; hi++) {
                                        const hs = newHotspots[hi]
                                        const ddx = cx - hs.x, ddy = cy - hs.y
                                        const minDist = hs.r + warnR
                                        if (ddx * ddx + ddy * ddy < minDist * minDist) { collides = true; break }
                                    }
                                }
                                if (!collides) return { x: cx, y: cy }
                            }
                        }
                        return fallback
                    }

                    for (let i = 0; i < canvas.sketch.primitives.atoms.length; i++) {
                        const a = canvas.sketch.primitives.atoms[i]

                        // ── Contracted sgroup node (FG / S&S abbreviation pill) ──────
                        if (a.isSgroup) {
                            const p = canvas.chemToCanvas(a.x, a.y)
                            const isSelected = canvas.sketch.selection.atom_ids && canvas.sketch.selection.atom_ids.indexOf(a.id) >= 0
                            ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                            const tw = root.measureCached(ctx, a.label)
                            const padX = 5 * root.scale
                            const padY = 3 * root.scale
                            const pillW = tw + padX * 2
                            const pillH = fontSize + padY * 2
                            const rx = pillH / 2
                            // Background pill
                            ctx.fillStyle = isSelected ? Theme.canvasSelectedFillColor : Theme.canvasPillFillColor
                            ctx.strokeStyle = isSelected ? Theme.canvasAccentColor : fgColor
                            ctx.lineWidth = Theme.clampStrokeWidth(1.2, root.scale)
                            ctx.beginPath()
                            drawRoundedRect(ctx, p.x - pillW / 2, p.y - pillH / 2, pillW, pillH, rx)
                            ctx.fill()
                            ctx.stroke()
                            // Label text
                            ctx.fillStyle = isSelected ? Theme.canvasAccentColor : fgColor
                            ctx.textAlign = "center"
                            ctx.textBaseline = "middle"
                            ctx.fillText(a.label, p.x, p.y)
                            continue
                        }
                        // ────────────────────────────────────────────────────────────

                        const hasIsotope  = a.isotope && a.isotope > 0
                        const hasRadical  = a.radical && a.radical > 0
                        const hasValence  = a.explicitValence !== undefined && a.explicitValence >= 0
                        const hasH        = (a.implicitHCount || 0) > 0
                        const hasAttachment = a.attachmentPoints && a.attachmentPoints > 0

                        const cipDisplay   = atomCipDisplay(a)

                        // Skip unlabelled carbons
                        const showCarbonByMode = carbonDisplay === "all" || (carbonDisplay === "terminal" && a.degree === 1)
                        if (a.element === "C" && a.charge === 0 && !cipDisplay &&
                                !docShowH && !showCarbonByMode && !hasIsotope && !hasRadical && !hasValence && !hasAttachment) {
                            if (!hasH || a.label === "C") {
                                if (a.aam > 0 || (showCheckBadges && a.checkWarning)) {
                                    const v = canvas.chemToCanvas(a.x, a.y)
                                    if (a.aam > 0) {
                                        const r = Math.max(6, 8 * root.scale)
                                        drawMapBadge(ctx, a.aam, v.x + r, v.y - r - 2 * root.scale, r)
                                    }
                                    if (showCheckBadges && a.checkWarning) {
                                        drawCheckBadge(ctx, v.x, v.y, 2 * root.scale, 2 * root.scale, i, a.checkWarning, newHotspots, pickBadgeCenter)
                                    }
                                }
                                continue
                            }
                        }

                        const p = canvas.chemToCanvas(a.x, a.y)
                        const isSelected = canvas.sketch.selection.atom_ids && canvas.sketch.selection.atom_ids.indexOf(a.id) >= 0

                        const baseElement  = a.element
                        const implicitH    = a.implicitHCount || 0
                        const charge       = a.charge || 0
                        const cipLabel     = cipDisplay
                        const aam          = a.aam || 0
                        const checkWarning = a.checkWarning || ""
                        const hOnLeft      = a.hOnLeft || false

                        // Chiral centers on a plain carbon show only the CIP letter (R/S/E/Z),
                        // not the "C" element symbol -- matches standard skeletal-formula
                        // convention (bare vertex + stereo descriptor, no atom label).
                        const isChiralCarbon = baseElement === "C" && charge === 0 && !hasIsotope &&
                                !hasRadical && !hasValence && !hasAttachment && cipLabel !== "" && !showCarbonByMode

                        if (isChiralCarbon && implicitH === 0 && !docShowH && chiralBondDir[a.id]) {
                            const dir = chiralBondDir[a.id]
                            const perpX = -dir.y, perpY = dir.x
                            const cipFontSize = Math.max(9, 11 * root.scale)
                            ctx.font = "bold " + cipFontSize + "px " + atomFamilyCss
                            const cipW = root.measureCached(ctx, cipLabel)
                            const cipOffset = 10 * root.scale + Math.max(0, (cipW - cipFontSize) * 0.45)
                            ctx.textAlign = "center"
                            ctx.textBaseline = "middle"
                            ctx.fillStyle = Theme.canvasAccentColor
                            ctx.fillText(cipLabel, p.x + perpX * cipOffset, p.y + perpY * cipOffset)
                            if (aam > 0) {
                                const r = Math.max(6, 8 * root.scale)
                                drawMapBadge(ctx, aam, p.x + r, p.y - r - 2 * root.scale, r)
                            }
                            if (showCheckBadges && checkWarning) {
                                drawCheckBadge(ctx, p.x, p.y, 2 * root.scale, 2 * root.scale, i, checkWarning, newHotspots, pickBadgeCenter)
                            }
                            continue
                        }

                        // ── Measure components ──────────────────────────────────────
                        ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                        const elemW = isChiralCarbon ? 0 : root.measureCached(ctx, baseElement)

                        let hText = "", hSubText = ""
                        if (implicitH > 0) {
                            hText = "H"
                            if (implicitH > 1) hSubText = implicitH.toString()
                        }
                        ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                        const hW = hText ? root.measureCached(ctx, hText) : 0
                        ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                        const hSubW = hSubText ? root.measureCached(ctx, hSubText) : 0

                        let chargeText = ""
                        if (charge !== 0) {
                            if      (charge ===  1) chargeText = "+"
                            else if (charge === -1) chargeText = "–"
                            else if (charge >   1)  chargeText = charge + "+"
                            else                    chargeText = Math.abs(charge) + "–"
                        }
                        ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                        const chargeW = chargeText ? root.measureCached(ctx, chargeText) : 0

                        let apText = ""
                        if (hasAttachment) {
                            apText = "*" + a.attachmentPoints
                        }
                        ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                        const apW = apText ? root.measureCached(ctx, apText) : 0

                        const isoText = hasIsotope ? a.isotope.toString() : ""
                        ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                        const isoW = isoText ? root.measureCached(ctx, isoText) : 0

                        const valText = hasValence ? ("(" + a.explicitValence + ")") : ""
                        ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                        const valW = valText ? root.measureCached(ctx, valText) : 0

                        let totalWidth = isoW + elemW + hW + hSubW + chargeW + valW + apW
                        // With other label text present (e.g. the H of a CH stereocentre) the CIP
                        // descriptor floats beside the pill instead of running into it ("HR").
                        const cipFloats = cipLabel !== "" && totalWidth > 0
                        let cipW = 0
                        const cipText = cipFloats ? cipLabel : (isChiralCarbon ? cipLabel : " " + cipLabel)
                        if (cipLabel) {
                            ctx.font = "bold " + subSize + "px " + atomFamilyCss
                            cipW = root.measureCached(ctx, cipText)
                            if (!cipFloats) totalWidth += cipW
                        }

                        // ── Background pill ──────────────────────────────────────────
                        const padX = 4 * root.scale
                        const padY = 4 * root.scale
                        const pillW = totalWidth + padX * 2
                        const pillH = fontSize * 1.1 + padY * 2

                        const marginPadPx = Math.max(0.0, (ds.marginWidthPt !== undefined ? ds.marginWidthPt : 1.6) * ptPx)
                        const knockPad = Math.min(marginPadPx * 0.45, 1.5 * root.scale)
                        const bgRx = totalWidth / 2 + knockPad
                        const bgRy = fontSize * 0.38 + knockPad

                        ctx.fillStyle = Theme.canvasPaperColor
                        ctx.beginPath()
                        ctx.ellipse(p.x, p.y, bgRx, bgRy, 0, 0, Math.PI * 2)
                        ctx.fill()

                        const colorStr = (colorMode === "cpk") ? Theme.getCanvasElementColor(a.element, a.color) : fgColor
                        const textColor = isSelected ? Theme.canvasAccentColor : colorStr

                        // ── Draw label left-to-right ─────────────────────────────────
                        let cx = p.x - totalWidth / 2

                        if (isoText) {
                            ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                            ctx.fillStyle = textColor
                            ctx.textAlign = "left"
                            ctx.textBaseline = "middle"
                            ctx.fillText(isoText, cx, p.y - fontSize * Theme.superscriptOffset)
                            cx += isoW
                        }

                        if (hOnLeft && hText) {
                            ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                            ctx.fillStyle = textColor
                            ctx.textAlign = "left"
                            ctx.textBaseline = "middle"
                            ctx.fillText(hText, cx, p.y)
                            cx += hW
                            if (hSubText) {
                                ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                                ctx.fillText(hSubText, cx, p.y + fontSize * Theme.subscriptOffset)
                                cx += hSubW
                            }
                            if (!isChiralCarbon) {
                                ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                                ctx.fillText(baseElement, cx, p.y)
                            }
                            cx += elemW
                        } else {
                            ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                            ctx.fillStyle = textColor
                            ctx.textAlign = "left"
                            ctx.textBaseline = "middle"
                            if (!isChiralCarbon) {
                                ctx.fillText(baseElement, cx, p.y)
                            }
                            cx += elemW
                            if (hText) {
                                ctx.fillText(hText, cx, p.y)
                                cx += hW
                                if (hSubText) {
                                    ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                                    ctx.fillText(hSubText, cx, p.y + fontSize * Theme.subscriptOffset)
                                    cx += hSubW
                                }
                            }
                        }

                        if (chargeText) {
                            ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                            ctx.fillStyle = textColor
                            ctx.fillText(chargeText, cx, p.y - fontSize * Theme.superscriptOffset)
                            cx += chargeW
                        }

                        if (apText) {
                            ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                            ctx.fillStyle = textColor
                            ctx.fillText(apText, cx, p.y - fontSize * Theme.superscriptOffset)
                            cx += apW
                        }

                        if (valText) {
                            ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                            ctx.fillStyle = isSelected ? Theme.canvasAccentColor : Theme.canvasSecondaryTextColor
                            ctx.fillText(valText, cx, p.y + fontSize * Theme.subscriptOffset)
                            cx += valW
                        }

                        if (cipLabel && !cipFloats) {
                            ctx.font = "bold " + subSize + "px " + atomFamilyCss
                            ctx.fillStyle = Theme.canvasAccentColor
                            ctx.fillText(cipText, cx, p.y)
                            cx += cipW
                        } else if (cipFloats) {
                            const fc = floatingCipCenter(a.id, p.x, p.y, pillW / 2, pillH / 2, cipW)
                            ctx.font = "bold " + subSize + "px " + atomFamilyCss
                            ctx.fillStyle = Theme.canvasAccentColor
                            ctx.textAlign = "center"
                            ctx.textBaseline = "middle"
                            ctx.fillText(cipText, fc.x, fc.y)
                            ctx.textAlign = "left"
                        }

                        // ── Radical dots above pill ──────────────────────────────────
                        if (hasRadical) {
                            const dotR  = Math.max(2, 2.5 * root.scale)
                            const dotY  = p.y - pillH / 2 - dotR - 1 * root.scale
                            ctx.fillStyle = textColor
                            if (a.radical === 102 || a.radical === 1) {
                                // Monoradical: single dot
                                ctx.beginPath()
                                ctx.arc(p.x, dotY, dotR, 0, Math.PI * 2)
                                ctx.fill()
                            } else if (a.radical === 101 || a.radical === 2) {
                                // Singlet diradical: two dots close together (paired)
                                const sep = dotR * 1.8
                                ctx.beginPath()
                                ctx.arc(p.x - sep / 2, dotY, dotR, 0, Math.PI * 2)
                                ctx.fill()
                                ctx.beginPath()
                                ctx.arc(p.x + sep / 2, dotY, dotR, 0, Math.PI * 2)
                                ctx.fill()
                                // Small line connecting them to signal pairing
                                ctx.strokeStyle = textColor
                                ctx.lineWidth = root.scale
                                ctx.beginPath()
                                ctx.moveTo(p.x - sep / 2 + dotR, dotY)
                                ctx.lineTo(p.x + sep / 2 - dotR, dotY)
                                ctx.stroke()
                            } else {
                                // Triplet diradical: two spaced dots
                                const sep = dotR * 4
                                ctx.beginPath()
                                ctx.arc(p.x - sep / 2, dotY, dotR, 0, Math.PI * 2)
                                ctx.fill()
                                ctx.beginPath()
                                ctx.arc(p.x + sep / 2, dotY, dotR, 0, Math.PI * 2)
                                ctx.fill()
                            }
                        }

                        // AAM (atom-atom mapping) number badge — small orange circle above pill
                        if (aam > 0) {
                            const badgeR = Math.max(6, 8 * root.scale)
                            const badgeY = p.y - pillH / 2 - badgeR - 1 * root.scale
                            drawMapBadge(ctx, aam, p.x + pillW / 2 + badgeR, badgeY, badgeR)
                        }

                        // Check warning badge — small red circle with "!", steered away from
                        // overlapping any atom's own label pill (see pickBadgeCenter above).
                        if (showCheckBadges && checkWarning) {
                            drawCheckBadge(ctx, p.x, p.y, pillW / 2, pillH / 2, i, checkWarning, newHotspots, pickBadgeCenter)
                        }
                    }

                    // ── Text annotations ─────────────────────────────────────────────
                    if (canvas.sketch.primitives.texts) {
                        const docFamily = (canvas.sketch.docFontFamily && canvas.sketch.docFontFamily.length > 0)
                            ? canvas.sketch.docFontFamily
                            : Theme.fontFamily
                        const docSize = (canvas.sketch.docFontSize && canvas.sketch.docFontSize > 0)
                            ? canvas.sketch.docFontSize
                            : 10
                        ctx.textAlign = "left"
                        ctx.textBaseline = "top"
                        for (let ti = 0; ti < canvas.sketch.primitives.texts.length; ti++) {
                            const t = canvas.sketch.primitives.texts[ti]
                            if (canvas.isEditingText && canvas.editingTextId === t.id) continue
                            const tp = canvas.chemToCanvas(t.x, t.y)
                            const ox = (canvas.selectedTextId === t.id) ? canvas.textPreviewDx : 0
                            const oy = (canvas.selectedTextId === t.id) ? canvas.textPreviewDy : 0
                            const effFamily = TextFormatting.effectiveFontFamily(t, docFamily, Theme.fontFamily)
                            const effPt = TextFormatting.effectiveFontSizePt(t, docSize)
                            const txFont = Math.max(1, effPt * ptPx)
                            ctx.font = TextFormatting.cssFontString(!!t.bold, !!t.italic, txFont, effFamily)
                            const rawTextColor = (t.color && t.color.length > 0) ? String(t.color) : ""
                            const fillCol = (!rawTextColor || (Theme.darkCanvasActive && Theme.isDefaultBlackColor(rawTextColor)))
                                ? Theme.canvasStrokeColor
                                : rawTextColor
                            ctx.fillStyle = fillCol
                            ctx.strokeStyle = fillCol

                            const txLines = String(t.content).split("\n")
                            let maxW = 0
                            const lineWidths = []
                            for (let li = 0; li < txLines.length; li++) {
                                const lw = root.measureCached(ctx, txLines[li])
                                lineWidths.push(lw)
                                if (lw > maxW) maxW = lw
                            }
                            const align = t.align || "left"
                            for (let li = 0; li < txLines.length; li++) {
                                const lw = lineWidths[li]
                                let lx = tp.x + ox
                                if (align === "center") lx += (maxW - lw) * 0.5
                                else if (align === "right") lx += (maxW - lw)
                                const ly = tp.y + oy + li * txFont * 1.25
                                ctx.fillText(txLines[li], lx, ly)
                                if (t.underline && lw > 0) {
                                    ctx.lineWidth = Math.max(1, txFont * 0.07)
                                    ctx.beginPath()
                                    ctx.moveTo(lx, ly + txFont * 1.08)
                                    ctx.lineTo(lx + lw, ly + txFont * 1.08)
                                    ctx.stroke()
                                }
                            }
                        }
                    }

                    // ── Bracket-around-group annotations ──────────────────────────────
                    if (canvas.sketch.primitives.brackets) {
                        const brPad = (ds.bracketPaddingPt > 0 ? ds.bracketPaddingPt : 3.0) * ptPx
                        const brLipRatio = (ds.bracketLipRatio > 0 ? ds.bracketLipRatio : 0.15)
                        ctx.strokeStyle = fgColor
                        ctx.lineWidth = Theme.clampStrokeWidth((ds.lineWidthPt > 0 ? ds.lineWidthPt : 0.6) * ptPx, 1.0)
                        for (let bi = 0; bi < canvas.sketch.primitives.brackets.length; bi++) {
                            const br = canvas.sketch.primitives.brackets[bi]
                            const topLeft = canvas.chemToCanvas(br.minX, br.minY)
                            const bottomRight = canvas.chemToCanvas(br.maxX, br.maxY)
                            const left = Math.min(topLeft.x, bottomRight.x) - brPad
                            const right = Math.max(topLeft.x, bottomRight.x) + brPad
                            const top = Math.min(topLeft.y, bottomRight.y) - brPad
                            const bottom = Math.max(topLeft.y, bottomRight.y) + brPad
                            const tick = Math.max(3 * root.scale, Math.min((right - left) * 0.45, (bottom - top) * brLipRatio))

                            ctx.beginPath()
                            ctx.moveTo(left + tick, top)
                            ctx.lineTo(left, top)
                            ctx.lineTo(left, bottom)
                            ctx.lineTo(left + tick, bottom)
                            ctx.stroke()

                            ctx.beginPath()
                            ctx.moveTo(right - tick, top)
                            ctx.lineTo(right, top)
                            ctx.lineTo(right, bottom)
                            ctx.lineTo(right - tick, bottom)
                            ctx.stroke()
                        }
                    }
                    // Bond CIP labels
                    if (showStereo && canvas.sketch.primitives.bonds && canvas.sketch.primitives.atomsById) {
                        const bondsList = canvas.sketch.primitives.bonds
                        for (let bi = 0; bi < bondsList.length; bi++) {
                            const bb = bondsList[bi]
                            if (!bb.cipLabel) continue

                            const beginA = canvas.sketch.primitives.atomsById[bb.begin.toString()]
                            const endA = canvas.sketch.primitives.atomsById[bb.end.toString()]
                            if (!beginA || !endA) continue

                            const p1 = canvas.chemToCanvas(beginA.x, beginA.y)
                            const p2 = canvas.chemToCanvas(endA.x, endA.y)

                            const midX = (p1.x + p2.x) / 2
                            const midY = (p1.y + p2.y) / 2

                            const bdx = p2.x - p1.x
                            const bdy = p2.y - p1.y
                            const blen = Math.sqrt(bdx * bdx + bdy * bdy)
                            if (blen === 0) continue

                            const dirX = bdx / blen
                            const dirY = bdy / blen
                            const perpX = -dirY
                            const perpY = dirX

                            const cipFontSize = Math.max(9, 11 * root.scale)
                            const cipOffset = 10 * root.scale

                            ctx.font = "bold " + cipFontSize + "px " + Theme.fontFamilyCss
                            ctx.textAlign = "center"
                            ctx.textBaseline = "middle"
                            ctx.fillStyle = Theme.canvasAccentColor
                            ctx.fillText(bb.cipLabel, midX + perpX * cipOffset, midY + perpY * cipOffset)
                        }
                    }

                    // Images
                    if (canvas.sketch.primitives.images) {
                        for (let ii = 0; ii < canvas.sketch.primitives.images.length; ii++) {
                            const imgNode = canvas.sketch.primitives.images[ii]
                            let tp = canvas.chemToCanvas(imgNode.x, imgNode.y)
                            let pixelW = imgNode.w * canvas.chemScale
                            let pixelH = imgNode.h * canvas.chemScale

                            if (canvas.selectedImageId === imgNode.id) {
                                const ma = canvas.mouseArea
                                if (ma && ma.resizingSelection) {
                                    const ax = ma.resizeAnchorCanvasX
                                    const ay = ma.resizeAnchorCanvasY
                                    const x1 = ax + (tp.x - ax) * ma.currentResizeFactor
                                    const y1 = ay + (tp.y - ay) * ma.currentResizeFactor
                                    const x2 = ax + (tp.x + pixelW - ax) * ma.currentResizeFactor
                                    const y2 = ay + (tp.y + pixelH - ay) * ma.currentResizeFactor
                                    tp = Qt.point(Math.min(x1, x2), Math.min(y1, y2))
                                    pixelW = Math.abs(x2 - x1)
                                    pixelH = Math.abs(y2 - y1)
                                } else if (ma && ma.movingImage) {
                                    const dx = ma.mouseX - ma.pressX
                                    const dy = ma.mouseY - ma.pressY
                                    tp = Qt.point(tp.x + dx, tp.y + dy)
                                }
                            }

                            const imgItem = imageRepeater.itemAt(ii)
                            if (imgItem && imgItem.status === Image.Ready) {
                                ctx.drawImage(imgItem, tp.x, tp.y, pixelW, pixelH)
                            }
                        }
                    }
                }

                Connections {
                    target: Theme
                    function onCpkColorsEnabledChanged() { labelCanvas.requestPaint() }
                }

                Connections {
                    target: canvas ? canvas.sketch : null
                    function onDrawingStyleChanged() {
                        root._measureCache = ({})
                        labelCanvas.requestPaint()
                    }
                }

                // Throttles label repaints during a pan to ~one per frame, matching MoleculeLayer's
                // panCoalesce, so atom labels, text, brackets and images move with the bonds instead
                // of staying behind until the pan ends.
                Timer {
                    id: labelPanCoalesce
                    interval: 16
                    repeat: false
                    onTriggered: labelCanvas.requestPaint()
                }

                function _onOffsetChanged() {
                    if (canvas && canvas._panningActive) {
                        if (!labelPanCoalesce.running) labelPanCoalesce.start()
                    } else {
                        labelCanvas.requestPaint()
                    }
                }

                Connections {
                    target: root
                    function onRenderVersionChanged() { labelCanvas.requestPaint() }
                    function onScaleChanged()         { labelCanvas.requestPaint() }
                    function onOffsetXChanged()        { labelCanvas._onOffsetChanged() }
                    function onOffsetYChanged()        { labelCanvas._onOffsetChanged() }
                }
            }
        }
    }

    function _requestCanvasPaint() {
        const c = labelCanvasLoader.item as Canvas
        if (c) c.requestPaint()
    }

    Repeater {
        id: imageRepeater
        model: canvas && canvas.sketch && canvas.sketch.primitives ? (canvas.sketch.primitives.images || []) : []
        Image {
            visible: false
            source: modelData.bitmap
            onStatusChanged: {
                if (status === Image.Ready)
                    root._requestCanvasPaint()
                else if (status === Image.Error)
                    console.warn("Failed to load embedded image:", modelData.bitmap ? modelData.bitmap.substring(0, 40) : "")
            }
        }
    }

    // Check-warning badge hover. ChemCanvas's own hover-enabled MouseArea sits above this
    // layer and takes every hover event, so a MouseArea here never received
    // onPositionChanged and the tooltip never showed. ChemCanvas forwards the pointer
    // position instead (both layers fill the same parent, so coordinates match).
    property bool _hoverActive: false
    property real _hoverX: 0
    property real _hoverY: 0

    function _recheckCheckWarningHover() {
        if (!_alive) return
        if (_hoverActive) updateCheckWarningHover(_hoverX, _hoverY)
        else checkWarningTip.visible = false
    }

    // Deferred post-paint hover re-check. A child Timer stopped on destruction rather
    // than Qt.callLater, so a re-check queued by the last paint never runs after the
    // layer's QML context is torn down when its tab closes.
    property bool _alive: true
    Timer {
        id: hoverRecheckTimer
        interval: 0
        repeat: false
        onTriggered: root._recheckCheckWarningHover()
    }
    Component.onDestruction: {
        _alive = false
        hoverRecheckTimer.stop()
    }

    function updateCheckWarningHover(px, py) {
        _hoverActive = true
        _hoverX = px
        _hoverY = py
        const spots = root.checkWarningHotspots
        let hit = null
        for (let i = 0; i < spots.length; i++) {
            const s = spots[i]
            const dx = px - s.x, dy = py - s.y
            if (dx * dx + dy * dy <= s.r * s.r) { hit = s; break }
        }
        if (hit) {
            checkWarningTip.text = hit.text
            checkWarningTip.x = px + 8
            checkWarningTip.y = py + 8
            checkWarningTip.visible = true
        } else {
            checkWarningTip.visible = false
        }
    }

    function hideCheckWarningTip() {
        _hoverActive = false
        checkWarningTip.visible = false
    }

    ToolTip {
        id: checkWarningTip
        visible: false
        timeout: -1
    }

    Connections {
        target: Theme
        function onDarkCanvasActiveChanged() { root._requestCanvasPaint() }
        function onIsDarkChanged() { root._requestCanvasPaint() }
    }
}
