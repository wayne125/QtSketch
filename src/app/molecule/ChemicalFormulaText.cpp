// src/app/molecule/ChemicalFormulaText.cpp
#include "ChemicalFormulaTextInternal.h"
#include "ChemicalFormulaTables.h"

#include <QRegularExpression>
#include <QSet>
#include <cmath>

namespace ChemicalFormulaParser {
namespace {

bool isBlockedNonChemicalAcronym(const QString& norm) {
    static const QSet<QString> kBlocked = {
        QStringLiteral("TLC"), QStringLiteral("UV"), QStringLiteral("VIS"),
        QStringLiteral("SEC"), QStringLiteral("SFC"), QStringLiteral("PBS"),
        QStringLiteral("VIP"), QStringLiteral("CONC"), QStringLiteral("SAT"),
        QStringLiteral("CAT"), QStringLiteral("REF"), QStringLiteral("FIG"),
        QStringLiteral("TAB"), QStringLiteral("EQ"), QStringLiteral("EQUIV"),
        QStringLiteral("MOL"), QStringLiteral("RT"), QStringLiteral("HV"),
        QStringLiteral("XS"), QStringLiteral("AQ"), QStringLiteral("NEAT"),
        QStringLiteral("REFLUX"), QStringLiteral("PH"), QStringLiteral("pH"),
        QStringLiteral("CPK"), QStringLiteral("ACS"), QStringLiteral("RSC"),
        QStringLiteral("NMR"), QStringLiteral("MS"), QStringLiteral("IR"),
        QStringLiteral("GC"), QStringLiteral("LC"), QStringLiteral("HPLC")
    };
    return kBlocked.contains(norm);
}

bool isAllowedStandaloneMetalInText(const QString& sym) {
    static const QSet<QString> kLabMetals = {
        QStringLiteral("Li"), QStringLiteral("Na"), QStringLiteral("Mg"), QStringLiteral("Al"),
        QStringLiteral("Si"), QStringLiteral("Ca"), QStringLiteral("Ti"), QStringLiteral("Cr"),
        QStringLiteral("Mn"), QStringLiteral("Fe"), QStringLiteral("Co"), QStringLiteral("Ni"),
        QStringLiteral("Cu"), QStringLiteral("Zn"), QStringLiteral("Zr"), QStringLiteral("Mo"),
        QStringLiteral("Ru"), QStringLiteral("Rh"), QStringLiteral("Pd"), QStringLiteral("Ag"),
        QStringLiteral("Cd"), QStringLiteral("Sn"), QStringLiteral("Sb"), QStringLiteral("Cs"),
        QStringLiteral("Ba"), QStringLiteral("Ce"), QStringLiteral("Sm"), QStringLiteral("Ir"),
        QStringLiteral("Pt"), QStringLiteral("Au"), QStringLiteral("Hg"), QStringLiteral("Pb"),
        QStringLiteral("Os")
    };
    return kLabMetals.contains(sym);
}

bool isSupportedCatalystSlash(const QString& line, int segStart, int slashIdx) {
    const QString left = line.mid(segStart, slashIdx - segStart).trimmed();
    if (left != QLatin1String("Pd") && left != QLatin1String("Pt")) return false;
    if (slashIdx + 1 >= line.size() || line[slashIdx + 1] != QLatin1Char('C')) return false;
    return (slashIdx + 2 >= line.size()) || !line[slashIdx + 2].isLetterOrNumber();
}

QStringList splitConditionLineTokens(const QString& line) {
    QStringList rawTokens;
    int depth = 0;
    int start = 0;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (c == QLatin1Char('(') || c == QLatin1Char('[')) ++depth;
        else if (c == QLatin1Char(')') || c == QLatin1Char(']')) --depth;
        else if (depth == 0) {
            const bool isSep = (c == QLatin1Char(',') || c == QLatin1Char(';')) || (c == QLatin1Char('/'));
            if (isSep) {
                if (c == QLatin1Char('/') && isSupportedCatalystSlash(line, start, i)) {
                    continue;
                }
                rawTokens.append(line.mid(start, i - start));
                start = i + 1;
            }
        }
    }
    rawTokens.append(line.mid(start));
    return rawTokens;
}

QString stripConditionSuffixes(QString tok) {
    static const QRegularExpression kStepPrefix(QStringLiteral("^\\s*(?:[0-9]+[.)]|i{1,3}[.)])\\s+"));
    static const QRegularExpression kTrailingParenNumericQty(QStringLiteral(
        "\\s*\\(\\s*(?:"
        "[~\u2248<>\\x{00B1}]?\\s*\\d+(?:\\.\\d+)?(?:\\s*[-\u2013]\\s*\\d+(?:\\.\\d+)?)?\\s*"
        "(?:(?i:mol\\s*%|wt\\s*%|vol\\s*%|v/v|w/w|w/v|eq\\.?|equiv\\.?|mmol|\u00B5mol|umol|mol|"
        "mg|\u00B5g|ug|kg|g|mL|\u00B5L|uL|L|ppm|ppb|atm|bar|psi|Pa|kPa|MPa|min|hr|hrs)|"
        "%|M|N|K|h|d)"
        "|"
        "[~\u2248<>\\x{00B1}]?\\s*[-+\u2212\u2013]?\\s*\\d+(?:\\.\\d+)?"
        "(?:(?:\\s*\u00B0\\s*[CF]?)?\\s*(?:[-\u2013\u2212]|(?i:to))\\s*[-+\u2212\u2013]?\\s*\\d+(?:\\.\\d+)?)?\\s*\u00B0\\s*[CF]"
        ")\\s*\\)\\s*$"));
    static const QRegularExpression kTrailingParenCond(QStringLiteral(
        "\\s*\\(\\s*(?:(?i:aq\\.?|sat\\.?(?:\\s+aq\\.?)?|conc\\.?|anhyd\\.?|anhydrous|"
        "dry|neat|xs|excess|cat\\.))\\s*\\)\\s*$"));
    static const QRegularExpression kTrailingBareQty(QStringLiteral(
        "\\s+(?:[~\u2248<>\\x{00B1}]?\\s*\\d+(?:\\.\\d+)?\\s*"
        "(?:(?i:mol\\s*%|wt\\s*%|vol\\s*%|eq\\.?|equiv\\.?|mmol|\u00B5mol|umol|mol|"
        "mg|g|mL|\u00B5L|uL|L|atm|bar|psi|min|hr|hrs)|%|M|N|K|h|d)|"
        "[-+\u2212\u2013]?\\d+(?:\\.\\d+)?\\s*\u00B0\\s*[CF]|(?i:rt|r\\.t\\.|reflux|neat|xs|excess|cat\\.))\\s*$"));

    tok = tok.trimmed();
    tok.remove(kStepPrefix);
    for (int pass = 0; pass < 4; ++pass) {
        const QString before = tok;
        tok.remove(kTrailingParenNumericQty);
        tok.remove(kTrailingParenCond);
        tok.remove(kTrailingBareQty);
        tok = tok.trimmed();
        if (tok == before) break;
    }
    return tok;
}

} // namespace

