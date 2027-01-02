#include "v8_process.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QEventLoop>
#include <QTimer>
#include <QJsonArray>
#include <QDebug>
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QClipboard>
#include <QMimeData>
#include "app/molecule/RenderPrimitives.h"
#include "app/molecule/RenderPrimitivesToVariant.h"
#include "app/molecule/ClipboardPreview.h"
#include "app/molecule/EditableMolecule.h"
#include "app/molecule/StructureScope.h"
#include "app/render/RenderScene.h"
#include "app/render/Exporter.h"
#include "app/AppPreferencesService.h"
#include "app/ClipboardMimeBuilder.h"
#include "app/PlacementEngines.h"
#include "app/BondAngleSuggester.h"
#include "app/ms/MSFacade.h"
#include "app/render/ChemImageProvider.h"
#include "app/molecule/BiopolymerWorkspace.h"
#include "app/molecule/BiopolymerTabHost.h"
#include "app/IndigoService.h"
#define _USE_MATH_DEFINES
#include <cmath>
#include <algorithm>
#include <QThreadPool>
#include <QtConcurrent>
#include <QPointer>
#include "indigo.h"

namespace {
QString retainCatalogDepiction(const TemplateLibrary& lib, int handle, bool isFg, QStringList& keysOut) {
    if (handle < 0) return QString();
    const QString key = ChemImageProvider::retainStructure(lib.molfileText(handle), isFg);
    if (!key.isEmpty()) keysOut.append(key);
    return key;
}

void swapRetainedDepictionKeys(QStringList& slot, QStringList&& nextKeys) {
    ChemImageProvider::releaseStructures(slot);
    slot = std::move(nextKeys);
}
} // namespace

V8Process::V8Process(QObject *parent, TemplateLibrary* templateLibrary)
    : QObject(parent), m_templateLibrary(templateLibrary) {
    m_docState = std::make_unique<DocumentState>();
    m_ms = new MSFacade(this);
    m_bio = new BiopolymerWorkspace(*m_docState, this);
    m_bio->setHostSyncCallback([this](const QString& tag) {
        applyLocalState(tag);
    });
}

V8Process::~V8Process() {
    ChemImageProvider::releaseBatchStructures(m_batchDepictionKeys);
}

double V8Process::bondLength() const {
    return m_docState->drawingStyle().bondLength;
}

QString V8Process::docFontFamily() const {
    const DrawingStyle& ds = m_docState->drawingStyle();
    return !ds.captionFontFamily.trimmed().isEmpty() ? ds.captionFontFamily : ds.fontFamily;
}

double V8Process::docFontSize() const {
    const DrawingStyle& ds = m_docState->drawingStyle();
    const double pt = (std::isfinite(ds.captionFontSizePt) && ds.captionFontSizePt > 0.0)
        ? ds.captionFontSizePt
        : ds.effectiveAtomFontSizePt();
    return (std::isfinite(pt) && pt > 0.0) ? std::max(1.0, pt) : 10.0;
}

bool V8Process::docMonochrome() const {
    return m_docState->drawingStyle().effectiveColorMode() == DrawingStyle::ColorMode::Monochrome;
}

bool V8Process::docShowExplicitH() const {
    return m_docState->drawingStyle().showExplicitH || m_docState->showExplicitH();
}

QVariantMap V8Process::drawingStyleMap() const {
    return m_docState->drawingStyle().toJson().toVariantMap();
}

QVariantMap V8Process::pageSettingsMap() const {
    return m_docState->pageSettings().toJson().toVariantMap();
}

MSFacade* V8Process::ms() const {
    return m_ms;
}

BiopolymerWorkspace* V8Process::bio() const {
    return m_bio;
}

void V8Process::applyLocalState(const QString &resultTag) {
    const DrawingStyle& ds = m_docState->drawingStyle();
    RenderPrimitives prims = RenderPrimitiveBuilder::build(
        m_docState->molecule(),
        m_docState->showExplicitH() || ds.showExplicitH,
        ds.bondLength,
        ds.carbonDisplay);
    m_primitives = renderPrimitivesToVariant(prims);
    m_selection = selectionStateToVariant(m_docState->selection());
    if (m_bio) m_bio->onDocumentChanged();
    emit primitivesChanged();
    emit selectionChanged();
    emit stateUpdated(m_primitives, m_selection, m_docState->isDirty(),
                       m_docState->canUndo(), m_docState->canRedo(),
                       resultTag.isEmpty() ? QVariant() : QVariant(resultTag));
    emit bondLengthChanged();
    emit drawingStyleChanged();
    emit pageSettingsChanged();
}

