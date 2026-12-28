// src/app/ClipboardMimeBuilder.cpp
#include "ClipboardMimeBuilder.h"
#include "molecule/EditableMolecule.h"
#include "molecule/PageSettings.h"
#include "molecule/RenderPrimitives.h"
#include "render/Exporter.h"
#include "render/RenderScene.h"
#include <QBuffer>
#include <QJsonDocument>

namespace ClipboardMimeBuilder {

std::unique_ptr<QMimeData> buildFragmentMimeData(
    const EditableMolecule& fragmentMol,
    const QString& molfile,
    const QJsonObject& extras,
    const DrawingStyle& docStyle,
    bool docShowExplicitH,
    const AppPreferencesService::ClipboardFormatsSnapshot& formats,
    int pngDpi,
    const QString& pngBackground,
    double cropMarginPt)
{
    auto mime = std::make_unique<QMimeData>();

    // Always place lossless internal QtSketch payload for exact intra-app Ctrl+V.
    QJsonObject payload;
    payload.insert(QStringLiteral("molfile"), molfile);
    if (!extras.isEmpty()) payload.insert(QStringLiteral("extras"), extras);
    mime->setData(QLatin1String(kQtSketchFragmentMime), QJsonDocument(payload).toJson(QJsonDocument::Compact));

    // Publication-safe tight-cropped image/vector representations (always light-safe).
    if (formats.png || formats.svg) {
        RenderPrimitives prims = RenderPrimitiveBuilder::build(
            fragmentMol, docShowExplicitH || docStyle.showExplicitH, docStyle.bondLength, docStyle.carbonDisplay);
        PageSettings tightPage = PageSettings::defaults();
        tightPage.canvasMode = PageSettings::CanvasMode::Infinite;
        RenderScene scene;
        if (scene.build(prims, docStyle, tightPage)) {
            if (formats.png) {
                PngExporter pngExp;
                pngExp.setResolution(pngDpi);
                pngExp.setBackgroundColor(pngBackground == QLatin1String("transparent") ? Qt::transparent : Qt::white);
                pngExp.setCropMarginPt(cropMarginPt);
                const QImage img = pngExp.exportToImage(scene);
                if (!img.isNull()) {
                    mime->setImageData(img);
                    QByteArray pngBytes;
                    QBuffer buf(&pngBytes);
                    if (buf.open(QIODevice::WriteOnly) && img.save(&buf, "PNG")) {
                        mime->setData(QLatin1String(kPngMime), pngBytes);
                    }
                }
            }
            if (formats.svg) {
                SvgExporter svgExp;
                svgExp.setCropMarginPt(cropMarginPt);
                QByteArray svgBytes;
                if (svgExp.exportToBuffer(scene, svgBytes) && !svgBytes.isEmpty()) {
                    mime->setData(QLatin1String(kSvgMime), svgBytes);
                }
            }
        }
    }

    if (formats.molfile) {
        mime->setData(QLatin1String(kMdlMolfileMime), molfile.toUtf8());
    }

    QString smiles;
    if (formats.smiles) {
        const StringResult smiRes = fragmentMol.toSmiles();
        if (smiRes.success && !smiRes.value.isEmpty()) {
            smiles = smiRes.value;
            mime->setData(QLatin1String(kDaylightSmilesMime), smiles.toUtf8());
        }
    }

    if (formats.smiles && !smiles.isEmpty()) {
        mime->setText(smiles);
    } else if (formats.molfile) {
        mime->setText(molfile);
    }
    return mime;
}

} // namespace ClipboardMimeBuilder
