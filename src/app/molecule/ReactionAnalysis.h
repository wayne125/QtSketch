// src/app/molecule/ReactionAnalysis.h
#ifndef REACTIONANALYSIS_H
#define REACTIONANALYSIS_H

#include "EditableMolecule.h"
#include "StructureScope.h"
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QRectF>
#include <QSet>
#include <QString>

struct ReactionComponentInfo {
    int index = 0;
    int roleCode = 0;          // 0 = Reactant, 1 = Product, 2 = Catalyst
    QString role;              // "Reactant" | "Product" | "Catalyst"
    QString name;              // Linked IUPAC/text label or "Reactant 1" / "Product 1" / "Catalyst 1"
    QString formula;           // Hill-system molecular formula (e.g. "C7H6O3", "H2O")
    double mw = 0.0;           // Indigo molecular weight (g/mol)
    int netCharge = 0;         // Sum of formal charges across atoms
    QMap<QString, int> counts; // Element symbol -> atom count (including implicit + explicit H)
    QList<AtomId> atomIds;
    int textId = -1;           // >= 0 when component originates from a standalone formula TextAnnotation
    QRectF bbox;
};

struct ReactionAnalysisResult {
    bool valid = false;
    QString error;
    bool balanced = false;
    int reactantCount = 0;
    int productCount = 0;
    int catalystCount = 0;
    QString reactantFormula;
    QString productFormula;
    int reactantCharge = 0;
    int productCharge = 0;
    int chargeDelta = 0;               // productCharge - reactantCharge
    QMap<QString, int> missingProduct; // max(0, reactant - product) per element
    QMap<QString, int> missingReactant;// max(0, product - reactant) per element
    QString missingOnProductSide;      // Hill formula of missingProduct (e.g. "H2O"), or ""
    QString missingOnReactantSide;     // Hill formula of missingReactant, or ""
    QString summary;                   // e.g. "Balanced (C11H12O6 · Charge 0)" or "Unbalanced (missing on product side: H2O)"
    QString detail;                    // Multi-line human-readable breakdown for Check Balance dialog
    QRectF reactionBBox;               // Bounding box of all structures + primary reaction arrow
    QList<ReactionComponentInfo> components; // Ordered: Reactants, then Catalysts, then Products

    QJsonObject toJson() const;
};

struct ReactionNameLink {
    QList<AtomId> atomIds;
    QString name;
};

namespace ReactionAnalysis {
    QString formatHillFormula(const QMap<QString, int>& counts);
    ReactionAnalysisResult analyzeWithLinks(const EditableMolecule& mol,
                                            double bondLength,
                                            const QList<ReactionNameLink>& nameLinks,
                                            const QSet<TextId>& excludedCaptionTextIds = {});
    ReactionAnalysisResult analyze(const EditableMolecule& mol,
                                   double bondLength,
                                   const QHash<int, QString>& linkedNamesByStructIdx = {});
}

#endif // REACTIONANALYSIS_H
