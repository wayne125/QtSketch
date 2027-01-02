// src/app/molecule/ChemicalFormulaTextFormat.cpp
#include "ChemicalFormulaTextInternal.h"
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"
#include "ElementData.h"
#include "ReactionAnalysis.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace ChemicalFormulaParser::text_detail {

namespace {

// Principal-isotope (most abundant naturally occurring stable/longest-lived nuclide) exact masses (Da),
// indexed by atomic number 1..118 (AME2020 / IUPAC).
constexpr double kPrincipalIsotopeMass[119] = {
    0.0,
    1.0078250322,   4.0026032541,   7.016003437,    9.01218307,     11.009305167,
    12.0000000000,  14.0030740044,  15.9949146196,  18.9984031627,  19.9924401762,
    22.9897692820,  23.985041697,   26.98153841,    27.9769265346,  30.9737619984,
    31.9720711744,  34.968852682,   39.9623831237,  38.9637064864,  39.962590863,
    44.9559071,     47.9479407,     50.9439570,     51.9405062,     54.9380439,
    55.9349363,     58.9331943,     57.9353424,     62.9295977,     63.9291420,
    68.9255735,     73.9211778,     74.9215946,     79.9165218,     78.9183376,
    83.9114977,     84.9117897,     87.9056125,     88.9058382,     89.9046977,
    92.9063730,     97.9054048,     97.9072124,     101.9043441,    102.9054980,
    105.9034804,    106.9050916,    113.9033650,    114.9038788,    119.9022016,
    120.9038120,    129.9062227,    126.9044719,    131.9041551,    132.9054520,
    137.9052470,    138.9063563,    139.9054431,    140.9076576,    141.9077290,
    144.9127559,    151.9197397,    152.9212380,    157.9241123,    158.9253547,
    163.9291819,    164.9303288,    165.9302995,    168.9342179,    173.9388664,
    174.9407752,    179.9465570,    180.9479958,    183.9509309,    186.9557501,
    191.9614807,    192.9629216,    194.9647917,    196.9665687,    201.9706434,
    204.9744278,    207.9766525,    208.9803991,    208.9824308,    209.9871479,
    222.0175777,    223.0197359,    226.0254098,    227.0277523,    232.0380558,
    231.0358842,    238.0507884,    237.0481736,    244.0642053,    243.0613813,
    247.0703541,    247.0703073,    251.0795886,    252.082980,     257.0951061,
    258.0984315,    259.10103,      262.10961,      267.12179,      268.12567,
    269.12863,      270.13336,      269.13375,      278.15631,      281.16451,
    282.16912,      285.17712,      286.18221,      289.19042,      290.19598,
    293.20449,      294.21046,      294.21392
};

QString unicodeSuperscriptDigit(QChar d) {
    switch (d.unicode()) {
    case '0': return QStringLiteral("\u2070");
    case '1': return QStringLiteral("\u00B9");
    case '2': return QStringLiteral("\u00B2");
    case '3': return QStringLiteral("\u00B3");
    case '4': return QStringLiteral("\u2074");
    case '5': return QStringLiteral("\u2075");
    case '6': return QStringLiteral("\u2076");
    case '7': return QStringLiteral("\u2077");
    case '8': return QStringLiteral("\u2078");
    case '9': return QStringLiteral("\u2079");
    case '+': return QStringLiteral("\u207A");
    case '-': return QStringLiteral("\u207B");
    default: return QString(d);
    }
}

QString unicodeSubscriptDigit(QChar d) {
    if (d >= QLatin1Char('0') && d <= QLatin1Char('9')) {
        return QString(QChar(0x2080 + (d.unicode() - '0')));
    }
    return QString(d);
}

QChar superCharToAscii(QChar ch) {
    const ushort u = ch.unicode();
    if (u == 0x2070) return QLatin1Char('0');
    if (u == 0x00B9) return QLatin1Char('1');
    if (u == 0x00B2) return QLatin1Char('2');
    if (u == 0x00B3) return QLatin1Char('3');
    if (u >= 0x2074 && u <= 0x2079) return QChar('0' + (u - 0x2070));
    if (u == 0x207A) return QLatin1Char('+');
    if (u == 0x207B) return QLatin1Char('-');
    return QChar();
}

bool isSuperDigit(QChar ch) { return superCharToAscii(ch).isDigit(); }

bool isSuperSign(QChar ch) {
    const QChar a = superCharToAscii(ch);
    return a == QLatin1Char('+') || a == QLatin1Char('-');
}

QString formatChargeSuperscript(int charge) {
    if (charge == 0) return QString();
    QString out;
    const int mag = std::abs(charge);
    if (mag > 1) {
        const QString magStr = QString::number(mag);
        for (QChar d : magStr) out.append(unicodeSuperscriptDigit(d));
    }
    out.append(charge > 0 ? QStringLiteral("\u207A") : QStringLiteral("\u207B"));
    return out;
}

QString formatBodySubscripts(const QString& body) {
    QString out;
    out.reserve(body.size() * 2);
    for (int i = 0; i < body.size(); ++i) {
        const QChar ch = body[i];
        if (!ch.isDigit()) {
            out.append(ch);
            continue;
        }
        const bool insideLeadingIso = (i > 0 && body[i - 1] == QLatin1Char('['));
        const bool afterSubTrigger = (i > 0 && (body[i - 1].isLetter() ||
                                                body[i - 1] == QLatin1Char(')') ||
                                                body[i - 1] == QLatin1Char(']') ||
                                                body[i - 1] == QLatin1Char('*')));
        const bool afterSubDigit = (i > 0 && body[i - 1].isDigit() &&
                                    !out.isEmpty() &&
                                    out.back().unicode() >= 0x2080 &&
                                    out.back().unicode() <= 0x2089);
        if (!insideLeadingIso && (afterSubTrigger || afterSubDigit)) {
            out.append(unicodeSubscriptDigit(ch));
        } else {
            out.append(ch);
        }
    }
    return out;
}

bool consumeSuperRun(const QString& s, int& i, QString& out) {
    const QChar ch = s[i];
    if (isSuperSign(ch)) {
        const QChar sign = superCharToAscii(ch);
        int j = i + 1;
        QString digits;
        while (j < s.size() && isSuperDigit(s[j])) {
            digits.append(superCharToAscii(s[j]));
            ++j;
        }
        if (!digits.isEmpty()) out.append(QLatin1Char('^')).append(digits);
        out.append(sign);
        i = j;
        return true;
    }
    if (!isSuperDigit(ch)) return false;

    int j = i;
    QString digits;
    while (j < s.size() && isSuperDigit(s[j])) {
        digits.append(superCharToAscii(s[j]));
        ++j;
    }
    if (j < s.size() && isSuperSign(s[j])) {
        const QChar sign = superCharToAscii(s[j++]);
        out.append(QLatin1Char('^')).append(digits).append(sign);
        i = j;
        return true;
    }
    if (j < s.size() && s[j].isUpper()) {
        // Superscript isotope mass number immediately before an element symbol (e.g. ¹³C -> 13C).
        out.append(digits);
        i = j;
        return true;
    }
    return false;
}

QString formatSegmentDisplay(const QString& seg, bool isAdductTail) {
    if (const auto* entry = curatedReagentMap().value(normalizeHyphenatedLookup(seg), nullptr)) {
        if (entry->display && *entry->display) {
            return QString::fromUtf8(entry->display);
        }
    }

    QString leadMult;
    QString work = seg;
    if (isAdductTail) {
        int i = 0;
        while (i < work.size() && work[i].isDigit()) ++i;
        if (i > 0 && i < work.size()) {
            leadMult = work.left(i);
            work = work.mid(i);
        }
    }

    QString body;
    int charge = 0;
    splitTrailingCharge(work, body, charge);

    if (charge == 0 && body.size() >= 3 &&
        body.front() == QLatin1Char('[') && body.back() == QLatin1Char(']')) {
        const QString inner = body.mid(1, body.size() - 2).trimmed();
        QString innerBody;
        int innerCharge = 0;
        if (splitTrailingCharge(inner, innerBody, innerCharge) && innerCharge != 0) {
            return leadMult + QLatin1Char('[') + formatBodySubscripts(innerBody.trimmed()) +
                   formatChargeSuperscript(innerCharge) + QLatin1Char(']');
        }
    }

    return leadMult + formatBodySubscripts(body) + formatChargeSuperscript(charge);
}

} // namespace

