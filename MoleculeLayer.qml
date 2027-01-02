import QtQuick
import Sketch.App

Item {
    id: root
    anchors.fill: parent

    property real scale: 1.0
    property real offsetX: 0
    property real offsetY: 0
    property real bondLength: 40
    property Item canvas
    property int renderVersion: 0

    // Shared with LabelLayer's label-retraction measurements: caches ctx.measureText
    // by (font, text) since results don't change unless the font string does.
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
        id: paintCanvasLoader
        anchors.fill: parent
        active: root.visible
        sourceComponent: Component {
            Canvas {
                id: paintCanvas
                Component.onCompleted: requestPaint()
                anchors.fill: parent
                // Item.antialiasing defaults to false; Context2D uses it as the QPainter
                // antialiasing hint, so without it all strokes render aliased.
                antialiasing: true

                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
        
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)

                    if (!canvas) return

                    if (!canvas || !canvas.sketch || !canvas.sketch.primitives || !canvas.sketch.primitives.bonds || !canvas.sketch.primitives.atoms) return

                    // Atoms with their own outgoing wedge/hash bond get their CIP label drawn
                    // beside that bond (LabelLayer.qml), not centered on the vertex -- so
                    // none of their bonds need retraction for it. Mirrors LabelLayer.qml's
                    // chiralBondDir pre-pass (the stereocenter is always the begin end).
                    const chiralBesideBondAtoms = {}
                    for (let sbi = 0; sbi < canvas.sketch.primitives.bonds.length; sbi++) {
                        const sbb = canvas.sketch.primitives.bonds[sbi]
                        if (sbb.stereo === 1 || sbb.stereo === 6) chiralBesideBondAtoms[sbb.begin] = true
                    }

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
                    const atomBold = !!ds.atomFontBold
                    const atomFontWeight = atomBold ? "bold " : ""
                    const showStereo = (ds.showStereoLabels !== false)
                    const showCheckBadges = (ds.showCheckWarningBadges !== false)
                    const checkStereoEnabled = AppPreferencesService.checkStereo
                    const bondLineW = Theme.clampStrokeWidth((ds.lineWidthPt > 0 ? ds.lineWidthPt : 0.6) * ptPx, 1.0)
                    const boldHalfW = (ds.boldWidthPt > 0 ? ds.boldWidthPt : 2.0) * ptPx
                    const bondSpacingPct = (ds.bondSpacingPct > 0 ? ds.bondSpacingPct : 18.0)
                    const hashSpacingPx = Math.max(2.0, (ds.hashSpacingPt > 0 ? ds.hashSpacingPt : 2.5) * ptPx)
                    const marginPadPx = Math.max(0.0, (ds.marginWidthPt !== undefined ? ds.marginWidthPt : 1.6) * ptPx)
                    const arrowHeadLenPx = Math.max(4.0, (ds.arrowHeadLengthPt > 0 ? ds.arrowHeadLengthPt : 4.5) * ptPx)
                    const arrowHeadHalfWPx = Math.max(2.0, (ds.arrowHeadWidthPt > 0 ? ds.arrowHeadWidthPt : 2.2) * ptPx)
                    const defaultArrowStyle = ds.arrowHeadStyle || "filled"
                    const plusFontPx = Math.max(10, Math.round((ds.rxnPlusSizePt > 0 ? ds.rxnPlusSizePt : 4.5) * 2.0 * ptPx * 1.4))

                    function atomHasLabel(a) {
                        if (!a) return false
                        if (a.isSgroup) return true
                        if (a.element !== "C") return true
                        if (a.charge !== 0) return true
                        if (showStereo) {
                            const enhGroup = (a.stereoType === 2 || a.stereoType === 3) ? (a.stereoLabel || "") : ""
                            const cipDisplay = (a.cipLabel && enhGroup) ? (a.cipLabel + " " + enhGroup) : (a.cipLabel || enhGroup)
                            if (cipDisplay !== "") return true
                        }
                        if (docShowH) return true
                        if (carbonDisplay === "all" || (carbonDisplay === "terminal" && a.degree === 1)) return true
                        if (a.isotope && a.isotope > 0) return true
                        if (a.radical && a.radical > 0) return true
                        if (a.explicitValence !== undefined && a.explicitValence >= 0) return true
                        if (a.attachmentPoints && a.attachmentPoints > 0) return true
                        return false
                    }

                    function getLabelRetraction(a, fontSize, ux, dirY) {
                        if (!atomHasLabel(a)) return 0
                        ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                        const absUx = Math.abs(ux)
                        const absUy = Math.abs(dirY)
                        if (a.isSgroup) {
                            const hw = (root.measureCached(ctx, a.label) / 2) + 5 * root.scale + marginPadPx
                            const hh = (fontSize / 2) + 3 * root.scale + marginPadPx
                            const tx = absUx > 1e-6 ? (hw / absUx) : 1e9
                            const ty = absUy > 1e-6 ? (hh / absUy) : 1e9
                            return Math.min(tx, ty)
                        }
                        const enhGroup = showStereo && (a.stereoType === 2 || a.stereoType === 3) ? (a.stereoLabel || "") : ""
                        const cipDisplay = showStereo ? ((a.cipLabel && enhGroup) ? (a.cipLabel + " " + enhGroup) : (a.cipLabel || enhGroup)) : ""
                        const carbonForced = (carbonDisplay === "all" || (carbonDisplay === "terminal" && a.degree === 1))
                        const implicitH = a.implicitHCount || 0
                        const isChiralCarbon = a.element === "C" && (a.charge || 0) === 0 &&
                                !(a.isotope > 0) && !(a.radical > 0) &&
                                !(a.explicitValence !== undefined && a.explicitValence >= 0) &&
                                !(a.attachmentPoints > 0) && cipDisplay !== "" && !carbonForced
                        if (isChiralCarbon && implicitH === 0 && !docShowH &&
                                chiralBesideBondAtoms[a.id]) {
                            return 0
                        }
                        const subSize = Math.max(1, fontSize * 0.72)
                        const superSize = Math.max(1, fontSize * 0.72)
                        let halfW = 0
                        if (!isChiralCarbon) {
                            ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                            halfW += root.measureCached(ctx, a.element || a.label || "") / 2
                            if (implicitH > 0) {
                                halfW += root.measureCached(ctx, "H") / 2
                                if (implicitH > 1) {
                                    ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                                    halfW += root.measureCached(ctx, implicitH.toString()) / 2
                                }
                            }
                            if (a.isotope && a.isotope > 0) {
                                ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                                halfW += root.measureCached(ctx, a.isotope.toString()) / 2
                            }
                            if (a.charge && a.charge !== 0) {
                                const chg = a.charge
                                const chgTxt = chg === 1 ? "+" : (chg === -1 ? "–" : (chg > 1 ? chg + "+" : Math.abs(chg) + "–"))
                                ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                                halfW += root.measureCached(ctx, chgTxt) / 2
                            }
                            if (a.explicitValence !== undefined && a.explicitValence >= 0) {
                                ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                                halfW += root.measureCached(ctx, "(" + a.explicitValence + ")") / 2
                            }
                            if (a.attachmentPoints && a.attachmentPoints > 0) {
                                ctx.font = atomFontWeight + superSize + "px " + atomFamilyCss
                                halfW += root.measureCached(ctx, "*" + a.attachmentPoints) / 2
                            }
                        } else if (implicitH > 0) {
                            ctx.font = atomFontWeight + fontSize + "px " + atomFamilyCss
                            halfW += root.measureCached(ctx, "H") / 2
                            if (implicitH > 1) {
                                ctx.font = atomFontWeight + subSize + "px " + atomFamilyCss
                                halfW += root.measureCached(ctx, implicitH.toString()) / 2
                            }
                        }
                        const hasNonCipLabel = !isChiralCarbon || implicitH > 0
                        const cipFloats = cipDisplay !== "" && hasNonCipLabel
                        if (cipDisplay !== "" && !cipFloats) {
                            ctx.font = "bold " + subSize + "px " + atomFamilyCss
                            halfW += root.measureCached(ctx, isChiralCarbon ? cipDisplay : " " + cipDisplay) / 2
                        }
                        let halfH = fontSize * 0.38
                        if (dirY > 0 && (implicitH > 1 || (a.explicitValence !== undefined && a.explicitValence >= 0))) {
                            halfH = Math.max(halfH, fontSize * (Theme.subscriptOffset + 0.72 * 0.38))
                        }
                        if (dirY < 0 && (a.isotope > 0 || !!a.charge || a.attachmentPoints > 0)) {
                            halfH = Math.max(halfH, fontSize * (Theme.superscriptOffset + 0.72 * 0.38))
                        }
                        const hw = halfW + marginPadPx
                        const hh = halfH + marginPadPx
                        const tx = absUx > 1e-6 ? (hw / absUx) : 1e9
                        const ty = absUy > 1e-6 ? (hh / absUy) : 1e9
                        return Math.min(tx, ty)
                    }

                    // Must match LabelLayer's atom font (physical pt via ptToCanvasPx) so bond
                    // retraction tracks the drawn label size.
                    const fontSize = Math.max(1, Math.min(400, atomPt * ptPx))

                    // 1. Draw Bonds
                    ctx.lineCap = "round"
                    ctx.lineJoin = "round"
                    for (let i = 0; i < canvas.sketch.primitives.bonds.length; i++) {
                        const b = canvas.sketch.primitives.bonds[i]
                        const a1 = canvas.sketch.primitives.atomsById[b.begin.toString()]
                        const a2 = canvas.sketch.primitives.atomsById[b.end.toString()]
                        if (!a1 || !a2) continue

                        const rawP1 = canvas.chemToCanvas(a1.x, a1.y)
                        const rawP2 = canvas.chemToCanvas(a2.x, a2.y)
                        let p1 = rawP1
                        let p2 = rawP2

                        const isSelected = canvas.sketch.selection.bond_ids && canvas.sketch.selection.bond_ids.indexOf(b.id) >= 0
                        const warnBond = showCheckBadges && ((checkStereoEnabled && b.invalidStereo) || b.checkWarning)
                        ctx.strokeStyle = isSelected ? Theme.canvasAccentColor : (warnBond ? Theme.error : fgColor)

                        // --- Bond Retraction ---
                        // Shorten bond endpoints if atom has a visible label
                        const dx_full = rawP2.x - rawP1.x
                        const dy_full = rawP2.y - rawP1.y
                        const bondLen = Math.sqrt(dx_full * dx_full + dy_full * dy_full)
                        let t0 = 0
                        let t1 = 0

                        if (bondLen > 0) {
                            const ux = dx_full / bondLen
                            const uy = dy_full / bondLen

                            let retract1 = getLabelRetraction(a1, fontSize, ux, uy)
                            let retract2 = getLabelRetraction(a2, fontSize, ux, -uy)
                            // Cap combined retraction so a bond between two labeled atoms (e.g. a
                            // CIP-labeled stereocenter next to a multi-character halogen symbol)
                            // never fully vanishes -- always leave at least 40% of the bond visible,
                            // scaling both ends down proportionally so neither pill's clearance is
                            // favored over the other's.
                            const maxTotalRetract = bondLen * 0.6
                            const totalRetract = retract1 + retract2
                            if (totalRetract > maxTotalRetract) {
                                const factor = maxTotalRetract / totalRetract
                                retract1 *= factor
                                retract2 *= factor
                            }

                            t0 = retract1 / bondLen
                            t1 = retract2 / bondLen
                            if (retract1 > 0) {
                                p1 = { x: rawP1.x + dx_full * t0, y: rawP1.y + dy_full * t0 }
                            }
                            if (retract2 > 0) {
                                p2 = { x: rawP2.x - dx_full * t1, y: rawP2.y - dy_full * t1 }
                            }
                        }

                        if (b.type === 1) {
                            if (b.stereo === 1) {
                                // UP / Wedge
                                const dx = p2.x - p1.x
                                const dy = p2.y - p1.y
                                const len = Math.sqrt(dx * dx + dy * dy)
                                const w = Math.min(boldHalfW, 0.4 * len)
                                const nx = len > 0 ? (dy / len) * w : 0
                                const ny = len > 0 ? (-dx / len) * w : 0
                                ctx.fillStyle = ctx.strokeStyle
                                ctx.beginPath()
                                ctx.moveTo(p1.x, p1.y)
                                ctx.lineTo(p2.x + nx, p2.y + ny)
                                ctx.lineTo(p2.x - nx, p2.y - ny)
                                ctx.closePath()
                                ctx.fill()
                            } else if (b.stereo === 6) {
                                // DOWN / Dash (Hashed Wedge)
                                const dx = p2.x - p1.x
                                const dy = p2.y - p1.y
                                const len = Math.sqrt(dx * dx + dy * dy)
                                const maxW = Math.min(boldHalfW, 0.4 * len)
                                const numHashes = Math.max(2, Math.min(200, Math.round(len / hashSpacingPx)))
                                ctx.lineWidth = bondLineW
                                ctx.beginPath()
                                for (let j = 1; j <= numHashes; j++) {
                                    let t = j / numHashes
                                    let cx = p1.x + dx * t
                                    let cy = p1.y + dy * t
                                    let hw = t * maxW
                                    let hnx = len > 0 ? (dy / len) * hw : 0
                                    let hny = len > 0 ? (-dx / len) * hw : 0
                                    ctx.moveTo(cx + hnx, cy + hny)
                                    ctx.lineTo(cx - hnx, cy - hny)
                                }
                                ctx.stroke()
                            } else if (b.stereo === 4 || b.stereo === 3) {
                                // Wavy / UP_DOWN — smooth quadratic curves
                                ctx.lineWidth = bondLineW
                                ctx.beginPath()
                                ctx.moveTo(p1.x, p1.y)
                                const dx = p2.x - p1.x
                                const dy = p2.y - p1.y
                                const len = Math.sqrt(dx * dx + dy * dy)
                                const numWaves = Math.max(2, Math.floor(len / Theme.clampDim(Theme.wavyWaveSpacing, root.scale)))
                                const amp = Math.max(0.5, 1.44 * ptPx)
                                const nx = len > 0 ? (dy / len) * amp : 0
                                const ny = len > 0 ? (-dx / len) * amp : 0
                                const seg = 1 / numWaves
                                for (let j = 0; j < numWaves; j++) {
                                    const t0 = j * seg
                                    const t1 = (j + 1) * seg
                                    const tMid = (t0 + t1) / 2
                                    const sign = (j % 2 === 0) ? 1 : -1
                                    const cpx = p1.x + dx * tMid + nx * sign
                                    const cpy = p1.y + dy * tMid + ny * sign
                                    const ex = p1.x + dx * t1
                                    const ey = p1.y + dy * t1
                                    ctx.quadraticCurveTo(cpx, cpy, ex, ey)
                                }
                                ctx.lineTo(p2.x, p2.y)
                                ctx.stroke()
                            } else {
                                // Regular single bond
                                ctx.lineWidth = bondLineW
                                ctx.beginPath()
                                ctx.moveTo(p1.x, p1.y)
                                ctx.lineTo(p2.x, p2.y)
                                ctx.stroke()
                            }
                        } else {
                            // --- Ring-Aware Double Bond Offset ---
                            let nx, ny
                            const dxb = p2.x - p1.x
                            const dyb = p2.y - p1.y
                            const lenb = Math.sqrt(dxb * dxb + dyb * dyb)
                            const spacing = Math.max(0.5, (bondSpacingPct / 100.0) * canvas.docBondLength * canvas.chemScale)

                            if (b.ringCenterX !== undefined && b.ringCenterY !== undefined) {
                                // Bond is in a ring: offset toward the ring center
                                const ringC = canvas.chemToCanvas(b.ringCenterX, b.ringCenterY)
                                const midX = (p1.x + p2.x) / 2
                                const midY = (p1.y + p2.y) / 2
                                // Perpendicular to bond
                                const perpX = lenb > 0 ? -(dyb / lenb) : 0
                                const perpY = lenb > 0 ? (dxb / lenb) : 0
                                // Determine which side the ring center is on
                                const toRingX = ringC.x - midX
                                const toRingY = ringC.y - midY
                                const dot = toRingX * perpX + toRingY * perpY
                                const sign = dot >= 0 ? 1 : -1
                                nx = perpX * spacing * sign
                                ny = perpY * spacing * sign
                            } else {
                                // Not in a ring: default perpendicular offset
                                const perpLen = lenb > 0 ? lenb : 1
                                nx = lenb > 0 ? (-(dyb) / perpLen) * spacing : 0
                                ny = lenb > 0 ? ((dxb) / perpLen) * spacing : 0
                            }

                            if (b.type === 2) {
                                ctx.lineWidth = bondLineW
                                // Main bond line
                                ctx.beginPath()
                                ctx.moveTo(p1.x, p1.y)
                                ctx.lineTo(p2.x, p2.y)
                                ctx.stroke()

                                let innerT0 = Math.max(t0, 0.15)
                                let innerT1 = Math.max(t1, 0.15)
                                if (innerT0 + innerT1 >= 0.85) {
                                    innerT0 = t0
                                    innerT1 = t1
                                }
                                ctx.beginPath()
                                ctx.moveTo(rawP1.x + dx_full * innerT0 + nx, rawP1.y + dy_full * innerT0 + ny)
                                ctx.lineTo(rawP1.x + dx_full * (1.0 - innerT1) + nx, rawP1.y + dy_full * (1.0 - innerT1) + ny)
                                ctx.stroke()
                            } else if (b.type === 3) {
                                ctx.lineWidth = bondLineW
                                ctx.beginPath()
                                ctx.moveTo(p1.x + nx, p1.y + ny)
                                ctx.lineTo(p2.x + nx, p2.y + ny)
                                ctx.moveTo(p1.x - nx, p1.y - ny)
                                ctx.lineTo(p2.x - nx, p2.y - ny)
                                ctx.stroke()

                                ctx.beginPath()
                                ctx.moveTo(p1.x, p1.y)
                                ctx.lineTo(p2.x, p2.y)
                                ctx.stroke()
                            } else if (b.type === 4) {
                                ctx.lineWidth = bondLineW
                                ctx.beginPath()
                                ctx.moveTo(p1.x, p1.y)
                                ctx.lineTo(p2.x, p2.y)
                                ctx.stroke()
                            }
                        }

                        // E/Z CIP descriptor is rendered by LabelLayer.qml to avoid duplicate shifted labels.

                        // Reacting-center mark, offset perpendicular from the bond midpoint on the opposite side
                        // from the CIP descriptor (same midpoint/perpendicular math, negated offset).
                        if (b.reactingCenterStatus && b.reactingCenterStatus !== 0) {
                            const rcMidX = (p1.x + p2.x) / 2
                            const rcMidY = (p1.y + p2.y) / 2
                            const rcDx = p2.x - p1.x
                            const rcDy = p2.y - p1.y
                            const rcLen = Math.sqrt(rcDx * rcDx + rcDy * rcDy)
                            const rcPerpX = rcLen > 0 ? -(rcDy / rcLen) : 0
                            const rcPerpY = rcLen > 0 ? (rcDx / rcLen) : 0
                            const rcFontSize = Math.max(9, 11 * root.scale)
                            const rcOffset = -10 * root.scale
                            let rcLabel = ""
                            // Bitwise per the MDL reacting-center enum: 4=MADE_OR_BROKEN, 8=ORDER_CHANGED,
                            // 12=MADE_OR_BROKEN_AND_CHANGED (4|8), 1=CENTER, 2=UNCHANGED. UNCHANGED (2) alone is
                            // deliberately not shown - "confirmed unchanged" is not interesting to flag visually.
                            if ((b.reactingCenterStatus & 4) && (b.reactingCenterStatus & 8)) rcLabel = "\u00B1\u0394"
                            else if (b.reactingCenterStatus & 4) rcLabel = "\u00B1"
                            else if (b.reactingCenterStatus & 8) rcLabel = "\u0394"
                            else if (b.reactingCenterStatus === 1) rcLabel = "*"
                            if (rcLabel) {
                                ctx.font = "bold " + rcFontSize + "px " + Theme.fontFamilyCss
                                ctx.textAlign = "center"
                                ctx.textBaseline = "middle"
                                ctx.fillStyle = Theme.canvasReactingCenterColor
                                ctx.fillText(rcLabel, rcMidX + rcPerpX * rcOffset, rcMidY + rcPerpY * rcOffset)
                            }
                        }
                    }

                    // 1b. Aromatic ring circles
                    if (canvas.sketch.primitives.rings) {
                        ctx.strokeStyle = fgColor
                        ctx.lineWidth = Theme.clampStrokeWidth((ds.lineWidthPt > 0 ? ds.lineWidthPt : 0.6) * ptPx * 0.7, 1.0)
                        for (let ri = 0; ri < canvas.sketch.primitives.rings.length; ri++) {
                            const ring = canvas.sketch.primitives.rings[ri]
                            if (!ring.hasBondType4) continue
                            const rc = canvas.chemToCanvas(ring.x, ring.y)
                            const rPix = ring.radius * root.scale * root.bondLength
                            ctx.beginPath()
                            ctx.arc(rc.x, rc.y, rPix * 0.65, 0, Math.PI * 2)
                            ctx.stroke()
                        }
                    }

                    // 2. Draw Reaction Arrows (mode-dispatched)
                    if (canvas.sketch.primitives.rxnArrows) {
                        // Helper: filled triangular arrowhead at (tipX,tipY) pointing along `angle`
                        // with independent axial length `len` and perpendicular half-width `halfW`
                        // (matches RenderScene.cpp's arrowheadPolygon).
                        function drawFilledHead(tipX, tipY, angle, len, halfW) {
                            const ux = Math.cos(angle), uy = Math.sin(angle)
                            const bx = tipX - ux * len, by = tipY - uy * len
                            const px = -uy * halfW, py = ux * halfW
                            ctx.beginPath()
                            ctx.moveTo(tipX, tipY)
                            ctx.lineTo(bx + px, by + py)
                            ctx.lineTo(bx - px, by - py)
                            ctx.closePath()
                            ctx.fill()
                        }
                        // Helper: open V arrowhead at (tipX,tipY) pointing along `angle`
                        function drawOpenHead(tipX, tipY, angle, len, halfW) {
                            const ux = Math.cos(angle), uy = Math.sin(angle)
                            const bx = tipX - ux * len, by = tipY - uy * len
                            const px = -uy * halfW, py = ux * halfW
                            ctx.beginPath()
                            ctx.moveTo(bx + px, by + py)
                            ctx.lineTo(tipX, tipY)
                            ctx.lineTo(bx - px, by - py)
                            ctx.stroke()
                        }
                        // Helper: draw centered horizontal text at (x,y) with given font size
                        function drawCondText(text, x, y, fontSize) {
                            if (!text || text.length === 0) return
                            ctx.font = "italic " + fontSize + "px " + Theme.fontDisplayCss
                            ctx.textAlign = "center"
                            ctx.textBaseline = "middle"
                            ctx.fillStyle = Theme.canvasStrokeColor
                            ctx.fillText(text, x, y)
                        }

                        for (let i = 0; i < canvas.sketch.primitives.rxnArrows.length; ++i) {
                            const ar = canvas.sketch.primitives.rxnArrows[i]
                            const a1 = canvas.chemToCanvas(ar.p1.x, ar.p1.y)
                            const a2 = canvas.chemToCanvas(ar.p2.x, ar.p2.y)
                            const angle = Math.atan2(a2.y - a1.y, a2.x - a1.x)
                            const headLen = arrowHeadLenPx
                            const headW = arrowHeadHalfWPx
                            const shaftW = bondLineW
                            const mode = ar.mode || (defaultArrowStyle === "filled" ? "filled-triangle" : (defaultArrowStyle === "open" ? "hollow-triangle" : "open-angle"))

                            ctx.strokeStyle = fgColor
                            ctx.fillStyle = fgColor
                            ctx.lineWidth = shaftW
                            ctx.lineCap = "round"

                            if (mode === "curved-mechanism") {
                                // Curved quadratic shaft + open arrowhead at end (synthesizes upward arc if curvature is unset)
                                const dxArc = a2.x - a1.x
                                const dyArc = a2.y - a1.y
                                const ctrl = ar.curvature
                                    ? canvas.chemToCanvas(ar.curvature.x, ar.curvature.y)
                                    : { x: (a1.x + a2.x) * 0.5 + dyArc * 0.38, y: (a1.y + a2.y) * 0.5 - dxArc * 0.38 }
                                ctx.beginPath()
                                ctx.moveTo(a1.x, a1.y)
                                ctx.quadraticCurveTo(ctrl.x, ctrl.y, a2.x, a2.y)
                                ctx.stroke()
                                // Tangent angle at end ≈ direction from control to end
                                const endAngle = Math.atan2(a2.y - ctrl.y, a2.x - ctrl.x)
                                ctx.lineWidth = shaftW
                                drawOpenHead(a2.x, a2.y, endAngle, headLen, headW)
                            } else if (mode === "equilibrium-FF") {
                                // Two filled half-heads at both ends, shortened shaft
                                ctx.beginPath()
                                ctx.moveTo(a1.x + headLen * 0.6 * Math.cos(angle), a1.y + headLen * 0.6 * Math.sin(angle))
                                ctx.lineTo(a2.x - headLen * 0.6 * Math.cos(angle), a2.y - headLen * 0.6 * Math.sin(angle))
                                ctx.stroke()
                                drawFilledHead(a1.x, a1.y, angle + Math.PI, headLen * 0.8, headW * 0.8)
                                drawFilledHead(a2.x, a2.y, angle, headLen * 0.8, headW * 0.8)
                            } else if (mode === "equilibrium-FH") {
                                // Filled head at end, open half-head at start
                                ctx.beginPath()
                                ctx.moveTo(a1.x + headLen * 0.6 * Math.cos(angle), a1.y + headLen * 0.6 * Math.sin(angle))
                                ctx.lineTo(a2.x - headLen * 0.6 * Math.cos(angle), a2.y - headLen * 0.6 * Math.sin(angle))
                                ctx.stroke()
                                drawOpenHead(a1.x, a1.y, angle + Math.PI, headLen * 0.8, headW * 0.8)
                                drawFilledHead(a2.x, a2.y, angle, headLen, headW)
                            } else if (mode === "retrosynthetic") {
                                // Filled triangle at end + crossbar near tail
                                ctx.beginPath()
                                ctx.moveTo(a1.x, a1.y)
                                ctx.lineTo(a2.x - headLen * Math.cos(angle), a2.y - headLen * Math.sin(angle))
                                ctx.stroke()
                                drawFilledHead(a2.x, a2.y, angle, headLen, headW)
                                // Crossbar perpendicular to shaft, ~25% from tail
                                const barT = 0.25
                                const bx = a1.x + (a2.x - a1.x) * barT
                                const by = a1.y + (a2.y - a1.y) * barT
                                const barHalf = headW * 1.5
                                ctx.beginPath()
                                ctx.moveTo(bx + barHalf * Math.cos(angle + Math.PI / 2), by + barHalf * Math.sin(angle + Math.PI / 2))
                                ctx.lineTo(bx - barHalf * Math.cos(angle + Math.PI / 2), by - barHalf * Math.sin(angle + Math.PI / 2))
                                ctx.stroke()
                            } else if (mode === "open-angle") {
                                // Open V arrowhead at end (no fill)
                                ctx.beginPath()
                                ctx.moveTo(a1.x, a1.y)
                                ctx.lineTo(a2.x - headLen * 0.6 * Math.cos(angle), a2.y - headLen * 0.6 * Math.sin(angle))
                                ctx.stroke()
                                drawOpenHead(a2.x, a2.y, angle, headLen, headW)
                            } else if (mode === "hollow-triangle") {
                                // Hollow closed triangle arrowhead at end; shaft stops at triangle base
                                const ux = Math.cos(angle), uy = Math.sin(angle)
                                const bx = a2.x - ux * headLen, by = a2.y - uy * headLen
                                const px = -uy * headW, py = ux * headW
                                ctx.beginPath()
                                ctx.moveTo(a1.x, a1.y)
                                ctx.lineTo(bx, by)
                                ctx.stroke()
                                ctx.beginPath()
                                ctx.moveTo(a2.x, a2.y)
                                ctx.lineTo(bx + px, by + py)
                                ctx.lineTo(bx - px, by - py)
                                ctx.closePath()
                                ctx.stroke()
                            } else {
                                // "filled-triangle" (default) — filled triangular arrowhead
                                ctx.beginPath()
                                ctx.moveTo(a1.x, a1.y)
                                ctx.lineTo(a2.x - headLen * Math.cos(angle), a2.y - headLen * Math.sin(angle))
                                ctx.stroke()
                                drawFilledHead(a2.x, a2.y, angle, headLen, headW)
                            }

                            // Conditions text above/below the shaft midpoint
                            if (ar.conditionsText && (ar.conditionsText.above || ar.conditionsText.below)) {
                                const midX = (a1.x + a2.x) / 2
                                const midY = (a1.y + a2.y) / 2
                                const perpX = Math.sin(angle)
                                const perpY = -Math.cos(angle)
                                const condFontSize = Math.max(9, 11 * root.scale)
                                const condOffset = headW + 6 * root.scale
                                if (ar.conditionsText.above) {
                                    drawCondText(ar.conditionsText.above, midX + perpX * condOffset, midY + perpY * condOffset, condFontSize)
                                }
                                if (ar.conditionsText.below) {
                                    drawCondText(ar.conditionsText.below, midX - perpX * condOffset, midY - perpY * condOffset, condFontSize)
                                }
                            }
                        }
                    }

                    // 3. Draw Reaction Plus signs
                    if (canvas.sketch.primitives.rxnPluses) {
                        for (let i = 0; i < canvas.sketch.primitives.rxnPluses.length; ++i) {
                            const rp = canvas.sketch.primitives.rxnPluses[i]
                            const p = canvas.chemToCanvas(rp.x, rp.y)
                            const isSelected = canvas.sketch.selection.rxnPlus_ids && canvas.sketch.selection.rxnPlus_ids.indexOf(rp.id) >= 0
                            const color = isSelected ? Theme.canvasAccentColor : fgColor
                            const fontSize = plusFontPx
                            ctx.font = "bold " + fontSize + "px " + Theme.fontDisplayCss
                            ctx.textAlign = "center"
                            ctx.textBaseline = "middle"
                            ctx.fillStyle = color
                            ctx.fillText("+", p.x, p.y)
                        }
                    }

                    // 5. Draw Multi-tail Branching Arrows
                    if (canvas.sketch.primitives.multitailArrows) {
                        for (let i = 0; i < canvas.sketch.primitives.multitailArrows.length; ++i) {
                            const mta = canvas.sketch.primitives.multitailArrows[i]
                            const spineTop = canvas.chemToCanvas(mta.spineTopX, mta.spineTopY)
                            const spineBot = canvas.chemToCanvas(mta.spineTopX, mta.spineTopY + mta.height)
                            const isSelected = canvas.sketch.selection.multitailArrow_ids && canvas.sketch.selection.multitailArrow_ids.indexOf(mta.id) >= 0
                            const color = isSelected ? Theme.canvasAccentColor : fgColor
                            ctx.strokeStyle = color
                            ctx.fillStyle = color
                            ctx.lineWidth = bondLineW
                            ctx.lineCap = "round"

                            // Draw spine (vertical line)
                            ctx.beginPath()
                            ctx.moveTo(spineTop.x, spineTop.y)
                            ctx.lineTo(spineBot.x, spineBot.y)
                            ctx.stroke()

                            // Draw tails (horizontal lines)
                            if (mta.tails) {
                                for (let j = 0; j < mta.tails.length; ++j) {
                                    const tail = mta.tails[j]
                                    const tailStart = canvas.chemToCanvas(tail.x, tail.y)
                                    const tailEnd = canvas.chemToCanvas(mta.spineTopX, tail.y)
                                    ctx.beginPath()
                                    ctx.moveTo(tailStart.x, tailStart.y)
                                    ctx.lineTo(tailEnd.x, tailEnd.y)
                                    ctx.stroke()
                                }
                            }

                            // Draw arrow head from spine top to head offset
                            if (mta.headOffsetX !== 0 || mta.headOffsetY !== 0) {
                                const headTip = canvas.chemToCanvas(mta.spineTopX + mta.headOffsetX, mta.spineTopY + mta.headOffsetY)
                                const angle = Math.atan2(headTip.y - spineTop.y, headTip.x - spineTop.x)
                                const headLen = arrowHeadLenPx
                                const ux = Math.cos(angle), uy = Math.sin(angle)
                                const bx = headTip.x - ux * headLen, by = headTip.y - uy * headLen
                                const px = -uy * arrowHeadHalfWPx, py = ux * arrowHeadHalfWPx

                                // Shaft from spine top to just before head tip
                                ctx.beginPath()
                                ctx.moveTo(spineTop.x, spineTop.y)
                                ctx.lineTo(bx, by)
                                ctx.stroke()

                                // Filled triangle arrowhead
                                ctx.beginPath()
                                ctx.moveTo(headTip.x, headTip.y)
                                ctx.lineTo(bx + px, by + py)
                                ctx.lineTo(bx - px, by - py)
                                ctx.closePath()
                                ctx.fill()
                            }
                        }
                    }
                }
            }
        }
    }

    function _requestCanvasPaint() {
        const c = paintCanvasLoader.item as Canvas
        if (c) c.requestPaint()
    }

    function repaint() {
        root._requestCanvasPaint()
    }

    Timer {
        id: panCoalesce
        interval: 16
        repeat: false
        onTriggered: root._requestCanvasPaint()
    }

    Connections {
        target: root
        function onScaleChanged() { root._requestCanvasPaint() }
        // start(), not restart(): restart() re-arms the 16 ms timer on every pan step, so a
        // continuous pan (steps < 16 ms apart) never fires it and the bonds freeze until the
        // pointer pauses. start() is a no-op while running, giving ~one repaint per frame.
        function onOffsetXChanged() { if (!panCoalesce.running) panCoalesce.start() }
        function onOffsetYChanged() { if (!panCoalesce.running) panCoalesce.start() }
        function onRenderVersionChanged() { root._requestCanvasPaint() }
    }

    Connections {
        target: Theme
        function onDarkCanvasActiveChanged() { root._requestCanvasPaint() }
        function onIsDarkChanged() { root._requestCanvasPaint() }
    }

    Connections {
        target: AppPreferencesService
        function onCheckStereoChanged() { root._requestCanvasPaint() }
    }
}
