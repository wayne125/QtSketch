// src/app/molecule/IndigoMonomerAdapter.h
#ifndef INDIGOMONOMERADAPTER_H
#define INDIGOMONOMERADAPTER_H

// Monomer adapter over the bundled Indigo library.
//
// Provides canonical monomer definitions, stereochemistry, attachments, and
// terminal chemistry for the 20 standard L-amino acids and canonical DNA/RNA
// nucleotides (A,C,G,T / A,C,G,U).
//
// Builds real CTAB chemistry inside an isolated Indigo scratch session using
// indigoMerge + indigoMapAtom, exports via molfile into EditableMolecule with
// EditableMolecule::insertStructure(), preserves existing atom IDs/coordinates
// on incremental insertion, and validates atom ownership and CIP descriptors.

#include <QString>
#include <QStringList>
#include <QHash>
#include <QList>
#include <QMap>
#include <QSet>

#include "BiopolymerState.h"

// Indigo CIPDesc enum values (molecule_cip_calculator.h, not exposed in indigo.h)
inline constexpr int kIndigoCipNone = 0;
inline constexpr int kIndigoCipUnknown = 1;
inline constexpr int kIndigoCipSmallS = 2;
inline constexpr int kIndigoCipSmallR = 3;
inline constexpr int kIndigoCipS = 4;
inline constexpr int kIndigoCipR = 5;

// Monomer template definition
struct MonomerTemplate {
    QString symbol;               // Single-letter code
    QString alias;                // Full name
    QString monomerClass;         // "AminoAcid" or "Base"
    bool ambiguous = false;

    // Canonical chiral SMILES for the complete monomer (free acid for peptide,
    // 5'-monophosphate for DNA/RNA).
    QString smiles;

    // Attachment points for polymer connections
    // For peptides: [0] = N-terminus (Amine N), [1] = C-terminus (Carbonyl C)
    // For nucleotides: [0] = 5' phosphate P, [1] = 3' hydroxyl O3'
    QList<int> attachmentPoints;

    // Atomic details matching Indigo's 0-based atom order when loading `smiles`
    QList<QString> atomLabels;
    QList<int> atomCharges;
    QList<int> atomValencies;

    // Stereochemistry metadata
    QString stereochemistry;      // "L" for chiral L-amino acids, "" otherwise
    QList<int> chiralAtomIndices; // 0-based indices in `smiles`

    // Nucleotide component indices
    QList<int> baseAtomIndices;
    QList<int> sugarAtomIndices;
    QList<int> phosphateAtomIndices;

    // Deterministic expansion metadata
    QList<AtomRole> atomRoles;
    int r1AtomIndex = -1;                  // N (peptide) or P (nucleotide)
    int r2AtomIndex = -1;                  // C=O carbon (peptide) or O3' (nucleotide)
    int o5PrimeAtomIndex = -1;             // O5' (nucleotide only)
    QList<int> r1LeavingIndices;           // Dropped when bonding to previous residue
    QList<int> r2LeavingIndices;           // Dropped when bonding to next residue
    QList<int> no5PrimePhosphateDropIndices; // Dropped when 5'-OH (no incoming phosphate)
    QMap<int, int> expectedCipByIndex;     // templateIndex -> kIndigoCipS (4) / kIndigoCipR (5)
};

// Terminal group template
struct TerminalGroupTemplate {
    QString name;
    QString smiles;
    QList<int> attachmentIndices;  // Where this attaches to residue
};

// Expansion result: maps a residue to generated atoms
struct ExpansionResult {
    bool success = false;
    QString errorMessage;

    QString molfile;                         // Scaled MOL file of the expanded monomer
    QList<AtomId> createdAtomIds;            // IDs created in EditableMolecule
    QList<BondId> createdBondIds;            // IDs created in EditableMolecule

    QMap<int, AtomId> templateIndexToAtomId; // template atom index -> AtomId
    QMap<int, AtomId> attachmentPointAtomIds;

    QHash<AtomId, AtomRole> atomRolesByAtomId;
    AtomId r1AtomId = -1;
    AtomId r2AtomId = -1;
    AtomId o5PrimeAtomId = -1;
    QList<AtomId> r2LeavingAtomIds;
};

struct ChainExpansionOptions {
    QString chainName = QStringLiteral("A");
    bool has5PrimePhosphate = false;
    bool has3PrimePhosphate = false;
    double centerX = 0.0;
    double centerY = 0.0;
    double bondLength = 1.5;
    int existingChainId = -1; // When >= 0, populate this existing empty chain instead of allocating a new ChainId
};

struct ChainExpansionResult {
    bool success = false;
    QString errorMessage;
    int chainId = -1;
    QList<int> residueIds;
    QList<AtomId> createdAtomIds;
    QList<BondId> createdBondIds;
};

// Connection result: maps a bond between residues
struct ConnectionResult {
    bool success = false;
    QString errorMessage;

    BondId createdBondId = -1;
    AtomId fromAtomId = -1;
    AtomId toAtomId = -1;
};

// Main deterministic monomer adapter class
class IndigoMonomerAdapter {
public:
    IndigoMonomerAdapter();
    ~IndigoMonomerAdapter();

    // ========== Monomer Template Access ==========

    const MonomerTemplate* templateForSymbol(const QString& symbol, PolymerType type) const;
    bool isValidSymbol(const QString& symbol, PolymerType type) const;
    QList<QString> validSymbols(PolymerType type) const;
    QList<MonomerTemplate> templates(PolymerType type) const;

    // ========== Monomer Expansion ==========