double principalIsotopeMass(int atomicNumber) {
    if (atomicNumber >= 1 && atomicNumber <= 118) return kPrincipalIsotopeMass[atomicNumber];
    return 0.0;
}

bool isMetalAtomicNumber(int z) {
    if (z == 3 || z == 4 || z == 11 || z == 12 || z == 13 || z == 19 || z == 20 ||
        z == 31 || z == 37 || z == 38 || z == 49 || z == 50 || z == 55 || z == 56 ||
        z == 81 || z == 82 || z == 83 || z == 87 || z == 88) {
        return true;
    }
    return (z >= 21 && z <= 30) || (z >= 39 && z <= 48) ||
           (z >= 57 && z <= 80) || (z >= 89 && z <= 112);
}

QString normalizeTextFormulaInput(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) return s;
    if (s == QLatin1String("Grubbs I") || s == QLatin1String("Grubbs II") ||
        s == QLatin1String("Hoveyda-Grubbs II")) {
        return s;
    }

    QString out;
    out.reserve(s.size() + 4);
    for (int i = 0; i < s.size();) {
        if (consumeSuperRun(s, i, out)) continue;
        const QChar ch = s[i++];
        const ushort u = ch.unicode();
        if (u >= 0x2080 && u <= 0x2089) {
            out.append(QChar('0' + (u - 0x2080)));
        } else if (u == 0x00B7 || u == 0x2022 || u == 0x2219) {
            out.append(QLatin1Char('.'));
        } else if (u == 0x2212 || u == 0x2013 || u == 0x2014 || u == 0x2010) {
            out.append(QLatin1Char('-'));
        } else {
            out.append(ch);
        }
    }

    static const QRegularExpression kDotSpaces(QStringLiteral("\\s*([.*])\\s*"));
    out.replace(kDotSpaces, QStringLiteral("\\1"));

    QString clean;
    clean.reserve(out.size());
    for (int i = 0; i < out.size(); ++i) {
        if (out[i] == QLatin1Char('*')) {
            const bool isCpStar = (i >= 2 && out[i - 2] == QLatin1Char('C') && out[i - 1] == QLatin1Char('p'));
            clean.append(isCpStar ? QLatin1Char('*') : QLatin1Char('.'));
        } else {
            clean.append(out[i]);
        }
    }
    return clean.trimmed();
}

