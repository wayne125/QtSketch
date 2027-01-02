// src/app/render/ChemImageProvider.h
#ifndef CHEMIMAGEPROVIDER_H
#define CHEMIMAGEPROVIDER_H

#include <QQuickAsyncImageProvider>
#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

// Asynchronous QML image provider ("image://chem/<key>?dark=0|1") backed by
// EditableMolecule + RenderPrimitiveBuilder + RenderScene.
//
// Used by TemplateBrowserDialog, ToolPanel saved templates, and SdfRecordPicker
// so every chemical thumbnail is depicted with publication-grade RenderScene
// geometry (expanded SUP functional groups/salts, normalized 1.5 bond lengths,
// bond-margin retraction, stereo wedges/hashes, ring-interior double bonds,
// subscripted H counts, and high-contrast light/dark CPK palettes).
class ChemImageProvider : public QQuickAsyncImageProvider {
public:
    ChemImageProvider();
    ~ChemImageProvider() override = default;

    QQuickImageResponse* requestImageResponse(const QString& id,
                                              const QSize& requestedSize) override;

    // Registers a pinned structure (template / user template) in the thread-safe
    // content-addressed store and returns its deterministic hex key.
    // Set isFunctionalGroup=true for substituent templates whose M SAP attachment
    // atom connects to a parent molecule.
    static QString internStructure(const QString& data, bool isFunctionalGroup = false);

    // Registers a lifetime-managed structure depiction with reference counting
    // (used for template catalogs, saved templates, and SDF/batch records).
    // Matching keys are evicted from both structure store and rendered image cache
    // once all owners call releaseStructures() (unless also pinned).
    static QString retainStructure(const QString& data, bool isFunctionalGroup = false);
    static void releaseStructures(const QStringList& keys);

    // Convenience wrappers for non-FG batch depictions.
    static QString retainBatchStructure(const QString& data);
    static void releaseBatchStructures(const QStringList& keys);
    static int storedStructureCount();

    // Synchronous depiction helper (safe to call from worker threads or tests;
    // allocates and releases its own Indigo session for the call).
    static QImage renderStructureImage(const QString& data,
                                       bool isFunctionalGroup,
                                       const QSize& targetSize,
                                       bool darkMode);

    // Stops accepting new depiction work and drains both background thread pools
    // before QGuiApplication and static Indigo/Qt state are torn down.
    static void shutdown();
};

#endif // CHEMIMAGEPROVIDER_H