QString V8Process::buildSdfBatchListJson() {
    int count = m_sdfBatch.recordCount();
    int limit = std::min(count, 500);
    QStringList newKeys;
    newKeys.reserve(limit);
    QJsonArray records;
    for (int i = 0; i < limit; ++i) {
        SdfBatch::Thumbnail thumb = m_sdfBatch.thumbnailAt(i);
        QJsonArray atomsArr;
        for (const SdfBatch::ThumbnailAtom& a : thumb.atoms) {
            QJsonObject o;
            o["x"] = a.x;
            o["y"] = a.y;
            o["label"] = a.label;
            atomsArr.append(o);
        }
        QJsonArray bondsArr;
        for (const SdfBatch::ThumbnailBond& b : thumb.bonds) {
            QJsonObject o;
            o["x1"] = b.x1;
            o["y1"] = b.y1;
            o["x2"] = b.x2;
            o["y2"] = b.y2;
            o["type"] = b.type;
            bondsArr.append(o);
        }
        QJsonObject thumbObj;
        thumbObj["atoms"] = atomsArr;
        thumbObj["bonds"] = bondsArr;
        QJsonObject rec;
        rec["index"] = i;
        rec["label"] = m_sdfBatch.labelAt(i);
        rec["thumb"] = thumbObj;
        const QString key = ChemImageProvider::retainBatchStructure(m_sdfBatch.molfileAt(i));
        if (!key.isEmpty()) newKeys.append(key);
        rec["imgKey"] = key;
        records.append(rec);
    }
    // Release previous batch keys AFTER retaining the new set so unchanged records stay cached.
    ChemImageProvider::releaseBatchStructures(m_batchDepictionKeys);
    m_batchDepictionKeys = std::move(newKeys);
    QJsonObject root;
    root["count"] = count;
    root["records"] = records;
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

// Takes over the records that IndigoService has just read from a batch file.
void V8Process::takeBatch(QObject* indigoService) {
    if (auto* service = qobject_cast<IndigoService*>(indigoService)) m_sdfBatch.setRecords(service->takeParsedBatch());
    emit structureReady(QStringLiteral("sdf_batch_list"), buildSdfBatchListJson());
}

void V8Process::sendCommand(const QString& cmd, const QVariantList& args) {
        if (cmd == "getMoleculeName") {
            // Read-only: emits directly, no applyLocalState() -- nothing mutated. reqId "mol_name"
            // and raw-string (not JSON) data confirmed against 40-serialize.js:104-106.
            emit structureReady(QStringLiteral("mol_name"), m_docState->molecule().name());
            return;
        }
        if (cmd == "getSaltsAndSolventsList") {
            if (!m_templateLibrary) return;
            static QStringList s_retainedSaltsListKeys;
            QStringList nextKeys;
            QStringList names = m_templateLibrary->saltOrSolventNames();
            QJsonArray arr;
            for (const QString& n : names) {
                QJsonObject o;
                o["label"] = n;
                const int h = m_templateLibrary->saltOrSolvent(n);
                if (h >= 0) {
                    o["imgKey"] = retainCatalogDepiction(*m_templateLibrary, h, false, nextKeys);
                }
                arr.append(o);
            }
            swapRetainedDepictionKeys(s_retainedSaltsListKeys, std::move(nextKeys));
            emit structureReady(QStringLiteral("salts"),
                                 QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
            return;
        }
        if (cmd == "getFunctionalGroupsList") {
            if (!m_templateLibrary) return;
            static QStringList s_retainedFgListKeys;
            QStringList nextKeys;
            QStringList names = m_templateLibrary->functionalGroupNames();
            std::sort(names.begin(), names.end());
            QJsonArray arr;
            for (const QString& n : names) {
                QJsonObject o;
                o["label"] = n;
                o["group"] = m_templateLibrary->functionalGroupGroup(n);
                const int h = m_templateLibrary->functionalGroup(n);
                if (h >= 0) {
                    o["imgKey"] = retainCatalogDepiction(*m_templateLibrary, h, true, nextKeys);
                }
                arr.append(o);
            }
            swapRetainedDepictionKeys(s_retainedFgListKeys, std::move(nextKeys));
            emit structureReady(QStringLiteral("fg_list"),
                                 QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
            return;
        }
        if (cmd == "getTemplateLibraryList") {
            if (!m_templateLibrary) return;
            static QStringList s_retainedLibListKeys;
            QStringList nextKeys;
            QStringList names = m_templateLibrary->libraryTemplateNames();
            QJsonArray arr;
            for (const QString& n : names) {
                QJsonObject o;
                o["label"] = n;
                o["group"] = m_templateLibrary->libraryTemplateGroup(n);
                const int h = m_templateLibrary->libraryTemplate(n);
                if (h >= 0) {
                    o["imgKey"] = retainCatalogDepiction(*m_templateLibrary, h, false, nextKeys);
                }
                arr.append(o);
            }
            swapRetainedDepictionKeys(s_retainedLibListKeys, std::move(nextKeys));
            emit structureReady(QStringLiteral("library_list"),
                                 QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
            return;
        }
        if (cmd == "getClipboardPreview") {
            if (m_docClipboardMol.isEmpty()) {
                emit structureReady(QStringLiteral("clipboard_preview"), QStringLiteral("null"));
                return;
            }
            ClipboardPreview preview = buildClipboardPreview(m_docClipboardMol);
            QJsonArray atomsArr;
            for (const ClipboardPreviewAtom& a : preview.atoms) {
                QJsonObject o;
                o["x"] = a.x;
                o["y"] = a.y;
                o["label"] = a.label;
                atomsArr.append(o);
            }
            QJsonArray bondsArr;
            for (const ClipboardPreviewBond& b : preview.bonds) {
                QJsonObject o;
                o["x1"] = b.x1;
                o["y1"] = b.y1;
                o["x2"] = b.x2;
                o["y2"] = b.y2;
                bondsArr.append(o);
            }
            QJsonObject root;
            root["atoms"] = atomsArr;
            root["bonds"] = bondsArr;
            root["cx"] = preview.cx;
            root["cy"] = preview.cy;
            emit structureReady(QStringLiteral("clipboard_preview"),
                                 QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)));
            return;
        }
        if (cmd == "loadSdfBatchRecord" && !args.isEmpty()) {
            int index = args[0].toInt();
            QString mf = m_sdfBatch.molfileAt(index);
            if (mf.isEmpty()) return; // matches the real code's silent no-response early return
            cancelPendingJobs();
            // A reaction record (RDF, CML, CDX) opens as a reaction, with its arrow.
            if (mf.trimmed().startsWith(QLatin1String("$RXN"))) {
                m_docState->replaceWithReaction(mf);
            } else {
                m_docState->deserializeMol(mf, false, false, m_sdfBatch.fieldsAt(index));
            }
            applyLocalState();
            emit structureReady(QStringLiteral("sdf_batch_load"), QString());
            return;
        }
        if (cmd == "getSdfBatchMolfiles") {
            // "all": every record with its data fields (Export Batch to File, Align to Scaffold).
            // "molecules": every molecule. Otherwise the first 500 molecules, for the tools whose
            // time and memory grow fast with the batch.
            const QString mode = args.isEmpty() ? QString() : args[0].toString();
            QJsonObject root;
            if (mode == QLatin1String("all")) {
                QJsonArray molfilesArr, labelsArr, propsArr;
                for (int i = 0; i < m_sdfBatch.recordCount(); ++i) {
                    QString mf = m_sdfBatch.molfileAt(i);
                    if (mf.isEmpty()) continue; // matches the real per-record skip-on-failure
                    molfilesArr.append(mf);
                    labelsArr.append(m_sdfBatch.labelAt(i));
                    // SDF data fields, one object per record, for Export Batch to File.
                    QJsonObject fields;
                    for (const auto& field : m_sdfBatch.fieldsAt(i)) fields[field.first] = field.second;
                    propsArr.append(fields);
                }
                root["molfiles"] = molfilesArr;
                root["labels"] = labelsArr;
                root["props"] = propsArr;
            } else {
                const SdfBatch::WorkingSet set = m_sdfBatch.workingSet(mode == QLatin1String("molecules") ? 0 : 500);
                root["molfiles"] = QJsonArray::fromStringList(set.molfiles);
                root["labels"] = QJsonArray::fromStringList(set.labels);
                root["note"] = set.note();
            }
            emit structureReady(QStringLiteral("sdf_batch_molfiles"),
                                 QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)));
            return;
        }
        if (cmd == "realignSdfBatch" && !args.isEmpty()) {
            QJsonParseError err;
            QJsonDocument doc = QJsonDocument::fromJson(args[0].toString().toUtf8(), &err);
            if (err.error != QJsonParseError::NoError || !doc.isArray()) return; // matches the
                // real code's try/catch: a JSON.parse throw on malformed input silently returns
                // with no response, regardless of the current batch's state -- must be checked
                // BEFORE calling realign(), since a malformed-input empty list could otherwise
                // coincidentally match an empty batch's length (0 == 0) and wrongly succeed
            QStringList aligned;
            for (const QJsonValue& v : doc.array()) aligned.append(v.toString());
            if (!m_sdfBatch.realign(aligned)) return; // matches the real code's silent no-response early return
            emit structureReady(QStringLiteral("sdf_batch_realigned"), buildSdfBatchListJson());
            return;
        }
        if (cmd == "getSdfProps") {
            QJsonObject obj;
            for (const auto& field : m_docState->molecule().sdfFields()) obj[field.first] = field.second;
            emit structureReady(QStringLiteral("sdf_props"),
                                 QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
            return;
        }
        if (cmd == "deleteRxnArrow" && !args.isEmpty()) {
            m_docState->deleteRxnArrow(args[0].toInt());
        } else if (cmd == "deleteRxnPlus" && !args.isEmpty()) {
            m_docState->deleteRxnPlus(args[0].toInt());
        } else if (cmd == "moveImage" && args.size() >= 3) {
            m_docState->moveImage(args[0].toInt(), args[1].toDouble(), args[2].toDouble());
        } else if (cmd == "resizeImage" && args.size() >= 2) {
            if (args.size() >= 4) {
                m_docState->resizeImage(args[0].toInt(), args[1].toDouble(),
                                        args[2].toDouble(), args[3].toDouble());
            } else {
                m_docState->resizeImage(args[0].toInt(), args[1].toDouble());
            }
        } else if (cmd == "toggleSgroupExpanded" && !args.isEmpty()) {
            m_docState->toggleSgroupExpanded(args[0].toInt());
        } else if (cmd == "renameSgroup" && args.size() >= 2) {
            m_docState->renameSGroup(args[0].toInt(), args[1].toString());
        } else if (cmd == "addBracketSelection") {
            m_docState->addBracketSelection();
        } else if (cmd == "insertRecognizedStructure" && args.size() >= 3) {
            m_docState->insertStructureAt(args[0].toString(), args[1].toDouble(), args[2].toDouble());
        } else if (cmd == "setMoleculeName" && !args.isEmpty()) {
            m_docState->setMoleculeName(args[0].toString());
        } else if (cmd == "selectRing") {
            m_docState->selectRing(
                (!args.isEmpty() && args[0].isValid()) ? args[0].toInt() : -1,
                (args.size() > 1 && args[1].isValid()) ? args[1].toInt() : -1);
            applyLocalState(QStringLiteral("selectionOnly"));
            return;
        } else if (cmd == "selectChain") {
            m_docState->selectChain(
                (!args.isEmpty() && args[0].isValid()) ? args[0].toInt() : -1,
                (args.size() > 1 && args[1].isValid()) ? args[1].toInt() : -1);
            applyLocalState(QStringLiteral("selectionOnly"));
            return;
        } else if (cmd == "selectSubstructureMatches" && !args.isEmpty()) {
            m_docState->selectSubstructureMatches(args[0].toString());
            applyLocalState(QStringLiteral("selectionOnly"));
            return;
        } else if (cmd == "setShowExplicitH" && !args.isEmpty()) {
            m_docState->setShowExplicitH(args[0].toBool());
        } else if (cmd == "layoutSelectedChain") {
            m_docState->layoutSelectedChain();
        } else if (cmd == "centerStructure") {
            m_docState->centerStructure();
        } else if (cmd == "normalizeStructure") {
            requestSerialize(QStringLiteral("normalize"));
            return;
        } else {
            return; // unhandled command name on a C++-engine document: silent no-op,
                     // matching every other unsupported gesture's existing behavior
        }
        applyLocalState();
        return;
}

void V8Process::init() {
    applyLocalState(); return; // m_docState is always a freshly-constructed empty document (see constructor)
}
void V8Process::loadMol(const QString& molfile) {
    m_docState->deserializeMol(molfile); applyLocalState(); return;
}
void V8Process::addAtom(const QString& label, double x, double y, int charge) {
    AtomId id = m_docState->addAtom(label, x, y);
    if (charge != 0) m_docState->changeAtomCharge(id, charge);
    applyLocalState();
}
void V8Process::addBondAndAtom(int beginAtomId, const QString& endAtomLabel, double x, double y, int bondType, int stereo) {
    m_docState->addBondAndAtom(beginAtomId, endAtomLabel, x, y, bondType, stereo);
    applyLocalState();
}
void V8Process::addBondBetweenCoords(double x1, double y1, double x2, double y2, int type, int stereo) {
    m_docState->addBondBetweenCoords(x1, y1, x2, y2, type, stereo);
    applyLocalState();
}
void V8Process::addBond(int beginAtomId, int endAtomId, int bondType, int stereoDir) {
    m_docState->addBond(beginAtomId, endAtomId, bondType, stereoDir); applyLocalState(); return;
}
QVariantMap V8Process::suggestBondEndpoint(int fromAtomId, double bondLength) {
    QVariantMap atomsById = m_primitives.value(QStringLiteral("atomsById")).toMap();
    QVariantMap fromAtom = atomsById.value(QString::number(fromAtomId)).toMap();
    QVariantMap result;
    if (fromAtom.isEmpty()) return result;
    double cx = fromAtom.value(QStringLiteral("x")).toDouble();
    double cy = fromAtom.value(QStringLiteral("y")).toDouble();
    QVariantList bondsList = m_primitives.value(QStringLiteral("bonds")).toList();

    std::optional<double> angle = BondAngleSuggester::suggestAngle(fromAtomId, atomsById, bondsList);
    if (angle.has_value()) {
        result[QStringLiteral("x")] = cx + std::cos(*angle) * bondLength;
        result[QStringLiteral("y")] = cy + std::sin(*angle) * bondLength;
        return result;
    }

    // 0 or 3+ existing neighbors: unchanged fallback.
    QList<double> existingAngles;
    for (const QVariant& bVar : bondsList) {
        QVariantMap b = bVar.toMap();
        int beginId = b.value(QStringLiteral("begin")).toInt();
        int endId = b.value(QStringLiteral("end")).toInt();
        int otherId = -1;
        if (beginId == fromAtomId) otherId = endId;
        else if (endId == fromAtomId) otherId = beginId;
        if (otherId == -1) continue;
        QVariantMap other = atomsById.value(QString::number(otherId)).toMap();
        if (other.isEmpty()) continue;
        double ox = other.value(QStringLiteral("x")).toDouble();
        double oy = other.value(QStringLiteral("y")).toDouble();
        existingAngles.append(std::atan2(oy - cy, ox - cx));
    }
    QPointF start(cx, cy);
    PlacementResult placed = AtomPlacementEngine::compute(start, start, QStringLiteral("C"), existingAngles, bondLength);
    if (placed.valid && !placed.atoms.isEmpty()) {
        result[QStringLiteral("x")] = placed.atoms[0].pos.x();
        result[QStringLiteral("y")] = placed.atoms[0].pos.y();
    }
    return result;
}
// Same {x,y}-or-empty-map convention as suggestBondEndpoint, for the FG_/SS_/LIB_/TEMPLATE_
// click-to-place path (AppController::handleDragEnd). Returns an empty map for 0 or 3+
// existing neighbors -- the caller's own existing fallback (FragmentPlacementEngine::compute)
// covers those, unchanged.
QVariantMap V8Process::suggestFragmentAttachPoint(int fromAtomId, double bondLength) {
    QVariantMap atomsById = m_primitives.value(QStringLiteral("atomsById")).toMap();
    QVariantMap fromAtom = atomsById.value(QString::number(fromAtomId)).toMap();
    QVariantMap result;
    if (fromAtom.isEmpty()) return result;
    double cx = fromAtom.value(QStringLiteral("x")).toDouble();
    double cy = fromAtom.value(QStringLiteral("y")).toDouble();
    QVariantList bondsList = m_primitives.value(QStringLiteral("bonds")).toList();

    std::optional<double> angle = BondAngleSuggester::suggestAngle(fromAtomId, atomsById, bondsList);
    if (!angle.has_value()) return result;
    result[QStringLiteral("x")] = cx + std::cos(*angle) * bondLength;
    result[QStringLiteral("y")] = cy + std::sin(*angle) * bondLength;
    return result;
}
void V8Process::addRing(const QVariantList& coords, bool aromatic) {
    QList<double> pts;
    for (const QVariant& v : coords) pts.append(v.toDouble());
    m_docState->addRing(pts, aromatic);
    applyLocalState();
}
void V8Process::deleteAtomById(int id) {
    m_docState->deleteAtom(id); applyLocalState(); return;
}
void V8Process::deleteBondById(int id) {
    m_docState->deleteBond(id); applyLocalState(); return;
}
void V8Process::deleteSelection() {
    m_docState->deleteSelectionEntities();
    applyLocalState();
}
void V8Process::undo() {
    m_docState->undo();
    applyLocalState();
}
void V8Process::redo() {
    m_docState->redo();
    applyLocalState();
}

bool V8Process::cancelLiveDrag() {
    if (!m_docState->hasActiveLiveDrag()) return false;
    m_docState->undo();
    applyLocalState();
    return true;
}
static const QString kClipboardMimeType = QStringLiteral("application/x-qtsketch-fragment+json");

void V8Process::putCopyOnOsClipboard() {
    if (m_docClipboardMol.isEmpty()) return;
    EditableMolecule tmp;
    const EditableMolecule::InsertResult ins =
        tmp.insertStructure(m_docClipboardMol, [](double x, double y) { return QPointF(x, y); });
    if (ins.createdAtoms.isEmpty()) return;
    if (!m_docClipboardExtras.isEmpty()) {
        EditableMolecule::applyFragmentExtras(tmp, ins, m_docClipboardExtras);
    }
    ClipboardMimeBuilder::ClipboardMimeOptions opts;
    opts.docStyle = m_docState->drawingStyle();
    opts.docShowExplicitH = m_docState->showExplicitH();
    opts.formats = AppPreferencesService::clipboardFormatsSnapshot();
    opts.pngDpi = AppPreferencesService::exportPngDpiSnapshot();
    opts.pngBackground = AppPreferencesService::exportPngBackgroundSnapshot();
    opts.cropMarginPt = AppPreferencesService::exportCropMarginPtSnapshot();
    auto mime = ClipboardMimeBuilder::buildFragmentMimeData(
        tmp, m_docClipboardMol, m_docClipboardExtras, opts);
    QGuiApplication::clipboard()->setMimeData(mime.release());
}
void V8Process::copySelection() {
    m_docClipboardExtras = QJsonObject();
    m_docClipboardMol = m_docState->copySelection(/*forNaming=*/false, /*forClipboard=*/true, &m_docClipboardExtras);
    putCopyOnOsClipboard();
}
void V8Process::cutSelection() {
    m_docClipboardExtras = QJsonObject();
    m_docClipboardMol = m_docState->cutSelection(&m_docClipboardExtras);
    putCopyOnOsClipboard();
    applyLocalState();
}
void V8Process::pasteSelection(double cx, double cy) {
    const QMimeData* md = QGuiApplication::clipboard()->mimeData();
    if (md && md->hasFormat(kClipboardMimeType)) {
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(md->data(kClipboardMimeType), &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject obj = doc.object();
            const QString molfile = obj.value(QStringLiteral("molfile")).toString();
            const QJsonObject extras = obj.value(QStringLiteral("extras")).toObject();
            if (!molfile.isEmpty()) {
                m_docState->insertStructureAt(molfile, cx, cy, extras);
                applyLocalState();
                return;
            }
        }
    }
    const QString osText = getOsClipboardText().trimmed();
    if (!osText.isEmpty()) {
        EditableMolecule probe(osText);
        if (probe.isValid() && probe.atomCount() > 0) {
            StringResult mf = probe.toMolfile();
            if (mf.success && !mf.value.isEmpty()) {
                m_docState->insertStructureAt(mf.value, cx, cy);
                applyLocalState();
            }
        }
        return;
    }
    if (m_docClipboardMol.isEmpty()) return;
    m_docState->insertStructureAt(m_docClipboardMol, cx, cy, m_docClipboardExtras);
    applyLocalState();
}
void V8Process::selectAll() {
    m_docState->selectAll(); applyLocalState("selectionOnly"); return;
}
void V8Process::clearCanvas() {
    cancelPendingJobs();
    m_docState->clearCanvas(); applyLocalState(); return;
}
void V8Process::loadBenzene() {
    cancelPendingJobs();
    m_docState->loadBenzene(); applyLocalState(); return;
}
void V8Process::deserializeMol(const QString& data) {
    cancelPendingJobs();
    m_docState->deserializeMol(data); applyLocalState(); return;
}
void V8Process::requestStructure(const QString& fmt, const QString& reqId) {
    // Async, signal-based structure export: the actual Save UI flow (MainWindow.qml's
    // saveActive()) calls THIS method -- not the synchronous getStructure() below -- and
    // listens for structureReady to actually write the file to disk. Emitting
    // structureReady synchronously here is what makes save-to-file work; this exactly
    // matches how getStructure() itself already works.
    emit structureReady(reqId, getStructure(fmt));
}
void V8Process::requestSelectionStructure(const QString& reqId) {
    const QString selectionMol = m_docState->copySelection(/*forNaming=*/false, /*forClipboard=*/false);
    if (selectionMol.isEmpty()) {
        emit structureReady(reqId, QString());
        return;
    }
    EditableMolecule mol(selectionMol);
    emit structureReady(reqId, mol.isValid() ? mol.toKetJson() : QString());
}
static bool isManagedStructureJob(const QString& kind) {
    return kind == QStringLiteral("layout") ||
           kind == QStringLiteral("clean2d") ||
           kind == QStringLiteral("aromatize") ||
           kind == QStringLiteral("dearomatize") ||
           kind == QStringLiteral("unfoldH") ||
           kind == QStringLiteral("foldH") ||
           kind == QStringLiteral("normalize") ||
           kind == QStringLiteral("standardize") ||
           kind == QStringLiteral("ionize") ||
           kind == QStringLiteral("canonical_tautomer");
}
void V8Process::cancelPendingJobs() {
    for (auto it = m_pendingScope.begin(); it != m_pendingScope.end(); ++it) {
        it->canceled = true;
        it->structures.clear();
        it->atomOrder.clear();
        it->bondOrder.clear();
        it->coord.reset();
        it->isSelectionClean = false;
    }
}
void V8Process::clearPendingJob(const QString& kind) {
    m_pendingScope.remove(kind);
}
void V8Process::requestSerialize(const QString& reqId) {
    const bool managedMutating = isManagedStructureJob(reqId);
    if (managedMutating) {
        if (m_pendingScope.contains(reqId)) {
            emit statusMessage(QStringLiteral(
                "Another structure job is still running. Try again when it finishes."));
            return;
        }
    } else if (reqId == QStringLiteral("check")) {
        m_pendingScope.remove(reqId);
    }

    if (reqId == QStringLiteral("layout") || reqId == QStringLiteral("clean2d")) {
        DocumentState::CoordinateJobBuild build = m_docState->buildCoordinateJob(reqId);
        if (build.status == DocumentState::CoordinateJobStatus::EmptySelectionNoOp) {
            emit statusMessage(QStringLiteral(
                "Clean 2D: nothing to clean in the selection (partially selected rings stay fixed)."));
            return;
        }
        if (build.status == DocumentState::CoordinateJobStatus::Ready) {
            PendingScope scope;
            scope.mode = PendingMode::Coordinate;
            scope.editRevision = m_docState->editRevision();
            scope.coord = std::move(build.job);
            scope.isSelectionClean = build.isSelectionClean;
            m_pendingScope.insert(reqId, std::move(scope));
            const StringResult r = m_docState->molecule().toMolfile();
            emit structureReady(reqId, r.success ? r.value : QString());
            return;
        }
        // WholeDocFallback falls through to normal rxn/mol routing.
    }

    const bool isMutatingScoped =
        reqId == QStringLiteral("aromatize") ||
        reqId == QStringLiteral("dearomatize") ||
        reqId == QStringLiteral("unfoldH") ||
        reqId == QStringLiteral("foldH") ||
        reqId == QStringLiteral("normalize") ||
        reqId == QStringLiteral("standardize") ||
        reqId == QStringLiteral("ionize") ||
        reqId == QStringLiteral("canonical_tautomer");
    const bool isCheck = (reqId == QStringLiteral("check"));
    const bool isCopyScoped =
        reqId == QStringLiteral("smiles") ||
        reqId == QStringLiteral("canonical_smiles") ||
        reqId == QStringLiteral("inchi") ||
        reqId == QStringLiteral("inchikey") ||
        reqId == QStringLiteral("hash") ||
        reqId == QStringLiteral("mass_composition") ||
        reqId == QStringLiteral("pka_values") ||
        reqId == QStringLiteral("copy_mol");

    if (isMutatingScoped || isCheck || isCopyScoped) {
        bool isSel = false;
        const EditableMolecule& mol = m_docState->molecule();
        const QList<StructureInfo> structs = StructureScope::scopeStructures(
            mol, m_docState->selection(), m_docState->drawingStyle().bondLength, &isSel);
        if (isSel) {
            if (reqId == QStringLiteral("canonical_tautomer") && structs.size() > 1) {
                PendingScope scope;
                scope.mode = PendingMode::SelectionSplice;
                scope.editRevision = m_docState->editRevision();
                scope.canceled = true;
                m_pendingScope.insert(reqId, std::move(scope));
                emit structureReady(reqId, QStringLiteral("$RXN\n"));
                return;
            }
            QList<AtomId> unionAtoms;
            for (const StructureInfo& s : structs) unionAtoms.append(s.atomIds);
            std::sort(unionAtoms.begin(), unionAtoms.end());
            unionAtoms.erase(std::unique(unionAtoms.begin(), unionAtoms.end()), unionAtoms.end());
            QList<AtomId> atomOrder;
            QList<BondId> bondOrder;
            const StringResult r = StructureScope::structureMolfile(mol, unionAtoms, false, &atomOrder, &bondOrder);
            if (isMutatingScoped || isCheck) {
                PendingScope scope;
                scope.mode = PendingMode::SelectionSplice;
                scope.editRevision = m_docState->editRevision();
                if (r.success) {
                    scope.structures = structs;
                    scope.atomOrder = atomOrder;
                    scope.bondOrder = bondOrder;
                } else if (isCheck) {
                    scope.canceled = true;
                }
                m_pendingScope.insert(reqId, std::move(scope));
            }
            emit structureReady(reqId, r.success ? r.value : QString());
            return;
        }
        if (reqId == QStringLiteral("copy_mol")) {
            emit structureReady(reqId, mol.atomCount() > 0 ? getStructure(QStringLiteral("mol")) : QString());
            return;
        }
    }

    if (managedMutating || reqId == QStringLiteral("check")) {
        PendingScope scope;
        scope.mode = PendingMode::WholeDoc;
        scope.editRevision = m_docState->editRevision();
        m_pendingScope.insert(reqId, std::move(scope));
    }

    if ((reqId == QStringLiteral("automap") ||
         reqId == QStringLiteral("clear_mapping") ||
         reqId == QStringLiteral("correct_reacting_centers") ||
         reqId == QStringLiteral("render_grid") ||
         reqId == QStringLiteral("smiles") ||
         reqId == QStringLiteral("canonical_smiles") ||
         reqId == QStringLiteral("canonical_tautomer") ||
         reqId == QStringLiteral("hash") ||
         reqId == QStringLiteral("check")) &&
        m_docState->molecule().rxnArrowCount() > 0) {
        requestStructure(QStringLiteral("rxn"), reqId);
        return;
    }
    requestStructure("mol", reqId);
}
void V8Process::requestScopedSerialize(const QString& reqId) {
    const bool forNaming = (reqId == QStringLiteral("enumerate_stereoisomers"));
    const bool singleStructEnum = (reqId == QStringLiteral("enumerate_tautomers") ||
                                   reqId == QStringLiteral("enumerate_stereoisomers"));
    bool isSel = false;
    const EditableMolecule& mol = m_docState->molecule();
    const QList<StructureInfo> structs = StructureScope::scopeStructures(
        mol, m_docState->selection(), m_docState->drawingStyle().bondLength, &isSel);
    if (isSel) {
        if (singleStructEnum && structs.size() > 1) {
            emit structureReady(reqId, QStringLiteral("$RXN\n"));
            return;
        }
        QList<AtomId> unionAtoms;
        for (const StructureInfo& s : structs) unionAtoms.append(s.atomIds);
        std::sort(unionAtoms.begin(), unionAtoms.end());
        unionAtoms.erase(std::unique(unionAtoms.begin(), unionAtoms.end()), unionAtoms.end());
        const StringResult r = StructureScope::structureMolfile(mol, unionAtoms, forNaming, nullptr, nullptr);
        emit structureReady(reqId, r.success ? r.value : QString());
        return;
    }
    if (mol.atomCount() == 0) {
        emit structureReady(reqId, QString());
        return;
    }
    if (singleStructEnum && mol.rxnArrowCount() > 0) {
        emit structureReady(reqId, QStringLiteral("$RXN\n"));
        return;
    }
    if (forNaming) {
        emit structureReady(reqId, mol.molfileForNaming());
        return;
    }
    const StringResult r = mol.toMolfile();
    emit structureReady(reqId, r.success ? r.value : QString());
}
int V8Process::scopeStructureCount() const {
    bool isSel = false;
    const QList<StructureInfo> structs = StructureScope::scopeStructures(
        m_docState->molecule(), m_docState->selection(), m_docState->drawingStyle().bondLength, &isSel);
    return isSel ? structs.size() : 0;
}
QVariantList V8Process::scopeStructureMolfiles(bool forNaming) const {
    QVariantList out;
    const EditableMolecule& mol = m_docState->molecule();
    const QList<StructureInfo> structs = StructureScope::scopeStructures(
        mol, m_docState->selection(), m_docState->drawingStyle().bondLength, nullptr);
    out.reserve(structs.size());
    for (const StructureInfo& s : structs) {
        const StringResult res = StructureScope::structureMolfile(mol, s.atomIds, forNaming, nullptr, nullptr);
        QVariantList ids;
        ids.reserve(s.atomIds.size());
        for (AtomId aid : s.atomIds) ids.append(aid);
        QVariantMap entry;
        entry.insert(QStringLiteral("atomIds"), ids);
        entry.insert(QStringLiteral("molfile"), res.success ? res.value : QString());
        entry.insert(QStringLiteral("bold"),
                     m_docState->effectiveAnnotationBold(
                         forNaming ? DocumentState::AnnotationKind::Name
                                   : DocumentState::AnnotationKind::Properties,
                         s.atomIds));
        out.append(entry);
    }
    return out;
}
void V8Process::placeStructureAnnotations(const QString& kind, const QVariantList& items) {
    const DocumentState::AnnotationKind k =
        (kind == QStringLiteral("properties")) ? DocumentState::AnnotationKind::Properties
                                               : DocumentState::AnnotationKind::Name;
    QList<DocumentState::AnnotationItem> list;
    list.reserve(items.size());
    for (const QVariant& v : items) {
        const QVariantMap m = v.toMap();
        const QString text = m.value(QStringLiteral("text")).toString();
        if (text.trimmed().isEmpty()) continue;
        DocumentState::AnnotationItem item;
        item.text = text;
        item.width = m.value(QStringLiteral("width")).toDouble();
        item.lineHeight = m.value(QStringLiteral("lineHeight")).toDouble();
        for (const QVariant& idVar : m.value(QStringLiteral("atomIds")).toList()) {
            item.atomIds.append(idVar.toInt());
        }
        if (!item.atomIds.isEmpty()) list.append(std::move(item));
    }
    if (list.isEmpty()) return;
    m_docState->placeStructureAnnotations(k, list);
    applyLocalState();
}
QString V8Process::applyPendingJobResult(const QString& kind, const QString& molfile) {
    if (!isManagedStructureJob(kind)) return QStringLiteral("unmanaged");
    if (!m_pendingScope.contains(kind)) return QStringLiteral("canceled");
    const PendingScope entry = m_pendingScope.take(kind);
    if (entry.canceled || entry.editRevision != m_docState->editRevision()) {
        return QStringLiteral("canceled");
    }
    if (entry.mode == PendingMode::WholeDoc) {
        return QStringLiteral("whole_doc_fallback");
    }
    if (entry.mode == PendingMode::Coordinate) {
        if (!entry.coord.has_value() || !m_docState->applyCoordinateJob(*entry.coord, molfile)) {
            return entry.isSelectionClean
                ? QStringLiteral("failed")
                : QStringLiteral("whole_doc_fallback");
        }
        applyLocalState();
        return QStringLiteral("applied");
    }
    if (!m_docState->spliceStructures(entry.structures, molfile)) {
        return QStringLiteral("failed");
    }
    applyLocalState();
    return QStringLiteral("applied");
}
QVariantList V8Process::pendingCleanIndices() const {
    QVariantList indices;
    const QString key = QStringLiteral("clean2d");
    if (!m_pendingScope.contains(key)) return indices;
    const PendingScope& entry = m_pendingScope[key];
    if (entry.canceled || !entry.coord.has_value() || !entry.isSelectionClean) return indices;
    const DocumentState::CoordinateJob& job = *entry.coord;
    for (int i = 0; i < job.atomOrder.size(); ++i) {
        if (job.movable.contains(job.atomOrder[i])) indices.append(i);
    }
    return indices;
}
QString V8Process::applyScopedCheckIssues(const QString& jsonMap) {
    const QString key = QStringLiteral("check");
    if (!m_pendingScope.contains(key)) return QStringLiteral("no_scope");
    const PendingScope entry = m_pendingScope.take(key);
    if (entry.canceled || entry.editRevision != m_docState->editRevision()) {
        return QStringLiteral("canceled");
    }
    if (entry.mode == PendingMode::WholeDoc) {
        return QStringLiteral("whole_doc_fallback");
    }

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonMap.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return QStringLiteral("canceled");
    }

    const EditableMolecule& mol = m_docState->molecule();
    const QList<AtomId> docAtomOrder = mol.atomIdsInIndigoOrder();
    const QList<BondId> docBondOrder = mol.bondIdsInIndigoOrder();
    QHash<AtomId, int> atomPosById;
    for (int i = 0; i < docAtomOrder.size(); ++i) atomPosById.insert(docAtomOrder[i], i);
    QHash<BondId, int> bondPosById;
    for (int i = 0; i < docBondOrder.size(); ++i) bondPosById.insert(docBondOrder[i], i);

    QJsonArray outIssues;
    const QJsonArray issues = doc.object().value(QStringLiteral("issues")).toArray();
    for (const QJsonValue& iv : issues) {
        QJsonObject obj = iv.toObject();
        QString target = obj.value(QStringLiteral("target")).toString();
        if (target.isEmpty()) target = QStringLiteral("atom");
        QJsonArray remappedIds;
        for (const QJsonValue& idVal : obj.value(QStringLiteral("ids")).toArray()) {
            const int localIdx = idVal.toInt(-1);
            if (target == QStringLiteral("atom")) {
                if (localIdx < 0 || localIdx >= entry.atomOrder.size()) continue;
                const int docIdx = atomPosById.value(entry.atomOrder[localIdx], -1);
                if (docIdx >= 0) remappedIds.append(docIdx);
            } else {
                if (localIdx < 0 || localIdx >= entry.bondOrder.size()) continue;
                const int docIdx = bondPosById.value(entry.bondOrder[localIdx], -1);
                if (docIdx >= 0) remappedIds.append(docIdx);
            }
        }
        obj.insert(QStringLiteral("ids"), remappedIds);
        outIssues.append(obj);
    }

    QJsonObject outRoot;
    outRoot.insert(QStringLiteral("issues"), outIssues);
    m_docState->setCheckIssues(QString::fromUtf8(QJsonDocument(outRoot).toJson(QJsonDocument::Compact)));
    applyLocalState(QStringLiteral("checkUpdated"));
    return QStringLiteral("applied");
}
void V8Process::requestMolfileForNaming(const QString& reqId) {
    QString mf = getMolfileForNaming();
    emit structureReady(reqId, mf);
}
QString V8Process::getStructure(const QString& fmt) {
    if (fmt == "ket") return m_docState->molecule().toKetJson();
    if (fmt == "rxn") {
        StringResult rxn = m_docState->molecule().toRxnfile();
        return rxn.success ? rxn.value : QString();
    }
    if (fmt != "mol" && fmt != "sdf") return QString();
    StringResult r = fmt == "sdf" ? m_docState->molecule().toSdfRecord() : m_docState->molecule().toMolfile();
    return r.success ? r.value : QString();
}
QString V8Process::serializeMol() {
    return getStructure("mol");
}
QString V8Process::getMolfileForNaming() {
    return m_docState->molecule().molfileForNaming();
}
bool V8Process::importReaction(const QString& text) {
    cancelPendingJobs();
    if (!m_docState->importReaction(text)) return false;
    applyLocalState();
    return true;
}
bool V8Process::replaceWithReaction(const QString& text) {
    cancelPendingJobs();
    if (!m_docState->replaceWithReaction(text)) return false;
    applyLocalState();
    return true;
}
bool V8Process::loadStructure(const QString& format, const QString& data, bool centerOnPage, bool preserveExtensions) {
    cancelPendingJobs();
    if (data.trimmed().startsWith(QStringLiteral("$RXN"))) {
        const bool ok = preserveExtensions ? m_docState->applyReactionResult(data)
                                           : m_docState->replaceWithReaction(data);
        if (ok) applyLocalState();
        return ok;
    }
    if (format == "mol") {
        const bool ok = m_docState->deserializeMol(data, centerOnPage, preserveExtensions);
        applyLocalState();
        return ok;
    }
    if (format == "ket") {
        EditableMolecule mol(data);
        if (!mol.isValid()) return false;
        StringResult mf = mol.toMolfile();
        if (!mf.success) return false;
        const bool ok = m_docState->deserializeMol(mf.value, centerOnPage, preserveExtensions);
        applyLocalState();
        return ok;
    }
    return false;
}
void V8Process::insertFunctionalGroup(const QString& fgName, double cx, double cy, int targetAtomId, bool fullStructure) {
    if (!m_templateLibrary) return;
    m_docState->insertFunctionalGroup(*m_templateLibrary, fgName, cx, cy, targetAtomId, fullStructure);
    applyLocalState();
}
void V8Process::insertLibraryTemplateFused(const QString& fgName, double cx, double cy, int targetBondId) {
    if (!m_templateLibrary) return;
    m_docState->insertLibraryTemplateFused(*m_templateLibrary, fgName, cx, cy, targetBondId);
    applyLocalState();
}
void V8Process::requestSaltsAndSolventsList() { sendCommand("getSaltsAndSolventsList"); }
void V8Process::requestFunctionalGroupsList() { sendCommand("getFunctionalGroupsList"); }
void V8Process::requestTemplateLibraryList() { sendCommand("getTemplateLibraryList"); }

