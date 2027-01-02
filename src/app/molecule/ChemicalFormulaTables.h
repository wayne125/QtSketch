// src/app/molecule/ChemicalFormulaTables.h
#ifndef CHEMICALFORMULATABLES_H
#define CHEMICALFORMULATABLES_H

#include "ChemicalFormulaParser.h"
#include <QList>
#include <QMap>
#include <QString>

namespace ChemicalFormulaParser::detail {

struct GroupAliasEntry {
    const char* key;
    const char* fgTemplateName; // non-empty if backed by templates/fg.sdf
    const char* smiles;         // non-empty if synthesized from SMILES
    int attachIdx0;
    int attachIdx1;             // >= 0 for divalent linkers (can equal attachIdx0)
    int attachFreeValence;
    const char* displayLabel;
    const char* description;
};

struct StandaloneFormulaEntry {
    const char* key;
    const char* smiles;
    const char* title;
};

struct ScratchIndigoSession {
    unsigned long long sid = 0;
    ScratchIndigoSession();
    ~ScratchIndigoSession();
    ScratchIndigoSession(const ScratchIndigoSession&) = delete;
    ScratchIndigoSession& operator=(const ScratchIndigoSession&) = delete;
};

const GroupAliasEntry* findMonovalentAlias(const QString& key);
const GroupAliasEntry* findDivalentAlias(const QString& key);
const StandaloneFormulaEntry* findStandaloneInorganic(const QString& key);

const QList<GroupAliasEntry>& allMonovalentAliases();
const QList<GroupAliasEntry>& allDivalentAliases();
const QList<StandaloneFormulaEntry>& allStandaloneInorganics();

int maxAllowedValenceForElement(int atomicNumber, int charge);
int defaultNeutralValenceForElement(const QString& symbol);
double exactNuclideMass(int atomicNumber, const QString& symbol, int massNumber, bool* outValid = nullptr);
QString indigoGrossFormulaString(int molHandle);
QString subtractGrossHydrogens(const QString& indigoGross, int removeH);

struct SynthesizedGroup {
    QString molfile;
    QString molecularFormula;
    double molecularWeight = 0.0;
    QString error;
};

bool synthesizeGroupMolfile(const QString& smiles,
                            const QList<int>& attachIndices,
                            const QString& displayLabel,
                            bool createSuperatom,
                            const FormulaContext& ctx,
                            SynthesizedGroup& out);

bool tryMatchSingleAtom(const QString& rawNorm, const FormulaContext& ctx, FormulaResolution& out);
bool resolveExactSingleAtomFromComposition(const QString& rawNorm,
                                           const QMap<QString, int>& counts,
                                           int netCharge,
                                           SingleAtomSpec& outSpec);

FormulaResolution tryParseCondensedFormula(const QString& normalized,
                                           const FormulaContext& ctx,
                                           bool standalone);

} // namespace ChemicalFormulaParser::detail

#endif // CHEMICALFORMULATABLES_H
