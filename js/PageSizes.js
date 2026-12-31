.pragma library

// Named page sizes in millimetres. A document stores its own width and height
// (PageSettings); a name is a preset label for common sheet/figure sizes.
const SIZES = {
    "A4": { w: 210, h: 297 },
    "US Letter": { w: 215.9, h: 279.4 },
    "Legal": { w: 215.9, h: 355.6 },
    "A3": { w: 297, h: 420 },
    "A5": { w: 148, h: 210 },
    "16:9 Slide": { w: 338.67, h: 190.5 },
    "1-Column Journal": { w: 85, h: 85 },
    "2-Column Journal": { w: 175, h: 120 }
}

// Legacy alias lookup so older saved uiSettings.pageSize ("Letter") resolves cleanly.
const ALIASES = {
    "Letter": "US Letter"
}

// The order of the page-size box. A function, as a QML file cannot read a "const" of this file.
function names() {
    return ["A4", "US Letter", "Legal", "A3", "A5", "16:9 Slide", "1-Column Journal", "2-Column Journal"]
}

function sizeMm(name) {
    const resolved = ALIASES[name] || name
    const s = SIZES[resolved] || SIZES["A4"]
    return { w: s.w, h: s.h }
}

function close(a, b) { return Math.abs(a - b) < 0.6 }

// Name of a page matching the exact preset orientation, or "" for rotated/custom sizes.
function nameFor(w, h) {
    for (const name of names()) {
        if (close(w, SIZES[name].w) && close(h, SIZES[name].h)) return name
    }
    return ""
}

// Matching preset name regardless of portrait/landscape orientation, or "" for custom sizes.
function basePresetFor(w, h) {
    return nameFor(w, h) || nameFor(h, w)
}

// Display label: "A4", "A4 landscape", "16:9 Slide portrait", or "180 × 120 mm".
function label(w, h) {
    const exact = nameFor(w, h)
    if (exact) return exact
    const swapped = nameFor(h, w)
    if (swapped) {
        return swapped + (SIZES[swapped].w > SIZES[swapped].h ? " portrait" : " landscape")
    }
    const round = v => String(Math.round(v * 10) / 10)
    return round(w) + " × " + round(h) + " mm"
}
