// src/app/render/ChemImageProvider.cpp
#include "ChemImageProvider.h"
#include "RenderScene.h"
#include "BondAngleSuggester.h"
#include "molecule/DocumentState.h"
#include "molecule/DrawingStyle.h"
#include "molecule/EditableMolecule.h"
#include "molecule/PageSettings.h"
#include "molecule/RenderPrimitives.h"
#include "indigo.h"

#include <QCryptographicHash>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRunnable>
#include <QThreadPool>
#include <QUrlQuery>
#include <QVariantList>
#include <QVariantMap>
#include <algorithm>
#include <cmath>

namespace {

struct StoredStructure {
    QString data;
    bool isFunctionalGroup = false;
    bool pinned = false;
    int batchRefCount = 0;
};

QString computeStructureKey(const QString& data, bool isFunctionalGroup) {
    const QString trimmed = data.trimmed();
    if (trimmed.isEmpty()) return QString();
    QByteArray payload;
    payload.reserve(trimmed.size() + 8);
    payload.append(isFunctionalGroup ? "FG:" : "MOL:");
    payload.append(trimmed.toUtf8());
    return QString::fromLatin1(
        QCryptographicHash::hash(payload, QCryptographicHash::Sha1).toHex().left(20));
}

QMutex g_storeMutex;
QHash<QString, StoredStructure> g_structureStore;

QMutex g_imageCacheMutex;
QHash<QString, QImage> g_imageCache;
QList<QString> g_imageCacheOrder;
constexpr int kMaxCachedImages = 1200;

QThreadPool& providerThreadPool() {
    static QThreadPool pool;
    static const bool configured = []() {
        pool.setMaxThreadCount(3);
        pool.setExpiryTimeout(15000);
        return true;
    }();
    (void)configured;
    return pool;
}

// Separate 1-thread lane for high-cyclomatic polycyclic cages or very large payloads so
// expensive depictions can never occupy all 3 threads of providerThreadPool().
QThreadPool& heavyDepictionThreadPool() {
    static QThreadPool pool;
    static const bool configured = []() {
        pool.setMaxThreadCount(1);
        pool.setExpiryTimeout(15000);
        return true;
    }();
    (void)configured;
    return pool;
}

bool looksLikeHeavyOrCagePayload(const QString& data) {
    if (data.size() > 8192) return true;
    const QString trimmed = data.trimmed();
    if (trimmed.isEmpty()) return false;
    if (!trimmed.contains(QLatin1Char('\n'))) {
        // Single-line SMILES: count ring-closure tokens outside bracket atoms.
        int ringTokens = 0;
        bool inBracket = false;
        for (int i = 0; i < trimmed.size(); ++i) {
            const QChar ch = trimmed[i];
            if (ch == QLatin1Char('[')) { inBracket = true; continue; }
            if (ch == QLatin1Char(']')) { inBracket = false; continue; }
            if (inBracket) continue;
            if (ch == QLatin1Char('%') && i + 2 < trimmed.size() &&
                trimmed[i + 1].isDigit() && trimmed[i + 2].isDigit()) {
                ++ringTokens;
                i += 2;
            } else if (ch.isDigit()) {
                ++ringTokens;
            }
        }
        return (ringTokens / 2) > 8;
    }
    // V2000 MOL/SDF counts line (4th line, 0-based index 3): "aaabbb..."
    const QStringList lines = data.split(QLatin1Char('\n'));
    if (lines.size() > 3) {
        const QString& counts = lines[3];
        if (counts.size() >= 6) {
            bool okA = false, okB = false;
            const int atoms = counts.left(3).trimmed().toInt(&okA);
            const int bonds = counts.mid(3, 3).trimmed().toInt(&okB);
            if (okA && okB && atoms > 0 && (bonds - atoms + 1) > 8) {
                return true;
            }
        }
    }
    return false;
}

struct ScopedIndigoSession {
    unsigned long long id = 0;
    ScopedIndigoSession() : id(indigoAllocSessionId()) {
        indigoSetSessionId(id);
    }
    ~ScopedIndigoSession() {
        if (id != 0) {
            indigoReleaseSessionId(id);
        }
    }
};

QString remapDepictionAtomColor(const QString& hex, const QString& element, bool darkMode) {
    const QString up = hex.trimmed().toUpper();
    if (darkMode) {
        if (element == QLatin1String("C") || up == QLatin1String("#000000") || up == QLatin1String("#909090"))
            return QStringLiteral("#ECECEC");
        if (up == QLatin1String("#3050F8")) return QStringLiteral("#7EA6FF"); // N
        if (up == QLatin1String("#FF0D0D")) return QStringLiteral("#FF6B6B"); // O
        if (up == QLatin1String("#FFFF30") || up == QLatin1String("#C6A400") || element == QLatin1String("S"))
            return QStringLiteral("#FFD43B"); // S
        if (up == QLatin1String("#FF8000")) return QStringLiteral("#FFA94D"); // P
        if (up == QLatin1String("#90E050")) return QStringLiteral("#8CE99A"); // F
        if (up == QLatin1String("#1FF01F")) return QStringLiteral("#69DB7C"); // Cl
        if (up == QLatin1String("#A62929")) return QStringLiteral("#FF8787"); // Br
        if (up == QLatin1String("#940094") || up == QLatin1String("#57178F"))
            return QStringLiteral("#DA77F2"); // I
        if (up == QLatin1String("#FFB5B5")) return QStringLiteral("#FFC9C9"); // B
        const QColor c(hex);
        if (c.isValid() && c.lightnessF() < 0.48) {
            return c.lighter(175).name();
        }
        return hex.isEmpty() ? QStringLiteral("#ECECEC") : hex;
    }

    // Light mode: deepen pale yellow sulfur/fluorine so labels stay crisp on white cards.
    if (up == QLatin1String("#FFFF30") || element == QLatin1String("S"))
        return QStringLiteral("#9A7400");
    if (up == QLatin1String("#90E050") || element == QLatin1String("F"))
        return QStringLiteral("#2B8A3E");
    if (element == QLatin1String("C") || up == QLatin1String("#909090"))
        return QStringLiteral("#1A1A1A");
    return hex;
}

struct AttachmentStubMark {
    QPointF tip;
    QPointF unitDir; // from attach atom toward stub tip
};

// Suggests an outward direction in model coordinates for an attachment stub on `attachId`.
QPointF computeAttachmentDirection(const EditableMolecule& mol, AtomId attachId) {
    QVariantMap atomsById;
    for (AtomId id : mol.atomIds()) {
        double x = 0.0, y = 0.0;
        if (!mol.atomPos(id, x, y)) continue;
        QVariantMap a;
        a[QStringLiteral("x")] = x;
        a[QStringLiteral("y")] = y;
        atomsById[QString::number(id)] = a;
    }
    QVariantList bondsList;
    for (BondId id : mol.bondIds()) {
        AtomId a1 = -1, a2 = -1;
        if (!mol.bondEndpoints(id, a1, a2)) continue;
        QVariantMap b;
        b[QStringLiteral("begin")] = a1;
        b[QStringLiteral("end")] = a2;
        bondsList.append(b);
    }
    std::optional<double> ang = BondAngleSuggester::suggestAngle(attachId, atomsById, bondsList);
    if (!ang.has_value()) {
        ang = BondAngleSuggester::suggestFallbackAngle(attachId, atomsById, bondsList);
    }
    const double rad = ang.value_or(-2.61799387799); // -150 deg fallback
    return QPointF(std::cos(rad), std::sin(rad));
}

void normalizeMedianBondLength(EditableMolecule& mol, double targetLen = 1.5) {
    QList<double> lengths;
    for (BondId bid : mol.bondIds()) {
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;
        if (!mol.atomPos(a, x1, y1) || !mol.atomPos(b, x2, y2)) continue;
        const double len = std::hypot(x2 - x1, y2 - y1);
        if (std::isfinite(len) && len > 0.05) {
            lengths.append(len);
        }
    }
    if (lengths.isEmpty()) return;
    std::sort(lengths.begin(), lengths.end());
    const double median = lengths[lengths.size() / 2];
    if (median > 0.1 && std::abs(median - targetLen) > 0.04) {
        const QPointF c = mol.computeCentroid();
        mol.scaleAllCoordinates(targetLen / median, c.x(), c.y());
    }
}

QImage renderMoleculeToCard(EditableMolecule& mol,
                            bool isFunctionalGroup,
                            const QSize& targetSize,
                            bool darkMode) {
    const int outW = std::clamp(targetSize.width() > 0 ? targetSize.width() : 288, 32, 2048);
    const int outH = std::clamp(targetSize.height() > 0 ? targetSize.height() : 176, 24, 2048);

    QImage image(outW, outH, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    if (!mol.isValid() || (mol.atomCount() == 0 && mol.rxnArrowCount() == 0)) {
        return image;
    }

    // 1. Resolve functional-group attachment atoms BEFORE expanding S-groups.
    QList<AtomId> attachAtoms;
    if (isFunctionalGroup) {
        for (SGroupId sgId : mol.sgroupIds()) {
            AtomId att = -1;
            if (mol.superatomAttachAtom(sgId, att) && att >= 0 && !attachAtoms.contains(att)) {
                attachAtoms.append(att);
            }
        }
        if (attachAtoms.isEmpty()) {
            for (AtomId aid : mol.atomIds()) {
                if (mol.atomAttachmentOrder(aid) > 0) {
                    attachAtoms.append(aid);
                }
            }
        }
    }

    // 2. Expand S-groups so Functional Groups (fg.sdf), Salts & Solvents (salts-and-solvents.sdf),
    //    and any unlabelled/whole-molecule superatoms depict their actual molecular structure
    //    instead of collapsing into blank nodes.
    const int totalAtoms = mol.atomCount();
    for (SGroupId sgId : mol.sgroupIds()) {
        const bool wholeMoleculeGroup = (mol.sgroupMemberAtomIds(sgId).size() >= totalAtoms);
        const bool unlabelledGroup = mol.sgroupLabel(sgId).trimmed().isEmpty();
        if (isFunctionalGroup || wholeMoleculeGroup || unlabelledGroup) {
            mol.setSGroupExpanded(sgId, true);
        }
    }

    // 3. Normalize template coordinate scale to 1.5 model units so bond lengths, double-bond
    //    offsets, stereo wedges, and 10 pt atom labels keep uniform proportions across all SDFs.
    normalizeMedianBondLength(mol, 1.5);

    // 4. For substituent functional groups, sprout a short attachment bond stub so Indigo
    //    computes exact substituent implicit-H counts (Ac stays CH3-C(=O)-*, Bn stays Ph-CH2-*,
    //    OMe stays CH3-O-*) and the attachment point is clearly marked with a wavy cut-bar.
    QList<AtomId> stubAtomIds;
    QList<AttachmentStubMark> stubMarks;
    if (isFunctionalGroup) {
        for (AtomId att : attachAtoms) {
            double ax = 0.0, ay = 0.0;
            if (!mol.atomPos(att, ax, ay)) continue;
            const QPointF dir = computeAttachmentDirection(mol, att);
            const QPointF tip(ax + dir.x() * (1.5 * 0.72), ay + dir.y() * (1.5 * 0.72));
            const AtomId starId = mol.addPseudoAtom(QStringLiteral("*"), tip.x(), tip.y());
            if (starId >= 0) {
                if (mol.addBond(att, starId, 1) >= 0) {
                    stubAtomIds.append(starId);
                    stubMarks.append({tip, dir});
                } else {
                    mol.removeAtom(starId);
                }
            }
        }
    }

    // 5. Build RenderPrimitives and RenderScene.
    DrawingStyle style;
    style.bondLength = 1.5;
    style.modelToMmScale = 5.08 / 1.5;
    style.fontFamily = QStringLiteral("Arial");
    style.setAtomFontSizePt(10.0);
    style.atomFontBold = false;
    style.lineWidth = 0.8;
    style.boldWidthPt = 2.1;
    style.hashSpacingPt = 2.2;
    style.marginWidthPt = 1.6;
    style.bondSpacingPct = 18.0;
    style.showStereoLabels = false;
    const int realAtomCount = mol.atomCount() - stubAtomIds.size();
    style.carbonDisplay = (realAtomCount <= 1)
        ? DrawingStyle::CarbonDisplay::AllCarbons
        : DrawingStyle::CarbonDisplay::TerminalMethyl;
    style.setColorMode(DrawingStyle::ColorMode::CPK);

    RenderPrimitives prims = RenderPrimitiveBuilder::build(
        mol, /*showExplicitH=*/false, style.bondLength, style.carbonDisplay);

    for (AtomPrim& atom : prims.atoms) {
        if (stubAtomIds.contains(atom.id) && !atom.isSgroup) {
            atom.label.clear();
            atom.element.clear();
            continue;
        }
        atom.color = remapDepictionAtomColor(atom.color, atom.element, darkMode);
    }

    PageSettings page;
    page.canvasMode = PageSettings::CanvasMode::Infinite;

    RenderScene scene;
    const QColor fgColor = darkMode ? QColor(QStringLiteral("#ECECEC"))
                                    : QColor(QStringLiteral("#1A1A1A"));
    scene.setDefaultForegroundColor(fgColor);
    if (!scene.build(prims, style, page)) {
        return image;
    }

    QRectF bounds = scene.modelBounds();
    for (const AttachmentStubMark& mark : stubMarks) {
        constexpr double kStubWavePad = 0.34;
        const QRectF stubBox(mark.tip.x() - kStubWavePad, mark.tip.y() - kStubWavePad,
                             kStubWavePad * 2.0, kStubWavePad * 2.0);
        bounds = bounds.isEmpty() ? stubBox : bounds.united(stubBox);
    }
    if (bounds.width() <= 1e-6 && bounds.height() <= 1e-6) {
        return image;
    }

    // Use 192 DPI for 2x supersampled buffers (>= 180 px wide) so 10 pt labels render at crisp
    // native 1:1 visual proportions without blurring on 125% / 150% / 200% HiDPI displays.
    const double deviceDpi = (outW >= 180 || outH >= 120) ? 192.0 : 120.0;
    image.setDotsPerMeterX(std::max(1, qRound(deviceDpi / 0.0254)));
    image.setDotsPerMeterY(std::max(1, qRound(deviceDpi / 0.0254)));

    const double padPx = std::max(6.0, std::min(outW, outH) * 0.07);
    const double availW = std::max(8.0, outW - 2.0 * padPx);
    const double availH = std::max(8.0, outH - 2.0 * padPx);

    const double unfittedCtm = scene.modelToMmScale() * (deviceDpi / 25.4);
    const double fitW = availW / std::max(0.25, bounds.width());
    const double fitH = availH / std::max(0.25, bounds.height());
    // Cap small molecules near natural 1.15x physical scale so 2-3 atom groups don't inflate
    // into oversized cartoon letters, while large polycyclics downscale proportionally.
    const double ctmScale = std::min({unfittedCtm * 1.15, fitW, fitH});
    if (!std::isfinite(ctmScale) || ctmScale <= 1e-6) {
        return image;
    }

    QPainter painter(&image);
    if (!painter.isActive()) return image;
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QPointF centerModel = bounds.center();
    painter.save();
    painter.translate(outW * 0.5, outH * 0.5);
    painter.scale(ctmScale, ctmScale);
    painter.translate(-centerModel.x(), -centerModel.y());

    scene.paint(&painter);

    // Paint perpendicular wavy cut-bars across functional-group attachment stubs.
    if (!stubMarks.isEmpty()) {
        const double fitScale = (unfittedCtm > 1e-9 && ctmScale < unfittedCtm - 1e-6)
            ? (ctmScale / unfittedCtm)
            : 1.0;
        const double ptToModel = ((deviceDpi / 72.0) / ctmScale) * fitScale;
        const QColor waveColor = darkMode ? QColor(QStringLiteral("#9AA0A6"))
                                          : QColor(QStringLiteral("#5F6368"));
        QPen wavePen(waveColor, std::max(0.75 * ptToModel, 1.1 / ctmScale));
        wavePen.setCapStyle(Qt::RoundCap);
        painter.setPen(wavePen);
        painter.setBrush(Qt::NoBrush);

        for (const AttachmentStubMark& mark : stubMarks) {
            const QPointF perp(-mark.unitDir.y(), mark.unitDir.x());
            const double halfLen = 0.30;
            const double amp = 0.085;
            const QPointF pStart = mark.tip - perp * halfLen;
            QPainterPath wave(pStart);
            constexpr int kSegments = 4;
            for (int s = 0; s < kSegments; ++s) {
                const double tMid = (s + 0.5) / kSegments;
                const double tEnd = double(s + 1) / kSegments;
                const QPointF mid = pStart + perp * (2.0 * halfLen * tMid)
                                  + mark.unitDir * ((s % 2 == 0) ? amp : -amp);
                const QPointF end = pStart + perp * (2.0 * halfLen * tEnd);
                wave.quadTo(mid, end);
            }
            painter.drawPath(wave);
        }
    }

    painter.restore();
    painter.end();
    return image;
}

class ChemAsyncImageResponse final : public QQuickImageResponse, public QRunnable {
public:
    ChemAsyncImageResponse(QString rawId, QSize requestedSize)
        : m_rawId(std::move(rawId)), m_requestedSize(requestedSize) {
        setAutoDelete(false);
    }

    QQuickTextureFactory* textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    void run() override {
        QString key = m_rawId;
        bool darkMode = false;
        const int qIdx = key.indexOf(QLatin1Char('?'));
        if (qIdx >= 0) {
            const QUrlQuery query(key.mid(qIdx + 1));
            darkMode = (query.queryItemValue(QStringLiteral("dark")) == QLatin1String("1"));
            key = key.left(qIdx);
        }

        const QSize effSize(m_requestedSize.width() > 0 ? m_requestedSize.width() : 288,
                            m_requestedSize.height() > 0 ? m_requestedSize.height() : 176);
        const QString cacheKey = QStringLiteral("%1|%2x%3|%4")
                                     .arg(key)
                                     .arg(effSize.width())
                                     .arg(effSize.height())
                                     .arg(darkMode ? 1 : 0);

        {
            QMutexLocker lock(&g_imageCacheMutex);
            const auto it = g_imageCache.constFind(cacheKey);
            if (it != g_imageCache.constEnd()) {
                m_image = it.value();
                emit finished();
                return;
            }
        }

        StoredStructure stored;
        bool found = false;
        {
            QMutexLocker lock(&g_storeMutex);
            const auto it = g_structureStore.constFind(key);
            if (it != g_structureStore.constEnd()) {
                stored = it.value();
                found = true;
            }
        }

        if (found && !stored.data.isEmpty()) {
            m_image = ChemImageProvider::renderStructureImage(
                stored.data, stored.isFunctionalGroup, effSize, darkMode);
            if (!m_image.isNull()) {
                QMutexLocker lock(&g_imageCacheMutex);
                if (!g_imageCache.contains(cacheKey)) {
                    if (g_imageCacheOrder.size() >= kMaxCachedImages) {
                        const QString oldest = g_imageCacheOrder.takeFirst();
                        g_imageCache.remove(oldest);
                    }
                    g_imageCache.insert(cacheKey, m_image);
                    g_imageCacheOrder.append(cacheKey);
                }
            }
        } else {
            m_image = QImage(effSize, QImage::Format_ARGB32_Premultiplied);
            m_image.fill(Qt::transparent);
        }

        emit finished();
    }

private:
    QString m_rawId;
    QSize m_requestedSize;
    QImage m_image;
};

} // namespace

ChemImageProvider::ChemImageProvider() = default;

QQuickImageResponse* ChemImageProvider::requestImageResponse(const QString& id,
                                                             const QSize& requestedSize) {
    auto* response = new ChemAsyncImageResponse(id, requestedSize);

    QString key = id;
    const int qIdx = key.indexOf(QLatin1Char('?'));
    if (qIdx >= 0) key = key.left(qIdx);

    bool routeToHeavy = false;
    {
        QMutexLocker lock(&g_storeMutex);
        const auto it = g_structureStore.constFind(key);
        if (it != g_structureStore.constEnd()) {
            routeToHeavy = looksLikeHeavyOrCagePayload(it->data);
        }
    }
    if (routeToHeavy) {
        heavyDepictionThreadPool().start(response);
    } else {
        providerThreadPool().start(response);
    }
    return response;
}

QString ChemImageProvider::internStructure(const QString& data, bool isFunctionalGroup) {
    const QString key = computeStructureKey(data, isFunctionalGroup);
    if (key.isEmpty()) return QString();

    QMutexLocker lock(&g_storeMutex);
    auto it = g_structureStore.find(key);
    if (it == g_structureStore.end()) {
        g_structureStore.insert(key, StoredStructure{data, isFunctionalGroup, /*pinned=*/true, /*batchRefCount=*/0});
    } else {
        it->pinned = true;
    }
    return key;
}

QString ChemImageProvider::retainBatchStructure(const QString& data) {
    const QString key = computeStructureKey(data, false);
    if (key.isEmpty()) return QString();

    QMutexLocker lock(&g_storeMutex);
    auto it = g_structureStore.find(key);
    if (it == g_structureStore.end()) {
        g_structureStore.insert(key, StoredStructure{data, /*isFunctionalGroup=*/false, /*pinned=*/false, /*batchRefCount=*/1});
    } else {
        ++(it->batchRefCount);
    }
    return key;
}

void ChemImageProvider::releaseBatchStructures(const QStringList& keys) {
    if (keys.isEmpty()) return;
    QStringList evictedKeys;
    {
        QMutexLocker lock(&g_storeMutex);
        for (const QString& key : keys) {
            auto it = g_structureStore.find(key);
            if (it == g_structureStore.end()) continue;
            if (it->batchRefCount > 0) --(it->batchRefCount);
            if (it->batchRefCount <= 0 && !it->pinned) {
                g_structureStore.erase(it);
                evictedKeys.append(key);
            }
        }
    }
    if (evictedKeys.isEmpty()) return;
    QMutexLocker cacheLock(&g_imageCacheMutex);
    for (const QString& evicted : evictedKeys) {
        const QString prefix = evicted + QLatin1Char('|');
        for (int i = g_imageCacheOrder.size() - 1; i >= 0; --i) {
            if (g_imageCacheOrder[i].startsWith(prefix)) {
                g_imageCache.remove(g_imageCacheOrder[i]);
                g_imageCacheOrder.removeAt(i);
            }
        }
    }
}

int ChemImageProvider::storedStructureCount() {
    QMutexLocker lock(&g_storeMutex);
    return g_structureStore.size();
}

QImage ChemImageProvider::renderStructureImage(const QString& data,
                                               bool isFunctionalGroup,
                                               const QSize& targetSize,
                                               bool darkMode) {
    ScopedIndigoSession sessionGuard;
    try {
        if (data.trimmed().startsWith(QLatin1String("$RXN"))) {
            DocumentState rxnDoc;
            if (rxnDoc.replaceWithReaction(data)) {
                return renderMoleculeToCard(rxnDoc.molecule(), false, targetSize, darkMode);
            }
        }
        EditableMolecule mol(data);
        mol.ensure2dCoordinates();
        return renderMoleculeToCard(mol, isFunctionalGroup, targetSize, darkMode);
    } catch (...) {
        const int w = std::clamp(targetSize.width() > 0 ? targetSize.width() : 288, 32, 2048);
        const int h = std::clamp(targetSize.height() > 0 ? targetSize.height() : 176, 24, 2048);
        QImage fallback(w, h, QImage::Format_ARGB32_Premultiplied);
        fallback.fill(Qt::transparent);
        return fallback;
    }
}
