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
    const ClipboardMimeOptions& options)
{
    auto mime = std::make_unique<QMimeData>();

    // Always place lossless internal QtSketch payload for exact intra-app Ctrl+V.
    QJsonObject payload;
    payload.insert(QStringLiteral("molfile"), molfile);
    if (!extras.isEmpty()) payload.insert(QStringLiteral("extras"), extras);
    mime->setData(QLatin1String(kQtSketchFragmentMime), QJsonDocument(payload).toJson(QJsonDocument::Compact));

    // Apply fragment extras (incl. S-group expanded/label state) onto an isolated copy when needed.
    std::unique_ptr<EditableMolecule> localMol;
    const EditableMolecule* renderMol = &fragmentMol;
    if (!extras.isEmpty() && !molfile.isEmpty()) {
        localMol = std::make_unique<EditableMolecule>();
        const EditableMolecule::InsertResult ins =
            localMol->insertStructure(molfile, [](double x, double y) { return QPointF(x, y); });
        if (!ins.createdAtoms.isEmpty()) {
            EditableMolecule::applyFragmentExtras(*localMol, ins, extras);
            renderMol = localMol.get();
        }
    }

    // Publication-safe tight-cropped image/vector representations (always light-safe).
    if (options.formats.png || options.formats.svg) {
        RenderPrimitives prims = RenderPrimitiveBuilder::build(
            *renderMol, options.docShowExplicitH || options.docStyle.showExplicitH,
            options.docStyle.bondLength, options.docStyle.carbonDisplay);
        PageSettings tightPage = PageSettings::defaults();
        tightPage.canvasMode = PageSettings::CanvasMode::Infinite;
        RenderScene scene;
        if (scene.build(prims, options.docStyle, tightPage)) {
            if (options.formats.png) {
                PngExporter pngExp;
                pngExp.setResolution(options.pngDpi);
                pngExp.setBackgroundColor(options.pngBackground == QLatin1String("transparent") ? Qt::transparent : Qt::white);
                pngExp.setCropMarginPt(options.cropMarginPt);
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
            if (options.formats.svg) {
                SvgExporter svgExp;
                svgExp.setCropMarginPt(options.cropMarginPt);
                QByteArray svgBytes;
                if (svgExp.exportToBuffer(scene, svgBytes) && !svgBytes.isEmpty()) {
                    mime->setData(QLatin1String(kSvgMime), svgBytes);
                }
            }
        }
    }

    if (options.formats.molfile) {
        mime->setData(QLatin1String(kMdlMolfileMime), molfile.toUtf8());
    }

    QString smiles;
    if (options.formats.smiles) {
        const StringResult smiRes = renderMol->toSmiles();
        if (smiRes.success && !smiRes.value.isEmpty()) {
            smiles = smiRes.value;
            mime->setData(QLatin1String(kDaylightSmilesMime), smiles.toUtf8());
        }
    }

    if (options.formats.smiles && !smiles.isEmpty()) {
        mime->setText(smiles);
    } else if (options.formats.molfile) {
        mime->setText(molfile);
    }
    return mime;
}

} // namespace ClipboardMimeBuilder
