// src/app/molecule/ChemicalFormulaParser.cpp
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"
#include "ElementData.h"
#include "TemplateLibrary.h"
#include "indigo.h"

#include <algorithm>
#include <cmath>

namespace ChemicalFormulaParser {

namespace detail {

ScratchIndigoSession::ScratchIndigoSession() {
    sid = indigoAllocSessionId();
    indigoSetSessionId(sid);
}

ScratchIndigoSession::~ScratchIndigoSession() {
    indigoSetSessionId(sid);
    indigoFreeAllObjects();
    indigoReleaseSessionId(sid);
}

QString indigoGrossFormulaString(int molHandle) {
    if (molHandle < 0) return QString();
    const int fh = indigoGrossFormula(molHandle);
    if (fh < 0) return QString();
    const char* raw = indigoToString(fh);
    const QString out = raw ? QString::fromUtf8(raw) : QString();
    indigoFree(fh);
    return out;
}

QString subtractGrossHydrogens(const QString& indigoGross, int removeH) {
    if (removeH <= 0 || indigoGross.isEmpty()) return indigoGross;
    QStringList toks = indigoGross.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int i = 0; i < toks.size(); ++i) {
        const QString& t = toks[i];
        if (!t.startsWith(QLatin1Char('H'))) continue;
        bool digitsOnly = true;
        for (int k = 1; k < t.size(); ++k) {
            if (!t[k].isDigit()) { digitsOnly = false; break; }
        }
        if (!digitsOnly) continue;
        const int curH = (t.size() == 1) ? 1 : t.mid(1).toInt();
        const int remH = std::max(0, curH - removeH);
        if (remH == 0) toks.removeAt(i);
        else toks[i] = (remH == 1) ? QStringLiteral("H") : QStringLiteral("H%1").arg(remH);
        break;
    }
    return toks.join(QLatin1Char(' '));
}

bool synthesizeGroupMolfile(const QString& smiles,
                            const QList<int>& attachIndices,
                            const QString& displayLabel,
                            bool createSuperatom,
                            const FormulaContext& ctx,
                            SynthesizedGroup& out) {
    out = SynthesizedGroup{};
    ScratchIndigoSession sess;
    const int m = indigoLoadMoleculeFromString(smiles.toUtf8().constData());
    if (m < 0) {
        out.error = QStringLiteral("Could not parse formula structure.");
        return false;
    }
    const int nAtoms = indigoCountAtoms(m);
    if (nAtoms <= 0) {
        indigoFree(m);
        return false;
    }
    for (int idx : attachIndices) {
        if (idx < 0 || idx >= nAtoms) {
            indigoFree(m);
            return false;
        }
    }

    out.molecularFormula = indigoGrossFormulaString(m);
    double mw = indigoMolecularWeight(m);
    if (createSuperatom && ctx.incomingBondOrderSum > 0) {
        out.molecularFormula = subtractGrossHydrogens(out.molecularFormula, ctx.incomingBondOrderSum);
        mw = std::max(0.0, mw - 1.00794 * static_cast<double>(ctx.incomingBondOrderSum));
    }
    out.molecularWeight = mw;

    if (indigoLayout(m) < 0) {
        indigoFree(m);
        out.error = QStringLiteral("Could not lay out 2D coordinates.");
        return false;
    }

    if (createSuperatom && nAtoms >= 2 && !attachIndices.isEmpty()) {
        QList<int> allIdx;
        allIdx.reserve(nAtoms);
        for (int i = 0; i < nAtoms; ++i) allIdx.append(i);
        const QByteArray lbl = displayLabel.toUtf8();
        const int sup = indigoAddSuperatom(m, allIdx.size(), allIdx.data(), lbl.constData());
        if (sup >= 0) {
            indigoAddSGroupAttachmentPoint(sup, attachIndices.first(), -1, "");
            if (attachIndices.size() > 1 && attachIndices[1] != attachIndices[0]) {
                indigoAddSGroupAttachmentPoint(sup, attachIndices[1], -1, "");
            }
            indigoFree(sup);
        }
    }

    const char* mf = indigoMolfile(m);
    if (mf) out.molfile = QString::fromUtf8(mf);
    indigoFree(m);
    return !out.molfile.isEmpty();
}

} // namespace detail

