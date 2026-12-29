.pragma library

function rowKeyFor(comp, roleOrdinal) {
    return String(comp.role || "Reactant") + ":" + String(comp.formula || "") + ":" + String(roleOrdinal || 0)
}

function _minAtomId(atomIds) {
    if (!Array.isArray(atomIds) || atomIds.length === 0) return null
    let minId = null
    for (let i = 0; i < atomIds.length; ++i) {
        const v = Number(atomIds[i])
        if (isFinite(v) && (minId === null || v < minId)) minId = v
    }
    return minId
}

function _copyAtomIds(atomIds) {
    if (!Array.isArray(atomIds) || atomIds.length === 0) return []
    const out = []
    for (let i = 0; i < atomIds.length; ++i) {
        const v = Number(atomIds[i])
        if (isFinite(v)) out.push(v)
    }
    return out
}

function _normNumStr(val) {
    return String(val === null || val === undefined ? "" : val).trim().replace(",", ".")
}

function createDefaultState() {
    return {
        limitingKey: "",
        baseMmol: 10.0,
        entries: {}
    }
}

function _cloneEntry(e) {
    const src = e || {}
    const out = {
        equiv: src.equiv,
        spec: src.spec !== undefined ? String(src.spec) : "",
        actualMg: src.actualMg !== undefined ? String(src.actualMg) : "",
        active: src.active !== false
    }
    if (Array.isArray(src.atomIds) && src.atomIds.length > 0) {
        out.atomIds = _copyAtomIds(src.atomIds)
    }
    if (src.role !== undefined && src.role !== "") out.role = String(src.role)
    if (src.formula !== undefined && src.formula !== "") out.formula = String(src.formula)
    if (typeof src.order === "number" && isFinite(src.order)) out.order = src.order
    return out
}

function _cloneState(state) {
    const src = state || createDefaultState()
    const entries = {}
    if (src.entries) {
        const keys = Object.keys(src.entries)
        for (let i = 0; i < keys.length; ++i) {
            const k = keys[i]
            entries[k] = _cloneEntry(src.entries[k])
        }
    }
    return {
        limitingKey: src.limitingKey ? String(src.limitingKey) : "",
        baseMmol: (src.baseMmol > 0 && isFinite(src.baseMmol)) ? Number(src.baseMmol) : 10.0,
        entries: entries
    }
}

function _setEntryMeta(entry, comp, order) {
    if (!comp) return
    if (Array.isArray(comp.atomIds) && comp.atomIds.length > 0) {
        entry.atomIds = _copyAtomIds(comp.atomIds)
    }
    entry.role = String(comp.role || "Reactant")
    entry.formula = String(comp.formula || "")
    if (typeof order === "number" && isFinite(order)) entry.order = order
}

function _findComponentIndexByKey(keys, targetKey) {
    for (let i = 0; i < keys.length; ++i) {
        if (keys[i] === targetKey) return i
    }
    return -1
}

function _findComponentByKey(components, keys, targetKey) {
    for (let i = 0; i < keys.length; ++i) {
        if (keys[i] === targetKey) return components[i]
    }
    return null
}

function _hasUserValues(entry) {
    if (!entry) return false
    const hasEquiv = (entry.equiv !== undefined && isFinite(Number(entry.equiv)) && Number(entry.equiv) !== 1.0)
    const hasSpec = (entry.spec !== undefined && String(entry.spec).trim() !== "")
    const hasActual = (entry.actualMg !== undefined && String(entry.actualMg).trim() !== "")
    return hasEquiv || hasSpec || hasActual
}

function _jaccardOverlap(a, b) {
    if (!Array.isArray(a) || !Array.isArray(b) || a.length === 0 || b.length === 0) return 0
    const setA = {}
    let sizeA = 0
    for (let i = 0; i < a.length; ++i) {
        const k = String(a[i])
        if (!setA[k]) { setA[k] = true; ++sizeA }
    }
    let inter = 0
    const seenB = {}
    let sizeB = 0
    for (let j = 0; j < b.length; ++j) {
        const k = String(b[j])
        if (!seenB[k]) {
            seenB[k] = true
            ++sizeB
            if (setA[k]) ++inter
        }
    }
    const union = sizeA + sizeB - inter
    return union > 0 ? (inter / union) : 0
}

