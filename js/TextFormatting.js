.pragma library

var _SUB_MAP = {
    "0": "\u2080", "1": "\u2081", "2": "\u2082", "3": "\u2083", "4": "\u2084",
    "5": "\u2085", "6": "\u2086", "7": "\u2087", "8": "\u2088", "9": "\u2089",
    "+": "\u208A", "-": "\u208B", "=": "\u208C", "(": "\u208D", ")": "\u208E",
    "a": "\u2090", "e": "\u2091", "h": "\u2095", "i": "\u1D62", "j": "\u2C7C",
    "k": "\u2096", "l": "\u2097", "m": "\u2098", "n": "\u2099", "o": "\u2092",
    "p": "\u209A", "r": "\u1D63", "s": "\u209B", "t": "\u209C", "u": "\u1D64",
    "v": "\u1D65", "x": "\u2093"
}

var _SUP_MAP = {
    "0": "\u2070", "1": "\u00B9", "2": "\u00B2", "3": "\u00B3", "4": "\u2074",
    "5": "\u2075", "6": "\u2076", "7": "\u2077", "8": "\u2078", "9": "\u2079",
    "+": "\u207A", "-": "\u207B", "=": "\u207C", "(": "\u207D", ")": "\u207E",
    "n": "\u207F", "i": "\u2071"
}

var _SUB_TO_ASCII = {}
var _SUP_TO_ASCII = {}
;(function() {
    for (var k in _SUB_MAP) _SUB_TO_ASCII[_SUB_MAP[k]] = k
    for (var k2 in _SUP_MAP) _SUP_TO_ASCII[_SUP_MAP[k2]] = k2
})()

function effectiveFontFamily(t, docFontFamily, themeFontFamily) {
    if (t && t.fontFamily && t.fontFamily.length > 0) return t.fontFamily
    if (docFontFamily && docFontFamily.length > 0) return docFontFamily
    return themeFontFamily || "Arial"
}

function effectiveFontSizePt(t, docFontSize) {
    if (t && t.fontSize > 0) return t.fontSize
    if (docFontSize && docFontSize > 0) return docFontSize
    return 10
}

function formatFontSizePt(pt) {
    var v = (pt && pt > 0) ? Number(pt) : 10
    var tenths = Math.round(v * 10)
    return (tenths % 10 === 0) ? String(tenths / 10) : (tenths / 10).toFixed(1)
}

function effectivePixelSize(pt, baseFontSize, scale, fontSizeMin, fontSizeMax) {
    var effPt = (pt && pt > 0) ? pt : 10
    var minPx = (fontSizeMin !== undefined) ? fontSizeMin : 8.0
    var maxPx = (fontSizeMax !== undefined) ? fontSizeMax : 24.0
    var clamped10 = Math.max(minPx, Math.min(maxPx, baseFontSize * scale))
    return Math.max(5.0, clamped10 * (effPt / 10.0))
}

