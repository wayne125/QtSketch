// src/app/molecule/ChemicalFormulaTextParser.cpp
#include "ChemicalFormulaTextInternal.h"
#include "ChemicalFormulaTables.h"
#include "ElementData.h"

#include <QRegularExpression>

namespace ChemicalFormulaParser::text_detail {

namespace {

bool readOptionalMult(const QString& s, int& pos, int& outMult) {
    outMult = 1;
    const int start = pos;
    while (pos < s.size() && s[pos].isDigit()) ++pos;
    if (pos == start) return true;
    bool ok = false;
    outMult = s.mid(start, pos - start).toInt(&ok);
    return ok && outMult >= 1 && outMult <= 999;
}

bool parseChargeToken(const QString& raw, int& outCharge) {
    outCharge = 0;
    QString t = raw.trimmed();
    if (t.isEmpty()) return true;
    if (t.startsWith(QLatin1Char('^'))) {
        t = t.mid(1);
        if (t.isEmpty()) return false;
    }
    if (t == QLatin1String("+")) { outCharge = 1; return true; }
    if (t == QLatin1String("-")) { outCharge = -1; return true; }
    if (t == QLatin1String("++")) { outCharge = 2; return true; }
    if (t == QLatin1String("--")) { outCharge = -2; return true; }
    static const QRegularExpression kChg(QStringLiteral("^(?:([0-9]{1,2})([+-])|([+-])([0-9]{1,2}))$"));
    const auto m = kChg.match(t);
    if (!m.hasMatch()) return false;
    const bool numFirst = !m.captured(2).isEmpty();
    const int mag = (numFirst ? m.captured(1) : m.captured(4)).toInt();
    if (mag <= 0 || mag > 12) return false;
    const bool neg = (numFirst ? m.captured(2) : m.captured(3)) == QLatin1String("-");
    outCharge = neg ? -mag : mag;
    return true;
}

int findMatchingBracket(const QString& s, int openPos, QChar openCh, QChar closeCh) {
    int depth = 0;
    for (int i = openPos; i < s.size(); ++i) {
        if (s[i] == openCh) ++depth;
        else if (s[i] == closeCh && --depth == 0) return i;
    }
    return -1;
}

bool parseInBracketCharge(const QString& inner, QString& bodyOut, int& chargeOut) {
    bodyOut = inner;
    chargeOut = 0;
    static const QRegularExpression kSpacedChg(
        QStringLiteral("^(.*)\\s+(\\^?(?:[0-9]{1,2}[+-]|[+-][0-9]{0,2}|\\+\\+|--))$"));
    if (const auto m = kSpacedChg.match(inner); m.hasMatch()) {
        bodyOut = m.captured(1).trimmed();
        return !bodyOut.isEmpty() && parseChargeToken(m.captured(2), chargeOut);
    }
    return splitTrailingCharge(inner, bodyOut, chargeOut);
}

bool looksLikeTrivalentLanthanideOrActinidePrefix(const QString& s, int afterPos) {
    const QString rest = s.mid(afterPos);
    return rest == QLatin1String("Cl3") || rest == QLatin1String("Br3") ||
           rest == QLatin1String("F3") || rest == QLatin1String("I3") ||
           rest == QLatin1String("2O3") || rest == QLatin1String("(NO3)3") ||
           rest == QLatin1String("(OTf)3") || rest == QLatin1String("(OAc)3") ||
           rest == QLatin1String("2(SO4)3");
}

bool parseSegmentBodyRec(const QString& s, int& pos, int depth,
                         bool atSquareBracketHead, ParsedComposition& out);

bool tryParseBracketedSingleAtom(const QString& s, int& pos, ParsedComposition& out, bool& matched) {
    matched = false;
    if (pos >= s.size() || s[pos] != QLatin1Char('[')) return true;

    const int closePos = findMatchingBracket(s, pos, QLatin1Char('['), QLatin1Char(']'));
    if (closePos < 0) return true;
    const QString inside = s.mid(pos + 1, closePos - pos - 1).trimmed();

    static const QRegularExpression kSingleBracket(
        QStringLiteral("^(\\d{1,3})?([A-Z][a-z]{0,2})\\s*(\\^?(?:[0-9]{1,2}[+-]|[+-][0-9]{0,2}|\\+\\+|--))?$"));
    const auto m = kSingleBracket.match(inside);
    if (!m.hasMatch()) return true;

    QString sym = m.captured(2);
    const bool hasIso = !m.captured(1).isEmpty();
    int massNum = hasIso ? m.captured(1).toInt() : 0;
    if (hasIso && massNum <= 0) {
        matched = true;
        return false;
    }
    if (sym == QLatin1String("D") && !hasIso) { sym = QStringLiteral("H"); massNum = 2; }
    else if (sym == QLatin1String("T") && !hasIso) { sym = QStringLiteral("H"); massNum = 3; }

    const auto* eInfo = ElementData::infoFor(sym);
    if (!eInfo) return true;

    matched = true;
    int inCharge = 0;
    if (!m.captured(3).isEmpty() && !parseChargeToken(m.captured(3), inCharge)) return false;

    double isoMass = 0.0;
    if (massNum > 0) {
        bool isoValid = false;
        isoMass = detail::exactNuclideMass(eInfo->number, sym, massNum, &isoValid);
        if (!isoValid) return false;
    }

    int nextPos = closePos + 1;
    int mult = 1;
    if (!readOptionalMult(s, nextPos, mult)) return false;

    QMap<QString, int> single;
    single.insert(sym, 1);
    if (!addCountsChecked(out.counts, single, mult, out.totalAtoms)) return false;
    if (massNum > 0) {
        const double pMass = principalIsotopeMass(eInfo->number);
        const double monoM = (pMass > 0.0) ? pMass : eInfo->mass;
        out.extraIsoStandardMassDelta += (isoMass - eInfo->mass) * mult;
        out.extraIsoMonoMassDelta += (isoMass - monoM) * mult;
    }
    if (inCharge != 0) {
        out.netCharge += inCharge * mult;
        out.hadExplicitCharge = true;
    }
    out.hadBrackets = true;
    pos = nextPos;
    return true;
}

bool tryParseBracketGroup(const QString& s, int& pos, int depth, ParsedComposition& out) {
    const QChar openCh = s[pos];
    const QChar closeCh = (openCh == QLatin1Char('(')) ? QLatin1Char(')') : QLatin1Char(']');
    const int closePos = findMatchingBracket(s, pos, openCh, closeCh);
    if (closePos < 0) return false;

    QString innerStr = s.mid(pos + 1, closePos - pos - 1).trimmed();
    if (innerStr.isEmpty()) return false;

    int innerCharge = 0;
    if (openCh == QLatin1Char('[')) {
        QString stripped;
        if (!parseInBracketCharge(innerStr, stripped, innerCharge)) return false;
        innerStr = stripped.trimmed();
        if (innerStr.isEmpty()) return false;
    }

    int innerPos = 0;
    ParsedComposition inner;
    if (!parseSegmentBodyRec(innerStr, innerPos, depth + 1, openCh == QLatin1Char('['), inner) ||
        innerPos != innerStr.size()) {
        return false;
    }
    if (innerCharge != 0 && inner.hadExplicitCharge) return false;

    int nextPos = closePos + 1;
    int mult = 1;
    if (!readOptionalMult(s, nextPos, mult)) return false;
    if (!addCountsChecked(out.counts, inner.counts, mult, out.totalAtoms)) return false;

    const int totalInnerCharge = inner.netCharge + innerCharge;
    out.netCharge += totalInnerCharge * mult;
    out.hadExplicitCharge = out.hadExplicitCharge || inner.hadExplicitCharge || (innerCharge != 0);
    out.deuteriumCount += inner.deuteriumCount * mult;
    out.tritiumCount += inner.tritiumCount * mult;
    out.extraIsoStandardMassDelta += inner.extraIsoStandardMassDelta * mult;
    out.extraIsoMonoMassDelta += inner.extraIsoMonoMassDelta * mult;
    out.hadBrackets = true;
    if (openCh == QLatin1Char('[') && inner.isBareSquareBracketMacro && totalInnerCharge == 0) {
        out.isBareSquareBracketMacro = true;
    }
    pos = nextPos;
    return true;
}

bool tryParseHyphenatedAlkyl(const QString& s, int& pos, ParsedComposition& out, bool& matched) {
    matched = false;
    const QChar ch = s[pos];
    if ((ch != QLatin1Char('n') && ch != QLatin1Char('s') &&
         ch != QLatin1Char('t') && ch != QLatin1Char('i')) ||
        pos + 3 >= s.size() || s[pos + 1] != QLatin1Char('-')) {
        return true;
    }
    const QString cand = QString(ch) + s.mid(pos + 2, 2);
    const char* macroFormula = nullptr;
    if (cand == QLatin1String("nBu") || cand == QLatin1String("sBu") ||
        cand == QLatin1String("tBu") || cand == QLatin1String("iBu")) {
        macroFormula = "C4H9";
    } else if (cand == QLatin1String("nPr") || cand == QLatin1String("iPr")) {
        macroFormula = "C3H7";
    }
    if (!macroFormula) return true;

    matched = true;
    pos += 4;
    int mult = 1;
    if (!readOptionalMult(s, pos, mult)) return false;
    QMap<QString, int> mc;
    return parsePlainElementalSum(QString::fromLatin1(macroFormula), mc) &&
           addCountsChecked(out.counts, mc, mult, out.totalAtoms);
}

bool tryParseOrganicMacro(const QString& s, int& pos, int depth, bool atSquareBracketHead,
                          ParsedComposition& out, bool& matched) {
    matched = false;
    const bool metalHead = (atSquareBracketHead && pos == 0);
    const bool trivalentHead = (depth == 0 && pos == 0 &&
                                looksLikeTrivalentLanthanideOrActinidePrefix(s, pos + 2));

    if (!metalHead && !trivalentHead && (s.mid(pos, 2) == QLatin1String("Ac") ||
                                         s.mid(pos, 2) == QLatin1String("Pr"))) {
        const QString formula = (s.mid(pos, 2) == QLatin1String("Ac"))
            ? QStringLiteral("C2H3O") : QStringLiteral("C3H7");
        matched = true;
        pos += 2;
        int mult = 1;
        if (!readOptionalMult(s, pos, mult)) return false;
        QMap<QString, int> mc;
        return parsePlainElementalSum(formula, mc) &&
               addCountsChecked(out.counts, mc, mult, out.totalAtoms);
    }

    int count = 0;
    const MacroSpec* macros = ligandMacros(count);
    for (int i = 0; i < count; ++i) {
        const auto& m = macros[i];
        if (m.bracketOnly && depth == 0) continue;
        const QString tok = QString::fromLatin1(m.token);
        if (metalHead && tok == QLatin1String("Ts")) continue;
        if (s.mid(pos, tok.size()) != tok) continue;
        const int endPos = pos + tok.size();
        if (endPos < s.size() && s[endPos].isLower()) continue;
        matched = true;
        pos = endPos;
        int mult = 1;
        if (!readOptionalMult(s, pos, mult)) return false;
        QMap<QString, int> mc;
        return parsePlainElementalSum(QString::fromLatin1(m.formula), mc) &&
               addCountsChecked(out.counts, mc, mult, out.totalAtoms);
    }
    return true;
}

bool tryParseElementToken(const QString& s, int& pos, ParsedComposition& out) {
    if (!s[pos].isUpper()) return false;
    QString sym;
    bool isD = false;
    bool isT = false;
    if (pos + 1 < s.size() && s[pos + 1].isLower()) {
        const QString two = s.mid(pos, 2);
        if (ElementData::infoFor(two)) { sym = two; pos += 2; }
    }
    if (sym.isEmpty()) {
        const QString one = s.mid(pos, 1);
        if (one == QLatin1String("D")) { sym = QStringLiteral("H"); isD = true; pos += 1; }
        else if (one == QLatin1String("T")) { sym = QStringLiteral("H"); isT = true; pos += 1; }
        else if (ElementData::infoFor(one)) { sym = one; pos += 1; }
        else return false;
    }
    int mult = 1;
    if (!readOptionalMult(s, pos, mult)) return false;
    QMap<QString, int> elem;
    elem.insert(sym, 1);
    if (!addCountsChecked(out.counts, elem, mult, out.totalAtoms)) return false;
    if (isD) out.deuteriumCount += mult;
    if (isT) out.tritiumCount += mult;
    return true;
}

bool parseSegmentBodyRec(const QString& s, int& pos, int depth,
                         bool atSquareBracketHead, ParsedComposition& out) {
    if (depth > kMaxBracketDepth) return false;
    int tokenCount = 0;
    bool onlyOrganicMacro = true;

    while (pos < s.size()) {
        const QChar ch = s[pos];
        if (ch == QLatin1Char(')') || ch == QLatin1Char(']')) return false;

        bool matched = false;
        if (ch == QLatin1Char('[')) {
            if (!tryParseBracketedSingleAtom(s, pos, out, matched)) return false;
            if (matched) { ++tokenCount; onlyOrganicMacro = false; continue; }
        }
        if (ch == QLatin1Char('(') || ch == QLatin1Char('[')) {
            if (!tryParseBracketGroup(s, pos, depth, out)) return false;
            ++tokenCount;
            if (tokenCount > 1) out.isBareSquareBracketMacro = false;
            onlyOrganicMacro = false;
            continue;
        }
        if (!tryParseHyphenatedAlkyl(s, pos, out, matched)) return false;
        if (matched) { ++tokenCount; continue; }

        if (!tryParseOrganicMacro(s, pos, depth, atSquareBracketHead, out, matched)) return false;
        if (matched) { ++tokenCount; continue; }

        if (!tryParseElementToken(s, pos, out)) return false;
        ++tokenCount;
        onlyOrganicMacro = false;
    }

    if (atSquareBracketHead && tokenCount == 1 && onlyOrganicMacro && !out.hadBrackets) {
        out.isBareSquareBracketMacro = true;
    }
    return tokenCount > 0;
}

} // namespace

bool addCountsChecked(QMap<QString, int>& dst, const QMap<QString, int>& src, int mult, int& totalAtoms) {
    if (mult < 1 || mult > 999) return false;
    for (auto it = src.constBegin(); it != src.constEnd(); ++it) {
        if (it.value() <= 0) continue;
        if (it.value() > kMaxAtomTotal / mult) return false;
        const int add = it.value() * mult;
        if (dst[it.key()] > kMaxAtomTotal - add) return false;
        if (totalAtoms > kMaxAtomTotal - add) return false;
        dst[it.key()] += add;
        totalAtoms += add;
    }
    return true;
}

bool parsePlainElementalSum(const QString& s, QMap<QString, int>& outCounts) {
    int pos = 0;
    int total = 0;
    while (pos < s.size()) {
        if (!s[pos].isUpper()) return false;
        QString sym;
        if (pos + 1 < s.size() && s[pos + 1].isLower() && ElementData::infoFor(s.mid(pos, 2))) {
            sym = s.mid(pos, 2);
            pos += 2;
        } else if (ElementData::infoFor(s.mid(pos, 1))) {
            sym = s.mid(pos, 1);
            pos += 1;
        } else {
            return false;
        }
        int mult = 1;
        if (!readOptionalMult(s, pos, mult)) return false;
        if (outCounts[sym] > kMaxAtomTotal - mult || total > kMaxAtomTotal - mult) return false;
        outCounts[sym] += mult;
        total += mult;
    }
    return !outCounts.isEmpty();
}

bool splitTrailingCharge(const QString& seg, QString& bodyOut, int& chargeOut) {
    bodyOut = seg;
    chargeOut = 0;
    if (seg.isEmpty()) return false;

    static const QRegularExpression kCaretCharge(QStringLiteral("^(.*)\\^(?:([0-9]{1,2})([+-])|([+-])([0-9]{0,2}))$"));
    if (const auto cm = kCaretCharge.match(seg); cm.hasMatch()) {
        bodyOut = cm.captured(1);
        const bool numFirst = !cm.captured(3).isEmpty();
        const int mag = numFirst ? cm.captured(2).toInt()
                                 : (cm.captured(5).isEmpty() ? 1 : cm.captured(5).toInt());
        if (mag <= 0 || mag > 12) return false;
        const bool neg = (numFirst ? cm.captured(3) : cm.captured(4)) == QLatin1String("-");
        chargeOut = neg ? -mag : mag;
        return !bodyOut.isEmpty();
    }

    static const QRegularExpression kBracketIon(
        QStringLiteral("^(\\[.*\\])(?:([0-9]{1,2})?([+-])|([+-])([0-9]{1,2}))$"));
    if (const auto bm = kBracketIon.match(seg); bm.hasMatch()) {
        bodyOut = bm.captured(1);
        const bool signTrailing = !bm.captured(3).isEmpty();
        const int mag = signTrailing ? (bm.captured(2).isEmpty() ? 1 : bm.captured(2).toInt())
                                     : bm.captured(5).toInt();
        if (mag <= 0 || mag > 12) return false;
        const bool neg = (signTrailing ? bm.captured(3) : bm.captured(4)) == QLatin1String("-");
        chargeOut = neg ? -mag : mag;
        return true;
    }

    static const QRegularExpression kSingleAtomIon(
        QStringLiteral("^([A-Z][a-z]?)(?:([1-9])([+-])|([+-])([1-9]))$"));
    if (const auto sm = kSingleAtomIon.match(seg); sm.hasMatch() && ElementData::infoFor(sm.captured(1))) {
        bodyOut = sm.captured(1);
        const bool numFirst = !sm.captured(3).isEmpty();
        const int mag = (numFirst ? sm.captured(2) : sm.captured(5)).toInt();
        const bool neg = (numFirst ? sm.captured(3) : sm.captured(4)) == QLatin1String("-");
        chargeOut = neg ? -mag : mag;
        return true;
    }

    const QChar last = seg.back();
    if (last != QLatin1Char('+') && last != QLatin1Char('-')) return true;
    bodyOut = seg.left(seg.size() - 1);
    chargeOut = (last == QLatin1Char('-')) ? -1 : 1;
    return !bodyOut.isEmpty();
}

bool parseFullAdductFormula(const QString& norm, ParsedComposition& out) {
    const QStringList parts = splitTopLevelAdducts(norm);
    if (parts.isEmpty() || parts.size() > 6) return false;
    out.hadAdduct = (parts.size() > 1);

    for (int i = 0; i < parts.size(); ++i) {
        QString seg = parts[i].trimmed();
        if (seg.isEmpty()) return false;

        int segMult = 1;
        if (i > 0) {
            int k = 0;
            while (k < seg.size() && seg[k].isDigit()) ++k;
            if (k > 0) {
                bool ok = false;
                segMult = seg.left(k).toInt(&ok);
                if (!ok || segMult < 1 || segMult > 99) return false;
                seg = seg.mid(k);
                if (seg.isEmpty()) return false;
            }
        } else if (seg[0].isDigit()) {
            return false;
        }

        if (const auto* entry = curatedReagentMap().value(normalizeHyphenatedLookup(seg), nullptr)) {
            if (entry->formula && *entry->formula) {
                QMap<QString, int> mc;
                if (!parsePlainElementalSum(QString::fromLatin1(entry->formula), mc)) return false;
                if (!addCountsChecked(out.counts, mc, segMult, out.totalAtoms)) return false;
                continue;
            }
        }

        QString body;
        int charge = 0;
        if (!splitTrailingCharge(seg, body, charge)) return false;

        ParsedComposition segComp;
        if (charge != 0 && ElementData::infoFor(body) != nullptr) {
            QMap<QString, int> elem;
            elem.insert(body, 1);
            if (!addCountsChecked(segComp.counts, elem, 1, segComp.totalAtoms)) return false;
        } else {
            int pos = 0;
            if (!parseSegmentBodyRec(body, pos, 0, false, segComp) || pos != body.size() || segComp.counts.isEmpty()) {
                return false;
            }
        }
        if (charge != 0 && segComp.hadExplicitCharge) return false;
        if (segComp.isBareSquareBracketMacro && charge == 0 && !segComp.hadExplicitCharge) return false;
        if (!addCountsChecked(out.counts, segComp.counts, segMult, out.totalAtoms)) return false;
        out.netCharge += (charge + segComp.netCharge) * segMult;
        out.deuteriumCount += segComp.deuteriumCount * segMult;
        out.tritiumCount += segComp.tritiumCount * segMult;
        out.extraIsoStandardMassDelta += segComp.extraIsoStandardMassDelta * segMult;
        out.extraIsoMonoMassDelta += segComp.extraIsoMonoMassDelta * segMult;
        out.hadBrackets = out.hadBrackets || segComp.hadBrackets;
        out.hadExplicitCharge = out.hadExplicitCharge || segComp.hadExplicitCharge || (charge != 0);
    }
    return !out.counts.isEmpty();
}

} // namespace ChemicalFormulaParser::text_detail