function parseReagentSpec(specStr) {
    const s = _normNumStr(specStr)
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
        return massMg > 0 ? (massMg / 1000.0) / parsed.value : null
    }
    if (parsed.kind === "molarity" && parsed.value > 0) {
        return mmol / parsed.value
    }
    return null
}

function _assignKeys(components) {
    const counts = {}
    const minCounts = {}
    const keys = []
    const list = components || []
    for (let i = 0; i < list.length; ++i) {
        const c = list[i]
        const minId = _minAtomId(c.atomIds)
        if (minId !== null) {
            const base = "comp:" + String(minId)
            const dup = minCounts[base] || 0
            minCounts[base] = dup + 1
            keys.push(dup === 0 ? base : (base + ":" + String(dup)))
        } else {
            const base = String(c.role || "Reactant") + ":" + String(c.formula || "")
            const ord = counts[base] || 0
            counts[base] = ord + 1
            keys.push(rowKeyFor(c, ord))
        }
    }
    return keys
}

function _migrateByOverlap(list, keys, st, claimedComp, claimedEntry) {
    const allEntryKeys = Object.keys(st.entries)
    const candidates = []
    for (let i = 0; i < list.length; ++i) {
        if (claimedComp[i]) continue
        const c = list[i]
        if (!Array.isArray(c.atomIds) || c.atomIds.length === 0) continue
        for (let j = 0; j < allEntryKeys.length; ++j) {
            const oldKey = allEntryKeys[j]
            if (claimedEntry[oldKey] || oldKey.indexOf("comp:") !== 0) continue
            const ov = _jaccardOverlap(c.atomIds, st.entries[oldKey].atomIds)
            if (ov > 0) candidates.push({ i: i, oldKey: oldKey, ov: ov })
        }
    }
    candidates.sort(function(a, b) { return b.ov - a.ov })
    for (let cIdx = 0; cIdx < candidates.length; ++cIdx) {
        const cand = candidates[cIdx]
        if (claimedComp[cand.i] || claimedEntry[cand.oldKey]) continue
        const newKey = keys[cand.i]
        const migrated = _cloneEntry(st.entries[cand.oldKey])
        _setEntryMeta(migrated, list[cand.i], cand.i)
        migrated.active = true
        delete st.entries[cand.oldKey]
        st.entries[newKey] = migrated
        if (st.limitingKey === cand.oldKey) st.limitingKey = newKey
        claimedComp[cand.i] = true
        claimedEntry[newKey] = true
        claimedEntry[cand.oldKey] = true
    }
}

function _hasDistinctOrders(entries, entryKeys) {
    const seen = {}
    for (let i = 0; i < entryKeys.length; ++i) {
        const e = entries[entryKeys[i]]
        if (!e || typeof e.order !== "number" || !isFinite(e.order)) return false
        const ok = String(e.order)
        if (seen[ok]) return false
        seen[ok] = true
    }
    return true
}

function _migrateSameRoleFormula(list, keys, st, claimedComp, claimedEntry) {
    const compBuckets = {}
    for (let i = 0; i < list.length; ++i) {
        if (claimedComp[i]) continue
        const c = list[i]
        const bucket = String(c.role || "Reactant") + "\0" + String(c.formula || "")
        if (!compBuckets[bucket]) compBuckets[bucket] = []
        compBuckets[bucket].push(i)
    }
    const entryBuckets = {}
    const oldKeys = Object.keys(st.entries)
    for (let j = 0; j < oldKeys.length; ++j) {
        const oldKey = oldKeys[j]
        if (claimedEntry[oldKey]) continue
        const e = st.entries[oldKey]
        if (!e || e.active === false) continue
        const bucket = String(e.role || "Reactant") + "\0" + String(e.formula || "")
        if (!entryBuckets[bucket]) entryBuckets[bucket] = []
        entryBuckets[bucket].push(oldKey)
    }
    const bucketNames = Object.keys(compBuckets)
    for (let b = 0; b < bucketNames.length; ++b) {
        const name = bucketNames[b]
        const compIdxs = compBuckets[name]
        const entryKeys = entryBuckets[name]
        if (!entryKeys || compIdxs.length === 0 || compIdxs.length !== entryKeys.length) continue
        if (compIdxs.length > 1) {
            if (!_hasDistinctOrders(st.entries, entryKeys)) continue
            entryKeys.sort(function(a, b2) { return st.entries[a].order - st.entries[b2].order })
        }
        for (let m = 0; m < compIdxs.length; ++m) {
            const ci = compIdxs[m]
            const oldKey = entryKeys[m]
            const newKey = keys[ci]
            const migrated = _cloneEntry(st.entries[oldKey])
            _setEntryMeta(migrated, list[ci], ci)
            migrated.active = true
            if (oldKey !== newKey) delete st.entries[oldKey]
            st.entries[newKey] = migrated
            if (st.limitingKey === oldKey) st.limitingKey = newKey
            claimedComp[ci] = true
            claimedEntry[newKey] = true
            claimedEntry[oldKey] = true
        }
    }
}

