// src/app/ClipboardMimeBuilder.h
#ifndef CLIPBOARDMIMEBUILDER_H
#define CLIPBOARDMIMEBUILDER_H

#include "AppPreferencesService.h"
#include "molecule/DrawingStyle.h"
#include <QJsonObject>
#include <QMimeData>
#include <QString>
#include <memory>

class EditableMolecule;

namespace ClipboardMimeBuilder {
inline constexpr const char* kQtSketchFragmentMime = "application/x-qtsketch-fragment+json";
inline constexpr const char* kMdlMolfileMime = "chemical/x-mdl-molfile";
inline constexpr const char* kDaylightSmilesMime = "chemical/x-daylight-smiles";
inline constexpr const char* kSvgMime = "image/svg+xml";
inline constexpr const char* kPngMime = "image/png";

struct ClipboardMimeOptions {
    DrawingStyle docStyle = DrawingStyle::defaults();
    bool docShowExplicitH = false;
    AppPreferencesService::ClipboardFormatsSnapshot formats{};
    int pngDpi = 600;
    QString pngBackground = QStringLiteral("white");
    double cropMarginPt = 6.0;
};

std::unique_ptr<QMimeData> buildFragmentMimeData(
    const EditableMolecule& fragmentMol,
    const QString& molfile,
    const QJsonObject& extras,
    const ClipboardMimeOptions& options);
} // namespace ClipboardMimeBuilder

#endif // CLIPBOARDMIMEBUILDER_H
