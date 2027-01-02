// src/app/molecule/ChemicalFormulaCondensed.cpp
#include "ChemicalFormulaTables.h"
#include "ChemicalFormulaCondensedInternal.h"
#include "indigo.h"

#include <QList>

namespace ChemicalFormulaParser::detail {

namespace {

using namespace condensed;

constexpr qint64 kMaxFragmentAtoms = 400;

SubFrag parseSegment(const QString& s, int depth) {
    SubFrag out;
    if (depth > 8 || s.isEmpty()) return out;

    int pos = 0;
    if (s[pos] == QLatin1Char('=')) { out.leadingBondOrder = 2; ++pos; }
    else if (s[pos] == QLatin1Char('#')) { out.leadingBondOrder = 3; ++pos; }
    else if (s[pos] == QLatin1Char('-')) { out.leadingBondOrder = 1; ++pos; }

    QList<SubFrag> pendingPrefix;
    qint64 pendingPrefixAtoms = 0;
    int pendingBondOrder = 0;
    int lastTail = -1;
    int firstHead = -1;

    auto canAddAtoms = [&](qint64 addCount) -> bool {
        return addCount >= 0 &&
               static_cast<qint64>(out.graph.atoms.size()) + pendingPrefixAtoms + addCount <= kMaxFragmentAtoms;
    };

    auto attachSubToBackbone = [&](const SubFrag& sub, int bondOrder, bool explicitLeadBond) -> bool {
        if (!canAddAtoms(static_cast<qint64>(sub.graph.atoms.size()))) return false;
        const auto [h, t] = out.graph.mergeSub(sub.graph, sub.head, sub.tail);
        if (h < 0 || t < 0) return false;
        if (firstHead < 0) firstHead = h;
        if (lastTail >= 0) {
            out.graph.addBond(lastTail, h, bondOrder > 0 ? bondOrder : 1, explicitLeadBond);
        }
        lastTail = t;
        for (const SubFrag& pf : pendingPrefix) {
            const int pfAttach = (pf.graph.freeVal(pf.head) > 0) ? pf.head : pf.tail;
            const auto [ph, pt] = out.graph.mergeSub(pf.graph, pfAttach, pfAttach);
            out.graph.addBond(h, ph, 1);
            Q_UNUSED(pt);
        }
        pendingPrefix.clear();
        pendingPrefixAtoms = 0;
        return true;
    };

    while (pos < s.size()) {
        const QChar ch = s[pos];
        if (ch == QLatin1Char('=') || ch == QLatin1Char('#') || ch == QLatin1Char('-')) {
            if (pendingBondOrder > 0 || lastTail < 0) return SubFrag{};
            pendingBondOrder = (ch == QLatin1Char('=')) ? 2 : ((ch == QLatin1Char('#')) ? 3 : 1);
            ++pos;
            continue;
        }

        if (ch == QLatin1Char('(')) {
            int depthParen = 0;
            int closePos = -1;
            for (int k = pos; k < s.size(); ++k) {
                if (s[k] == QLatin1Char('(')) ++depthParen;
                else if (s[k] == QLatin1Char(')')) {
                    if (--depthParen == 0) { closePos = k; break; }
                }
            }
            if (closePos < 0) return SubFrag{};
            const QString inner = s.mid(pos + 1, closePos - pos - 1);
            pos = closePos + 1;
            const int rep = readInt(s, pos);
            if (rep < 1) return SubFrag{};

            const SubFrag sub = parseSegment(inner, depth + 1);
            if (!sub.valid) return SubFrag{};
            if (!canAddAtoms(static_cast<qint64>(sub.graph.atoms.size()) * rep)) return SubFrag{};

            const int subTotFree = sub.graph.totalFreeVal();
            if (lastTail < 0) {
                if (pendingBondOrder > 0) return SubFrag{};
                if (subTotFree == 1) {
                    for (int r = 0; r < rep; ++r) {
                        pendingPrefix.append(sub);
                        pendingPrefixAtoms += sub.graph.atoms.size();
                    }
                } else {
                    for (int r = 0; r < rep; ++r) {
                        if (!attachSubToBackbone(sub, 1, false)) return SubFrag{};
                    }
                }
            } else {
                if (pendingBondOrder > 0 && sub.leadingBondOrder > 0) return SubFrag{};
                const bool hasExplicitOrd = (pendingBondOrder > 0 || sub.leadingBondOrder > 0);
                const int ord = (pendingBondOrder > 0)
                    ? pendingBondOrder
                    : ((sub.leadingBondOrder > 0) ? sub.leadingBondOrder : 1);
                const int neededForPendantDoubles = 2 * rep + (pos < s.size() ? 1 : 0);
                const bool divalentChain = (subTotFree == 2 && sub.leadingBondOrder == 0 && ord == 1 &&
                                            out.graph.freeVal(lastTail) < neededForPendantDoubles);
                if (divalentChain) {
                    for (int r = 0; r < rep; ++r) {
                        if (!attachSubToBackbone(sub, 1, r == 0 && hasExplicitOrd)) return SubFrag{};
                    }
                } else {
                    if (out.graph.freeVal(lastTail) < ord * rep) return SubFrag{};
                    const int subAttach = (sub.graph.freeVal(sub.head) >= ord) ? sub.head : sub.tail;
                    if (sub.graph.freeVal(subAttach) < ord) return SubFrag{};
                    for (int r = 0; r < rep; ++r) {
                        const auto [sh, st] = out.graph.mergeSub(sub.graph, subAttach, subAttach);
                        out.graph.addBond(lastTail, sh, ord, hasExplicitOrd);
                        Q_UNUSED(st);
                    }
                }
            }
            pendingBondOrder = 0;
            continue;
        }

        SubFrag unit;
        if (tryMatchIdiom(s, pos, unit)) {
            if (!attachSubToBackbone(unit, pendingBondOrder, pendingBondOrder > 0)) return SubFrag{};
            pendingBondOrder = 0;
            continue;
        }

        unit = makeBranchedShorthand(s, pos);
        if (unit.valid) {
            const int rep = (pos < s.size() && s[pos].isDigit()) ? readInt(s, pos) : 1;
            if (rep < 1 || !canAddAtoms(static_cast<qint64>(unit.graph.atoms.size()) * rep)) return SubFrag{};
            if (rep > 1 && lastTail < 0) {
                for (int r = 0; r < rep; ++r) {
                    pendingPrefix.append(unit);
                    pendingPrefixAtoms += unit.graph.atoms.size();
                }
            } else if (rep > 1 && lastTail >= 0) {
                if (pendingBondOrder > 1) return SubFrag{};
                for (int r = 0; r < rep; ++r) {
                    const auto [sh, st] = out.graph.mergeSub(unit.graph, unit.head, unit.head);
                    out.graph.addBond(lastTail, sh, 1, pendingBondOrder > 0);
                    Q_UNUSED(st);
                }
            } else if (!attachSubToBackbone(unit, pendingBondOrder, pendingBondOrder > 0)) {
                return SubFrag{};
            }
            pendingBondOrder = 0;
            continue;
        }

        int leadingH = 0;
        if (lastTail < 0 && ch == QLatin1Char('H')) {
            const int save = pos;
            ++pos;
            leadingH = readInt(s, pos);
            if (leadingH < 1 || pos >= s.size() || !s[pos].isUpper()) {
                pos = save;
                leadingH = 0;
            }
        }

        const QString sym = readElementSymbol(s, pos);
        if (sym.isEmpty()) return SubFrag{};
        const int symVal = defaultNeutralValenceForElement(sym);
        if (symVal <= 0) return SubFrag{};

        int count = 1;
        if (pos < s.size() && s[pos].isDigit()) {
            count = readInt(s, pos);
            if (count < 1) return SubFrag{};
        }

        int hCount = leadingH;
        if (count == 1 && pos < s.size() && s[pos] == QLatin1Char('H') &&
            !(pos + 1 < s.size() && s[pos + 1].isLower())) {
            ++pos;
            const int h = readInt(s, pos);
            if (h < 1) return SubFrag{};
            hCount += h;
        }

        if (count > 1 && isHalogen(sym) && lastTail >= 0) {
            if (pendingBondOrder > 1 || !canAddAtoms(count)) return SubFrag{};
            for (int r = 0; r < count; ++r) {
                out.graph.addBond(lastTail, out.graph.addAtom(sym, 1, 0), 1, true);
            }
            pendingBondOrder = 0;
            continue;
        }
        if (count > 1 || !canAddAtoms(1)) return SubFrag{};

        const int atomIdx = out.graph.addAtom(sym, symVal, hCount);
        if (sym == QLatin1String("C") || sym == QLatin1String("Si") ||
            sym == QLatin1String("B") || sym == QLatin1String("P") || sym == QLatin1String("S")) {
            while (pos < s.size() && s[pos].isUpper()) {
                int peek = pos;
                const QString hs = readElementSymbol(s, peek);
                if (!isHalogen(hs)) break;
                const int hRep = (peek < s.size() && s[peek].isDigit()) ? readInt(s, peek) : 1;
                if (hRep < 1 || out.graph.freeVal(atomIdx) < hRep || !canAddAtoms(hRep)) break;
                if (hRep == 1 && peek == s.size() && lastTail >= 0 && out.graph.freeVal(atomIdx) == 1) break;
                for (int r = 0; r < hRep; ++r) out.graph.addBond(atomIdx, out.graph.addAtom(hs, 1, 0), 1, true);
                pos = peek;
            }
        }

        if (firstHead < 0) firstHead = atomIdx;
        if (lastTail >= 0) {
            out.graph.addBond(lastTail, atomIdx, pendingBondOrder > 0 ? pendingBondOrder : 1, pendingBondOrder > 0);
        }
        lastTail = atomIdx;
        for (const SubFrag& pf : pendingPrefix) {
            const int pfAttach = (pf.graph.freeVal(pf.head) > 0) ? pf.head : pf.tail;
            const auto [ph, pt] = out.graph.mergeSub(pf.graph, pfAttach, pfAttach);
            out.graph.addBond(atomIdx, ph, 1);
            Q_UNUSED(pt);
        }
        pendingPrefix.clear();
        pendingPrefixAtoms = 0;
        pendingBondOrder = 0;
    }

    if (!pendingPrefix.isEmpty() || pendingBondOrder > 0 || firstHead < 0 || lastTail < 0) return SubFrag{};
    if (out.graph.anyOverValence()) return SubFrag{};
    out.head = firstHead;
    out.tail = lastTail;
    out.valid = true;
    return out;
}

} // namespace

FormulaResolution tryParseCondensedFormula(const QString& normalized,
                                           const FormulaContext& ctx,
                                           bool standalone) {
    FormulaResolution res;
    if (normalized.size() < 2 || normalized.size() > 96) return res;

    const bool leadDash = normalized.startsWith(QLatin1Char('-'));
    const bool trailDash = normalized.endsWith(QLatin1Char('-'));
    QString core = normalized;
    if (leadDash) core.remove(0, 1);
    if (trailDash && !core.isEmpty()) core.chop(1);
    if (core.isEmpty()) return res;

    SubFrag frag = parseSegment(core, 0);
    if (!frag.valid || frag.graph.atoms.size() < 2) return res;
    if (leadDash && frag.leadingBondOrder > 0) return res;
    const int explicitLeadOrd = leadDash ? 1 : frag.leadingBondOrder;

    for (int pass = 0; pass < 2; ++pass) {
        for (CBond& b : frag.graph.bonds) {
            while (!b.explicitOrder && b.order < 3 && frag.graph.freeVal(b.u) > 0 && frag.graph.freeVal(b.v) > 0) {
                ++b.order;
                ++frag.graph.atoms[b.u].usedOrder;
                ++frag.graph.atoms[b.v].usedOrder;
            }
        }
    }
    if (frag.graph.anyOverValence()) return res;

    int attachIdx = -1;
    if (standalone || ctx.incomingBondCount == 0) {
        if (explicitLeadOrd > 0 || trailDash || frag.graph.totalFreeVal() != 0) return res;
    } else {
        const int needed = ctx.incomingBondOrderSum;
        if (explicitLeadOrd > 0 && trailDash) {
            if (ctx.incomingBondCount != 2 || explicitLeadOrd != 1 || needed != 2) return res;
            attachIdx = frag.head;
        } else if (explicitLeadOrd > 0) {
            if (ctx.incomingBondCount != 1 || explicitLeadOrd != needed) return res;
            attachIdx = frag.head;
        } else if (trailDash) {
            if (ctx.incomingBondCount != 1 || needed != 1) return res;
            attachIdx = frag.tail;
        } else if (frag.graph.freeVal(frag.head) == needed && frag.graph.totalFreeVal() == needed) {
            attachIdx = frag.head;
        } else if (frag.graph.freeVal(frag.tail) == needed && frag.graph.totalFreeVal() == needed) {
            attachIdx = frag.tail;
        } else {
            return res;
        }

        if (attachIdx < 0 || frag.graph.freeVal(attachIdx) < needed || frag.graph.totalFreeVal() != needed) return res;
        if (ctx.incomingBondCount > 1 && !(ctx.incomingBondCount == 2 && needed == 2)) return res;
    }

    ScratchIndigoSession sess;
    const int mol = buildIndigoMolFromGraph(frag.graph);
    if (mol < 0) return res;

    const int checkMol = indigoClone(mol);
    if (checkMol < 0) { indigoFree(mol); return res; }
    if (attachIdx >= 0) {
        const int targetA = indigoGetAtom(checkMol, attachIdx);
        for (int ord : ctx.incidentBondOrders) {
            const int dummy = indigoAddAtom(checkMol, "C");
            const int b = indigoAddBond(targetA, dummy, ord);
            if (b >= 0) indigoFree(b);
            if (dummy >= 0) indigoFree(dummy);
        }
        if (targetA >= 0) indigoFree(targetA);
    }
    const char* badVal = indigoCheckBadValence(checkMol);
    const bool valenceOk = (!badVal || !*badVal);
    indigoFree(checkMol);
    if (!valenceOk) { indigoFree(mol); return res; }

    const char* rawSmi = indigoSmiles(mol);
    const QString smi = rawSmi ? QString::fromUtf8(rawSmi) : QString();
    res.molecularFormula = indigoGrossFormulaString(mol);
    res.molecularWeight = indigoMolecularWeight(mol);
    indigoFree(mol);
    if (smi.isEmpty()) return res;

    QList<int> attachList;
    if (attachIdx >= 0) {
        attachList.append(attachIdx);
        if (ctx.incomingBondCount == 2) attachList.append(attachIdx);
    }
    SynthesizedGroup syn;
    const bool isSub = (!standalone && ctx.incomingBondCount > 0);
    if (!synthesizeGroupMolfile(smi, attachList, core, isSub, ctx, syn)) {
        return res;
    }

    res.kind = isSub ? FormulaKind::SubstituentGroup : FormulaKind::StandaloneMolecule;
    res.group.molfile = syn.molfile;
    res.molecularFormula = syn.molecularFormula;
    res.molecularWeight = syn.molecularWeight;
    res.group.smiles = smi;
    res.group.attachAtomIndices = attachList;
    res.group.attachFreeValence = isSub ? ctx.incomingBondOrderSum : 0;
    res.group.displayLabel = core;
    res.summaryLabel = isSub
        ? QStringLiteral("Condensed group: -%1").arg(core)
        : QStringLiteral("Condensed formula: %1").arg(core);
    return res;
}

} // namespace ChemicalFormulaParser::detail