namespace {

constexpr int kMaxElementCount = 100000;

bool parseFormulaCompositionRec(const QString& s, int& pos, QMap<QString, int>& outCounts) {
    while (pos < s.size()) {
        const QChar ch = s[pos];
        if (ch == QLatin1Char(')')) return true;
        if (ch == QLatin1Char('(')) {
            ++pos;
            QMap<QString, int> inner;
            if (!parseFormulaCompositionRec(s, pos, inner) || pos >= s.size() || s[pos] != QLatin1Char(')')) {
                return false;
            }
            ++pos;
            int mult = 1;
            const int numStart = pos;
            while (pos < s.size() && s[pos].isDigit()) ++pos;
            if (pos > numStart) {
                bool ok = false;
                mult = s.mid(numStart, pos - numStart).toInt(&ok);
                if (!ok || mult < 1 || mult > 999) return false;
            }
            if (inner.isEmpty()) return false;
            for (auto it = inner.constBegin(); it != inner.constEnd(); ++it) {
                if (it.value() > kMaxElementCount / mult) return false;
                const int add = it.value() * mult;
                if (outCounts[it.key()] > kMaxElementCount - add) return false;
                outCounts[it.key()] += add;
            }
            continue;
        }
        if (!ch.isUpper()) return false;
        QString sym;
        if (pos + 1 < s.size() && s[pos + 1].isLower()) {
            const QString two = s.mid(pos, 2);
            if (ElementData::infoFor(two)) { sym = two; pos += 2; }
        }
        if (sym.isEmpty()) {
            const QString one = s.mid(pos, 1);
            if (one == QLatin1String("D") || one == QLatin1String("T")) {
                sym = QStringLiteral("H");
                pos += 1;
            } else if (ElementData::infoFor(one)) {
                sym = one;
                pos += 1;
            } else {
                return false;
            }
        }
        int mult = 1;
        const int numStart = pos;
        while (pos < s.size() && s[pos].isDigit()) ++pos;
        if (pos > numStart) {
            bool ok = false;
            mult = s.mid(numStart, pos - numStart).toInt(&ok);
            if (!ok || mult < 1 || mult > 999) return false;
        }
        if (outCounts[sym] > kMaxElementCount - mult) return false;
        outCounts[sym] += mult;
    }
    return true;
}

void populateGroupMolMetrics(const QString& mf, int removeH, QString& outFormula, double& outMw) {
    detail::ScratchIndigoSession sess;
    const int probe = indigoLoadMoleculeFromString(mf.toUtf8().constData());
    if (probe < 0) return;
    QString formula = detail::indigoGrossFormulaString(probe);
    double mw = indigoMolecularWeight(probe);
    if (removeH > 0) {
        formula = detail::subtractGrossHydrogens(formula, removeH);
        mw = std::max(0.0, mw - 1.00794 * static_cast<double>(removeH));
    }
    outFormula = formula;
    outMw = mw;
    indigoFree(probe);
}

FormulaResolution resolveAliasEntry(const detail::GroupAliasEntry& entry,
                                    const FormulaContext& ctx,
                                    const TemplateLibrary* lib) {
    FormulaResolution res;
    if (ctx.incomingBondOrderSum > entry.attachFreeValence) {
        res.error = QStringLiteral("Group %1 cannot attach to an atom with bond order sum %2.")
                        .arg(QString::fromLatin1(entry.displayLabel))
                        .arg(ctx.incomingBondOrderSum);
        return res;
    }

    res.group.displayLabel = QString::fromLatin1(entry.displayLabel);
    res.group.attachFreeValence = entry.attachFreeValence;
    res.group.attachAtomIndices.append(entry.attachIdx0);
    if (entry.attachIdx1 >= 0) res.group.attachAtomIndices.append(entry.attachIdx1);

    if (entry.fgTemplateName && *entry.fgTemplateName && lib) {
        const QString tplName = QString::fromLatin1(entry.fgTemplateName);
        const int h = lib->functionalGroup(tplName);
        if (h >= 0) {
            const QString mf = lib->molfileText(h);
            populateGroupMolMetrics(mf, ctx.incomingBondOrderSum, res.molecularFormula, res.molecularWeight);
            res.group.fgTemplateName = tplName;
            res.group.molfile = mf;
            res.kind = FormulaKind::SubstituentGroup;
            res.summaryLabel = QStringLiteral("Group: %1 (%2)")
                                   .arg(res.group.displayLabel, QString::fromLatin1(entry.description));
            return res;
        }
    }

    if (entry.smiles && *entry.smiles) {
        const QString smi = QString::fromLatin1(entry.smiles);
        detail::SynthesizedGroup syn;
        if (!detail::synthesizeGroupMolfile(smi, res.group.attachAtomIndices, res.group.displayLabel,
                                            true, ctx, syn)) {
            res.error = syn.error;
            return res;
        }
        res.group.molfile = syn.molfile;
        res.molecularFormula = syn.molecularFormula;
        res.molecularWeight = syn.molecularWeight;
        res.group.smiles = smi;
        res.kind = FormulaKind::SubstituentGroup;
        res.summaryLabel = QStringLiteral("Group: %1 (%2)")
                               .arg(res.group.displayLabel, QString::fromLatin1(entry.description));
        return res;
    }

    if (entry.fgTemplateName && *entry.fgTemplateName) {
        res.group.fgTemplateName = QString::fromLatin1(entry.fgTemplateName);
        res.kind = FormulaKind::SubstituentGroup;
        res.summaryLabel = QStringLiteral("Group: %1 (%2)")
                               .arg(res.group.displayLabel, QString::fromLatin1(entry.description));
    }
    return res;
}

} // namespace