namespace {
QString formatTemplateDisplayName(const QString& rawLabel) {
    // Turn "ALA-L-Alanine" / "ASP-D-Aspartic acid" into "L-Alanine (Ala)" / "D-Aspartic acid (Asp)".
    static const QRegularExpression kAminoRe(QStringLiteral("^([A-Z]{3})-([DL])-(.+)$"));
    const QRegularExpressionMatch m = kAminoRe.match(rawLabel);
    if (m.hasMatch()) {
        QString code = m.captured(1).toLower();
        if (!code.isEmpty()) code[0] = code[0].toUpper();
        const QString stereo = m.captured(2);
        const QString name = m.captured(3).trimmed();
        return QStringLiteral("%1-%2 (%3)").arg(stereo, name, code);
    }
    // Turn "1_2_3-Oxadiazole" into "1,2,3-Oxadiazole" and "Ferrocene_covalent" into "Ferrocene covalent".
    static const QRegularExpression kDigitUnderscoreRe(QStringLiteral("(\\d)_(\\d)"));
    QString cleaned = rawLabel;
    while (cleaned.contains(kDigitUnderscoreRe)) {
        cleaned.replace(kDigitUnderscoreRe, QStringLiteral("\\1,\\2"));
    }
    cleaned.replace(QLatin1Char('_'), QLatin1Char(' '));
    return cleaned;
}
} // namespace

