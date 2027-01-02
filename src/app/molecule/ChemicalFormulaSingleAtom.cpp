// src/app/molecule/ChemicalFormulaSingleAtom.cpp
#include "ChemicalFormulaTables.h"
#include "ElementData.h"
#include "indigo.h"

#include <QRegularExpression>
#include <algorithm>

namespace ChemicalFormulaParser::detail {

namespace {

bool parseChargeSuffix(const QString& rawTxt, int& outCharge) {
    outCharge = 0;
    QString txt = rawTxt.trimmed();
    if (txt.isEmpty()) return true;
    if (txt.startsWith(QLatin1Char('^'))) {
        txt = txt.mid(1);
        if (txt.isEmpty()) return false;
    }
    if (txt == QLatin1String("+")) { outCharge = 1; return true; }
    if (txt == QLatin1String("-")) { outCharge = -1; return true; }
    if (txt == QLatin1String("++")) { outCharge = 2; return true; }
    if (txt == QLatin1String("--")) { outCharge = -2; return true; }
    static const QRegularExpression kNumSign(QStringLiteral("^([1-8])([+-])$"));
    static const QRegularExpression kSignNum(QStringLiteral("^([+-])([1-8])$"));
    if (const auto m = kNumSign.match(txt); m.hasMatch()) {
        const int mag = m.captured(1).toInt();
        outCharge = (m.captured(2) == QLatin1String("+")) ? mag : -mag;
        return true;
    }
    if (const auto m = kSignNum.match(txt); m.hasMatch()) {
        const int mag = m.captured(2).toInt();
        outCharge = (m.captured(1) == QLatin1String("+")) ? mag : -mag;
        return true;
    }
    return false;
}

QString badValenceMessage(int molHandle) {
    const char* raw = indigoCheckBadValence(molHandle);
    return (raw && *raw) ? QString::fromUtf8(raw) : QString();
}

FormulaResolution validateSingleAtom(const SingleAtomSpec& spec, const FormulaContext& ctx) {
    FormulaResolution res;
    const ElementData::ElementInfo* info = ElementData::infoFor(spec.symbol);
    if (!info) return res;

    double baseMass = info->mass;
    if (spec.isotope > 0) {
        bool isoValid = false;
        baseMass = exactNuclideMass(info->number, spec.symbol, spec.isotope, &isoValid);
        if (!isoValid) {
            res.error = QStringLiteral("Invalid isotope mass number %1 for element %2.")
                            .arg(spec.isotope).arg(spec.symbol);
            return res;
        }
    }

    const int maxV = maxAllowedValenceForElement(info->number, spec.charge);
    if (ctx.incomingBondOrderSum > maxV) {
        res.error = QStringLiteral("%1 exceeds maximum valence (%2) for an atom with bond order sum %3.")
                        .arg(spec.symbol).arg(maxV).arg(ctx.incomingBondOrderSum);
        return res;
    }
    if (spec.explicitTypedH >= 0 && ctx.incomingBondOrderSum + spec.explicitTypedH > maxV) {
        res.error = QStringLiteral("%1H%2 exceeds valence (%3) for an atom with bond order sum %4.")
                        .arg(spec.symbol)
                        .arg(spec.explicitTypedH > 1 ? QString::number(spec.explicitTypedH) : QString())
                        .arg(maxV).arg(ctx.incomingBondOrderSum);
        return res;
    }

    ScratchIndigoSession sess;
    const int m = indigoCreateMolecule();
    if (m < 0) return res;
    const int a = indigoAddAtom(m, spec.symbol.toLatin1().constData());
    if (a < 0) { indigoFree(m); return res; }
    if (spec.isotope > 0) indigoSetIsotope(a, spec.isotope);
    if (spec.charge != 0) indigoSetCharge(a, spec.charge);
    for (int ord : ctx.incidentBondOrders) {
        const int d = indigoAddAtom(m, "C");
        const int b = indigoAddBond(a, d, ord);
        if (b >= 0) indigoFree(b);
        if (d >= 0) indigoFree(d);
    }

    int autoH = 0;
    indigoCountHydrogens(a, &autoH);
    const QString initialValErr = badValenceMessage(m);
    const bool hasValErr = !initialValErr.isEmpty();
    SingleAtomSpec validated = spec;

    const int desiredH = (spec.symbol == QLatin1String("H") && spec.explicitTypedH < 0)
        ? 0
        : spec.explicitTypedH;

    if (desiredH >= 0) {
        if (hasValErr || autoH != desiredH) {
            const int reqVal = ctx.incomingBondOrderSum + desiredH;
            indigoSetExplicitValence(a, reqVal);
            indigoCountHydrogens(a, &autoH);
            const QString retryValErr = badValenceMessage(m);
            if (!retryValErr.isEmpty() || autoH != desiredH) {
                indigoFree(a);
                indigoFree(m);
                res.error = QStringLiteral("Incompatible valence for %1 with %2 bond(s).")
                                .arg(spec.symbol).arg(ctx.incomingBondCount);
                return res;
            }
            validated.explicitValence = reqVal;
        }
    } else if (hasValErr) {
        indigoFree(a);
        indigoFree(m);
        res.error = QStringLiteral("Invalid valence for %1 (%2).")
                        .arg(spec.symbol, initialValErr);
        return res;
    }

    indigoFree(a);
    indigoFree(m);

    res.kind = FormulaKind::SingleAtom;
    res.singleAtom = validated;
    const int shownH = (desiredH >= 0) ? desiredH : std::max(0, autoH);
    res.molecularWeight = baseMass + shownH * 1.00794;
    res.molecularFormula = spec.symbol;
    if (shownH == 1) res.molecularFormula += QStringLiteral(" H");
    else if (shownH > 1) res.molecularFormula += QStringLiteral(" H%1").arg(shownH);

    QString label = info->title;
    if (spec.isotope == 2 && spec.symbol == QLatin1String("H")) label = QStringLiteral("Deuterium (D)");
    else if (spec.isotope == 3 && spec.symbol == QLatin1String("H")) label = QStringLiteral("Tritium (T)");
    res.summaryLabel = QStringLiteral("Element: %1 (%2)").arg(spec.symbol, label);
    return res;
}

bool applyOuterCharge(SingleAtomSpec& sp, bool hadInnerCharge, bool hasOuterCharge, int outerCharge) {
    if (!hasOuterCharge) return true;
    if (hadInnerCharge) return false;
    sp.charge = outerCharge;
    return true;
}

} // namespace

bool tryMatchSingleAtom(const QString& rawNorm, const FormulaContext& ctx, FormulaResolution& out) {
    QString s = rawNorm;
    bool bracketed = false;
    bool hasOuterCharge = false;
    int outerCharge = 0;

    if (s.startsWith(QLatin1Char('['))) {
        const int closeIdx = s.indexOf(QLatin1Char(']'));
        if (closeIdx < 2) return false;
        const QString outerTail = s.mid(closeIdx + 1).trimmed();
        if (!outerTail.isEmpty()) {
            if (!parseChargeSuffix(outerTail, outerCharge)) return false;
            hasOuterCharge = true;
        }
        s = s.mid(1, closeIdx - 1).trimmed();
        bracketed = true;
    }
    if (s.isEmpty() || s.size() > 14) return false;

    if (!bracketed && ctx.incomingBondCount <= 1 &&
        (s == QLatin1String("Ac") || s == QLatin1String("Pr") || s == QLatin1String("Ts"))) {
        return false;
    }

    static const QRegularExpression kDT(QStringLiteral("^([DT])(\\^?(?:[+-]|[1-8][+-]|[+-][1-8]))?$"));
    if (const auto m = kDT.match(s); m.hasMatch()) {
        SingleAtomSpec sp;
        sp.symbol = QStringLiteral("H");
        sp.isotope = (m.captured(1) == QLatin1String("D")) ? 2 : 3;
        const bool hadInner = !m.captured(2).isEmpty();
        if (!parseChargeSuffix(m.captured(2), sp.charge)) return false;
        if (!applyOuterCharge(sp, hadInner, hasOuterCharge, outerCharge)) return false;
        out = validateSingleAtom(sp, ctx);
        return true;
    }

    static const QRegularExpression kFwd(
        QStringLiteral("^(\\d{1,3})?([A-Z][a-z]?)(?:(H)(\\d{0,2}))?(\\^?(?:[+-]{1,2}|[1-8][+-]|[+-][1-8]))?$"));
    if (const auto m = kFwd.match(s); m.hasMatch()) {
        const QString sym = m.captured(2);
        if (ElementData::infoFor(sym)) {
            SingleAtomSpec sp;
            sp.symbol = sym;
            if (!m.captured(1).isEmpty()) {
                sp.isotope = m.captured(1).toInt();
                if (sp.isotope <= 0 || sp.isotope > 310) return false;
            }
            if (!m.captured(3).isEmpty()) {
                if (sym == QLatin1String("H")) return false;
                sp.explicitTypedH = m.captured(4).isEmpty() ? 1 : m.captured(4).toInt();
            }
            const bool hadInner = !m.captured(5).isEmpty();
            if (!parseChargeSuffix(m.captured(5), sp.charge)) return false;
            if (!applyOuterCharge(sp, hadInner, hasOuterCharge, outerCharge)) return false;
            out = validateSingleAtom(sp, ctx);
            return true;
        }
    }

    static const QRegularExpression kRev(
        QStringLiteral("^([+-])?(H)(\\d{0,2})(\\d{1,3})?([A-Z][a-z]?)(\\^?(?:[+-]{1,2}|[1-8][+-]|[+-][1-8]))?$"));
    if (const auto m = kRev.match(s); m.hasMatch()) {
        const QString sym = m.captured(5);
        if (ElementData::infoFor(sym) && sym != QLatin1String("H")) {
            if (!m.captured(1).isEmpty() && !m.captured(6).isEmpty()) return false;
            SingleAtomSpec sp;
            sp.symbol = sym;
            sp.explicitTypedH = m.captured(3).isEmpty() ? 1 : m.captured(3).toInt();
            if (sp.explicitTypedH <= 0) return false;
            if (!m.captured(4).isEmpty()) {
                sp.isotope = m.captured(4).toInt();
                if (sp.isotope <= 0 || sp.isotope > 310) return false;
            }
            const QString chgStr = !m.captured(6).isEmpty() ? m.captured(6) : m.captured(1);
            const bool hadInner = !chgStr.isEmpty();
            if (!parseChargeSuffix(chgStr, sp.charge)) return false;
            if (!applyOuterCharge(sp, hadInner, hasOuterCharge, outerCharge)) return false;
            out = validateSingleAtom(sp, ctx);
            return true;
        }
    }

    static const QRegularExpression kLeadSign(QStringLiteral("^([+-])([A-Z][a-z]?)$"));
    if (const auto m = kLeadSign.match(s); m.hasMatch()) {
        const QString sym = m.captured(2);
        if (ElementData::infoFor(sym)) {
            if (hasOuterCharge) return false;
            SingleAtomSpec sp;
            sp.symbol = sym;
            sp.charge = (m.captured(1) == QLatin1String("+")) ? 1 : -1;
            out = validateSingleAtom(sp, ctx);
            return true;
        }
    }
    return false;
}

bool resolveExactSingleAtomFromComposition(const QString& rawNorm,
                                           const QMap<QString, int>& counts,
                                           int netCharge,
                                           SingleAtomSpec& outSpec) {
    FormulaResolution base;
    const FormulaContext emptyCtx;
    if (!tryMatchSingleAtom(rawNorm, emptyCtx, base) ||
        base.kind != FormulaKind::SingleAtom ||
        base.singleAtom.charge != netCharge) {
        return false;
    }
    SingleAtomSpec req = base.singleAtom;
    if (req.symbol == QLatin1String("H")) {
        if (counts.size() != 1 || counts.value(QStringLiteral("H"), 0) != 1) return false;
        req.explicitTypedH = 0;
    } else {
        const int elemCnt = counts.value(req.symbol, 0);
        const int hCnt = counts.value(QStringLiteral("H"), 0);
        const int expectedKeys = (hCnt > 0 ? 1 : 0) + 1;
        if (elemCnt != 1 || counts.size() != expectedKeys) return false;
        req.explicitTypedH = hCnt;
    }
    const FormulaResolution exact = validateSingleAtom(req, emptyCtx);
    if (exact.kind != FormulaKind::SingleAtom) return false;
    outSpec = exact.singleAtom;
    return true;
}

} // namespace ChemicalFormulaParser::detail