function reconcileState(components, state) {
    const list = components || []
    const st = _cloneState(state)
    const keys = _assignKeys(list)
    const hasAtomIdComponents = list.some(function(c) { return _minAtomId(c.atomIds) !== null })
    if (!hasAtomIdComponents) return st

    const claimedComp = {}
    const claimedEntry = {}

    // Pass 1: exact key match ("comp:<minAtomId>")
    for (let i = 0; i < list.length; ++i) {
        const k = keys[i]
        if (Object.prototype.hasOwnProperty.call(st.entries, k)) {
            claimedComp[i] = true
            claimedEntry[k] = true
            _setEntryMeta(st.entries[k], list[i], i)
            st.entries[k].active = true
        }
    }

    // Pass 2: atom-ID Jaccard overlap migration
    _migrateByOverlap(list, keys, st, claimedComp, claimedEntry)

    // Pass 3: unambiguous bucketed (role, formula) migration sorted by component order
    _migrateSameRoleFormula(list, keys, st, claimedComp, claimedEntry)

    // Ensure active components retain metadata for subsequent edits.
    for (let i = 0; i < list.length; ++i) {
        if (claimedComp[i]) continue
        const k = keys[i]
        if (!st.entries[k]) {
            const fresh = _cloneEntry({})
            _setEntryMeta(fresh, list[i], i)
            fresh.active = true
            st.entries[k] = fresh
            claimedComp[i] = true
            claimedEntry[k] = true
        }
    }

    // Cap retained unclaimed entries (kept so Ctrl+Z Undo restores deleted component values).
    const finalKeys = Object.keys(st.entries)
    const unclaimed = []
    for (let i = 0; i < finalKeys.length; ++i) {
        const k = finalKeys[i]
        if (!claimedEntry[k]) {
            if (!_hasUserValues(st.entries[k])) {
                delete st.entries[k]
            } else {
                st.entries[k].active = false
                unclaimed.push(k)
            }
        }
    }
    const maxUnclaimed = 64
    if (unclaimed.length > maxUnclaimed) {
        for (let i = 0; i < unclaimed.length - maxUnclaimed; ++i) {
            delete st.entries[unclaimed[i]]
        }
    }
    return st
}

function deactivateEntries(state) {
    const st = _cloneState(state)
    const keys = Object.keys(st.entries)
    const kept = []
    for (let i = 0; i < keys.length; ++i) {
        const k = keys[i]
        if (!_hasUserValues(st.entries[k])) {
            delete st.entries[k]
        } else {
            st.entries[k].active = false
            kept.push(k)
        }
    }
    const maxUnclaimed = 64
    if (kept.length > maxUnclaimed) {
        for (let i = 0; i < kept.length - maxUnclaimed; ++i) {
            delete st.entries[kept[i]]
        }
    }
    return st
}

