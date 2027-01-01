// src/app/molecule/ChemicalFormulaTextInternal.h
#ifndef CHEMICALFORMULATEXTINTERNAL_H
#define CHEMICALFORMULATEXTINTERNAL_H

#include "ChemicalFormulaText.h"
#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>

namespace ChemicalFormulaParser::text_detail {

constexpr int kMaxFormulaLength = 128;
constexpr int kMaxBracketDepth = 8;
constexpr int kMaxAtomTotal = 100000;

constexpr double kDeuteriumMass = 2.0141017781;
constexpr double kTritiumMass = 3.0160492813;

struct MacroSpec {
    const char* token;
    const char* formula;
    bool bracketOnly;
};

struct CuratedReagentEntry {
    const char* key;
    const char* display;
    const char* formula;
    const char* title;
    const char* category;
    const char* smiles2D;
    bool preferText;
};

struct ParsedComposition {
    QMap<QString, int> counts;
    int netCharge = 0;
    int totalAtoms = 0;
    int deuteriumCount = 0;
    int tritiumCount = 0;
    double extraIsoStandardMassDelta = 0.0;
    double extraIsoMonoMassDelta = 0.0;
    bool hadBrackets = false;
    bool hadAdduct = false;
    bool hadExplicitCharge = false;
    bool isBareSquareBracketMacro = false;
};

const MacroSpec* ligandMacros(int& outCount);
const CuratedReagentEntry* curatedReagents(int& outCount);
const QHash<QString, const CuratedReagentEntry*>& curatedReagentMap();

double principalIsotopeMass(int atomicNumber);
bool isMetalAtomicNumber(int z);
QString normalizeTextFormulaInput(const QString& raw);
QString normalizeHyphenatedLookup(const QString& norm);
QStringList splitTopLevelAdducts(const QString& norm);
bool splitTrailingCharge(const QString& seg, QString& bodyOut, int& chargeOut);
QString formatFormulaDisplay(const QString& norm);

bool addCountsChecked(QMap<QString, int>& dst, const QMap<QString, int>& src, int mult, int& totalAtoms);
bool parsePlainElementalSum(const QString& s, QMap<QString, int>& outCounts);
bool parseFullAdductFormula(const QString& norm, ParsedComposition& out);
void computeMassesAndFlags(TextFormulaIdentity& out, const ParsedComposition& comp, const TemplateLibrary* lib);

} // namespace ChemicalFormulaParser::text_detail

#endif // CHEMICALFORMULATEXTINTERNAL_H