function cssFontString(bold, italic, px, family) {
    var cleanFamily = String(family || "sans-serif").replace(/["\\]/g, "")
    return (italic ? "italic " : "") + (bold ? "bold " : "") + px + 'px "' + cleanFamily + '", sans-serif'
}

function composeProbeText(baseText, preeditText, cursorPosition) {
    var base = String(baseText || "")
    var pre = String(preeditText || "")
    if (pre.length === 0) {
        return base.length > 0 ? (base + " ") : "M"
    }
    var rawPos = (cursorPosition !== undefined && cursorPosition !== null) ? Number(cursorPosition) : base.length
    var pos = isNaN(rawPos) ? base.length : Math.max(0, Math.min(base.length, Math.floor(rawPos)))
    return base.slice(0, pos) + pre + base.slice(pos) + " "
}

function recordCheckRequest(map, id, configRev, isExplicit, explicitId, calcLatest) {
    var cm = map || {}
    cm[id] = { rev: configRev, explicit: !!isExplicit }
    var cutoff = id - 64
    var keys = Object.keys(cm)
    for (var i = 0; i < keys.length; ++i) {
        var num = Number(keys[i])
        if (num <= cutoff && num !== explicitId && num !== calcLatest) {
            delete cm[keys[i]]
        }
    }
    return cm
}

function canShowCheckFinished(map, requestId, explicitId, currentConfigRev) {
    if (requestId <= 0 || requestId !== explicitId) return false
    var entry = map ? map[requestId] : undefined
    return !!(entry && entry.explicit && entry.rev === currentConfigRev)
}

function consumeCheckIssuesReply(map, requestId, explicitId, currentConfigRev) {
    if (!map || map[requestId] === undefined) {
        return { kind: "ignore", rev: -1, clearExplicit: false, clearPending: false }
    }
    var entry = map[requestId]
    delete map[requestId]
    if (entry.explicit) {
        if (requestId !== explicitId) {
            return { kind: "ignore", rev: entry.rev, clearExplicit: false, clearPending: false }
        }
        if (entry.rev !== currentConfigRev) {
            return { kind: "ignore", rev: entry.rev, clearExplicit: true, clearPending: true }
        }
        return { kind: "explicit", rev: entry.rev, clearExplicit: true, clearPending: false }
    }
    if (entry.rev !== currentConfigRev) {
        return { kind: "ignore", rev: entry.rev, clearExplicit: false, clearPending: false }
    }
    return { kind: "live", rev: entry.rev, clearExplicit: false, clearPending: false }
}

function _toggleScript(text, selStart, selEnd, targetMap, targetReverse, otherReverse) {
    var str = String(text || "")
    var s = Math.max(0, Math.min(str.length, selStart || 0))
    var e = Math.max(s, Math.min(str.length, selEnd !== undefined ? selEnd : s))
    if (s === e) {
        return { text: str, selStart: s, selEnd: e }
    }
    var seg = str.slice(s, e)
    var hasConvertible = false
    var allTarget = true
    for (var i = 0; i < seg.length; i++) {
        var ch = seg.charAt(i)
        if (targetReverse[ch] !== undefined) {
            hasConvertible = true
        } else if (otherReverse[ch] !== undefined || targetMap[ch] !== undefined) {
            hasConvertible = true
            allTarget = false
        }
    }
    if (!hasConvertible) {
        return { text: str, selStart: s, selEnd: e }
    }
    var out = ""
    for (var j = 0; j < seg.length; j++) {
        var c = seg.charAt(j)
        if (allTarget) {
            out += (targetReverse[c] !== undefined) ? targetReverse[c] : c
        } else {
            var base = (otherReverse[c] !== undefined) ? otherReverse[c] : c
            out += (targetMap[base] !== undefined) ? targetMap[base] : c
        }
    }
    return {
        text: str.slice(0, s) + out + str.slice(e),
        selStart: s,
        selEnd: s + out.length
    }
}

function toggleSubscript(text, selStart, selEnd) {
    return _toggleScript(text, selStart, selEnd, _SUB_MAP, _SUB_TO_ASCII, _SUP_TO_ASCII)
}

function toggleSuperscript(text, selStart, selEnd) {
    return _toggleScript(text, selStart, selEnd, _SUP_MAP, _SUP_TO_ASCII, _SUB_TO_ASCII)
}

function toggleFormulaSubscripts(text) {
    var str = String(text || "")
    var plainFormulaRe = /([A-Za-z)\]])([0-9]+)/g
    if (plainFormulaRe.test(str)) {
        return str.replace(/([A-Za-z)\]])([0-9]+)/g, function(match, prefix, digits) {
            var conv = ""
            for (var i = 0; i < digits.length; i++) {
                conv += _SUB_MAP[digits.charAt(i)] || digits.charAt(i)
            }
            return prefix + conv
        })
    }
    return str.replace(/([A-Za-z)\]])([\u2080-\u2089]+)/g, function(match, prefix, subs) {
        var conv = ""
        for (var i = 0; i < subs.length; i++) {
            conv += _SUB_TO_ASCII[subs.charAt(i)] || subs.charAt(i)
        }
        return prefix + conv
    })
}

function insertAtSelection(text, selStart, selEnd, snippet) {
    var str = String(text || "")
    var ins = String(snippet || "")
    var s = Math.max(0, Math.min(str.length, selStart || 0))
    var e = Math.max(s, Math.min(str.length, selEnd !== undefined ? selEnd : s))
    return {
        text: str.slice(0, s) + ins + str.slice(e),
        cursor: s + ins.length
    }
}

function curatedFontList(systemFonts) {
    var preferred = [
        "Arial", "Helvetica", "Times New Roman", "Calibri", "Segoe UI",
        "Consolas", "Courier New", "Georgia", "Verdana", "Cambria"
    ]
    var out = []
    var seen = {}
    var sysList = systemFonts || []
    var sysSet = {}
    for (var i = 0; i < sysList.length; i++) {
        var sf = String(sysList[i])
        sysSet[sf.toLowerCase()] = sf
    }
    for (var p = 0; p < preferred.length; p++) {
        var pf = preferred[p]
        var key = pf.toLowerCase()
        if (sysList.length === 0 || sysSet[key] !== undefined) {
            var actual = (sysSet[key] !== undefined) ? sysSet[key] : pf
            if (!seen[key]) {
                seen[key] = true
                out.push(actual)
            }
        }
    }
    for (var j = 0; j < sysList.length; j++) {
        var f = String(sysList[j])
        var fk = f.toLowerCase()
        if (!seen[fk]) {
            seen[fk] = true
            out.push(f)
        }
    }
    return out
}

