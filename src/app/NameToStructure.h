// src/app/NameToStructure.h
#ifndef NAMETOSTRUCTURE_H
#define NAMETOSTRUCTURE_H

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QUrl>

namespace NameToStructure {
    // Trims whitespace, strips matching outer quotes, replaces Unicode dashes with ASCII '-',
    // and collapses internal whitespace while preserving letter case.
    QString cleanChemicalName(const QString& rawName);

    // Normalizes whitespace, case, quotes, and Unicode dashes for dictionary lookup.
    QString normalizeKey(const QString& rawName);

    // Tier 1: Bundled offline dictionary lookup (~200+ drugs, solvents, reagents,
    // protecting groups, acids/bases, amino acids, heterocycles, and common IUPAC aliases).
    // Returns canonical/isomeric SMILES, or empty QString if not in dictionary.
    QString lookupOfflineSmiles(const QString& rawName);

    // Exposes all (key, smiles) pairs so unit tests can verify every dictionary SMILES loads in Indigo.
    QList<QPair<QString, QString>> allDictionaryEntries();

    // Builds percent-encoded PubChem PUG-REST property URL for a chemical name.
    QUrl buildPubChemUrl(const QString& rawName);

    // Extracts first valid SMILES from PubChem PUG-REST PropertyTable JSON
    // (handles "IsomericSMILES", "SMILES", "CanonicalSMILES", and "ConnectivitySMILES" keys).
    QString extractSmilesFromPubChemJson(const QByteArray& jsonBytes);
}

#endif // NAMETOSTRUCTURE_H