QString normalizeHyphenatedLookup(const QString& norm) {
    if (norm == QLatin1String("n-BuLi")) return QStringLiteral("nBuLi");
    if (norm == QLatin1String("s-BuLi")) return QStringLiteral("sBuLi");
    if (norm == QLatin1String("t-BuLi")) return QStringLiteral("tBuLi");
    if (norm == QLatin1String("m-CPBA")) return QStringLiteral("mCPBA");
    if (norm == QLatin1String("p-TsOH")) return QStringLiteral("TsOH");
    if (norm == QLatin1String("p-TsOH.H2O")) return QStringLiteral("TsOH.H2O");
    if (norm == QLatin1String("p-TsCl")) return QStringLiteral("TsCl");
    if (norm == QLatin1String("n-PrMgBr")) return QStringLiteral("nPrMgBr");
    if (norm == QLatin1String("i-PrMgCl")) return QStringLiteral("iPrMgCl");
    if (norm == QLatin1String("i-PrMgBr")) return QStringLiteral("iPrMgBr");
    return norm;
}

QStringList splitTopLevelAdducts(const QString& norm) {
    QStringList parts;
    int depth = 0;
    int start = 0;
    for (int i = 0; i < norm.size(); ++i) {
        const QChar c = norm[i];
        if (c == QLatin1Char('(') || c == QLatin1Char('[')) ++depth;
        else if (c == QLatin1Char(')') || c == QLatin1Char(']')) --depth;
        else if (c == QLatin1Char('.') && depth == 0) {
            parts.append(norm.mid(start, i - start));
            start = i + 1;
        }
    }
    parts.append(norm.mid(start));
    return parts;
}