function recalculate(components, state) {
    const list = components || []
    const st = reconcileState(list, state)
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
        const parsedSpec = parseReagentSpec(spec)
        const volMl = computeVolumeMl(mmol, massMg, spec)
        const actualStr = saved.actualMg !== undefined ? String(saved.actualMg).trim() : ""
        const actualNum = (actualStr !== "" && !isNaN(Number(actualStr)) && isFinite(Number(actualStr)) && Number(actualStr) >= 0)
            ? Number(actualStr)
            : null
        const yieldPct = (c.role === "Product" && actualNum !== null && massMg > 0)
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
            specInvalid: parsedSpec.kind === "invalid",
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
    const list = components || []
    const next = reconcileState(list, state)
    const keys = _assignKeys(list)
    const calc = recalculate(list, next)
    let row = null
    for (let i = 0; i < calc.rows.length; ++i) {
        if (calc.rows[i].key === targetKey) { row = calc.rows[i]; break }
    }
    if (!row || row.role !== "Reactant") return next
    const newBase = (row.mmol > 0 && isFinite(row.mmol)) ? row.mmol : calc.baseMmol
    next.limitingKey = targetKey
    next.baseMmol = newBase
    for (let i = 0; i < calc.rows.length; ++i) {
        const r = calc.rows[i]
        if (r.role === "Product") continue
        if (!next.entries[r.key]) next.entries[r.key] = _cloneEntry({})
        const entry = next.entries[r.key]
        entry.equiv = (r.key === targetKey) ? 1.0 : ((newBase > 0 && r.mmol > 0) ? (r.mmol / newBase) : r.equiv)
        entry.active = true
        const cIdx = _findComponentIndexByKey(keys, r.key)
        _setEntryMeta(entry, cIdx >= 0 ? list[cIdx] : null, cIdx)
    }
    return next
}

function setEquiv(components, state, targetKey, newEquiv) {
    const val = Number(_normNumStr(newEquiv))
    const list = components || []
    const next = reconcileState(list, state)
    if (!(val > 0) || !isFinite(val)) return next
    const keys = _assignKeys(list)
    const calc = recalculate(list, next)
    if (targetKey === calc.limitingKey) return next
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].equiv = val
    next.entries[targetKey].active = true
    const cIdx = _findComponentIndexByKey(keys, targetKey)
    _setEntryMeta(next.entries[targetKey], cIdx >= 0 ? list[cIdx] : null, cIdx)
    return next
}

function setMmol(components, state, targetKey, newMmol) {
    const val = Number(_normNumStr(newMmol))
    const list = components || []
    const next = reconcileState(list, state)
    if (!(val > 0) || !isFinite(val)) return next
    const keys = _assignKeys(list)
    const calc = recalculate(list, next)
    if (targetKey === calc.limitingKey) {
        next.baseMmol = val
    } else if (calc.baseMmol > 0) {
        if (!next.entries[targetKey]) next.entries[targetKey] = {}
        next.entries[targetKey].equiv = val / calc.baseMmol
        next.entries[targetKey].active = true
        const cIdx = _findComponentIndexByKey(keys, targetKey)
        _setEntryMeta(next.entries[targetKey], cIdx >= 0 ? list[cIdx] : null, cIdx)
    }
    return next
}

function setMassMg(components, state, targetKey, mw, newMassMg) {
    const mass = Number(_normNumStr(newMassMg))
    const mwNum = Number(mw)
    if (!(mass > 0) || !(mwNum > 0) || !isFinite(mass) || !isFinite(mwNum)) return _cloneState(state)
    return setMmol(components, state, targetKey, mass / mwNum)
}

function setSpec(state, targetKey, specStr) {
    const next = _cloneState(state)
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].spec = String(specStr || "").trim()
    next.entries[targetKey].active = true
    return next
}

function setActualMg(state, targetKey, actualStr) {
    const next = _cloneState(state)
    const s = _normNumStr(actualStr)
    if (s !== "") {
        const n = Number(s)
        if (isNaN(n) || !isFinite(n) || n < 0) return next
    }
    if (!next.entries[targetKey]) next.entries[targetKey] = {}
    next.entries[targetKey].actualMg = s
    next.entries[targetKey].active = true
    return next
}

function _csvField(val) {
    let s = String(val === null || val === undefined ? "" : val)
    // Spreadsheets evaluate a cell that starts with = + - @ tab or CR as a formula. Compound
    // names and specs come from the document, so such text is prefixed with ' to keep it text.
    // Plain numbers (e.g. -1.5) are left alone.
    if (/^[=+\-@\t\r]/.test(s) && !/^[+-]?\d+(\.\d+)?$/.test(s)) s = "'" + s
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
