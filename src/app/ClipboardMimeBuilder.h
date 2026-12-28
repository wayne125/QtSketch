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

std::unique_ptr<QMimeData> buildFragmentMimeData(
    const EditableMolecule& fragmentMol,
    const QString& molfile,
    const QJsonObject& extras,
    const DrawingStyle& docStyle,
    bool docShowExplicitH,
    const AppPreferencesService::ClipboardFormatsSnapshot& formats,
    int pngDpi,
    const QString& pngBackground,
    double cropMarginPt);
} // namespace ClipboardMimeBuilder

#endif // CLIPBOARDMIMEBUILDER_H
