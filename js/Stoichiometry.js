.pragma library

function rowKeyFor(comp, roleOrdinal) {
    return String(comp.role || "Reactant") + ":" + String(comp.formula || "") + ":" + String(roleOrdinal || 0)
}

function createDefaultState() {
    return {
        limitingKey: "",
        baseMmol: 10.0,
        entries: {}
    }
}

function _cloneState(state) {
    const src = state || createDefaultState()
    const entries = {}
    if (src.entries) {
        const keys = Object.keys(src.entries)
        for (let i = 0; i < keys.length; ++i) {
            const k = keys[i]
            const e = src.entries[k] || {}
            entries[k] = {
                equiv: e.equiv,
                spec: e.spec !== undefined ? String(e.spec) : "",
                actualMg: e.actualMg !== undefined ? String(e.actualMg) : ""
            }
        }
    }
    return {
        limitingKey: src.limitingKey ? String(src.limitingKey) : "",
        baseMmol: (src.baseMmol > 0 && isFinite(src.baseMmol)) ? Number(src.baseMmol) : 10.0,
        entries: entries
    }
}

function parseReagentSpec(specStr) {
    const s = String(specStr || "").trim()
    if (s === "") return { kind: "none", value: 0 }
    const molMatch = s.match(/^([0-9]*\.?[0-9]+)\s*(m|mol\/l|mmol\/ml)$/i)
    if (molMatch) {
        const v = parseFloat(molMatch[1])
        return (v > 0 && isFinite(v)) ? { kind: "molarity", value: v } : { kind: "invalid", value: 0 }
    }
    const densMatch = s.match(/^([0-9]*\.?[0-9]+)\s*(g\/ml|g\/cm3)?$/i)
    if (densMatch) {
        const v = parseFloat(densMatch[1])
        return (v > 0 && isFinite(v)) ? { kind: "density", value: v } : { kind: "invalid", value: 0 }
    }
    return { kind: "invalid", value: 0 }
}

function computeVolumeMl(mmol, massMg, specStr) {
    const parsed = parseReagentSpec(specStr)
    if (parsed.kind === "density" && parsed.value > 0) {
        return (massMg / 1000.0) / parsed.value
    }
    if (parsed.kind === "molarity" && parsed.value > 0) {
        return mmol / parsed.value
    }
    return null
}

function _assignKeys(components) {
    const counts = {}
    const keys = []
    const list = components || []
    for (let i = 0; i < list.length; ++i) {
        const c = list[i]
        const base = String(c.role || "Reactant") + ":" + String(c.formula || "")
        const ord = counts[base] || 0
        counts[base] = ord + 1
        keys.push(rowKeyFor(c, ord))
    }
    return keys
}

function recalculate(components, state) {
    const list = components || []
    const st = _cloneState(state)
    const keys = _assignKeys(list)
    const reactantKeys = []
    for (let i = 0; i < list.length; ++i) {
        if (list[i].role === "Reactant") reactantKeys.push(keys[i])
    }

    let limitingKey = st.limitingKey
    if (reactantKeys.indexOf(limitingKey) === -1) {
        limitingKey = reactantKeys.length > 0 ? reactantKeys[0] : ""
    }
    const baseMmol = (st.baseMmol > 0 && isFinite(st.baseMmol)) ? st.baseMmol : 10.0

    const rows = []
    for (let i = 0; i < list.length; ++i) {
        const c = list[i]
        const key = keys[i]
        const saved = st.entries[key] || {}
        const isLimiting = (c.role === "Reactant" && key === limitingKey)
        const savedEquiv = (saved.equiv !== undefined && isFinite(Number(saved.equiv)) && Number(saved.equiv) > 0)
            ? Number(saved.equiv)
            : 1.0
        const equiv = isLimiting ? 1.0 : savedEquiv
        const mw = (c.mw !== undefined && isFinite(Number(c.mw))) ? Number(c.mw) : 0.0
        const mmol = equiv * baseMmol
        const massMg = mmol * mw
        const spec = saved.spec !== undefined ? String(saved.spec) : ""
        const volMl = computeVolumeMl(mmol, massMg, spec)
        const actualStr = saved.actualMg !== undefined ? String(saved.actualMg).trim() : ""
        const actualNum = (actualStr !== "" && !isNaN(Number(actualStr)) && isFinite(Number(actualStr)))
            ? Number(actualStr)
            : null
        const yieldPct = (c.role === "Product" && actualNum !== null && actualNum >= 0 && massMg > 0)
            ? ((actualNum / massMg) * 100.0)
            : null

        rows.push({
            key: key,
            index: c.index !== undefined ? c.index : i,
            role: String(c.role || "Reactant"),
            name: String(c.name || ""),
            formula: String(c.formula || ""),
            mw: mw,
            isLimiting: isLimiting,
            equiv: equiv,
            mmol: mmol,
            massMg: massMg,
            spec: spec,
            volMl: volMl,
            actualMg: actualStr,
            yieldPct: yieldPct
        })
    }

    return {
        limitingKey: limitingKey,
        baseMmol: baseMmol,
        rows: rows
    }
}