function fontSizePresets() {
    return [6, 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72]
}

function colorSwatches() {
    return [
        { label: "Default", hex: "" },
        { label: "Black", hex: "#000000" },
        { label: "Dark Gray", hex: "#5D5D5D" },
        { label: "Red", hex: "#C42B1C" },
        { label: "Blue", hex: "#0067C0" },
        { label: "Green", hex: "#0F7B0F" },
        { label: "Orange", hex: "#D83B01" },
        { label: "Purple", hex: "#8764B8" },
        { label: "Teal", hex: "#008272" },
        { label: "Brown", hex: "#7E562E" }
    ]
}

function chemSymbols() {
    return ["\u00B0", "\u00B1", "\u00B7", "\u2192", "\u21CC", "\u0394", "\u03B1", "\u03B2", "\u03B3", "\u03B4", "\u03BC", "\u03BB", "\u00C5", "\u207A", "\u207B"]
}

var _sharedCopiedTextAnnotation = null

function setCopiedTextAnnotation(t) {
    _sharedCopiedTextAnnotation = t ? Object.assign({}, t) : null
}

function getCopiedTextAnnotation() {
    return _sharedCopiedTextAnnotation
}

// Direction (radians, canvas y-down) from an atom to the middle of the widest gap
// between its bonds. Mirrors widestGapDirection() in RenderScene.cpp: with no bonds
// the mark goes up-right.
function widestGapAngle(bondAngles) {
    if (!bondAngles || bondAngles.length === 0) return -Math.PI / 4
    var a = bondAngles.slice().sort(function(x, y) { return x - y })
    var best = -1, angle = 0
    for (var i = 0; i < a.length; i++) {
        var next = (i + 1 < a.length) ? a[i + 1] : a[0] + 2 * Math.PI
        if (next - a[i] > best + (1 / 1048576)) {
            best = next - a[i]
            angle = (next + a[i]) / 2
        }
    }
    return angle
}

// Centre of a small mark (e.g. an R/S descriptor) placed beside an atom label box
// centred at (cx, cy): pushed along the widest bond gap until the mark's box clears
// the label box (implicit-H text included) by `gap` on at least one axis, so the
// two never overlap.
function floatingMarkCenter(cx, cy, labelHalfW, labelHalfH, markHalfW, markHalfH, bondAngles, gap) {
    var ang = widestGapAngle(bondAngles)
    var dx = Math.cos(ang), dy = Math.sin(ang)
    var g = (gap === undefined) ? 1 : gap
    var alongX = (labelHalfW + markHalfW + g) / Math.max(1 / 1048576, Math.abs(dx))
    var alongY = (labelHalfH + markHalfH + g) / Math.max(1 / 1048576, Math.abs(dy))
    var t = Math.min(alongX, alongY)
    return { x: cx + dx * t, y: cy + dy * t }
}

// True when two centre/half-extent boxes overlap (touching edges do not count).
function boxesOverlap(ax, ay, aHalfW, aHalfH, bx, by, bHalfW, bHalfH) {
    var eps = 1 / (1024 * 1048576)
    return Math.abs(ax - bx) < aHalfW + bHalfW - eps &&
           Math.abs(ay - by) < aHalfH + bHalfH - eps
}

function formatInitialAtomFormula(prim) {
    if (!prim) return ""
    if (prim.isSgroup || prim.isRGroup || prim.isAtomList) return String(prim.label || "")
    var elem = String(prim.element || "")
    var iso = Number(prim.isotope || 0)
    var chg = Number(prim.charge || 0)
    var expVal = (prim.explicitValence !== undefined) ? Number(prim.explicitValence) : -1
    var impH = Number(prim.implicitHCount || 0)
    var isoPrefix = ""
    var base = ""
    if (elem === "H" && iso === 2) {
        base = "D"
    } else if (elem === "H" && iso === 3) {
        base = "T"
    } else {
        isoPrefix = (iso > 0) ? String(iso) : ""
        if (expVal >= 0 && elem.length > 0 && elem !== "H") {
            base = elem + (impH <= 0 ? "H0" : (impH === 1 ? "H" : ("H" + impH)))
        } else {
            base = String(prim.label || elem)
        }
    }
    var chgSuffix = chg === 0 ? ""
        : (chg === 1 ? "+" : (chg === -1 ? "-" : (chg > 1 ? (String(chg) + "+") : (String(-chg) + "-"))))
    var spec = isoPrefix + base + chgSuffix
    if (elem === "Ac" || elem === "Pr" || elem === "Ts") spec = "[" + spec + "]"
    return spec
}