TextFormulaIdentity identifyTextFormula(const QString& rawText,
                                        const TemplateLibrary* lib,
                                        bool strictTextAnnotationMode) {
    TextFormulaIdentity out;
    if (rawText.contains(QLatin1Char('\n')) || rawText.contains(QLatin1Char('\r'))) return out;

    const QString norm = text_detail::normalizeTextFormulaInput(rawText);
    if (norm.isEmpty() || norm.size() > text_detail::kMaxFormulaLength) return out;
    if (isBlockedNonChemicalAcronym(norm)) return out;

    const QString lookupKey = text_detail::normalizeHyphenatedLookup(norm);

    if (const auto* curated = text_detail::curatedReagentMap().value(lookupKey, nullptr)) {
        text_detail::ParsedComposition comp;
        bool parsed = false;
        if (curated->formula && *curated->formula) {
            QMap<QString, int> fc;
            if (text_detail::parsePlainElementalSum(QString::fromLatin1(curated->formula), fc)) {
                parsed = text_detail::addCountsChecked(comp.counts, fc, 1, comp.totalAtoms);
            }
        } else {
            parsed = text_detail::parseFullAdductFormula(lookupKey, comp);
        }
        if (parsed && !comp.counts.isEmpty()) {
            out.valid = true;
            out.rawNormalized = norm;
            out.formattedDisplay = (curated->display && *curated->display)
                ? QString::fromUtf8(curated->display)
                : text_detail::formatFormulaDisplay(norm);
            out.title = curated->title ? QString::fromUtf8(curated->title) : QString();
            out.smiles2D = (curated->smiles2D && *curated->smiles2D)
                ? QString::fromLatin1(curated->smiles2D) : QString();
            out.preferTextMode = curated->preferText;
            text_detail::computeMassesAndFlags(out, comp, lib);
            return out;
        }
    }

    for (QChar ch : norm) {
        if (ch.isSpace()) return out;
    }

    QString knownTitle;
    QString knownSmiles;
    if (const auto* inorg = detail::findStandaloneInorganic(lookupKey)) {
        knownTitle = QString::fromLatin1(inorg->title);
        if (inorg->smiles && *inorg->smiles) knownSmiles = QString::fromLatin1(inorg->smiles);
    }

    text_detail::ParsedComposition comp;
    if (!text_detail::parseFullAdductFormula(norm, comp)) return out;

    if (strictTextAnnotationMode &&
        comp.totalAtoms == 1 &&
        comp.netCharge == 0 &&
        comp.deuteriumCount == 0 &&
        comp.tritiumCount == 0 &&
        std::abs(comp.extraIsoStandardMassDelta) < 1e-9 &&
        !comp.hadBrackets &&
        comp.counts.size() == 1) {
        if (!isAllowedStandaloneMetalInText(comp.counts.constBegin().key())) return out;
    }

    out.valid = true;
    out.rawNormalized = norm;
    out.formattedDisplay = text_detail::formatFormulaDisplay(norm);
    out.title = knownTitle;
    out.smiles2D = knownSmiles;
    out.preferTextMode = false;
    text_detail::computeMassesAndFlags(out, comp, lib);
    return out;
}

QList<TextFormulaIdentity> extractConditionFormulas(const QString& conditionText,
                                                    const TemplateLibrary* lib) {
    QList<TextFormulaIdentity> results;
    if (conditionText.trimmed().isEmpty()) return results;

    static const QRegularExpression kStepPrefix(QStringLiteral("^\\s*(?:[0-9]+[.)]|i{1,3}[.)])\\s+"));
    const QStringList lines = conditionText.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                                  Qt::SkipEmptyParts);
    for (QString line : lines) {
        line = line.trimmed();
        line.remove(kStepPrefix);
        for (const QString& rawTok : splitConditionLineTokens(line)) {
            const QString tok = stripConditionSuffixes(rawTok);
            if (tok.isEmpty()) continue;
            const TextFormulaIdentity id = identifyTextFormula(tok, lib, /*strictTextAnnotationMode=*/true);
            if (id.valid) results.append(id);
        }
    }
    return results;
}

} // namespace ChemicalFormulaParser