function setLimiting(components, state, targetKey) {
    const calc = recalculate(components, state)
    const next = _cloneState(state)
    const row = calc.rows.find(function(r) { return r.key === targetKey && r.role === "Reactant" })
    if (!row) return next
    next.limitingKey = targetKey
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].equiv = 1.0
    return next
}

function setEquiv(components, state, targetKey, newEquiv) {
    const val = Number(newEquiv)
    const next = _cloneState(state)
    if (!(val > 0) || !isFinite(val)) return next
    const calc = recalculate(components, next)
    if (targetKey === calc.limitingKey) return next
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].equiv = val
    return next
}

function setMmol(components, state, targetKey, newMmol) {
    const val = Number(newMmol)
    const next = _cloneState(state)
    if (!(val > 0) || !isFinite(val)) return next
    const calc = recalculate(components, next)
    if (targetKey === calc.limitingKey) {
        next.baseMmol = val
    } else if (calc.baseMmol > 0) {
        if (!next.entries[targetKey]) next.entries[targetKey] = {}
        next.entries[targetKey].equiv = val / calc.baseMmol
    }
    return next
}

function setMassMg(components, state, targetKey, mw, newMassMg) {
    const mass = Number(newMassMg)
    const mwNum = Number(mw)
    if (!(mass > 0) || !(mwNum > 0) || !isFinite(mass) || !isFinite(mwNum)) return _cloneState(state)
    return setMmol(components, state, targetKey, mass / mwNum)
}

function setSpec(state, targetKey, specStr) {
    const next = _cloneState(state)
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].spec = String(specStr || "")
    return next
}

function setActualMg(state, targetKey, actualStr) {
    const next = _cloneState(state)
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].actualMg = String(actualStr || "")
    return next
}

function _csvField(val) {
    const s = String(val === null || val === undefined ? "" : val)
    if (s.indexOf(",") !== -1 || s.indexOf("\"") !== -1 || s.indexOf("\n") !== -1 || s.indexOf("\r") !== -1) {
        return "\"" + s.replace(/"/g, "\"\"") + "\""
    }
    return s
}

function toCsv(calcResult, summary) {
    const lines = []
    if (summary) {
        lines.push(_csvField("Reaction Balance") + "," + _csvField(summary))
    }
    lines.push("Compound,Formula,Role,MW (g/mol),Limiting,Equiv,mmol,Mass / Theor. (mg),Density / Conc.,Vol (mL),Actual (mg),Yield (%)")
    const rows = (calcResult && calcResult.rows) ? calcResult.rows : []
    for (let i = 0; i < rows.length; ++i) {
        const r = rows[i]
        lines.push([
            _csvField(r.name),
            _csvField(r.formula),
            _csvField(r.role),
            _csvField(r.mw.toFixed(3)),
            _csvField(r.isLimiting ? "Yes" : ""),
            _csvField(r.equiv.toFixed(2)),
            _csvField(r.mmol.toFixed(2)),
            _csvField(r.massMg.toFixed(1)),
            _csvField(r.spec),
            _csvField(r.volMl !== null ? r.volMl.toFixed(2) : ""),
            _csvField(r.role === "Product" ? r.actualMg : ""),
            _csvField(r.yieldPct !== null ? r.yieldPct.toFixed(1) : "")
        ].join(","))
    }
    return lines.join("\n") + "\n"
}

function toCanvasText(calcResult, summary) {
    const lines = []
    lines.push("Reaction Stoichiometry" + (summary ? " \u2014 " + summary : ""))
    const rows = (calcResult && calcResult.rows) ? calcResult.rows : []
    for (let i = 0; i < rows.length; ++i) {
        const r = rows[i]
        const tagParts = []
        if (r.formula) tagParts.push(r.formula)
        tagParts.push(r.role)
        if (r.isLimiting) tagParts.push("Lim")
        const prefix = r.name + " (" + tagParts.join(", ") + "): "
        if (r.role === "Product") {
            let line = prefix + r.equiv.toFixed(2) + " eq | " + r.mmol.toFixed(2) + " mmol | Theor. " + r.massMg.toFixed(1) + " mg"
            if (r.actualMg !== "") {
                line += " | Actual " + r.actualMg + " mg"
                if (r.yieldPct !== null) line += " (" + r.yieldPct.toFixed(1) + "%)"
            }
            lines.push(line)
        } else {
            let line = prefix + r.equiv.toFixed(2) + " eq | " + r.mmol.toFixed(2) + " mmol | " + r.massMg.toFixed(1) + " mg"
            if (r.volMl !== null) line += " | " + r.volMl.toFixed(2) + " mL"
            lines.push(line)
        }
    }
    return lines.join("\n")
}