    ExpansionResult expandMonomer(EditableMolecule& molecule,
                                  const QString& symbol,
                                  PolymerType type,
                                  double x, double y,
                                  bool include5PrimePhosphate = false,
                                  double bondLength = 1.5) const;

    ExpansionResult expandMonomerWithLabels(EditableMolecule& molecule,
                                            const QString& symbol,
                                            PolymerType type,
                                            const QMap<int, QString>& atomLabelOverrides,
                                            double x, double y) const;

    // ========== Deterministic Chain Expansion & Incremental Insertion ==========

    ChainExpansionResult expandChain(EditableMolecule& molecule,
                                     BiopolymerState& state,
                                     PolymerType type,
                                     const QStringList& symbols,
                                     const ChainExpansionOptions& options = {}) const;

    ChainExpansionResult insertResidueInChain(EditableMolecule& molecule,
                                              BiopolymerState& state,
                                              int chainId,
                                              int insertPosition1Based,
                                              const QString& symbol,
                                              double bondLength = 1.5) const;

    ChainExpansionResult deleteResidueRangeInChain(EditableMolecule& molecule,
                                                   BiopolymerState& state,
                                                   int chainId,
                                                   int startPos1Based,
                                                   int endPos1Based,
                                                   double bondLength = 1.5) const;

    ChainExpansionResult replaceResidueRangeInChain(EditableMolecule& molecule,
                                                    BiopolymerState& state,
                                                    int chainId,
                                                    int startPos1Based,
                                                    int endPos1Based,
                                                    const QStringList& newSymbols,
                                                    double bondLength = 1.5) const;

    // ========== Terminal Group Expansion ==========

    ExpansionResult expandNTerminus(EditableMolecule& molecule, AtomId attachTo, double x, double y) const;
    ExpansionResult expandCTerminus(EditableMolecule& molecule, AtomId attachTo, double x, double y) const;
    ExpansionResult expandPhosphate5Prime(EditableMolecule& molecule, AtomId attachTo, double x, double y) const;
    ExpansionResult expandPhosphate3Prime(EditableMolecule& molecule, AtomId attachTo, double x, double y) const;

    // ========== Residue Connection ==========

    ConnectionResult connectResidues(EditableMolecule& molecule,
                                     const QString& fromSymbol, PolymerType fromType,
                                     const QString& toSymbol, PolymerType toType,
                                     AtomId fromAtomId, AtomId toAtomId) const;

    ConnectionResult connectByAttachmentPoints(EditableMolecule& molecule,
                                               const QString& fromSymbol, PolymerType fromType,
                                               const QString& toSymbol, PolymerType toType,
                                               int fromAttachmentIndex,
                                               int toAttachmentIndex,
                                               AtomId fromAtomId, AtomId toAtomId) const;

    // ========== Validation ==========

    bool validateExpansion(const EditableMolecule& molecule,
                           const ExpansionResult& result,
                           const QString& symbol,
                           PolymerType type) const;

    bool validateChainExpansion(const EditableMolecule& molecule,
                                const BiopolymerState& state,
                                int chainId,
                                QString* outError = nullptr) const;

    bool validateConnection(const EditableMolecule& molecule,
                            const ConnectionResult& result,
                            const QString& fromSymbol, PolymerType fromType,
                            const QString& toSymbol, PolymerType toType) const;

    // ========== Utility Methods ==========

    AtomId getAttachmentPointAtom(const EditableMolecule& molecule,
                                  const QString& symbol,
                                  PolymerType type,
                                  int attachmentIndex,
                                  const QMap<int, AtomId>& templateIndexToAtomId) const;

    bool hasModification(const QString& symbol, PolymerType type, const QString& modification) const;
    QString getStereochemistry(const QString& symbol, PolymerType type) const;
    int expectedHeavyAtomCount(const QString& symbol, PolymerType type) const;
    QString atomLabelAtPosition(const QString& symbol, PolymerType type, int position) const;

    // ========== Static Helper Methods ==========

    static QString polymerTypeToString(PolymerType type);
    static QString normalizePolymerTypeString(const QString& type);
    static QString normalizeMonomerSymbol(const QString& symbol);
    static QString monomerAlias(const QString& symbol, PolymerType type = PolymerType::Peptide);
    static bool supportsModification(PolymerType type, const QString& modification);

private:
    static const QList<MonomerTemplate> s_peptideTemplates;
    static const QList<MonomerTemplate> s_dnaTemplates;
    static const QList<MonomerTemplate> s_rnaTemplates;
    static const QList<MonomerTemplate> s_ambiguousPeptideTemplates;
    static const QList<MonomerTemplate> s_ambiguousNucleotideTemplates;
    static const QList<TerminalGroupTemplate> s_peptideTerminalGroups;
    static const QList<TerminalGroupTemplate> s_nucleotideTerminalGroups;

    static QHash<QString, MonomerTemplate> buildFullTemplateMap(PolymerType type);

    const QList<MonomerTemplate>& templatesForType(PolymerType type) const;
    const QList<MonomerTemplate>& ambiguousTemplatesForType(PolymerType type) const;
    const QHash<QString, MonomerTemplate>& getTemplateMap(PolymerType type) const;

    QHash<QString, MonomerTemplate> m_peptideTemplateMap;
    QHash<QString, MonomerTemplate> m_dnaTemplateMap;
    QHash<QString, MonomerTemplate> m_rnaTemplateMap;

    QHash<QString, MonomerTemplate> m_fullPeptideTemplateMap;
    QHash<QString, MonomerTemplate> m_fullDnaTemplateMap;
    QHash<QString, MonomerTemplate> m_fullRnaTemplateMap;
};

#endif // INDIGOMONOMERADAPTER_H
