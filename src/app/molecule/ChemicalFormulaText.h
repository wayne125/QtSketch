// src/app/molecule/ChemicalFormulaText.h
#ifndef CHEMICALFORMULATEXT_H
#define CHEMICALFORMULATEXT_H

#include <QList>
#include <QMap>
#include <QString>

class TemplateLibrary;

namespace ChemicalFormulaParser {

struct FormulaResolution;

struct TextFormulaIdentity {
    bool valid = false;
    QString rawNormalized;       // Canonical ASCII form (e.g. "Pd(PPh3)4", "CuSO4.5H2O", "[Fe(CN)6]^4-")
    QString formattedDisplay;    // Unicode display form (e.g. "Pd(PPh₃)₄", "CuSO₄·5H₂O", "[Fe(CN)₆]⁴⁻")
    QString hillFormula;         // Hill-system formula (e.g. "C72H60P4Pd", "CuH10O9S")
    QString title;               // Known reagent/salt/complex name if recognized, else ""
    QString smiles2D;            // Optional curated 2D SMILES when expandable via Indigo
    QMap<QString, int> counts;   // Element symbol -> total integer count (D/T counted under "H")
    int netCharge = 0;           // Net formal charge
    int totalAtoms = 0;
    int heavyAtoms = 0;
    double molecularWeight = 0.0;  // Standard atomic weight (g/mol)
    double monoisotopicMass = 0.0; // Principal-isotope exact mass (Da)
    bool canExpand2D = false;      // True if expandable to a 2D structure
    bool preferTextMode = true;    // True for inorganic salts, metal complexes, adducts, or non-2D formulas
};

struct StandaloneReagentSuggestion {
    QString token;
    QString title;
    QString category;
};

// Identifies an inorganic salt, hydrate/adduct, coordination complex, organometallic catalyst,
// synthetic reagent abbreviation, or chemical formula written as canvas text.
// When strictTextAnnotationMode is true, bare single-letter uncharged elements ("C", "I", "N", ...)
// and ambiguous 2-letter English words ("In", "As", "No", ...) are rejected so ordinary canvas
// labels and prose never false-positive.
TextFormulaIdentity identifyTextFormula(const QString& rawText,
                                        const TemplateLibrary* lib = nullptr,
                                        bool strictTextAnnotationMode = true);

// Parses comma/semicolon/slash/newline separated reaction condition text
// (e.g. "1. n-BuLi (1.2 eq)\n2. NH4Cl" or "Pd(PPh3)4 (5 mol%), K2CO3, DMF")
// and returns every identified chemical species in order.
QList<TextFormulaIdentity> extractConditionFormulas(const QString& conditionText,
                                                    const TemplateLibrary* lib = nullptr);

// Autocomplete catalog entries for curated organometallics, reagents, and salts.
QList<StandaloneReagentSuggestion> suggestCuratedReagents(const QString& prefix, int limit = 7);

// Resolves a curated standalone reagent/solvent/salt with a known 2D SMILES to a StandaloneMolecule.
bool tryResolveCuratedStandalone2D(const QString& rawText, FormulaResolution& out);

} // namespace ChemicalFormulaParser

#endif // CHEMICALFORMULATEXT_H