QString normalizeInput(const QString& raw) {
    QString out;
    out.reserve(raw.size());
    for (QChar ch : raw.trimmed()) {
        const ushort u = ch.unicode();
        if (u >= 0x2080 && u <= 0x2089) out.append(QChar('0' + (u - 0x2080)));
        else if (u == 0x2070) out.append(QLatin1Char('0'));
        else if (u == 0x00B9) out.append(QLatin1Char('1'));
        else if (u == 0x00B2) out.append(QLatin1Char('2'));
        else if (u == 0x00B3) out.append(QLatin1Char('3'));
        else if (u >= 0x2074 && u <= 0x2079) out.append(QChar('0' + (u - 0x2070)));
        else if (u == 0x207A) out.append(QLatin1Char('+'));
        else if (u == 0x207B || u == 0x2212 || u == 0x2013 || u == 0x2014 || u == 0x2010) out.append(QLatin1Char('-'));
        else out.append(ch);
    }
    return out.trimmed();
}

bool isMolecularFormulaQuery(const QString& raw, QMap<QString, int>* outElementCounts) {
    const QString norm = normalizeInput(raw);
    if (norm.isEmpty() || norm.size() > 128) return false;
    QMap<QString, int> counts;
    int pos = 0;
    if (!parseFormulaCompositionRec(norm, pos, counts) || pos != norm.size() || counts.isEmpty()) {
        return false;
    }
    if (outElementCounts) *outElementCounts = counts;
    return true;
}

bool isEmpiricalSumFormula(const QString& raw) {
    const QString norm = normalizeInput(raw);
    if (norm.isEmpty() || norm.contains(QLatin1Char('(')) || norm.contains(QLatin1Char(')'))) {
        return false;
    }
    QMap<QString, int> seen;
    int pos = 0;
    while (pos < norm.size()) {
        if (!norm[pos].isUpper()) return false;
        QString sym;
        if (pos + 1 < norm.size() && norm[pos + 1].isLower() && ElementData::infoFor(norm.mid(pos, 2))) {
            sym = norm.mid(pos, 2);
            pos += 2;
        } else if (ElementData::infoFor(norm.mid(pos, 1))) {
            sym = norm.mid(pos, 1);
            pos += 1;
        } else {
            return false;
        }
        if (seen.contains(sym)) return false;
        seen.insert(sym, 1);
        while (pos < norm.size() && norm[pos].isDigit()) ++pos;
    }
    return !seen.isEmpty();
}

QString canonicalFormulaKey(const QMap<QString, int>& counts) {
    QString out;
    auto appendPair = [&](const QString& sym, int cnt) {
        out.append(sym);
        if (cnt > 1) out.append(QString::number(cnt));
    };
    const bool hasC = counts.contains(QStringLiteral("C"));
    if (hasC) {
        appendPair(QStringLiteral("C"), counts.value(QStringLiteral("C")));
        if (counts.contains(QStringLiteral("H"))) {
            appendPair(QStringLiteral("H"), counts.value(QStringLiteral("H")));
        }
    }
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
        if (hasC && (it.key() == QLatin1String("C") || it.key() == QLatin1String("H"))) continue;
        appendPair(it.key(), it.value());
    }
    return out;
}

QString canonicalFormulaKeyFromIndigoGross(const QString& indigoGross) {
    QString compact = indigoGross;
    compact.remove(QLatin1Char(' '));
    QMap<QString, int> counts;
    if (!isMolecularFormulaQuery(compact, &counts)) return QString();
    return canonicalFormulaKey(counts);
}

FormulaResolution resolveStandalone(const QString& raw, const TemplateLibrary* lib) {
    const QString norm = normalizeInput(raw);
    FormulaResolution res;
    if (norm.isEmpty()) {
        res.error = QStringLiteral("Enter a chemical formula.");
        return res;
    }
    const FormulaContext emptyCtx;

    if (const auto* inorg = detail::findStandaloneInorganic(norm)) {
        const QString smi = QString::fromLatin1(inorg->smiles);
        detail::SynthesizedGroup syn;
        if (detail::synthesizeGroupMolfile(smi, {}, norm, false, emptyCtx, syn)) {
            res.group.molfile = syn.molfile;
            res.molecularFormula = syn.molecularFormula;
            res.molecularWeight = syn.molecularWeight;
            res.kind = FormulaKind::StandaloneMolecule;
            res.group.smiles = smi;
            res.group.displayLabel = norm;
            res.summaryLabel = QStringLiteral("%1 (%2)").arg(QString::fromLatin1(inorg->title), norm);
            return res;
        }
    }

    if (tryResolveCuratedStandalone2D(raw, res)) return res;

    if (detail::tryMatchSingleAtom(norm, emptyCtx, res)) return res;

    res = detail::tryParseCondensedFormula(norm, emptyCtx, true);
    if (res.isValid()) return res;

    if (const auto* mono = detail::findMonovalentAlias(norm)) {
        if (lib || (mono->smiles && *mono->smiles)) {
            return resolveAliasEntry(*mono, emptyCtx, lib);
        }
    }

    res.error = QStringLiteral("Unrecognized chemical formula: \"%1\".").arg(norm);
    return res;
}