QString V8Process::internTemplateDepiction(const QString& data, bool isFunctionalGroup) const {
    return ChemImageProvider::internStructure(data, isFunctionalGroup);
}

QVariantMap V8Process::getTemplateCatalog() const {
    static const TemplateLibrary* s_cachedLib = nullptr;
    static uint64_t s_cachedEpoch = 0;
    static QVariantMap s_cachedCatalog;
    static QStringList s_retainedCatalogKeys;
    if (!m_templateLibrary) return QVariantMap();
    if (s_cachedLib == m_templateLibrary &&
        s_cachedEpoch == m_templateLibrary->reloadEpoch() &&
        !s_cachedCatalog.isEmpty()) {
        return s_cachedCatalog;
    }

    QStringList nextKeys;
    QVariantList fgItems;
    QStringList fgNames = m_templateLibrary->functionalGroupNames();
    std::sort(fgNames.begin(), fgNames.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });
    for (const QString& n : fgNames) {
        const int h = m_templateLibrary->functionalGroup(n);
        const QString key = retainCatalogDepiction(*m_templateLibrary, h, true, nextKeys);
        QVariantMap item;
        item[QStringLiteral("label")] = n;
        item[QStringLiteral("displayName")] = n;
        item[QStringLiteral("category")] = QStringLiteral("Functional Groups");
        item[QStringLiteral("toolId")] = QStringLiteral("FG_") + n;
        item[QStringLiteral("imgKey")] = key;
        fgItems.append(item);
    }

    QVariantList libItems;
    QStringList libGroups;
    QSet<QString> seenGroups;
    const QStringList libNames = m_templateLibrary->libraryTemplateNames();
    for (const QString& n : libNames) {
        const QString grp = m_templateLibrary->libraryTemplateGroup(n).trimmed().isEmpty()
            ? QStringLiteral("Other")
            : m_templateLibrary->libraryTemplateGroup(n).trimmed();
        if (!seenGroups.contains(grp)) {
            seenGroups.insert(grp);
            libGroups.append(grp);
        }
        const int h = m_templateLibrary->libraryTemplate(n);
        const QString key = retainCatalogDepiction(*m_templateLibrary, h, false, nextKeys);
        QVariantMap item;
        item[QStringLiteral("label")] = n;
        item[QStringLiteral("displayName")] = formatTemplateDisplayName(n);
        item[QStringLiteral("category")] = grp;
        item[QStringLiteral("toolId")] = QStringLiteral("LIB_") + n;
        item[QStringLiteral("imgKey")] = key;
        libItems.append(item);
    }

    // Sort library categories into a natural chemistry-first order (Amino Acids & Rings near top).
    static const QStringList kPreferredOrder = {
        QStringLiteral("L-Amino Acids"),
        QStringLiteral("D-Amino Acids"),
        QStringLiteral("Aromatics"),
        QStringLiteral("Heterocyclic Rings"),
        QStringLiteral("Rings"),
        QStringLiteral("Bicycles"),
        QStringLiteral("Bridged Polycyclics"),
        QStringLiteral("Nucleobases"),
        QStringLiteral("Sugars"),
        QStringLiteral("alpha-D-Sugars"),
        QStringLiteral("beta-D-Sugars"),
        QStringLiteral("D-Sugars"),
        QStringLiteral("Crown Ethers"),
        QStringLiteral("3D Templates")
    };
    std::sort(libGroups.begin(), libGroups.end(), [](const QString& a, const QString& b) {
        const int ia = kPreferredOrder.indexOf(a);
        const int ib = kPreferredOrder.indexOf(b);
        if (ia >= 0 && ib >= 0) return ia < ib;
        if (ia >= 0) return true;
        if (ib >= 0) return false;
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });

    QVariantList ssItems;
    const QStringList ssNames = m_templateLibrary->saltOrSolventNames();
    for (const QString& n : ssNames) {
        const int h = m_templateLibrary->saltOrSolvent(n);
        const QString key = retainCatalogDepiction(*m_templateLibrary, h, false, nextKeys);
        QVariantMap item;
        item[QStringLiteral("label")] = n;
        item[QStringLiteral("displayName")] = n;
        item[QStringLiteral("category")] = QStringLiteral("Salts & Solvents");
        item[QStringLiteral("toolId")] = QStringLiteral("SS_") + n;
        item[QStringLiteral("imgKey")] = key;
        ssItems.append(item);
    }

    QVariantMap out;
    out[QStringLiteral("functionalGroups")] = fgItems;
    out[QStringLiteral("libraryItems")] = libItems;
    out[QStringLiteral("libraryGroups")] = libGroups;
    out[QStringLiteral("saltsAndSolvents")] = ssItems;
    swapRetainedDepictionKeys(s_retainedCatalogKeys, std::move(nextKeys));
    s_cachedLib = m_templateLibrary;
    s_cachedEpoch = m_templateLibrary->reloadEpoch();
    s_cachedCatalog = out;
    return out;
}
// Render + normalize a single thumbnail's atoms/bonds. Runs entirely on whatever thread calls
// it, using whatever Indigo session is already active there -- caller's responsibility.
static QString renderThumbnailJson(const QString& molfile) {
    EditableMolecule tmp(molfile);
    RenderPrimitives prims = RenderPrimitiveBuilder::build(tmp, /*showExplicitH=*/false);

    QJsonArray atomsArr;
    QJsonArray bondsArr;
    if (prims.bbox.valid) {
        double w = prims.bbox.maxX - prims.bbox.minX;
        double h = prims.bbox.maxY - prims.bbox.minY;
        if (w <= 0) w = 1;
        if (h <= 0) h = 1;
        const double pad = 0.1;
        double scale = (1.0 - 2.0 * pad) / std::max(w, h);
        double offX = pad + (1.0 - 2.0 * pad - w * scale) / 2.0;
        double offY = pad + (1.0 - 2.0 * pad - h * scale) / 2.0;

        QHash<AtomId, QPointF> positions;
        for (const AtomPrim& a : prims.atoms) {
            double nx = offX + (a.x - prims.bbox.minX) * scale;
            double ny = offY + (a.y - prims.bbox.minY) * scale;
            positions.insert(a.id, QPointF(nx, ny));
            QJsonObject o;
            o["x"] = nx;
            o["y"] = ny;
            o["label"] = a.label;
            o["color"] = a.color;
            atomsArr.append(o);
        }
        for (const BondPrim& b : prims.bonds) {
            if (!positions.contains(b.begin) || !positions.contains(b.end)) continue;
            QPointF p1 = positions.value(b.begin);
            QPointF p2 = positions.value(b.end);
            QJsonObject o;
            o["x1"] = p1.x();
            o["y1"] = p1.y();
            o["x2"] = p2.x();
            o["y2"] = p2.y();
            o["type"] = b.type > 0 ? b.type : 1;
            o["stereo"] = b.stereo;
            bondsArr.append(o);
        }
    }

    QJsonObject result;
    result["atoms"] = atomsArr;
    result["bonds"] = bondsArr;
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

void V8Process::requestTemplateThumbnail(const QString& name, const QString& reqId, const QString& category) {
    if (m_templateLibrary) {
        QString effCat = category.trimmed();
        if (effCat.isEmpty()) {
            if (reqId.startsWith(QLatin1String("thumb_fg_"))) effCat = QStringLiteral("fg");
            else if (reqId.startsWith(QLatin1String("thumb_ss_"))) effCat = QStringLiteral("ss");
            else if (reqId.startsWith(QLatin1String("thumb_lib_"))) effCat = QStringLiteral("lib");
        }
        const int handle = m_templateLibrary->templateHandle(name, effCat);
        if (handle < 0) {
            emit structureReady(reqId, QStringLiteral("{}"));
            return;
        }

        // Rendering happens on a background thread, not here: a handful of real library
        // templates (confirmed empirically -- e.g. "C20H20", a dodecahedrane cage) make
        // Indigo's own SSSR ring-perception (EditableMolecule::ringMembership, called from
        // RenderPrimitiveBuilder::build) take an unbounded amount of time for certain highly
        // symmetric polycyclic topologies -- a known hard case for ring-perception algorithms
        // in general, not a bug in this port. On the main thread this manifested as a real,
        // reproduced Windows AppHang (confirmed via Event Viewer) the moment the Library
        // picker opened and synchronously requested all 249 thumbnails. Backgrounding it, the
        // exact same pattern already proven throughout IndigoService.cpp (fresh session
        // per task, QPointer-guarded emit marshaled back via QMetaObject::invokeMethod on
        // qApp), means a pathological template can only delay other thumbnails queued behind
        // it on the thumbnail pool -- never block the UI thread or the rest of the app.
        QString molfile = m_templateLibrary->molfileText(handle);
        QPointer<V8Process> self = this;

        // Dedicated small pool, not the global one: a pathological template's render can
        // run unbounded, and on the global pool enough of them would starve IndigoService's
        // own QtConcurrent jobs (properties, naming, clean) that share it.
        static QThreadPool thumbnailPool;
        static const bool poolConfigured = [] { thumbnailPool.setMaxThreadCount(2); return true; }();
        (void)poolConfigured;
        (void)QtConcurrent::run(&thumbnailPool, [self, reqId, molfile]() {
            unsigned long long threadSessionId = indigoAllocSessionId();
            indigoSetSessionId(threadSessionId);

            QString json = QStringLiteral("{\"atoms\":[],\"bonds\":[]}");
            try {
                json = renderThumbnailJson(molfile);
            } catch (...) {
            }

            indigoReleaseSessionId(threadSessionId);

            if (qApp) {
                QMetaObject::invokeMethod(qApp, [self, reqId, json]() {
                    if (self) emit self->structureReady(reqId, json);
                }, Qt::QueuedConnection);
            }
        });
        return;
    }
}
void V8Process::addRxnArrow(double x, double y, const QString& mode) {
    m_docState->addRxnArrow(x, y, mode); applyLocalState(); return;
}
void V8Process::addRxnPlus(double x, double y) {
    m_docState->addRxnPlus(x, y); applyLocalState(); return;
}
void V8Process::addCurvedArrow(double x1, double y1, double ctrlX, double ctrlY, double x2, double y2) {
    m_docState->addCurvedArrow(x1, y1, ctrlX, ctrlY, x2, y2); applyLocalState(); return;
}
void V8Process::setRxnArrowMode(int id, const QString& mode) {
    m_docState->setRxnArrowMode(id, mode); applyLocalState(); return;
}
void V8Process::setRxnArrowConditions(int id, const QString& above, const QString& below) {
    m_docState->setRxnArrowConditions(id, above, below); applyLocalState(); return;
}
void V8Process::setStereoFlags(const QString& type, int groupId) {
    m_docState->setStereoFlags(type, groupId); applyLocalState(); return;
}
bool V8Process::invertStereo() {
    const bool ok = m_docState->invertStereo();
    if (ok) applyLocalState();
    else emit statusMessage(QStringLiteral("Invert Stereo: no defined wedge or hash stereocenters found."));
    return ok;
}
bool V8Process::assignStereoGroup(const QString& type, int groupId) {
    const bool ok = m_docState->assignStereoGroup(type, groupId);
    if (ok) applyLocalState();
    else emit statusMessage(QStringLiteral("Stereo Group: select one or more defined wedge/hash stereocenters first."));
    return ok;
}
void V8Process::transformSelection(const QString& mode) {
    // Mode strings confirmed against 20-edit.js:982-990.
    if (mode == "rotate_cw") m_docState->rotateSelection90CW();
    else if (mode == "rotate_ccw") m_docState->rotateSelection90CCW();
    else if (mode == "flip_h") m_docState->flipSelectionHorizontal();
    else if (mode == "flip_v") m_docState->flipSelectionVertical();
    else { emit errorOccurred("Unknown transform mode: " + mode); return; }
    applyLocalState();
}
void V8Process::addChain(double x1, double y1, double x2, double y2) {
    m_docState->addChain(x1, y1, x2, y2); applyLocalState(); return;
}
void V8Process::addText(const QString& content, double x, double y, bool bold, bool italic) {
    m_docState->addText(content, x, y, bold, italic); applyLocalState(); return;
}
int V8Process::addTextStyled(const QString& content, double x, double y, const QVariantMap& style) {
    TextAnnotation ann;
    ann.x = x;
    ann.y = y;
    ann.content = content;
    ann.bold = style.value(QStringLiteral("bold"), false).toBool();
    ann.italic = style.value(QStringLiteral("italic"), false).toBool();
    ann.underline = style.value(QStringLiteral("underline"), false).toBool();
    ann.fontFamily = style.value(QStringLiteral("fontFamily")).toString();
    ann.fontSize = style.value(QStringLiteral("fontSize"), 0.0).toDouble();
    ann.color = style.value(QStringLiteral("color")).toString();
    ann.align = style.value(QStringLiteral("align"), QStringLiteral("left")).toString();
    const TextId id = m_docState->addText(ann);
    applyLocalState();
    return id;
}
void V8Process::updateText(int id, const QString& content, bool bold, bool italic) {
    m_docState->updateText(id, content, bold, italic); applyLocalState(); return;
}
void V8Process::updateTextStyled(int id, const QString& content, const QVariantMap& style) {
    TextAnnotation ann;
    if (!m_docState->molecule().textAnnotation(id, ann)) return;
    ann.content = content;
    if (style.contains(QStringLiteral("bold"))) ann.bold = style.value(QStringLiteral("bold")).toBool();
    if (style.contains(QStringLiteral("italic"))) ann.italic = style.value(QStringLiteral("italic")).toBool();
    if (style.contains(QStringLiteral("underline"))) ann.underline = style.value(QStringLiteral("underline")).toBool();
    if (style.contains(QStringLiteral("fontFamily"))) ann.fontFamily = style.value(QStringLiteral("fontFamily")).toString();
    if (style.contains(QStringLiteral("fontSize"))) ann.fontSize = style.value(QStringLiteral("fontSize")).toDouble();
    if (style.contains(QStringLiteral("color"))) ann.color = style.value(QStringLiteral("color")).toString();
    if (style.contains(QStringLiteral("align"))) ann.align = style.value(QStringLiteral("align")).toString();
    m_docState->updateText(id, ann);
    applyLocalState();
}
void V8Process::setTextStyle(int id, const QVariantMap& stylePatch) {
    m_docState->setTextStyle(id, stylePatch);
    applyLocalState();
}
void V8Process::moveText(int id, double x, double y) {
    m_docState->moveText(id, x, y);
    applyLocalState();
}
void V8Process::deleteText(int id) {
    m_docState->deleteText(id); applyLocalState(); return;
}
void V8Process::setDefaultFontStyle(const QString& fontFamily, double fontSize) {
    DrawingStyle s = m_docState->drawingStyle();
    if (!fontFamily.trimmed().isEmpty()) s.captionFontFamily = fontFamily.trimmed();
    if (std::isfinite(fontSize) && fontSize >= 4.0 && fontSize <= 72.0) s.captionFontSizePt = fontSize;
    m_docState->setDrawingStyle(s);
    applyLocalState();
}
void V8Process::addImage(const QString& base64DataUri, double cx, double cy, double halfW, double halfH) {
    // Not a real base64 decode -- ImagePrim::bitmap is round-tripped via
    // QString::fromUtf8 (RenderPrimitivesToVariant.cpp:122), meaning this port stores the
    // raw data-URI TEXT as the "image data" everywhere, same as the JS side (50-reactions.js
    // stores base64DataUri verbatim too). toUtf8() is the correct, exact-match conversion.
    m_docState->addImage(base64DataUri.toUtf8(), cx, cy, halfW, halfH);
    applyLocalState();
}
void V8Process::deleteImage(int id) {
    m_docState->deleteImage(id); applyLocalState(); return;
}
void V8Process::addRGroup(int rgroupNumber) {
    m_docState->addRGroup(rgroupNumber); applyLocalState(); return;
}
void V8Process::deleteRGroup(int rgroupNumber) {
    m_docState->deleteRGroup(rgroupNumber); applyLocalState(); return;
}
void V8Process::setRGroupLogic(int rgroupNumber, const QString& range, bool resth, int ifthen) {
    m_docState->setRGroupLogic(rgroupNumber, range, resth, ifthen); applyLocalState(); return;
}
void V8Process::addRGroupMember(int rgroupNumber) {
    m_docState->addRGroupMember(rgroupNumber); applyLocalState(); return;
}
void V8Process::removeRGroupMember(int rgroupNumber, int fragId) {
    m_docState->removeRGroupMember(rgroupNumber, fragId); applyLocalState(); return;
}
void V8Process::setAtomQueryList(int atomId, const QString& elementsCsv, bool notList) {
    m_docState->setAtomQueryList(atomId, elementsCsv, notList); applyLocalState(); return;
}
void V8Process::clearAtomQueryList(int atomId, const QString& fallbackLabel) {
    m_docState->clearAtomQueryList(atomId, fallbackLabel); applyLocalState(); return;
}
void V8Process::addMultitailArrow(double x, double y) {
    m_docState->addMultitailArrow(x, y); applyLocalState(); return;
}
void V8Process::deleteMultitailArrow(int id) {
    m_docState->deleteMultitailArrow(id); applyLocalState(); return;
}
void V8Process::addMultitailArrowTail(int id) {
    m_docState->addMultitailArrowTail(id); applyLocalState(); return;
}
void V8Process::changeAtomLabel(int id, const QString& label) {
    m_docState->changeAtomLabel(id, label); applyLocalState(); return;
}
QVariantMap V8Process::previewTypedFormula(int targetId, const QString& formula) const {
    if (!m_docState || !m_templateLibrary) return QVariantMap{{QStringLiteral("valid"), false}};
    return m_docState->previewTypedFormula(*m_templateLibrary, targetId, formula);
}
QVariantList V8Process::suggestTypedFormulas(int targetId, const QString& prefix) const {
    if (!m_docState || !m_templateLibrary) return {};
    return m_docState->suggestTypedFormulas(*m_templateLibrary, targetId, prefix);
}
QVariantMap V8Process::applyTypedFormula(int targetId, const QString& formula, double cx, double cy, bool expandFullStructure) {
    if (!m_docState || !m_templateLibrary) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("Document not ready.")}};
    }
    QString err;
    const bool ok = m_docState->applyTypedFormula(*m_templateLibrary, targetId, formula, cx, cy, expandFullStructure, &err);
    if (ok) applyLocalState();
    return QVariantMap{{QStringLiteral("ok"), ok}, {QStringLiteral("error"), err}};
}
QVariantMap V8Process::identifyFormulaText(const QString& text, bool strictTextAnnotation) const {
    if (!m_docState || !m_templateLibrary) return QVariantMap{{QStringLiteral("valid"), false}};
    return m_docState->identifyFormulaText(*m_templateLibrary, text, strictTextAnnotation);
}
QVariantMap V8Process::applyTypedFormulaAsText(const QString& formula, double cx, double cy, bool autoFormat) {
    if (!m_docState || !m_templateLibrary) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("textId"), -1}, {QStringLiteral("error"), QStringLiteral("Document not ready.")}};
    }
    QString err;
    const TextId id = m_docState->applyTypedFormulaAsText(*m_templateLibrary, formula, cx, cy, autoFormat, &err);
    if (id >= 0) applyLocalState();
    return QVariantMap{{QStringLiteral("ok"), id >= 0}, {QStringLiteral("textId"), id}, {QStringLiteral("error"), err}};
}
QVariantMap V8Process::expandFormulaTextTo2D(int textId) {
    if (!m_docState || !m_templateLibrary) {
        return QVariantMap{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("Document not ready.")}};
    }
    QString err;
    const bool ok = m_docState->expandFormulaTextTo2D(*m_templateLibrary, textId, &err);
    if (ok) applyLocalState();
    return QVariantMap{{QStringLiteral("ok"), ok}, {QStringLiteral("error"), err}};
}
void V8Process::setAtomMapping(int id, int mapping) {
    m_docState->setAtomMapping(id, mapping); applyLocalState(); return;
}
void V8Process::changeBondType(int id, int type, int stereo) {
    m_docState->changeBondTypeAndStereo(id, type, stereo); applyLocalState(); return;
}
int V8Process::atomCharge(int id) const {
    return m_docState ? m_docState->molecule().atomCharge(id) : 0;
}
void V8Process::changeAtomCharge(int id, int charge) {
    m_docState->changeAtomCharge(id, charge); applyLocalState(); return;
}
void V8Process::setAttachmentPoint(int id, int order) {
    m_docState->setAttachmentPoint(id, order); applyLocalState(); return;
}
void V8Process::changeAtomIsotope(int id, int isotope) {
    m_docState->changeAtomIsotope(id, isotope); applyLocalState(); return;
}
void V8Process::changeAtomRadical(int id, int radical) {
    m_docState->changeAtomRadical(id, radical); applyLocalState(); return;
}
void V8Process::changeAtomValence(int id, int valence) {
    m_docState->changeAtomValence(id, valence); applyLocalState(); return;
}
void V8Process::requestAtomProperties(int id) {
    // Read-only: emits directly via the same structureReady/reqId convention
    // requestStructure already established (sub-project 7b), no applyLocalState() call.
    if (!m_docState->molecule().atomIds().contains(id)) {
        emit structureReady(QStringLiteral("atom_props"), QStringLiteral("{}")); // matches real "JSON.stringify(props || {})"
        return;
    }
    DocumentState::AtomProperties props = m_docState->atomProperties(id);
    QJsonObject obj;
    obj["id"] = id;
    obj["label"] = props.label;
    obj["charge"] = props.charge;
    obj["isotope"] = props.isotope;
    obj["radical"] = props.radical;
    obj["explicitValence"] = props.explicitValence;
    emit structureReady(QStringLiteral("atom_props"), QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
}
void V8Process::selectByRect(double x1, double y1, double x2, double y2) {
    m_docState->selectByRect(x1, y1, x2, y2); applyLocalState("selectionOnly"); return;
}
void V8Process::addSelectionByRect(double x1, double y1, double x2, double y2) {
    m_docState->addSelectionByRect(x1, y1, x2, y2); applyLocalState("selectionOnly"); return;
}
void V8Process::selectByLasso(const QVariantList& pointsFlat) {
    QList<QPointF> pts;
    for (int i = 0; i + 1 < pointsFlat.size(); i += 2) {
        pts.append(QPointF(pointsFlat[i].toDouble(), pointsFlat[i + 1].toDouble()));
    }
    m_docState->selectByLasso(pts);
    applyLocalState("selectionOnly");
}
void V8Process::selectItem(const QVariant& atomId, const QVariant& bondId, const QVariant& rxnArrowId, const QVariant& rxnPlusId, const QVariant& multitailArrowId) {
    m_docState->selectSingleItem(
        atomId.isValid() ? atomId.toInt() : -1,
        bondId.isValid() ? bondId.toInt() : -1,
        rxnArrowId.isValid() ? rxnArrowId.toInt() : -1,
        rxnPlusId.isValid() ? rxnPlusId.toInt() : -1,
        multitailArrowId.isValid() ? multitailArrowId.toInt() : -1);
    applyLocalState("selectionOnly");
}
void V8Process::addItemToSelection(const QVariant& atomId, const QVariant& bondId) {
    // Atom-priority-over-bond dispatch, confirmed against 10-state.js:406-414.
    if (atomId.isValid()) m_docState->addAtomToSelection(atomId.toInt());
    else if (bondId.isValid()) m_docState->addBondToSelection(bondId.toInt());
    applyLocalState("selectionOnly");
}
void V8Process::removeItemFromSelection(const QVariant& atomId, const QVariant& bondId) {
    // Confirmed against 10-state.js:416-422.
    if (atomId.isValid()) m_docState->removeAtomFromSelection(atomId.toInt());
    else if (bondId.isValid()) m_docState->removeBondFromSelection(bondId.toInt());
    applyLocalState("selectionOnly");
}
void V8Process::selectFragment(const QVariant& atomId, const QVariant& bondId) {
    m_docState->selectFragment(
        atomId.isValid() ? atomId.toInt() : -1,
        bondId.isValid() ? bondId.toInt() : -1);
    applyLocalState("selectionOnly");
}
void V8Process::moveSelection(double dx, double dy) {
    m_docState->moveSelectionLive(dx, dy);
    applyLocalState();
}
void V8Process::commitMove() {
    m_docState->commitMove();
    applyLocalState();
}
void V8Process::rotateSelectionLive(double angleDelta) {
    m_docState->rotateSelectionLive(angleDelta); applyLocalState();
}
void V8Process::commitRotate() {
    m_docState->commitRotate(); applyLocalState();
}
void V8Process::scaleSelectionLive(double factor, double anchorX, double anchorY) {
    m_docState->scaleSelectionLive(factor, anchorX, anchorY); applyLocalState();
}
void V8Process::commitScale() {
    m_docState->commitScale(); applyLocalState();
}
void V8Process::centerStructure() { sendCommand("centerStructure"); }
void V8Process::normalizeStructure() { sendCommand("normalizeStructure"); }

void V8Process::alignAtoms(const QString& direction) {
    m_docState->alignAtoms(direction); applyLocalState();
}
void V8Process::distributeAtoms(const QString& direction) {
    m_docState->distributeAtoms(direction); applyLocalState();
}

void V8Process::setStereoDescriptors(const QString& jsonMap) {
    // Tagged "stereoUpdated" (matching the original JS engine's 60-analysis.js
    // convention, see archive/js-engine/worker/60-analysis.js) so MainWindow.qml's
    // onStateUpdated doesn't treat this routine, automatic recalculation (fired by
    // the calc_props debounce cycle after every edit) as a real structural edit --
    // without this tag it was wiping a just-generated IUPAC name every ~600ms.
    m_docState->setStereoDescriptors(jsonMap); applyLocalState("stereoUpdated");
}
void V8Process::setCheckIssues(const QString& jsonMap) {
    // Tagged "checkUpdated" for the same reason as setStereoDescriptors above.
    m_docState->setCheckIssues(jsonMap); applyLocalState("checkUpdated");
}

QString V8Process::getOsClipboardText() const {
    return QGuiApplication::clipboard()->text();
}

void V8Process::setOsClipboardText(const QString& text) {
    QGuiApplication::clipboard()->setText(text);
}

void V8Process::requestClipboardKet() {
    if (m_docClipboardMol.isEmpty()) {
        emit structureReady(QStringLiteral("clipboard_ket"), QString());
        return;
    }
    EditableMolecule mol(m_docClipboardMol);
    emit structureReady(QStringLiteral("clipboard_ket"), mol.isValid() ? mol.toKetJson() : QString());
}

bool V8Process::importKetAtPosition(const QString& ket, double cx, double cy) {
    EditableMolecule mol(ket);
    if (!mol.isValid() || mol.atomCount() == 0) return false;
    StringResult mf = mol.toMolfile();
    if (!mf.success || mf.value.isEmpty()) return false;
    const int beforeAtoms = m_docState->molecule().atomCount();
    m_docState->insertStructureAt(mf.value, cx, cy);
    if (m_docState->molecule().atomCount() <= beforeAtoms) return false;
    applyLocalState();
    return true;
}

bool V8Process::copyAsImage() {
    const DrawingStyle& ds = m_docState->drawingStyle();
    RenderPrimitives prims = RenderPrimitiveBuilder::build(
        m_docState->molecule(), m_docState->showExplicitH() || ds.showExplicitH, ds.bondLength, ds.carbonDisplay);
    RenderScene scene;
    if (!scene.build(prims, ds, m_docState->pageSettings())) return false;
    PngExporter exporter;
    exporter.setResolution(AppPreferencesService::exportPngDpiSnapshot());
    const QString bg = AppPreferencesService::exportPngBackgroundSnapshot();
    exporter.setBackgroundColor(bg == QLatin1String("transparent") ? Qt::transparent : Qt::white);
    exporter.setCropMarginPt(AppPreferencesService::exportCropMarginPtSnapshot());
    const QImage img = exporter.exportToImage(scene);
    if (img.isNull()) return false;
    QGuiApplication::clipboard()->setImage(img);
    return true;
}

void V8Process::setOverlayState(const QVariantMap& state) {
    if (m_overlayState != state) {
        m_overlayState = state;
        emit overlayStateChanged();
    }
}

static double getAngle(double x1, double y1, double x2, double y2) {
    return std::atan2(y2 - y1, x2 - x1);
}

double V8Process::getLargestEmptyAngle(const QVariant& atomId, const QVariantMap& primitives) {
    QVariantMap atomsById = primitives.value("atomsById").toMap();
    if (!atomsById.contains(atomId.toString())) return 0;
    
    QVariantMap atom = atomsById.value(atomId.toString()).toMap();
    double ax = atom.value("x").toDouble();
    double ay = atom.value("y").toDouble();
    
    QList<double> neighbors;
    QVariantList bonds = primitives.value("bonds").toList();
    for (const QVariant& bVar : bonds) {
        QVariantMap b = bVar.toMap();
        QVariant beginId = b.value("begin");
        QVariant endId = b.value("end");
        if (beginId == atomId) {
            QVariantMap n1 = atomsById.value(endId.toString()).toMap();
            if (!n1.isEmpty()) neighbors.append(getAngle(ax, ay, n1.value("x").toDouble(), n1.value("y").toDouble()));
        } else if (endId == atomId) {
            QVariantMap n2 = atomsById.value(beginId.toString()).toMap();
            if (!n2.isEmpty()) neighbors.append(getAngle(ax, ay, n2.value("x").toDouble(), n2.value("y").toDouble()));
        }
    }
    
    if (neighbors.isEmpty()) return 0;
    QList<double> validAngles;
    validAngles.reserve(neighbors.size());
    for (double ang : neighbors) {
        if (std::isfinite(ang)) validAngles.append(ang);
    }
    if (validAngles.isEmpty()) return 0;
    if (validAngles.size() == 1) return validAngles.first() + 2.61799;

    std::sort(validAngles.begin(), validAngles.end());
    double maxGap = -1.0;
    double bestAngle = validAngles.first() + M_PI;
    const int count = validAngles.size();
    for (int i = 0; i < count; ++i) {
        const double a1 = validAngles[i];
        const double a2 = (i + 1 < count) ? validAngles[i + 1] : (validAngles[0] + 2.0 * M_PI);
        double gap = a2 - a1;
        if (gap < 1e-9) gap = 0.0;
        if (gap > maxGap) {
            maxGap = gap;
            bestAngle = a1 + gap * 0.5;
        }
    }
    return bestAngle;
}

QVariantList V8Process::getRingPreviewCoords(int n, double cx, double cy, const QVariant& hoverAtomId, const QVariant& hoverBondId) {
    if (n < 3) return {};
    // Same runaway-coordinate limit as DocumentState's placement clamp (kPlace*):
    // rings can be placed anywhere on the page, not inside the old 60 x 42 box.
    cx = std::max(-5000.0, std::min(5000.0, cx));
    cy = std::max(-5000.0, std::min(5000.0, cy));
    QVariantList coords;
    const double docBondLen = m_docState->drawingStyle().bondLength;
    double L = (std::isfinite(docBondLen) && docBondLen > 0.0) ? docBondLen : 1.5;
    double R = L / (2 * std::sin(M_PI / n));
    double angleStep = (2 * M_PI) / n;

    if (!hoverBondId.isNull() && hoverBondId.isValid()) {
        QVariantMap bond;
        QVariantList bonds = m_primitives.value("bonds").toList();
        for (const QVariant& bVar : bonds) {
            if (bVar.toMap().value("id") == hoverBondId) {
                bond = bVar.toMap();
                break;
            }
        }
        if (!bond.isEmpty()) {
            QVariantMap atomsById = m_primitives.value("atomsById").toMap();
            QVariantMap a1 = atomsById.value(bond.value("begin").toString()).toMap();
            QVariantMap a2 = atomsById.value(bond.value("end").toString()).toMap();
            if (!a1.isEmpty() && !a2.isEmpty()) {
                double a1x = a1.value("x").toDouble();
                double a1y = a1.value("y").toDouble();
                double a2x = a2.value("x").toDouble();
                double a2y = a2.value("y").toDouble();
                double midX = (a1x + a2x) / 2;
                double midY = (a1y + a2y) / 2;
                double vx = a2x - a1x;
                double vy = a2y - a1y;
                double len = std::sqrt(vx*vx + vy*vy);
                if (len > 1e-6) {
                    double ux = vx / len;
                    double uy = vy / len;
                    double nx1 = -uy, ny1 = ux;
                    double nx2 = uy, ny2 = -ux;
                    double score1 = 0, score2 = 0;
                    for (auto it = atomsById.constBegin(); it != atomsById.constEnd(); ++it) {
                        if (it.key() == bond.value("begin").toString() || it.key() == bond.value("end").toString()) continue;
                        QVariantMap a = it.value().toMap();
                        double dx = a.value("x").toDouble() - midX;
                        double dy = a.value("y").toDouble() - midY;
                        double dot1 = dx * nx1 + dy * ny1;
                        double dot2 = dx * nx2 + dy * ny2;
                        if (dot1 > 0) score1 += dot1;
                        if (dot2 > 0) score2 += dot2;
                    }
                    double nx = (score1 < score2) ? nx1 : nx2;
                    double ny = (score1 < score2) ? ny1 : ny2;
                    double bondR = len / (2 * std::sin(M_PI / n));
                    double h = len / (2 * std::tan(M_PI / n));
                    double center_x = midX + nx * h;
                    double center_y = midY + ny * h;
                    double startAngle = getAngle(center_x, center_y, a1x, a1y);
                    double angle2 = getAngle(center_x, center_y, a2x, a2y);
                    double angleDiff = angle2 - startAngle;
                    while (angleDiff <= -M_PI) angleDiff += 2 * M_PI;
                    while (angleDiff > M_PI) angleDiff -= 2 * M_PI;
                    double step = (angleDiff > 0) ? angleStep : -angleStep;

                    QVariantMap p1; p1["x"] = a2x; p1["y"] = a2y; coords.append(p1);
                    QVariantMap p2; p2["x"] = a1x; p2["y"] = a1y; coords.append(p2);
                    for (int i = 2; i < n; i++) {
                        double a = startAngle - (i - 1) * step;
                        QVariantMap p;
                        p["x"] = center_x + bondR * std::cos(a);
                        p["y"] = center_y + bondR * std::sin(a);
                        coords.append(p);
                    }
                    return coords;
                }
            }
        }
    }
    
    if (!hoverAtomId.isNull() && hoverAtomId.isValid()) {
        QVariantMap atomsById = m_primitives.value("atomsById").toMap();
        QVariantMap atom = atomsById.value(hoverAtomId.toString()).toMap();
        if (!atom.isEmpty()) {
            double ax = atom.value("x").toDouble();
            double ay = atom.value("y").toDouble();
            double emptyAngle = getLargestEmptyAngle(hoverAtomId, m_primitives);
            double center_x = ax + R * std::cos(emptyAngle);
            double center_y = ay + R * std::sin(emptyAngle);
            double startAngle = getAngle(center_x, center_y, ax, ay);
            for (int i = 0; i < n; i++) {
                double a = startAngle + i * angleStep;
                QVariantMap p;
                p["x"] = center_x + R * std::cos(a);
                p["y"] = center_y + R * std::sin(a);
                coords.append(p);
            }
            return coords;
        }
    }
    
    double startAngle = -M_PI / 2;
    if (n % 2 == 0) startAngle += angleStep / 2;
    for (int i = 0; i < n; i++) {
        double a = startAngle + i * angleStep;
        QVariantMap p;
        p["x"] = cx + R * std::cos(a);
        p["y"] = cy + R * std::sin(a);
        coords.append(p);
    }
    return coords;
}

PlacementResult V8Process::getFunctionalGroupPlacementResult(const QString& toolId, double cx, double cy, int targetAtomId) {
    if (!toolId.startsWith("LIB_") && !toolId.startsWith("FG_") && !toolId.startsWith("SS_"))
        return PlacementResult{};
    if (!m_templateLibrary) return PlacementResult{};
    return m_docState->getFunctionalGroupPreview(*m_templateLibrary, toolId, cx, cy, targetAtomId);
}

QVariantList V8Process::getFunctionalGroupPreview(const QString& toolId, double cx, double cy, const QVariant& hoverAtomId) {
    int targetAtomId = -1;
    if (!hoverAtomId.isNull() && hoverAtomId.isValid()) targetAtomId = hoverAtomId.toInt();
    PlacementResult result = getFunctionalGroupPlacementResult(toolId, cx, cy, targetAtomId);

    QVariantList coords;
    for (const auto& a : result.atoms) {
        QVariantMap amap;
        amap["x"] = a.pos.x();
        amap["y"] = a.pos.y();
        amap["label"] = a.label;
        coords.append(amap);
    }
    for (const auto& b : result.bonds) {
        QVariantMap bmap;
        bmap["startX"] = b.start.x();
        bmap["startY"] = b.start.y();
        bmap["endX"] = b.end.x();
        bmap["endY"] = b.end.y();
        bmap["isBond"] = true;   // distinguishes bond entries from atom entries in the flat list
        coords.append(bmap);
    }
    return coords;
}

// Project file serialization methods
void V8Process::requestProjectSerialization(const QString& reqId) {
    QJsonObject json = ProjectFile::toJsonWithBiopolymer(
        m_docState->molecule(),
        m_docState->drawingStyle(),
        m_docState->pageSettings(),
        m_docState->biopolymerState(),
        m_docState->annotationLinks());
    if (json.isEmpty()) {
        emit structureReady(reqId, QString());
        return;
    }
    QJsonDocument doc(json);
    emit structureReady(reqId, doc.toJson(QJsonDocument::Compact));
}

bool V8Process::loadProject(const QUrl& fileUrl) {
    return loadProjectWithDiagnostics(fileUrl).value(QStringLiteral("ok")).toBool();
}

QVariantMap V8Process::loadProjectWithDiagnostics(const QUrl& fileUrl) {
    const QString filePath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    DrawingStyle style = m_docState->drawingStyle();
    PageSettings page = m_docState->pageSettings();
    QList<StructureAnnotationLink> loadedLinks;
    const ProjectFile::LoadDiagnostics diag = ProjectFile::loadProjectWithDiagnostics(
        filePath,
        m_docState->molecule(),
        style,
        page,
        m_docState->biopolymerState(),
        &loadedLinks);
    QVariantMap out;
    out["ok"] = diag.ok;
    out["error"] = diag.errorMessage;
    out["chemistryRecoverable"] = diag.chemistryRecoverable;
    out["filePath"] = filePath;
    if (!diag.ok) {
        if (!diag.chemistryRecoverable) {
            emit errorOccurred(QStringLiteral("Failed to load project: ") + diag.errorMessage);
        }
        return out;
    }
    cancelPendingJobs();
    m_docState->setDrawingStyleDirect(style);
    m_docState->setPageSettingsDirect(page);
    m_docState->syncAndClampBiopolymerHighWater();
    m_docState->clearSelection();
    m_docState->clearHistory();
    m_docState->markContentReplaced();
    m_docState->setAnnotationLinks(loadedLinks);
    m_docState->markClean();
    applyLocalState();
    return out;
}

int V8Process::recoverChemistryToNewTab(const QUrl& fileUrl) {
    if (!m_bio || !m_bio->tabHost()) return -1;
    const QString filePath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    QString err;
    const int tabId = ProjectFile::recoverChemistryIntoFreshTab(*m_bio->tabHost(), filePath, &err);
    if (tabId < 0 && !err.isEmpty()) {
        emit errorOccurred(QStringLiteral("Chemistry recovery failed: ") + err);
    }
    return tabId;
}

void V8Process::copySdfBatchFrom(V8Process* other) {
    if (other && other != this) m_sdfBatch.copyRecordsFrom(other->m_sdfBatch);
}

QVariantMap V8Process::editState() const {
    return {{QStringLiteral("dirty"), m_docState->isDirty()},
            {QStringLiteral("canUndo"), m_docState->canUndo()},
            {QStringLiteral("canRedo"), m_docState->canRedo()},
            {QStringLiteral("showExplicitH"), m_docState->showExplicitH()}};
}

double V8Process::editRevision() const {
    return static_cast<double>(m_docState->editRevision());
}

double V8Process::chemistryRevision() const {
    return static_cast<double>(m_docState->chemistryRevision());
}

void V8Process::setDirty(bool dirty) {
    if (dirty) m_docState->markDirty();
    else m_docState->markClean();
    applyLocalState("selectionOnly");
}

bool V8Process::saveProject(const QUrl& fileUrl) {
    const QString filePath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    return ProjectFile::saveProjectWithBiopolymer(
        filePath,
        m_docState->molecule(),
        m_docState->drawingStyle(),
        m_docState->pageSettings(),
        m_docState->biopolymerState(),
        m_docState->annotationLinks());
}

QJsonObject V8Process::getDrawingStyle() const {
    return m_docState->drawingStyle().toJson();
}

// Merges a (possibly partial) style JSON over the document's current style. The
// document's modelToMmScale is fixed; a style that carries its own scale (a preset, a
// style copied from another document) is rebased so its bond length stays physically
// the same instead of being reinterpreted in this document's model units.
static DrawingStyle styleForDocument(const QJsonObject& style, const DrawingStyle& current) {
    return DrawingStyle::fromJson(style, current, /*allowLegacyCaptionFallback=*/false)
        .rebasedToScale(current.modelToMmScale);
}

void V8Process::setDrawingStyle(const QJsonObject& style) {
    m_docState->setDrawingStyle(styleForDocument(style, m_docState->drawingStyle()));
    applyLocalState();
}

void V8Process::syncDrawingStyleDirect(const QJsonObject& style) {
    m_docState->setDrawingStyleDirect(styleForDocument(style, m_docState->drawingStyle()));
    emit drawingStyleChanged();
    emit bondLengthChanged();
}

void V8Process::applyDrawingStyleWithRescale(const QJsonObject& style, bool rescaleExisting) {
    m_docState->applyDrawingStyleWithRescale(styleForDocument(style, m_docState->drawingStyle()), rescaleExisting);
    applyLocalState();
}

void V8Process::applyDocumentSettings(const QJsonObject& style, const QJsonObject& pageSettings,
                                      bool rescaleExisting) {
    const DrawingStyle ds = styleForDocument(style, m_docState->drawingStyle());
    const PageSettings ps = PageSettings::fromJson(pageSettings, m_docState->pageSettings());
    m_docState->applyDocumentSettings(ds, ps, rescaleExisting);
    applyLocalState();
}

QJsonObject V8Process::getPageSettings() const {
    return m_docState->pageSettings().toJson();
}

void V8Process::setPageSettings(const QJsonObject& settings) {
    const PageSettings ps = PageSettings::fromJson(settings, m_docState->pageSettings());
    m_docState->setPageSettings(ps);
    applyLocalState();
}

void V8Process::syncPageSettingsDirect(const QJsonObject& settings) {
    const PageSettings ps = PageSettings::fromJson(settings, m_docState->pageSettings());
    m_docState->setPageSettingsDirect(ps);
    emit pageSettingsChanged();
}

QString V8Process::analyzeReactionJson() const {
    return m_docState ? m_docState->analyzeReactionJson() : QStringLiteral("{\"valid\":false,\"error\":\"No active document.\"}");
}