function isNoOpAtomFormulaCommit(targetId, initialText, submittedText, explicitOverrideOrExpandChange) {
    if (targetId === undefined || targetId === null || Number(targetId) < 0) return false
    if (explicitOverrideOrExpandChange) return false
    return String(submittedText || "").trim() === String(initialText || "").trim()
}

function recordFormulaToggleState(prevSnap, preText, preAuto, postText, postAuto) {
    var steps = []
    if (prevSnap && prevSnap.active) {
        if (prevSnap.steps && prevSnap.steps.length > 0) {
            var limit = (prevSnap.cursor !== undefined && prevSnap.cursor !== null)
                ? Math.max(0, Math.min(Number(prevSnap.cursor), prevSnap.steps.length))
                : prevSnap.steps.length
            var startIdx = Math.max(0, limit - 31)
            for (var i = startIdx; i < limit; ++i) {
                steps.push(prevSnap.steps[i])
            }
        } else {
            steps.push({
                preText: String(prevSnap.preText || ""),
                preAuto: !!prevSnap.preAuto,
                postText: String(prevSnap.postText || ""),
                postAuto: !!prevSnap.postAuto
            })
        }
    }
    var pre = String(preText || "")
    var post = String(postText || "")
    steps.push({ preText: pre, preAuto: !!preAuto, postText: post, postAuto: !!postAuto })
    return {
        active: true,
        preText: pre,
        preAuto: !!preAuto,
        postText: post,
        postAuto: !!postAuto,
        steps: steps,
        cursor: steps.length,
        lastText: post,
        autoFormat: !!postAuto
    }
}

function syncFormulaToggleState(toggleSnap, currentText, currentAutoFormat, directionHint) {
    var autoFmt = !!currentAutoFormat
    var cur = String(currentText || "")
    if (!toggleSnap || !toggleSnap.active) {
        return { active: false, preText: "", preAuto: autoFmt, postText: "", postAuto: autoFmt, steps: [], cursor: 0, lastText: cur, autoFormat: autoFmt }
    }
    var steps = (toggleSnap.steps && toggleSnap.steps.length > 0)
        ? toggleSnap.steps
        : [{
            preText: String(toggleSnap.preText || ""),
            preAuto: !!toggleSnap.preAuto,
            postText: String(toggleSnap.postText || ""),
            postAuto: !!toggleSnap.postAuto
        }]
    var cursor = (toggleSnap.cursor !== undefined && toggleSnap.cursor !== null)
        ? Math.max(0, Math.min(Number(toggleSnap.cursor), steps.length))
        : steps.length
    var prevSeen = (toggleSnap.lastText !== undefined && toggleSnap.lastText !== null)
        ? String(toggleSnap.lastText)
        : null
    var dir = Number(directionHint || 0)
    var canMatchUndo = cursor > 0 &&
        (prevSeen === null || prevSeen === steps[cursor - 1].postText) &&
        cur === steps[cursor - 1].preText
    var canMatchRedo = cursor < steps.length &&
        (prevSeen === null || prevSeen === steps[cursor].preText) &&
        cur === steps[cursor].postText
    var nextAuto = autoFmt
    var nextCursor = cursor
    if (dir > 0 && canMatchRedo) {
        nextAuto = !!steps[cursor].postAuto
        nextCursor = cursor + 1
    } else if (canMatchUndo) {
        nextAuto = !!steps[cursor - 1].preAuto
        nextCursor = cursor - 1
    } else if (canMatchRedo) {
        nextAuto = !!steps[cursor].postAuto
        nextCursor = cursor + 1
    }
    var refIdx = nextCursor > 0 ? (nextCursor - 1) : 0
    var refStep = steps[refIdx]
    return {
        active: true,
        preText: refStep.preText,
        preAuto: refStep.preAuto,
        postText: refStep.postText,
        postAuto: refStep.postAuto,
        steps: steps,
        cursor: nextCursor,
        lastText: cur,
        autoFormat: nextAuto
    }
}