FormulaResolution resolveForTarget(const QString& raw,
                                   const FormulaContext& ctx,
                                   const TemplateLibrary* lib) {
    const QString norm = normalizeInput(raw);
    FormulaResolution res;
    if (norm.isEmpty()) {
        res.error = QStringLiteral("Enter an element or formula.");
        return res;
    }
    if (ctx.incomingBondCount == 0) return resolveStandalone(norm, lib);

    if (ctx.incomingBondCount == 2 && ctx.incomingBondOrderSum == 2) {
        if (const auto* div = detail::findDivalentAlias(norm)) {
            return resolveAliasEntry(*div, ctx, lib);
        }
    }

    if (detail::tryMatchSingleAtom(norm, ctx, res)) return res;

    if (const auto* mono = detail::findMonovalentAlias(norm)) {
        return resolveAliasEntry(*mono, ctx, lib);
    }

    if (lib && ctx.incomingBondOrderSum <= 1 && lib->functionalGroup(norm) >= 0) {
        const int h = lib->functionalGroup(norm);
        res.group.fgTemplateName = norm;
        res.group.molfile = lib->molfileText(h);
        populateGroupMolMetrics(res.group.molfile, ctx.incomingBondOrderSum, res.molecularFormula, res.molecularWeight);
        res.group.displayLabel = norm;
        res.group.attachAtomIndices = {0};
        res.group.attachFreeValence = 1;
        res.kind = FormulaKind::SubstituentGroup;
        res.summaryLabel = QStringLiteral("Group: %1").arg(norm);
        return res;
    }

    res = detail::tryParseCondensedFormula(norm, ctx, false);
    if (res.isValid()) return res;

    res.error = QStringLiteral("Cannot identify \"%1\" for an atom with %2 bond(s).")
                    .arg(norm).arg(ctx.incomingBondCount);
    return res;
}

QList<FormulaSuggestion> suggest(const QString& prefix,
                                 const FormulaContext& ctx,
                                 const TemplateLibrary* lib,
                                 int limit) {
    Q_UNUSED(lib);
    QList<FormulaSuggestion> out;
    const QString norm = normalizeInput(prefix);
    if (norm.isEmpty() || limit <= 0) return out;
    const QString low = norm.toLower();

    auto addUnique = [&](const QString& tok, const QString& title, const QString& cat) {
        for (const auto& s : out) {
            if (s.token == tok) return;
        }
        out.append({tok, title, cat});
    };

    if (ctx.incomingBondCount == 2 && ctx.incomingBondOrderSum == 2) {
        for (const auto& e : detail::allDivalentAliases()) {
            const QString k = QString::fromLatin1(e.key);
            if (k.toLower().startsWith(low)) {
                addUnique(k, QString::fromLatin1(e.description), QStringLiteral("Linker"));
                if (out.size() >= limit) return out;
            }
        }
    }

    if (ctx.incomingBondOrderSum <= 1) {
        for (const auto& e : detail::allMonovalentAliases()) {
            const QString k = QString::fromLatin1(e.key);
            if (k.toLower().startsWith(low)) {
                addUnique(k, QString::fromLatin1(e.description), QStringLiteral("Group"));
                if (out.size() >= limit) return out;
            }
        }
    }

    if (ctx.incomingBondCount == 0) {
        for (const auto& r : suggestCuratedReagents(norm, limit)) {
            addUnique(r.token, r.title, r.category);
            if (out.size() >= limit) return out;
        }
        for (const auto& e : detail::allStandaloneInorganics()) {
            const QString k = QString::fromLatin1(e.key);
            if (k.toLower().startsWith(low)) {
                addUnique(k, QString::fromLatin1(e.title), QStringLiteral("Formula"));
                if (out.size() >= limit) return out;
            }
        }
    }

    for (int z = 1; z <= 118 && out.size() < limit; ++z) {
        const QString sym = ElementData::symbolForNumber(z);
        if (!sym.isEmpty() && sym.toLower().startsWith(low)) {
            const auto* info = ElementData::infoFor(sym);
            addUnique(sym, info ? info->title : sym, QStringLiteral("Element"));
        }
    }
    return out;
}

} // namespace ChemicalFormulaParser
