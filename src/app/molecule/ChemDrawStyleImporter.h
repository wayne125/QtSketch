// src/app/molecule/ChemDrawStyleImporter.h
#ifndef CHEMDRAWSTYLEIMPORTER_H
#define CHEMDRAWSTYLEIMPORTER_H

#include "DrawingStyle.h"
#include <QByteArray>
#include <QString>

// Self-contained style-only importer for ChemDraw .cdxml, .cds, and .cdx files.
// Follows the CDXConstants.h / CDXCommons.h framing, tag IDs, and unit scales.
class ChemDrawStyleImporter {
public:
    struct ImportResult {
        bool ok = false;
        QString name;
        QString provenance;
        QString errorMessage;
        DrawingStyle drawingStyle;
        int importedFieldCount = 0;
    };

    static ImportResult importFromFile(const QString& filePath,
                                       const DrawingStyle& base = DrawingStyle::defaults());
    static ImportResult importFromBytes(const QByteArray& bytes,
                                        const QString& sourceHint = QString(),
                                        const DrawingStyle& base = DrawingStyle::defaults());
};

#endif // CHEMDRAWSTYLEIMPORTER_H