QString formatFormulaDisplay(const QString& norm) {
    if (const auto* entry = curatedReagentMap().value(normalizeHyphenatedLookup(norm), nullptr)) {
        if (entry->display && *entry->display) {
            return QString::fromUtf8(entry->display);
        }
    }
    const QStringList parts = splitTopLevelAdducts(norm);
    QStringList formatted;
    formatted.reserve(parts.size());
    for (int i = 0; i < parts.size(); ++i) {
        formatted.append(formatSegmentDisplay(parts[i], i > 0));
    }
    return formatted.join(QStringLiteral("\u00B7"));
}

void computeMassesAndFlags(TextFormulaIdentity& out, const ParsedComposition& comp, const TemplateLibrary* lib) {
    out.counts = comp.counts;
    out.netCharge = comp.netCharge;
    out.totalAtoms = comp.totalAtoms;
    out.hillFormula = ReactionAnalysis::formatHillFormula(comp.counts);

    double mw = comp.extraIsoStandardMassDelta;
    double mono = comp.extraIsoMonoMassDelta;
    int heavy = 0;
    bool hasMetal = false;

    for (auto it = comp.counts.constBegin(); it != comp.counts.constEnd(); ++it) {
        const QString& sym = it.key();
        const int cnt = it.value();
        if (cnt <= 0) continue;
        const auto* info = ElementData::infoFor(sym);
        if (!info) continue;
        if (sym != QLatin1String("H")) heavy += cnt;
        if (isMetalAtomicNumber(info->number)) hasMetal = true;
        mw += info->mass * static_cast<double>(cnt);
        const double pMass = principalIsotopeMass(info->number);
        mono += (pMass > 0.0 ? pMass : info->mass) * static_cast<double>(cnt);
    }

    if (comp.deuteriumCount > 0 || comp.tritiumCount > 0) {
        const auto* hInfo = ElementData::infoFor(QStringLiteral("H"));
        const double hStd = hInfo ? hInfo->mass : 1.008;
        const double hMono = principalIsotopeMass(1);
        mw += (kDeuteriumMass - hStd) * comp.deuteriumCount + (kTritiumMass - hStd) * comp.tritiumCount;
        mono += (kDeuteriumMass - hMono) * comp.deuteriumCount + (kTritiumMass - hMono) * comp.tritiumCount;
    }

    out.heavyAtoms = heavy;
    out.molecularWeight = std::max(0.0, mw);
    out.monoisotopicMass = std::max(0.0, mono);

    if (!out.smiles2D.isEmpty()) {
        out.canExpand2D = true;
    } else if (!comp.hadAdduct) {
        const FormulaResolution standalone = resolveStandalone(out.rawNormalized, lib);
        if (standalone.kind == FormulaKind::StandaloneMolecule) {
            out.canExpand2D = standalone.isValid();
        } else if (standalone.kind == FormulaKind::SingleAtom) {
            SingleAtomSpec exactAtom;
            out.canExpand2D = detail::resolveExactSingleAtomFromComposition(
                out.rawNormalized, out.counts, out.netCharge, exactAtom);
        } else {
            out.canExpand2D = false;
        }
    } else {
        out.canExpand2D = false;
    }

    if (!out.canExpand2D || hasMetal || comp.hadAdduct || comp.hadBrackets || comp.netCharge != 0 ||
        out.smiles2D.contains(QLatin1Char('.'))) {
        out.preferTextMode = true;
    }
}

} // namespace ChemicalFormulaParser::text_detail
