// src/app/molecule/ChemicalFormulaParser.h
#ifndef CHEMICALFORMULAPARSER_H
#define CHEMICALFORMULAPARSER_H

#include <QList>
#include <QMap>
#include <QString>
#include "ChemicalFormulaText.h"

class TemplateLibrary;

namespace ChemicalFormulaParser {

enum class FormulaKind {
    Invalid,
    SingleAtom,
    SubstituentGroup,
    StandaloneMolecule
};

struct SingleAtomSpec {
    QString symbol;
    int isotope = 0;
    int charge = 0;
    int radical = 0;
    int explicitTypedH = -1;
    int explicitValence = -1;
};

struct GroupSpec {
    QString fgTemplateName;
    QString molfile;
    QString smiles;
    QList<int> attachAtomIndices;
    int attachFreeValence = 1;
    QString displayLabel;
};

struct FormulaContext {
    int incomingBondCount = 0;
    int incomingBondOrderSum = 0;
    QList<int> incidentBondOrders;
};

struct FormulaResolution {
    FormulaKind kind = FormulaKind::Invalid;
    SingleAtomSpec singleAtom;
    GroupSpec group;
    QString molecularFormula;
    double molecularWeight = 0.0;
    QString summaryLabel;
    QString error;

    bool isValid() const { return kind != FormulaKind::Invalid; }
};

struct FormulaSuggestion {
    QString token;
    QString title;
    QString category;
};

QString normalizeInput(const QString& raw);

bool isMolecularFormulaQuery(const QString& raw, QMap<QString, int>* outElementCounts = nullptr);

bool isEmpiricalSumFormula(const QString& raw);

QString canonicalFormulaKey(const QMap<QString, int>& counts);

QString canonicalFormulaKeyFromIndigoGross(const QString& indigoGross);

FormulaResolution resolveForTarget(const QString& raw,
                                   const FormulaContext& ctx,
                                   const TemplateLibrary* lib = nullptr);

FormulaResolution resolveStandalone(const QString& raw,
                                    const TemplateLibrary* lib = nullptr);

QList<FormulaSuggestion> suggest(const QString& prefix,
                                 const FormulaContext& ctx,
                                 const TemplateLibrary* lib = nullptr,
                                 int limit = 7);

} // namespace ChemicalFormulaParser

#endif // CHEMICALFORMULAPARSER_H
