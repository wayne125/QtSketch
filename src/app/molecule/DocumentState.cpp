// src/app/molecule/DocumentState.cpp
#include "DocumentState.h"
#include "ProjectFile.h"
#include "ReactionAnalysis.h"
#include "../IndigoLoad.h"
#include <memory>
#include <algorithm>
#include <cmath>
#include <limits>
#include <functional>
#include <QPointF>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QColor>
#include "indigo.h"
#include <optional>
#include "BondAngleSuggester.h"
#include "PlacementCleanup.h"
#include "BiopolymerImportSession.h"
#include "BiopolymerEditCommandWrapper.h"
#include "BiopolymerWorkspace.h"
#include "IndigoMonomerAdapter.h"
#include "ProjectFile.h"

// RAII guard for m_inCommand: execute/undo/redo previously set the flag true, ran an
// arbitrary EditCommand closure, then set it false -- if that closure ever threw (Indigo
// call, bad_alloc, ...), the flag stuck true forever and every future
// executeCommand/undo/redo silently no-op'd (their own `if (m_inCommand) return;` guards),
// bricking undo/redo for the rest of the session. The destructor resets the flag during
// stack unwinding too, so a throw still propagates to the caller but no longer leaves the
// document wedged.
namespace {
class InCommandGuard {
public:
    explicit InCommandGuard(bool& flag) : m_flag(flag) { m_flag = true; }
    ~InCommandGuard() { m_flag = false; }
private:
    bool& m_flag;
};

// Coordinates are stored in single precision, so a smaller shift than this is rounding, not a move.
bool isMove(double dx, double dy) { return std::abs(dx) > 1e-4 || std::abs(dy) > 1e-4; }

// How far the atoms must shift to have the middle of their bounding box at the origin.
QPointF offsetToOrigin(const EditableMolecule& mol) {
    double minX = 0, minY = 0, maxX = 0, maxY = 0;
    bool first = true;
    for (AtomId id : mol.atomIds()) {
        double x = 0, y = 0;
        if (!mol.atomPos(id, x, y)) continue;
        if (first) { minX = maxX = x; minY = maxY = y; first = false; }
        else {
            minX = std::min(minX, x); maxX = std::max(maxX, x);
            minY = std::min(minY, y); maxY = std::max(maxY, y);
        }
    }
    return QPointF(-(minX + maxX) / 2.0, -(minY + maxY) / 2.0);
}

// Atoms with their positions and bonds with their orders, to tell whether an edit changed them.
struct Skeleton {
    QMap<AtomId, QPair<double, double>> atoms;
    QMap<BondId, int> bonds;
    bool operator!=(const Skeleton& o) const { return atoms != o.atoms || bonds != o.bonds; }
};
Skeleton skeletonOf(const EditableMolecule& mol) {
    Skeleton s;
    for (AtomId id : mol.atomIds()) {
        double x = 0, y = 0;
        mol.atomPos(id, x, y);
        s.atoms.insert(id, {x, y});
    }
    for (BondId id : mol.bondIds()) s.bonds.insert(id, mol.bondOrder(id));
    return s;
}
} // namespace

// ---- Pure geometry helpers for selectByRect/addSelectionByRect/selectByLasso ------
// Plain file-scope functions, not DocumentState members -- matches RenderPrimitives.cpp's
// own convention for its pure helpers (isCorrectStereoCenter, stereoLabelFor). Nothing
// outside this file needs them.

// Direct port of chem-core.js:9059-9065's isPointOnSegment. Only called from
// segmentsIntersect below, always after a zero orientation test has established
// collinearity -- on its own it is a bounding-box containment check, not a true
// collinearity test.
static bool isPointOnSegment(QPointF segA, QPointF segB, QPointF point) {
    double minX = std::min(segA.x(), segB.x()), maxX = std::max(segA.x(), segB.x());
    double minY = std::min(segA.y(), segB.y()), maxY = std::max(segA.y(), segB.y());
    return point.x() >= minX && point.x() <= maxX && point.y() >= minY && point.y() <= maxY;
}

// Direct port of chem-core.js:9047-9056's Box2Abs.segmentIntersection. Cross-product
// orientation test; falls back to isPointOnSegment above only in the exact-collinear
// degenerate case (all four cross products are exactly 0.0).
static bool segmentsIntersect(QPointF a, QPointF b, QPointF c, QPointF d) {
    double dc = (a.x() - c.x()) * (b.y() - c.y()) - (a.y() - c.y()) * (b.x() - c.x());
    double dd = (a.x() - d.x()) * (b.y() - d.y()) - (a.y() - d.y()) * (b.x() - d.x());
    double da = (c.x() - a.x()) * (d.y() - a.y()) - (c.y() - a.y()) * (d.x() - a.x());
    double db = (c.x() - b.x()) * (d.y() - b.y()) - (c.y() - b.y()) * (d.x() - b.x());
    if (dc == 0.0 && dd == 0.0 && da == 0.0 && db == 0.0) {
        return isPointOnSegment(a, b, c) || isPointOnSegment(a, b, d)
            || isPointOnSegment(c, d, a) || isPointOnSegment(c, d, b);
    }
    if (dc * dd < 0 && da * db < 0) return true;
    // Touching case: an endpoint of one segment lies on the other (zero orientation plus
    // bounding-box containment). Without it a bond passing exactly through two corners of
    // the selection rectangle, with neither endpoint inside, was never selected.
    return (dc == 0.0 && isPointOnSegment(a, b, c)) || (dd == 0.0 && isPointOnSegment(a, b, d))
        || (da == 0.0 && isPointOnSegment(c, d, a)) || (db == 0.0 && isPointOnSegment(c, d, b));
}

// Direct port of selectByRect's own lineIntersectsRect (10-state.js:690-697): true if
// either endpoint lies inside the rect, or the segment crosses any of its 4 edges.
static bool segmentIntersectsRect(QPointF p1, QPointF p2, double minX, double minY, double maxX, double maxY) {
    if (p1.x() >= minX && p1.x() <= maxX && p1.y() >= minY && p1.y() <= maxY) return true;
    if (p2.x() >= minX && p2.x() <= maxX && p2.y() >= minY && p2.y() <= maxY) return true;
    QPointF c1(minX, minY), c2(maxX, minY), c3(maxX, maxY), c4(minX, maxY);
    return segmentsIntersect(p1, p2, c1, c2) || segmentsIntersect(p1, p2, c2, c3)
        || segmentsIntersect(p1, p2, c3, c4) || segmentsIntersect(p1, p2, c4, c1);
}

// Point-in-polygon via ray casting (even-odd rule), direct port of the real
// _pointInPolygon (10-state.js:735-745). poly is a list of (x,y) vertices.
static bool pointInPolygon(double px, double py, const QList<QPointF>& poly) {
    bool inside = false;
    for (int i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        double xi = poly[i].x(), yi = poly[i].y();
        double xj = poly[j].x(), yj = poly[j].y();
        bool intersect = ((yi > py) != (yj > py))
            && (px < (xj - xi) * (py - yi) / (yj - yi) + xi);
        if (intersect) inside = !inside;
    }
    return inside;
}

// Direct port of 10-state.js's shortestRingThroughBond (129-156): BFS over the whole bond
// graph WITH bondId itself excluded, from that bond's begin atom to its end atom. Returns
// an empty list if bondId doesn't exist or isn't part of any ring. -1 is used as the BFS
// "root" sentinel in the prev-map (matches this port's own null-id convention -- no real
// AtomId is ever -1), mirroring the real JS's `prev[start] = null`.
//
// Named bfsShortestRing (not shortestRingThroughBond) to avoid colliding with the
// PRE-EXISTING private DocumentState::shortestRingThroughBond(int moleculeHandle, int
// bondIdx) member function declared near the bottom of DocumentState.h (used by
// insertLibraryTemplateFused) -- that one operates on raw Indigo handles/indices, this one
// on this port's own EditableMolecule/AtomId/BondId wrapper types. Genuinely different
// functions serving different callers, not a duplicate to merge.
static QList<AtomId> bfsShortestRing(const EditableMolecule& mol, BondId bondId) {
    AtomId start = -1, goal = -1;
    if (!mol.bondEndpoints(bondId, start, goal)) return {};

    QHash<AtomId, QList<AtomId>> adj;
    for (BondId bid : mol.bondIds()) {
        if (bid == bondId) continue;
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        adj[a].append(b);
        adj[b].append(a);
    }

    QHash<AtomId, AtomId> prev;
    prev.insert(start, -1);
    QList<AtomId> queue;
    queue.append(start);
    int head = 0;
    while (head < queue.size()) {
        AtomId cur = queue[head++];
        if (cur == goal) break;
        for (AtomId nbr : adj.value(cur)) {
            if (!prev.contains(nbr)) {
                prev.insert(nbr, cur);
                queue.append(nbr);
            }
        }
    }
    if (!prev.contains(goal)) return {};

    QList<AtomId> cycle;
    for (AtomId a = goal; a != -1; a = prev.value(a, -1)) cycle.append(a);
    return cycle;
}

#include "BiopolymerWorkspace.h"

DocumentState::DocumentState(const QString& initialStructure)
    : m_molecule(initialStructure)
    , m_drawingStyle(DrawingStyle::defaults())
    , m_pageSettings(PageSettings::defaults()) {
}

DocumentState::~DocumentState() {
    delete m_bioWorkspace;
    m_bioWorkspace = nullptr;
}

EditableMolecule& DocumentState::molecule() {
    return m_molecule;
}

const EditableMolecule& DocumentState::molecule() const {
    return m_molecule;
}

void DocumentState::executeCommand(EditCommand cmd) {
    if (m_inCommand || !cmd.execute || !cmd.invert) {
        if (!m_inCommand) (void)m_molecule.takePendingSnapshotBytes();
        return;
    }
    // Record any active live move, rotate, or scale before the next edit mutates objects.
    // The snapshots this command's caller already took are pending; set them aside so the
    // nested move command does not take them as its own.
    {
        RetainedPayloads outerPayloads = m_molecule.takePendingSnapshotPayloads();
        const size_t outerBytes = m_molecule.takePendingSnapshotBytes();
        commitPendingLiveTransform();
        m_molecule.restorePendingSnapshotAccounting(outerBytes, outerPayloads);
    }
    auto liveBaseline = std::exchange(m_pendingCommittedLiveDragBio, std::nullopt);
    const bool checkBio = hasBiopolymerData() && cmd.affectsChemistry && !cmd.biopolymerAuthoritative;
    std::optional<LiveDragBioBaseline> localBaseline;
    if (checkBio && !liveBaseline.has_value()) {
        auto guard = m_molecule.pauseSnapshotAccounting();
        localBaseline.emplace(m_biopolymerState,
                              captureBiopolymerChemSnapshot(),
                              std::make_shared<MoleculeSnapshot>(m_molecule.snapshot()));
    }
    LiveDragBioBaseline* activeBaseline = liveBaseline.has_value()
                                              ? &(*liveBaseline)
                                              : (localBaseline.has_value() ? &(*localBaseline) : nullptr);
    const EditableMolecule::IdCounters before = m_molecule.idCounters();
    // Rewind the id counters for the re-run so redo hands out the same ids
    // the later history steps refer to.
    {
        std::function<void()> run = std::move(cmd.execute);
        EditableMolecule* mol = &m_molecule;
        cmd.execute = [mol, before, run]() {
            const EditableMolecule::IdCounters now = mol->idCounters();
            mol->setIdCounters(before);
            run();
            const EditableMolecule::IdCounters after = mol->idCounters();
            mol->setIdCounters({ std::max(now.atom, after.atom), std::max(now.bond, after.bond),
                                 std::max(now.sgroup, after.sgroup), std::max(now.text, after.text),
                                 std::max(now.rxnArrow, after.rxnArrow), std::max(now.rxnPlus, after.rxnPlus),
                                 std::max(now.multitailArrow, after.multitailArrow), std::max(now.image, after.image) });
        };
    }
    {
        InCommandGuard guard(m_inCommand);
        cmd.execute();
        if (cmd.changed && !cmd.changed()) {
            cmd.invert();
            m_molecule.setIdCounters(before);
            (void)m_molecule.takePendingSnapshotBytes();
            return;
        }
    }
    // Remove any future redo states -- matches executeCommand's
    // `_history.splice(_historyPointer + 1)` exactly.
    if (m_historyPointer + 1 < static_cast<int>(m_history.size())) {
        m_history.resize(m_historyPointer + 1);
    }
    if (checkBio && activeBaseline) {
        if (reconcileBiopolymerAfterChemicalEdit(activeBaseline->beforeBio,
                                                 activeBaseline->beforeChem,
                                                 activeBaseline->beforeMolSnap)) {
            auto beforeBioSnap = std::make_shared<BiopolymerState>(activeBaseline->beforeBio);
            auto afterBioSnap = std::make_shared<BiopolymerState>(m_biopolymerState);
            cmd.estimatedBytes += beforeBioSnap->estimatedBytes() + afterBioSnap->estimatedBytes();
            std::function<void()> origExec = std::move(cmd.execute);
            std::function<void()> origInv = std::move(cmd.invert);
            cmd.execute = [this, origExec, afterBioSnap]() {
                origExec();
                setBiopolymerStateAuthoritative(*afterBioSnap);
            };
            cmd.invert = [this, origInv, beforeBioSnap]() {
                origInv();
                setBiopolymerStateAuthoritative(*beforeBioSnap);
            };
        }
    }
    syncAndClampBiopolymerHighWater();
    resetAllDragState();
    reconcileSelectionAfterCommand();
    const bool affectsChem = cmd.affectsChemistry;
    // Always add retained snapshot bytes once (manual command estimates exclude snapshot bytes).
    cmd.retainedPayloads.append(m_molecule.takePendingSnapshotPayloads());
    cmd.estimatedBytes += m_molecule.takePendingSnapshotBytes();
    m_history.push_back(std::move(cmd));
    ++m_historyPointer;
    recomputeHistoryBytes();
    evictExcessHistory();
    m_dirty = true;
    ++m_editRevision;
    if (affectsChem) ++m_chemistryRevision;
}

void DocumentState::undo() {
    if (m_inCommand) return;
    // An uncommitted live move/rotate/scale is not in history: undo cancels the gesture and stops there.
    if (rollbackLiveDrag()) {
        resetAllDragState();
        m_selection.clear();
        ++m_editRevision;
        ++m_chemistryRevision;
        return;
    }
    if (m_historyPointer < 0) return;
    const bool affectsChem = m_history[m_historyPointer].affectsChemistry;
    {
        InCommandGuard guard(m_inCommand);
        m_history[m_historyPointer].invert();
    }
    syncAndClampBiopolymerHighWater();
    --m_historyPointer;
    m_selection.clear();
    resetAllDragState();
    m_dirty = true;
    ++m_editRevision;
    if (affectsChem) ++m_chemistryRevision;
}

void DocumentState::redo() {
    if (m_inCommand) return;
    if (rollbackLiveDrag()) {
        resetAllDragState();
        m_selection.clear();
        ++m_editRevision;
        ++m_chemistryRevision;
        return;
    }
    if (m_historyPointer >= static_cast<int>(m_history.size()) - 1) return;
    ++m_historyPointer;
    const bool affectsChem = m_history[m_historyPointer].affectsChemistry;
    {
        InCommandGuard guard(m_inCommand);
        m_history[m_historyPointer].execute();
    }
    syncAndClampBiopolymerHighWater();
    m_selection.clear();
    resetAllDragState();
    m_dirty = true;
    ++m_editRevision;
    if (affectsChem) ++m_chemistryRevision;
}

void DocumentState::reconcileSelectionAfterCommand() {
    if (!m_selection.atoms.isEmpty()) {
        QList<AtomId> allAtoms = m_molecule.atomIds();
        QList<SGroupId> allSgroups = m_molecule.sgroupIds();
        QSet<AtomId> validAtoms(allAtoms.begin(), allAtoms.end());
        QSet<SGroupId> validSgroups(allSgroups.begin(), allSgroups.end());
        QSet<AtomId> kept;
        for (AtomId id : m_selection.atoms) {
            if (validAtoms.contains(id) || validSgroups.contains(id)) kept.insert(id);
        }
        m_selection.atoms = kept;
    }
    if (!m_selection.bonds.isEmpty()) {
        QList<BondId> allBonds = m_molecule.bondIds();
        QSet<BondId> validBonds(allBonds.begin(), allBonds.end());
        QSet<BondId> kept;
        for (BondId id : m_selection.bonds) {
            if (validBonds.contains(id)) kept.insert(id);
        }
        m_selection.bonds = kept;
    }
    if (!m_selection.rxnArrows.isEmpty()) {
        QList<RxnArrowId> allArrows = m_molecule.rxnArrowIds();
        QSet<RxnArrowId> validArrows(allArrows.begin(), allArrows.end());
        QSet<RxnArrowId> kept;
        for (RxnArrowId id : m_selection.rxnArrows) {
            if (validArrows.contains(id)) kept.insert(id);
        }
        m_selection.rxnArrows = kept;
    }
    if (!m_selection.rxnPluses.isEmpty()) {
        QList<RxnPlusId> allPluses = m_molecule.rxnPlusIds();
        QSet<RxnPlusId> validPluses(allPluses.begin(), allPluses.end());
        QSet<RxnPlusId> kept;
        for (RxnPlusId id : m_selection.rxnPluses) {
            if (validPluses.contains(id)) kept.insert(id);
        }
        m_selection.rxnPluses = kept;
    }
    if (!m_selection.multitailArrows.isEmpty()) {
        QList<MultitailArrowId> allMtas = m_molecule.multitailArrowIds();
        QSet<MultitailArrowId> validMtas(allMtas.begin(), allMtas.end());
        QSet<MultitailArrowId> kept;
        for (MultitailArrowId id : m_selection.multitailArrows) {
            if (validMtas.contains(id)) kept.insert(id);
        }
        m_selection.multitailArrows = kept;
    }
}

bool DocumentState::isDirty() const {
    return m_dirty;
}

quint64 DocumentState::editRevision() const {
    return m_editRevision;
}

quint64 DocumentState::chemistryRevision() const {
    return m_chemistryRevision;
}

void DocumentState::markClean() {
    m_dirty = false;
}

void DocumentState::markDirty() {
    m_dirty = true;
    ++m_editRevision;
}

void DocumentState::clearHistory() {
    m_history.clear();
    m_historyPointer = -1;
    m_historyBytes = 0;
    (void)m_molecule.takePendingSnapshotBytes();
    ++m_editRevision;
}

// Sum of the estimates, with each implicitly shared buffer (an embedded PNG held by many
// snapshots) counted once.
static size_t historyBytesOf(const std::vector<EditCommand>& history) {
    size_t total = 0;
    QSet<const void*> seen;
    for (const EditCommand& c : history) {
        total += c.estimatedBytes;
        for (const QByteArray& b : c.retainedPayloads.bytes) {
            const void* key = b.constData();
            if (seen.contains(key)) continue;
            seen.insert(key);
            total += static_cast<size_t>(b.size());
        }
        for (const QString& str : c.retainedPayloads.strings) {
            const void* key = str.constData();
            if (seen.contains(key)) continue;
            seen.insert(key);
            total += static_cast<size_t>(str.size()) * 2;
        }
    }
    return total;
}

// Drops the oldest undo entries (then the redo tail) until both limits hold; always keeps one.
static void evictHistory(std::vector<EditCommand>& history, int& pointer, int maxSteps, size_t maxBytes) {
    size_t bytes = historyBytesOf(history);
    while (static_cast<int>(history.size()) > maxSteps ||
           (history.size() > 1 && bytes > maxBytes)) {
        const bool hasRedo = (static_cast<int>(history.size()) - 1 > pointer);
        if (pointer > 0 || (pointer == 0 && !hasRedo)) {
            history.erase(history.begin());
            --pointer;
        } else if (hasRedo) {
            history.pop_back();
        } else {
            history.erase(history.begin());
            --pointer;
        }
        bytes = historyBytesOf(history);
    }
}

void DocumentState::recomputeHistoryBytes() {
    m_historyBytes = historyBytesOf(m_history);
}

void DocumentState::evictExcessHistory() {
    evictHistory(m_history, m_historyPointer, m_maxHistorySteps, m_maxHistoryBytes);
    recomputeHistoryBytes();
}

int DocumentState::historyEntriesLostWithLimits(int maxSteps, size_t maxBytes) const {
    std::vector<EditCommand> copy = m_history;
    int pointer = m_historyPointer;
    evictHistory(copy, pointer, std::clamp(maxSteps, 1, 500), std::max<size_t>(1024, maxBytes));
    return static_cast<int>(m_history.size() - copy.size());
}

void DocumentState::setUndoLimits(int maxSteps, size_t maxBytes) {
    m_maxHistorySteps = std::clamp(maxSteps, 1, 500);
    m_maxHistoryBytes = std::max<size_t>(1024, maxBytes);
    evictExcessHistory();
}

void DocumentState::markContentReplaced() {
    m_annotationLinks.clear();
    ++m_editRevision;
    ++m_chemistryRevision;
}

void DocumentState::setAnnotationLinks(const QList<AnnotationLink>& links) {
    m_annotationLinks.clear();
    if (links.isEmpty()) return;
    const QList<TextId> liveTexts = m_molecule.textAnnotationIds();
    const QSet<TextId> liveTextSet(liveTexts.cbegin(), liveTexts.cend());
    const QList<AtomId> liveAtoms = m_molecule.atomIds();
    const QSet<AtomId> liveAtomSet(liveAtoms.cbegin(), liveAtoms.cend());
    for (const AnnotationLink& link : links) {
        if (!liveTextSet.contains(link.textId)) continue;
        AnnotationLink filtered;
        filtered.textId = link.textId;
        filtered.kind = link.kind;
        for (AtomId aid : link.lastAtomIds) {
            if (liveAtomSet.contains(aid) && !filtered.lastAtomIds.contains(aid)) {
                filtered.lastAtomIds.append(aid);
            }
        }
        if (filtered.lastAtomIds.isEmpty()) continue;
        if (std::isfinite(link.placedAt.x()) && std::isfinite(link.placedAt.y())) {
            filtered.placedAt = link.placedAt;
        } else {
            TextAnnotation ta;
            if (m_molecule.textAnnotation(link.textId, ta)) {
                filtered.placedAt = QPointF(ta.x, ta.y);
            }
        }
        m_annotationLinks.append(std::move(filtered));
    }
}

bool DocumentState::saveProjectToFile(const QString& filePath) const {
    return ProjectFile::saveProjectWithBiopolymer(
        filePath, m_molecule, m_drawingStyle, m_pageSettings, m_biopolymerState, m_annotationLinks);
}

QString DocumentState::loadProjectFromFile(const QString& filePath) {
    DrawingStyle style = m_drawingStyle;
    PageSettings page = m_pageSettings;
    BiopolymerState bio;
    QList<AnnotationLink> loadedLinks;
    const QString err = ProjectFile::loadProjectWithBiopolymer(
        filePath, m_molecule, style, page, bio, &loadedLinks);
    if (!err.isEmpty()) return err;
    setDrawingStyleDirect(style);
    setPageSettingsDirect(page);
    setBiopolymerStateAuthoritative(bio);
    clearSelection();
    clearHistory();
    markContentReplaced();
    setAnnotationLinks(loadedLinks);
    markClean();
    return QString();
}

DrawingStyle DocumentState::normalizedIncomingStyle(const DrawingStyle& style) const {
    DrawingStyle newStyle = style;
    if (newStyle.modelToMmScale <= 0) {
        newStyle.modelToMmScale = m_drawingStyle.modelToMmScale;
    }
    // A changed bond length is held to the editable range (setBondLengthFromUnit's clamp):
    // a style file or preset with an extreme value would otherwise drive the rescale to
    // scatter coordinates past the placement bounds or collapse them to a point. An
    // unchanged (possibly legacy, out-of-range) bond length is left alone.
    if (newStyle.bondLength != m_drawingStyle.bondLength) {
        if (!std::isfinite(newStyle.bondLength) || newStyle.bondLength <= 0.0) {
            newStyle.bondLength = m_drawingStyle.bondLength;
        } else {
            newStyle.bondLength = std::clamp(newStyle.bondLength, DrawingStyle::kMinBondLength,
                                             DrawingStyle::kMaxBondLength);
        }
    }
    return newStyle;
}

bool DocumentState::makeDrawingStyleCommand(const DrawingStyle& newStyle, bool rescaleExisting,
                                            EditCommand& cmd) {
    const bool rescale = rescaleExisting && m_drawingStyle.bondLength > 0.0
        && newStyle.bondLength > 0.0 && m_drawingStyle.bondLength != newStyle.bondLength;
    if (!rescale && m_drawingStyle == newStyle && m_showExplicitH == newStyle.showExplicitH) {
        return false;
    }

    const DrawingStyle oldStyle = m_drawingStyle;
    const bool oldShowH = m_showExplicitH;
    const bool changesShowH = (oldStyle.showExplicitH != newStyle.showExplicitH);
    const auto assignStyle = [this, changesShowH](const DrawingStyle& target, bool targetShowH) {
        if (changesShowH) {
            m_drawingStyle = target;
            m_showExplicitH = targetShowH;
        } else {
            const bool keepH = m_showExplicitH;
            m_drawingStyle = target;
            m_drawingStyle.showExplicitH = keepH;
            m_showExplicitH = keepH;
        }
    };

    if (!rescale) {
        cmd.affectsChemistry = false;
        cmd.execute = [assignStyle, newStyle]() { assignStyle(newStyle, newStyle.showExplicitH); };
        cmd.invert = [assignStyle, oldStyle, oldShowH]() { assignStyle(oldStyle, oldShowH); };
        return true;
    }

    // Whole-drawing rescale: new/old bond-length ratio about the drawing's centre
    // (atom centroid, or the extension-geometry box centre for a drawing with no atoms).
    const double scaleFactor = newStyle.bondLength / m_drawingStyle.bondLength;
    const QPointF centroid = m_molecule.computeScaleCenter();

    // Save old atom positions and annotation placement anchors
    QHash<AtomId, QPointF> oldPositions;
    for (AtomId id : m_molecule.atomIds()) {
        double x, y;
        if (m_molecule.atomPos(id, x, y)) {
            oldPositions[id] = QPointF(x, y);
        }
    }
    const QList<AnnotationLink> oldLinks = m_annotationLinks;

    cmd.execute = [this, assignStyle, newStyle, scaleFactor, centroid]() {
        m_molecule.scaleAllCoordinates(scaleFactor, centroid.x(), centroid.y());
        for (AnnotationLink& link : m_annotationLinks) {
            link.placedAt = QPointF(
                centroid.x() + (link.placedAt.x() - centroid.x()) * scaleFactor,
                centroid.y() + (link.placedAt.y() - centroid.y()) * scaleFactor);
        }
        // modelToMmScale is fixed for the document's lifetime (newStyle already
        // carries the document's true scale). The coordinate rescale above,
        // combined with the unchanged scale, is what makes a bond-length
        // change actually affect the final physical/export size -- do NOT
        // re-capture a legacy scale here, that would cancel the rescale out.
        assignStyle(newStyle, newStyle.showExplicitH);
    };
    cmd.invert = [this, assignStyle, oldStyle, oldShowH, oldPositions, oldLinks, scaleFactor, centroid]() {
        for (auto it = oldPositions.constBegin(); it != oldPositions.constEnd(); ++it) {
            m_molecule.setAtomPos(it.key(), it.value().x(), it.value().y());
        }
        // Arrows, pluses, texts, images and brackets were scaled with the atoms.
        m_molecule.scaleExtensionGeometry(1.0 / scaleFactor, centroid.x(), centroid.y());
        m_annotationLinks = oldLinks;
        assignStyle(oldStyle, oldShowH);
    };
    return true;
}

void DocumentState::setDrawingStyle(const DrawingStyle& style) {
    EditCommand cmd;
    if (makeDrawingStyleCommand(normalizedIncomingStyle(style), /*rescaleExisting=*/false, cmd)) {
        executeCommand(std::move(cmd));
    }
}

void DocumentState::setDrawingStyleDirect(const DrawingStyle& style) {
    DrawingStyle newStyle = style;
    if (newStyle.modelToMmScale <= 0) {
        newStyle.modelToMmScale = m_drawingStyle.modelToMmScale;
    }
    m_drawingStyle = newStyle;
    m_showExplicitH = newStyle.showExplicitH;
}

void DocumentState::applyDrawingStyleWithRescale(const DrawingStyle& style, bool rescaleExisting) {
    EditCommand cmd;
    if (makeDrawingStyleCommand(normalizedIncomingStyle(style), rescaleExisting, cmd)) {
        executeCommand(std::move(cmd));
    }
}

void DocumentState::setPageSettings(const PageSettings& settings) {
    if (m_pageSettings == settings) {
        return;
    }

    PageSettings oldSettings = m_pageSettings;
    PageSettings newSettings = settings;
    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.execute = [this, newSettings]() {
        m_pageSettings = newSettings;
    };
    cmd.invert = [this, oldSettings]() {
        m_pageSettings = oldSettings;
    };
    executeCommand(std::move(cmd));
}

void DocumentState::applyDocumentSettings(const DrawingStyle& style, const PageSettings& page,
                                          bool rescaleExisting) {
    EditCommand styleCmd;
    const bool styleChanges = makeDrawingStyleCommand(normalizedIncomingStyle(style), rescaleExisting, styleCmd);
    const bool pageChanges = !(m_pageSettings == page);
    if (!styleChanges && !pageChanges) return;
    if (!pageChanges) {
        executeCommand(std::move(styleCmd));
        return;
    }

    const PageSettings oldPage = m_pageSettings;
    const PageSettings newPage = page;
    EditCommand cmd;
    cmd.affectsChemistry = styleChanges && styleCmd.affectsChemistry;
    std::function<void()> styleExec = styleChanges ? styleCmd.execute : std::function<void()>();
    std::function<void()> styleInv = styleChanges ? styleCmd.invert : std::function<void()>();
    cmd.execute = [this, styleExec, newPage]() {
        if (styleExec) styleExec();
        m_pageSettings = newPage;
    };
    cmd.invert = [this, styleInv, oldPage]() {
        m_pageSettings = oldPage;
        if (styleInv) styleInv();
    };
    executeCommand(std::move(cmd));
}

void DocumentState::setPageSettingsDirect(const PageSettings& settings) {
    m_pageSettings = settings;
}

bool DocumentState::hasActiveLiveDrag() const {
    return m_moveGestureActive || m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0
        || !m_rotateOrigPos.isEmpty()
        || !m_scaleOrigPos.isEmpty();
}

void DocumentState::commitPendingLiveTransform() {
    if (m_moveGestureActive || m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0) commitMove();
    if (!m_rotateOrigPos.isEmpty()) commitRotate();
    if (!m_scaleOrigPos.isEmpty()) commitScale();
}

bool DocumentState::canUndo() const {
    return m_historyPointer >= 0;
}

bool DocumentState::canRedo() const {
    return m_historyPointer < static_cast<int>(m_history.size()) - 1;
}

void DocumentState::setShowExplicitH(bool show) {
    m_showExplicitH = show;
    m_drawingStyle.showExplicitH = show;
}

bool DocumentState::showExplicitH() const {
    return m_showExplicitH;
}

void DocumentState::selectAtom(AtomId id) {
    commitPendingLiveTransform();
    m_selection.clear();
    if (id >= 0 && (m_molecule.atomIds().contains(id) || m_molecule.sgroupIds().contains(id))) {
        m_selection.atoms.insert(id);
    }
}
void DocumentState::selectBond(BondId id) {
    commitPendingLiveTransform();
    m_selection.clear();
    if (id >= 0 && m_molecule.bondIds().contains(id)) {
        m_selection.bonds.insert(id);
    }
}
void DocumentState::selectRxnArrow(RxnArrowId id) {
    commitPendingLiveTransform();
    m_selection.clear();
    if (id >= 0 && m_molecule.rxnArrowIds().contains(id)) {
        m_selection.rxnArrows.insert(id);
    }
}
void DocumentState::selectRxnPlus(RxnPlusId id) {
    commitPendingLiveTransform();
    m_selection.clear();
    if (id >= 0 && m_molecule.rxnPlusIds().contains(id)) {
        m_selection.rxnPluses.insert(id);
    }
}
void DocumentState::selectMultitailArrow(MultitailArrowId id) {
    commitPendingLiveTransform();
    m_selection.clear();
    if (id >= 0 && m_molecule.multitailArrowIds().contains(id)) {
        m_selection.multitailArrows.insert(id);
    }
}
void DocumentState::clearSelection() {
    commitPendingLiveTransform();
    m_selection.clear();
}

void DocumentState::addAtomToSelection(AtomId id) {
    commitPendingLiveTransform();
    if (id >= 0 && (m_molecule.atomIds().contains(id) || m_molecule.sgroupIds().contains(id))) {
        m_selection.atoms.insert(id);
    }
}
void DocumentState::addBondToSelection(BondId id) {
    commitPendingLiveTransform();
    if (id >= 0 && m_molecule.bondIds().contains(id)) {
        m_selection.bonds.insert(id);
        m_selection.rectCrossingBonds.remove(id);
    }
}
void DocumentState::addRxnArrowToSelection(RxnArrowId id) {
    commitPendingLiveTransform();
    if (id >= 0 && m_molecule.rxnArrowIds().contains(id)) m_selection.rxnArrows.insert(id);
}
void DocumentState::addRxnPlusToSelection(RxnPlusId id) {
    commitPendingLiveTransform();
    if (id >= 0 && m_molecule.rxnPlusIds().contains(id)) m_selection.rxnPluses.insert(id);
}
void DocumentState::addMultitailArrowToSelection(MultitailArrowId id) {
    commitPendingLiveTransform();
    if (id >= 0 && m_molecule.multitailArrowIds().contains(id)) m_selection.multitailArrows.insert(id);
}

void DocumentState::removeAtomFromSelection(AtomId id) { commitPendingLiveTransform(); m_selection.atoms.remove(id); }
void DocumentState::removeBondFromSelection(BondId id) { commitPendingLiveTransform(); m_selection.bonds.remove(id); m_selection.rectCrossingBonds.remove(id); }
void DocumentState::removeRxnArrowFromSelection(RxnArrowId id) { commitPendingLiveTransform(); m_selection.rxnArrows.remove(id); }
void DocumentState::removeRxnPlusFromSelection(RxnPlusId id) { commitPendingLiveTransform(); m_selection.rxnPluses.remove(id); }
void DocumentState::removeMultitailArrowFromSelection(MultitailArrowId id) { commitPendingLiveTransform(); m_selection.multitailArrows.remove(id); }

void DocumentState::selectAll() {
    commitPendingLiveTransform();
    m_selection.clear();
    for (AtomId id : m_molecule.atomIds()) m_selection.atoms.insert(id);
    for (BondId id : m_molecule.bondIds()) m_selection.bonds.insert(id);
    for (RxnArrowId id : m_molecule.rxnArrowIds()) m_selection.rxnArrows.insert(id);
    for (RxnPlusId id : m_molecule.rxnPlusIds()) m_selection.rxnPluses.insert(id);
    for (MultitailArrowId id : m_molecule.multitailArrowIds()) m_selection.multitailArrows.insert(id);
}

SelectionState& DocumentState::selection() {
    return m_selection;
}

void DocumentState::selectByRect(double x1, double y1, double x2, double y2) {
    double minX = std::min(x1, x2), maxX = std::max(x1, x2);
    double minY = std::min(y1, y2), maxY = std::max(y1, y2);
    commitPendingLiveTransform();
    m_selection.clear();

    for (AtomId id : m_molecule.atomIds()) {
        double x = 0, y = 0;
        if (!m_molecule.atomPos(id, x, y)) continue;
        if (x >= minX && x <= maxX && y >= minY && y <= maxY) m_selection.atoms.insert(id);
    }
    for (BondId id : m_molecule.bondIds()) {
        AtomId ea = -1, eb = -1;
        if (!m_molecule.bondEndpoints(id, ea, eb)) continue;
        if (m_selection.atoms.contains(ea) && m_selection.atoms.contains(eb)) {
            m_selection.bonds.insert(id);
            continue;
        }
        double x1p = 0, y1p = 0, x2p = 0, y2p = 0;
        if (m_molecule.atomPos(ea, x1p, y1p) && m_molecule.atomPos(eb, x2p, y2p)
            && segmentIntersectsRect(QPointF(x1p, y1p), QPointF(x2p, y2p), minX, minY, maxX, maxY)) {
            m_selection.bonds.insert(id);
            m_selection.rectCrossingBonds.insert(id);
        }
    }
    for (RxnArrowId id : m_molecule.rxnArrowIds()) {
        double x1p = 0, y1p = 0, x2p = 0, y2p = 0;
        if (!m_molecule.rxnArrowEndpoints(id, x1p, y1p, x2p, y2p)) continue;
        if (segmentIntersectsRect(QPointF(x1p, y1p), QPointF(x2p, y2p), minX, minY, maxX, maxY)) {
            m_selection.rxnArrows.insert(id);
        }
    }
    for (RxnPlusId id : m_molecule.rxnPlusIds()) {
        double x = 0, y = 0;
        if (!m_molecule.rxnPlusPos(id, x, y)) continue;
        if (x >= minX && x <= maxX && y >= minY && y <= maxY) m_selection.rxnPluses.insert(id);
    }
    // Multitail arrows deliberately excluded -- matches the real code's own comment
    // ("no rect-intersection hit-test exists for their spine+tails geometry").
}

void DocumentState::addSelectionByRect(double x1, double y1, double x2, double y2) {
    commitPendingLiveTransform();
    double minX = std::min(x1, x2), maxX = std::max(x1, x2);
    double minY = std::min(y1, y2), maxY = std::max(y1, y2);

    for (AtomId id : m_molecule.atomIds()) {
        double x = 0, y = 0;
        if (!m_molecule.atomPos(id, x, y)) continue;
        if (x >= minX && x <= maxX && y >= minY && y <= maxY) m_selection.atoms.insert(id);
    }
    for (BondId id : m_molecule.bondIds()) {
        AtomId ea = -1, eb = -1;
        if (!m_molecule.bondEndpoints(id, ea, eb)) continue;
        double x1p = 0, y1p = 0, x2p = 0, y2p = 0;
        if (!m_molecule.atomPos(ea, x1p, y1p) || !m_molecule.atomPos(eb, x2p, y2p)) continue;
        if (x1p >= minX && x1p <= maxX && y1p >= minY && y1p <= maxY
            && x2p >= minX && x2p <= maxX && y2p >= minY && y2p <= maxY) {
            m_selection.bonds.insert(id);
            m_selection.rectCrossingBonds.remove(id);
        }
    }
    // rxnArrows/rxnPluses/multitailArrows deliberately untouched -- matches the real
    // addSelectionByRect exactly (it never references them at all).
}

void DocumentState::selectByLasso(const QList<QPointF>& points) {
    commitPendingLiveTransform();
    m_selection.clear();
    if (points.size() < 3) return;

    for (AtomId id : m_molecule.atomIds()) {
        double x = 0, y = 0;
        if (!m_molecule.atomPos(id, x, y)) continue;
        if (pointInPolygon(x, y, points)) m_selection.atoms.insert(id);
    }
    for (BondId id : m_molecule.bondIds()) {
        AtomId ea = -1, eb = -1;
        if (!m_molecule.bondEndpoints(id, ea, eb)) continue;
        if (m_selection.atoms.contains(ea) && m_selection.atoms.contains(eb)) {
            m_selection.bonds.insert(id);
        }
    }
    for (RxnArrowId id : m_molecule.rxnArrowIds()) {
        double x1p = 0, y1p = 0, x2p = 0, y2p = 0;
        if (!m_molecule.rxnArrowEndpoints(id, x1p, y1p, x2p, y2p)) continue;
        if (pointInPolygon(x1p, y1p, points) && pointInPolygon(x2p, y2p, points)) {
            m_selection.rxnArrows.insert(id);
        }
    }
    for (RxnPlusId id : m_molecule.rxnPlusIds()) {
        double x = 0, y = 0;
        if (!m_molecule.rxnPlusPos(id, x, y)) continue;
        if (pointInPolygon(x, y, points)) m_selection.rxnPluses.insert(id);
    }
    // Multitail arrows deliberately excluded, same reasoning as selectByRect.
}

void DocumentState::selectFragment(AtomId atomId, BondId bondId) {
    if (m_inCommand) return;
    commitPendingLiveTransform();
    // If bondId doesn't resolve to a real bond, atomId stays -1 and falls straight into
    // the clear-branch below -- same outcome as both args being null, matching the real
    // code's `if (atomId === null) { clear; return }` running AFTER this resolution
    // attempt (verified during spec review round 2: this is NOT the same as the
    // non-null-but-invalid no-op case further down).
    if (atomId == -1 && bondId != -1) {
        AtomId a = -1, b = -1;
        if (m_molecule.bondEndpoints(bondId, a, b)) atomId = a;
    }
    if (atomId == -1) {
        clearSelection();
        return;
    }

    QList<AtomId> allAtoms = m_molecule.atomIds();
    QSet<AtomId> validAtoms(allAtoms.begin(), allAtoms.end());
    if (!validAtoms.contains(atomId)) return; // no-op: not a real atom (sgroup-prim resolution out of scope)

    int fragIdx = m_molecule.atomFragmentIndex(atomId);
    QList<AtomId> fragAtoms = m_molecule.atomIdsInFragment(fragIdx);

    m_selection.clear();
    for (AtomId id : fragAtoms) m_selection.atoms.insert(id);

    QSet<AtomId> atomSet(fragAtoms.begin(), fragAtoms.end());
    for (BondId bid : m_molecule.bondIds()) {
        AtomId ea = -1, eb = -1;
        if (!m_molecule.bondEndpoints(bid, ea, eb)) continue;
        if (atomSet.contains(ea) && atomSet.contains(eb)) m_selection.bonds.insert(bid);
    }
}

void DocumentState::selectRing(AtomId atomId, BondId bondId) {
    if (m_inCommand) return;
    commitPendingLiveTransform();
    if (atomId == -1 && bondId == -1) {
        clearSelection();
        return;
    }

    BondId startBondId = -1;
    if (bondId != -1) {
        startBondId = bondId; // bondId takes precedence when both given -- matches the real code
    } else {
        int minLen = -1;
        BondId bestBond = -1;
        for (BondId bid : m_molecule.bondIds()) {
            AtomId a = -1, b = -1;
            if (!m_molecule.bondEndpoints(bid, a, b)) continue;
            if (a != atomId && b != atomId) continue;
            QList<AtomId> ring = bfsShortestRing(m_molecule, bid);
            if (!ring.isEmpty() && (minLen == -1 || ring.size() < minLen)) {
                minLen = ring.size();
                bestBond = bid;
            }
        }
        startBondId = bestBond;
    }

    if (startBondId == -1) return; // no start bond found -- leave selection untouched

    QList<AtomId> ringAtoms = bfsShortestRing(m_molecule, startBondId);
    if (ringAtoms.isEmpty()) return; // not part of any ring -- leave selection untouched

    QSet<AtomId> atomSet(ringAtoms.begin(), ringAtoms.end());
    m_selection.clear();
    for (AtomId id : ringAtoms) m_selection.atoms.insert(id);
    for (BondId bid : m_molecule.bondIds()) {
        AtomId ea = -1, eb = -1;
        if (!m_molecule.bondEndpoints(bid, ea, eb)) continue;
        if (atomSet.contains(ea) && atomSet.contains(eb)) m_selection.bonds.insert(bid);
    }
}

void DocumentState::selectChain(AtomId atomId, BondId bondId) {
    if (m_inCommand) return;
    commitPendingLiveTransform();
    if (atomId == -1 && bondId == -1) {
        clearSelection();
        return;
    }

    QList<AtomId> queue;
    QSet<AtomId> visited;
    AtomId seedA = -1, seedB = -1;

    if (atomId != -1) {
        // atomId takes precedence when both given -- matches the real code. No existence
        // check here: a bogus id is still pushed and selected as a lone 1-atom result (see
        // this method's own header comment for why that's the ported behavior, not a bug).
        queue.append(atomId);
        visited.insert(atomId);
    } else {
        AtomId a = -1, b = -1;
        if (!m_molecule.bondEndpoints(bondId, a, b)) return; // invalid bond -- leave selection untouched
        seedA = a;
        seedB = b;
        queue.append(a);
        queue.append(b);
        visited.insert(a);
        visited.insert(b);
    }

    // Ring-atom membership, computed once up-front over the WHOLE molecule -- matches the
    // real JS's own precompute exactly (same O(bonds^2) cost, not optimized away: fidelity
    // over performance for this port).
    QSet<AtomId> ringAtoms;
    for (BondId bid : m_molecule.bondIds()) {
        QList<AtomId> cycle = bfsShortestRing(m_molecule, bid);
        for (AtomId a : cycle) ringAtoms.insert(a);
    }

    QList<AtomId> resultAtoms;
    int head = 0;
    while (head < queue.size()) {
        AtomId cur = queue[head++];
        resultAtoms.append(cur);

        QString symbol = m_molecule.atomSymbol(cur);
        bool isH = (symbol == QStringLiteral("H"));
        bool isStart = (atomId != -1 && cur == atomId) || (atomId == -1 && (cur == seedA || cur == seedB));

        if (ringAtoms.contains(cur) && !isH && !isStart) {
            continue; // ring atom, not the seed: included but don't expand past it
        }

        QList<AtomId> neighbors = m_molecule.neighborAtomIds(cur);
        if (!isH) {
            int heavyCount = 0;
            for (AtomId n : neighbors) {
                if (m_molecule.atomSymbol(n) != QStringLiteral("H")) ++heavyCount;
            }
            if (heavyCount > 2) continue;             // branch point: unconditional, even at the seed
            if (heavyCount == 1 && !isStart) continue; // terminal, not the seed
            if (heavyCount == 0) continue;             // isolated
        }

        for (AtomId n : neighbors) {
            if (!visited.contains(n)) {
                visited.insert(n);
                queue.append(n);
            }
        }
    }

    QSet<AtomId> atomSet(resultAtoms.begin(), resultAtoms.end());
    m_selection.clear();
    for (AtomId id : resultAtoms) m_selection.atoms.insert(id);
    for (BondId bid : m_molecule.bondIds()) {
        AtomId ea = -1, eb = -1;
        if (!m_molecule.bondEndpoints(bid, ea, eb)) continue;
        if (atomSet.contains(ea) && atomSet.contains(eb)) m_selection.bonds.insert(bid);
    }
}

QString DocumentState::copySelection(bool forNaming, bool forClipboard, QJsonObject* outExtras) const {
    if (m_selection.atoms.isEmpty()) return QString();
    const QSet<AtomId> atoms = selectedAtomsWithGroupMembers();
    QList<AtomId> atomIds(atoms.begin(), atoms.end());
    QSet<BondId> bonds = m_selection.bonds;
    if (atoms != m_selection.atoms) {
        // A contracted group is selected by its own id; its inner bonds are never listed.
        for (BondId bid : m_molecule.bondIds()) {
            AtomId a = -1, b = -1;
            if (m_molecule.bondEndpoints(bid, a, b) && atoms.contains(a) && atoms.contains(b)
                && (!m_selection.atoms.contains(a) || !m_selection.atoms.contains(b))) bonds.insert(bid);
        }
    }
    QList<BondId> bondIds(bonds.begin(), bonds.end());
    QList<AtomId> order;
    StringResult r = m_molecule.submoleculeMolfile(atomIds, bondIds, forNaming, &order);
    if (!r.success) return QString();
    if (!forNaming && forClipboard && outExtras) {
        // A molfile has no place for these; insertStructureAt restores them from MIME extras.
        QJsonObject atomsObj;
        QHash<AtomId, int> position;
        for (int i = 0; i < order.size(); ++i) {
            const AtomId id = order[i];
            position.insert(id, i);
            const int aam = m_molecule.atomAAM(id);
            const int rxnRole = m_molecule.atomRxnRole(id);
            const QList<int> queryNumbers = m_molecule.atomQueryListNumbers(id);
            const bool queryNot = m_molecule.atomQueryListIsNotList(id);
            if (aam != 0 || rxnRole >= 0 || !queryNumbers.isEmpty()) {
                QJsonObject entry;
                if (aam != 0) entry[QStringLiteral("aam")] = aam;
                if (rxnRole >= 0) entry[QStringLiteral("rxnRole")] = rxnRole;
                if (!queryNumbers.isEmpty()) {
                    QJsonArray nums;
                    for (int qn : queryNumbers) nums.append(qn);
                    entry[QStringLiteral("queryNumbers")] = nums;
                    entry[QStringLiteral("queryNot")] = queryNot;
                }
                atomsObj[QString::number(i)] = entry;
            }
        }
        QJsonArray rcArr;
        for (BondId bid : bondIds) {
            AtomId a = -1, b = -1;
            const int rc = m_molecule.bondReactingCenter(bid);
            if (rc != 0 && m_molecule.bondEndpoints(bid, a, b)) {
                QJsonObject rcObj;
                rcObj[QStringLiteral("atomA")] = position.value(a);
                rcObj[QStringLiteral("atomB")] = position.value(b);
                rcObj[QStringLiteral("value")] = rc;
                rcArr.append(rcObj);
            }
        }
        QJsonArray sgArr;
        for (SGroupId sgId : m_molecule.sgroupIds()) {
            const QList<AtomId> members = m_molecule.sgroupMemberAtomIds(sgId);
            if (members.isEmpty()) continue;
            QJsonArray memberOrds;
            bool allIncluded = true;
            for (AtomId mid : members) {
                const auto pit = position.constFind(mid);
                if (pit == position.constEnd()) { allIncluded = false; break; }
                memberOrds.append(pit.value());
            }
            if (!allIncluded) continue;
            QJsonObject sgObj;
            sgObj[QStringLiteral("atoms")] = memberOrds;
            sgObj[QStringLiteral("expanded")] = m_molecule.sgroupExpanded(sgId);
            const QString label = m_molecule.sgroupLabel(sgId);
            if (!label.isEmpty()) sgObj[QStringLiteral("label")] = label;
            sgArr.append(sgObj);
        }
        if (!atomsObj.isEmpty()) (*outExtras)[QStringLiteral("atoms")] = atomsObj;
        if (!rcArr.isEmpty()) (*outExtras)[QStringLiteral("reactingCenters")] = rcArr;
        if (!sgArr.isEmpty()) (*outExtras)[QStringLiteral("sgroups")] = sgArr;
    }
    return r.value;
}

// The selection as real atoms: a contracted group is selected by its own id, which stands for all
// of its member atoms.
QSet<AtomId> DocumentState::selectedAtomsWithGroupMembers() const {
    QSet<AtomId> result;
    const QList<AtomId> atomIds = m_molecule.atomIds();
    const QSet<AtomId> existing(atomIds.begin(), atomIds.end());
    for (AtomId id : m_selection.atoms) {
        if (existing.contains(id)) { result.insert(id); continue; }
        for (AtomId member : m_molecule.sgroupMemberAtomIds(id)) result.insert(member);
    }
    return result;
}

AtomId DocumentState::addAtom(const QString& symbol, double x, double y) {
    if (!std::isfinite(x) || !std::isfinite(y)) return -1;
    const double cx = std::clamp(x, kPlaceMinX, kPlaceMaxX);
    const double cy = std::clamp(y, kPlaceMinY, kPlaceMaxY);
    auto idBox = std::make_shared<AtomId>(-1);
    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.execute = [&mol, idBox, symbol, cx, cy]() { *idBox = mol.addAtom(symbol, cx, cy); };
    cmd.invert = [&mol, idBox]() { mol.removeAtom(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

BondId DocumentState::addBond(AtomId a, AtomId b, int order, int stereo) {
    commitPendingLiveTransform();
    auto idBox = std::make_shared<BondId>(-1);
    EditableMolecule& mol = m_molecule;
    EditableMolecule::Direction dir;
    switch (stereo) {
        case 1: dir = EditableMolecule::Direction::Up; break;
        case 6: dir = EditableMolecule::Direction::Down; break;
        case 4: dir = EditableMolecule::Direction::Either; break;
        default: dir = EditableMolecule::Direction::None; break;
    }
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, idBox, a, b, order, dir]() {
        *idBox = mol.addBond(a, b, order);
        if (dir != EditableMolecule::Direction::None) mol.setBondStereo(*idBox, dir);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    cmd.changed = [idBox]() { return *idBox >= 0; }; // refused, for example between atoms that are already bonded
    executeCommand(std::move(cmd));
    return *idBox;
}

void DocumentState::deleteAtom(AtomId id) {
    // Plain-atom-and-incident-bonds case only in this sub-project (see the
    // sgroup-membership spike, Task 4). EditableMolecule::removeAtom already
    // cascades incident-bond removal internally (sub-project 1) for the
    // forward direction; the inverse must recreate the atom AND every bond
    // that existed on it, so incident-bond data is captured BEFORE removal
    // via bondEndpoints (Step 4) -- mirroring 20-edit.js's deleteAtomById
    // collecting bondsData first.
    // The id may also be a contracted group (eraser, context menu): its member atoms go then.
    EditableMolecule& mol = m_molecule;
    const QList<AtomId> doomed = mol.atomIds().contains(id) ? QList<AtomId>{id} : mol.sgroupMemberAtomIds(id);
    if (doomed.isEmpty()) return;

    // Undo restores a snapshot, so the atom and its bonds keep their ids and properties.
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    EditCommand cmd;
    cmd.execute = [&mol, doomed]() {
        for (AtomId a : doomed) mol.removeAtom(a);
        if (mol.atomCount() == 0) mol.setSdfFields({}); // see deleteSelectionEntities
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::deleteBond(BondId id) {
    EditableMolecule& mol = m_molecule;
    AtomId a = -1, b = -1;
    if (!mol.bondEndpoints(id, a, b)) return;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see deleteAtom
    EditCommand cmd;
    cmd.execute = [&mol, id]() { mol.removeBond(id); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::deleteSelectionEntities() {
    EditableMolecule& mol = m_molecule;

    // A contracted group is selected by its own id; its member atoms are deleted with it, as Cut does.
    const QSet<AtomId> resolvedAtoms = selectedAtomsWithGroupMembers();

    // Incident bonds go with their atoms.
    // Selected bond ids that no longer exist are dropped (stale).
    QSet<BondId> resolvedBonds;
    for (BondId bid : mol.bondIds()) {
        if (m_selection.bonds.contains(bid)) { resolvedBonds.insert(bid); continue; }
        AtomId ea = -1, eb = -1;
        if (!mol.bondEndpoints(bid, ea, eb)) continue;
        if (resolvedAtoms.contains(ea) || resolvedAtoms.contains(eb)) resolvedBonds.insert(bid);
    }

    const QList<BondId> bondsToRemove = resolvedBonds.values();
    const QList<AtomId> atomsToRemove = resolvedAtoms.values();
    // Selected arrow/plus ids that no longer exist are dropped too (stale).
    QList<RxnArrowId> arrowsToRemove;
    for (RxnArrowId id : mol.rxnArrowIds()) if (m_selection.rxnArrows.contains(id)) arrowsToRemove.append(id);
    QList<RxnPlusId> plusesToRemove;
    for (RxnPlusId id : mol.rxnPlusIds()) if (m_selection.rxnPluses.contains(id)) plusesToRemove.append(id);
    QList<MultitailArrowId> mtasToRemove;
    for (MultitailArrowId id : mol.multitailArrowIds()) if (m_selection.multitailArrows.contains(id)) mtasToRemove.append(id);

    // Nothing to delete: do not push an empty undo step or mark the document dirty.
    if (bondsToRemove.isEmpty() && atomsToRemove.isEmpty()
        && arrowsToRemove.isEmpty() && plusesToRemove.isEmpty() && mtasToRemove.isEmpty()) {
        clearSelection();
        return;
    }

    // Undo restores a snapshot, as in deleteAtom.
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());

    EditCommand cmd;
    cmd.execute = [&mol, bondsToRemove, atomsToRemove,
                   arrowsToRemove, plusesToRemove, mtasToRemove]() {
        // Indigo trims a group that loses some of its atoms and removes one that loses them all.
        for (BondId b : bondsToRemove) mol.removeBond(b);
        for (AtomId a : atomsToRemove) mol.removeAtom(a);
        // Nothing is left of the SDF record, so its data fields must not pass to the next drawing.
        if (mol.atomCount() == 0) mol.setSdfFields({});
        for (RxnArrowId a : arrowsToRemove) mol.removeRxnArrow(a);
        for (RxnPlusId p : plusesToRemove) mol.removeRxnPlus(p);
        for (MultitailArrowId m : mtasToRemove) mol.removeMultitailArrow(m);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
    clearSelection(); // matches 10-state.js's deleteSelection resetting _selection after executeCommand
}

QString DocumentState::cutSelection(QJsonObject* outExtras) {
    QString copied = copySelection(false, true, outExtras);
    if (!copied.isEmpty()) {
        deleteSelectionEntities();
    }
    return copied;
}

void DocumentState::setStereoDescriptors(const QString& jsonMap) {
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(jsonMap.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return;
    QJsonObject root = doc.object();

    EditableMolecule& mol = m_molecule;
    QList<AtomId> allAtomIds = mol.atomIdsInIndigoOrder();

    for (AtomId id : mol.atomIds()) mol.setAtomStereoDescriptor(id, QString(), 0, 0);
    for (BondId id : mol.bondIds()) mol.setBondStereoCipLabel(id, QString());

    QJsonObject atomsObj = root.value(QStringLiteral("atoms")).toObject();
    for (auto it = atomsObj.constBegin(); it != atomsObj.constEnd(); ++it) {
        bool ok = false;
        int idx = it.key().toInt(&ok);
        if (!ok || idx < 0 || idx >= allAtomIds.size()) continue;
        AtomId atomId = allAtomIds[idx];
        QJsonObject entry = it.value().toObject();
        QString cipLabel = entry.value(QStringLiteral("cipLabel")).toString();
        int type = entry.value(QStringLiteral("type")).toInt(0);
        int group = entry.value(QStringLiteral("group")).toInt(0);
        mol.setAtomStereoDescriptor(atomId, cipLabel, type, group);
    }

    QJsonObject bondsObj = root.value(QStringLiteral("bonds")).toObject();
    for (auto it = bondsObj.constBegin(); it != bondsObj.constEnd(); ++it) {
        QStringList parts = it.key().split(QLatin1Char('-'));
        if (parts.size() != 2) continue;
        bool ok1 = false, ok2 = false;
        int idx1 = parts[0].toInt(&ok1);
        int idx2 = parts[1].toInt(&ok2);
        if (!ok1 || !ok2 || idx1 < 0 || idx1 >= allAtomIds.size() || idx2 < 0 || idx2 >= allAtomIds.size()) continue;
        AtomId atomId1 = allAtomIds[idx1];
        AtomId atomId2 = allAtomIds[idx2];
        BondId bondId = mol.findBond(atomId1, atomId2);
        if (bondId == -1) continue;
        QJsonObject entry = it.value().toObject();
        mol.setBondStereoCipLabel(bondId, entry.value(QStringLiteral("cipLabel")).toString());
    }
}

void DocumentState::selectSubstructureMatches(const QString& matchesJson) {
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(matchesJson.toUtf8(), &err);
    QJsonArray matches;
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        matches = doc.object().value(QStringLiteral("matches")).toArray();
    }

    EditableMolecule& mol = m_molecule;
    QList<AtomId> allAtomIds = mol.atomIdsInIndigoOrder();

    QSet<AtomId> atomIdSet;
    for (const QJsonValue& matchVal : matches) {
        QJsonArray match = matchVal.toArray();
        for (const QJsonValue& idxVal : match) {
            // QJsonValue::toInt() has no &ok overload (unlike QString/QVariant);
            // isDouble() is how a JSON value's numeric-ness is actually validated
            // here, so a null/missing/non-numeric entry doesn't silently pass as 0.
            bool ok = idxVal.isDouble();
            int idx = idxVal.toInt();
            if (ok && idx >= 1 && idx <= allAtomIds.size()) atomIdSet.insert(allAtomIds[idx - 1]);
        }
    }

    clearSelection();
    for (AtomId id : atomIdSet) addAtomToSelection(id);

    for (BondId bid : mol.bondIds()) {
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        if (atomIdSet.contains(a) && atomIdSet.contains(b)) addBondToSelection(bid);
    }
}

void DocumentState::setCheckIssues(const QString& jsonMap) {
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(jsonMap.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return;
    QJsonObject root = doc.object();

    EditableMolecule& mol = m_molecule;

    for (AtomId id : mol.atomIds()) mol.setAtomCheckWarningText(id, QString());
    for (BondId id : mol.bondIds()) mol.setBondCheckWarningText(id, QString());

    QJsonArray issues = root.value(QStringLiteral("issues")).toArray();
    for (const QJsonValue& issueVal : issues) {
        QJsonObject issue = issueVal.toObject();
        QString target = issue.value(QStringLiteral("target")).toString();
        if (target.isEmpty()) target = QStringLiteral("atom");
        QString type = issue.value(QStringLiteral("type")).toString();
        QJsonArray idsArr = issue.value(QStringLiteral("ids")).toArray();

        if (target == QStringLiteral("atom")) {
            QList<AtomId> atomOrder = mol.atomIdsInIndigoOrder();
            for (const QJsonValue& idVal : idsArr) {
                int idx = idVal.toInt(-1);
                if (idx < 0 || idx >= atomOrder.size()) continue;
                mol.setAtomCheckWarningText(atomOrder[idx], type);
            }
        } else {
            QList<BondId> bondOrder = mol.bondIdsInIndigoOrder();
            for (const QJsonValue& idVal : idsArr) {
                int idx = idVal.toInt(-1);
                if (idx < 0 || idx >= bondOrder.size()) continue;
                mol.setBondCheckWarningText(bondOrder[idx], type);
            }
        }
    }
}

void DocumentState::clearCanvas() {
    commitPendingLiveTransform();
    const EditableMolecule& mol = m_molecule;
    const bool blank = mol.atomCount() == 0 && mol.textAnnotationIds().isEmpty() && mol.rxnArrowIds().isEmpty()
        && mol.rxnPlusIds().isEmpty() && mol.multitailArrowIds().isEmpty() && mol.imageIds().isEmpty()
        && mol.rgroupNumbers().isEmpty() && mol.bracketCount() == 0 && mol.name().isEmpty()
        && mol.sdfFields().isEmpty() && mol.stereoFlagsType() == QStringLiteral("abs") && mol.stereoFlagsGroupId() == 0
        && !m_biopolymerState.hasBiopolymerData() && m_annotationLinks.isEmpty();
    if (blank) return;
    deserializeMol(QString());
}

void DocumentState::loadBenzene() {
    m_molecule.loadFrom(QString());
    m_annotationLinks.clear();
    m_selection.clear();
    m_history.clear();
    m_historyPointer = -1;
    m_historyBytes = 0;
    resetAllDragState();
    m_molecule.addBenzeneRing(4.0, 4.0);
    markClean();
    ++m_editRevision;
    ++m_chemistryRevision;
}

// ========== Biopolymer State (M0-M7) ==========

BiopolymerState& DocumentState::biopolymerState() { return m_biopolymerState; }

const BiopolymerState& DocumentState::biopolymerState() const { return m_biopolymerState; }

void DocumentState::syncAndClampBiopolymerHighWater() {
    m_bioIdHighWater = BiopolymerIdCounters::maxOf(m_bioIdHighWater, m_biopolymerState.biopolymerIdCounters());
    m_biopolymerState.clampIdCounters(m_bioIdHighWater);
}

void DocumentState::setBiopolymerStateAuthoritative(const BiopolymerState& state) {
    m_biopolymerState = state;
    syncAndClampBiopolymerHighWater();
}

DocumentState::BiopolymerChemSnapshot DocumentState::captureBiopolymerChemSnapshot() const {
    BiopolymerChemSnapshot snap;
    if (!m_biopolymerState.hasBiopolymerData()) return snap;

    // Build atom -> incident bonds index once in O(E).
    QHash<AtomId, QList<BiopolymerIncidentBond>> adj;
    for (BondId bid : m_molecule.bondIds()) {
        AtomId a = -1, b = -1;
        if (!m_molecule.bondEndpoints(bid, a, b)) continue;
        const int order = m_molecule.bondOrder(bid);
        adj[a].append({bid, b, order});
        adj[b].append({bid, a, order});
    }

    QSet<int> touchedFragments;
    const QList<int> allResIds = m_biopolymerState.allResidueIds();
    for (int rid : allResIds) {
        const BiopolymerResidue* res = m_biopolymerState.residue(rid);
        if (!res) continue;
        for (AtomId aid : res->ownedAtomIds) {
            double x = 0.0, y = 0.0;
            if (!m_molecule.atomPos(aid, x, y)) continue;
            BiopolymerAtomChemRecord rec;
            rec.symbol = m_molecule.atomSymbol(aid);
            rec.charge = m_molecule.atomCharge(aid);
            rec.isotope = m_molecule.atomIsotope(aid);
            rec.radical = m_molecule.atomRadical(aid);
            rec.explicitValence = m_molecule.atomExplicitValence(aid);
            rec.stereoType = m_molecule.stereocenterType(aid);
            rec.stereoGroup = m_molecule.stereocenterGroup(aid);
            auto incidents = adj.value(aid);
            std::sort(incidents.begin(), incidents.end(), [](const BiopolymerIncidentBond& l, const BiopolymerIncidentBond& r) {
                if (l.bondId != r.bondId) return l.bondId < r.bondId;
                return l.neighbor < r.neighbor;
            });
            rec.incidentBonds = incidents;
            snap.atoms.insert(aid, rec);
            if (rec.stereoType > 0) {
                for (const BiopolymerIncidentBond& ib : incidents) {
                    if (ib.order == 1) {
                        snap.stereoBondDirections.insert(ib.bondId, m_molecule.bondStereoDirection(ib.bondId));
                    }
                }
            }
            const int frag = m_molecule.atomFragmentIndex(aid);
            if (frag >= 0) touchedFragments.insert(frag);
        }
    }

    for (AtomId aid : m_molecule.atomIds()) {
        const int frag = m_molecule.atomFragmentIndex(aid);
        if (touchedFragments.contains(frag)) {
            double x = 0.0, y = 0.0;
            if (m_molecule.atomPos(aid, x, y)) {
                snap.positions.insert(aid, QPointF(x, y));
                snap.fragmentByAtom.insert(aid, frag);
            }
            if (snap.atoms.contains(aid)) {
                snap.fragmentAtoms.insert(aid, snap.atoms.value(aid));
            } else {
                BiopolymerAtomChemRecord rec;
                rec.symbol = m_molecule.atomSymbol(aid);
                rec.charge = m_molecule.atomCharge(aid);
                rec.isotope = m_molecule.atomIsotope(aid);
                rec.radical = m_molecule.atomRadical(aid);
                rec.explicitValence = m_molecule.atomExplicitValence(aid);
                rec.stereoType = m_molecule.stereocenterType(aid);
                rec.stereoGroup = m_molecule.stereocenterGroup(aid);
                auto incidents = adj.value(aid);
                std::sort(incidents.begin(), incidents.end(), [](const BiopolymerIncidentBond& l, const BiopolymerIncidentBond& r) {
                    if (l.bondId != r.bondId) return l.bondId < r.bondId;
                    return l.neighbor < r.neighbor;
                });
                rec.incidentBonds = incidents;
                snap.fragmentAtoms.insert(aid, rec);
            }
        }
    }

    for (const BiopolymerConnection& conn : m_biopolymerState.allConnections()) {
        if (conn.bondId < 0) continue;
        AtomId a = -1, b = -1;
        if (!m_molecule.bondEndpoints(conn.bondId, a, b)) continue;
        snap.bonds.insert(conn.bondId, {std::min(a, b), std::max(a, b), m_molecule.bondOrder(conn.bondId)});
    }

    return snap;
}

void DocumentState::captureLiveDragBioBaselineIfNeeded() {
    if (!hasBiopolymerData()) {
        m_bioBeforeLiveDrag.reset();
        return;
    }
    auto guard = m_molecule.pauseSnapshotAccounting();
    m_bioBeforeLiveDrag.emplace(m_biopolymerState,
                                captureBiopolymerChemSnapshot(),
                                std::make_shared<MoleculeSnapshot>(m_molecule.snapshot()));
}

bool DocumentState::reconcileBiopolymerAfterChemicalEdit(
    const BiopolymerState& beforeBio,
    const BiopolymerChemSnapshot& beforeChem,
    const std::shared_ptr<MoleculeSnapshot>& beforeMolSnap) {
    Q_UNUSED(beforeBio);
    if (!m_biopolymerState.hasBiopolymerData()) return false;

    const BiopolymerChemSnapshot afterChem = captureBiopolymerChemSnapshot();
    bool changed = false;

    // 1. Per-residue atom existence, chemical properties, and sorted incident-bond checks.
    const QList<int> allResIds = m_biopolymerState.allResidueIds();
    for (int rid : allResIds) {
        const BiopolymerResidue* res = m_biopolymerState.residue(rid);
        if (!res) continue;
        const QList<AtomId> ownedCopy = res->ownedAtomIds;
        const int ownerChainId = res->chainId;
        QList<AtomId> deletedOwned;
        bool residueChanged = false;
        QString reason;
        for (AtomId aid : ownedCopy) {
            if (!afterChem.atoms.contains(aid)) {
                deletedOwned.append(aid);
                residueChanged = true;
                reason = QStringLiteral("Mapped atom deleted");
            } else if (!beforeChem.atoms.contains(aid) ||
                       beforeChem.atoms.value(aid) != afterChem.atoms.value(aid)) {
                residueChanged = true;
                if (reason.isEmpty()) reason = QStringLiteral("Chemical structure of residue modified");
            }
        }
        if (!deletedOwned.isEmpty()) {
            m_biopolymerState.removeResidueAtoms(rid, deletedOwned);
            changed = true;
            if (m_biopolymerState.atomsOwnedByResidue(rid).isEmpty()) {
                if (m_biopolymerState.invalidateChain(ownerChainId, QStringLiteral("Residue lost all mapped atoms"))) {
                    changed = true;
                }
            }
        }
        if (residueChanged) {
            if (m_biopolymerState.invalidateResidue(rid, reason)) changed = true;
        }
    }

    // 2. Backbone connection bond integrity checks.
    const QList<BiopolymerConnection> connsCopy = m_biopolymerState.allConnections();
    for (const BiopolymerConnection& conn : connsCopy) {
        if (conn.bondId < 0) continue;
        const auto* fromRes = m_biopolymerState.residue(conn.fromResidueId);
        const auto* toRes = m_biopolymerState.residue(conn.toResidueId);
        bool ok = false;
        bool bondGoneOrDetached = false;
        if (!afterChem.bonds.contains(conn.bondId)) {
            bondGoneOrDetached = true;
        } else {
            const BiopolymerBondChemRecord& afterBond = afterChem.bonds.value(conn.bondId);
            const bool sameAsBefore = beforeChem.bonds.contains(conn.bondId) &&
                                      beforeChem.bonds.value(conn.bondId) == afterBond;
            const bool endsMatch = fromRes && toRes &&
                                   ((fromRes->ownedAtomIds.contains(afterBond.a) && toRes->ownedAtomIds.contains(afterBond.b)) ||
                                    (fromRes->ownedAtomIds.contains(afterBond.b) && toRes->ownedAtomIds.contains(afterBond.a)));
            if (!endsMatch) bondGoneOrDetached = true;
            ok = sameAsBefore && endsMatch && afterBond.order == 1;
        }
        if (!ok) {
            const QString reason = QStringLiteral("Backbone connection broken or modified");
            if (m_biopolymerState.invalidateResidue(conn.fromResidueId, reason)) changed = true;
            if (m_biopolymerState.invalidateResidue(conn.toResidueId, reason)) changed = true;
            if (fromRes && m_biopolymerState.invalidateChain(fromRes->chainId, reason)) changed = true;
            if (toRes && m_biopolymerState.invalidateChain(toRes->chainId, reason)) changed = true;
            if (bondGoneOrDetached) {
                if (m_biopolymerState.removeResidueConnection(conn.fromResidueId, conn.toResidueId)) changed = true;
            }
        }
    }

    // 3. Stereocenter CIP check with rigid orientation-preserving similarity fast-path, decided per
    // fragment. Only fragments that fail it are re-checked, and CIP runs on those fragments only.
    QSet<int> stereoFragments;
    QList<int> validStereoResidues;
    for (int rid : allResIds) {
        const BiopolymerResidue* res = m_biopolymerState.residue(rid);
        if (!res || !res->isValid) continue;
        bool hasStereo = false;
        for (AtomId aid : res->ownedAtomIds) {
            if (beforeChem.atoms.value(aid).stereoType > 0 || afterChem.atoms.value(aid).stereoType > 0) {
                hasStereo = true;
                if (beforeChem.fragmentByAtom.contains(aid)) {
                    stereoFragments.insert(beforeChem.fragmentByAtom.value(aid));
                }
            }
        }
        if (hasStereo) validStereoResidues.append(rid);
    }

    if (!validStereoResidues.isEmpty()) {
        QHash<int, QList<AtomId>> fragAtoms;          // before fragment -> its atoms
        QHash<int, QSet<int>> afterFragsOf;           // before fragment -> after fragments of its atoms
        for (auto it = beforeChem.fragmentByAtom.constBegin(); it != beforeChem.fragmentByAtom.constEnd(); ++it) {
            if (!stereoFragments.contains(it.value())) continue;
            fragAtoms[it.value()].append(it.key());
            if (afterChem.fragmentByAtom.contains(it.key())) {
                afterFragsOf[it.value()].insert(afterChem.fragmentByAtom.value(it.key()));
            }
        }
        QSet<int> touchedFragments;
        // Wedge directions at a stereo atom changed.
        for (int rid : validStereoResidues) {
            const BiopolymerResidue* res = m_biopolymerState.residue(rid);
            if (!res) continue;
            for (AtomId aid : res->ownedAtomIds) {
                const int frag = beforeChem.fragmentByAtom.value(aid, -1);
                QSet<BondId> bonds;
                for (const BiopolymerIncidentBond& ib : beforeChem.atoms.value(aid).incidentBonds) bonds.insert(ib.bondId);
                for (const BiopolymerIncidentBond& ib : afterChem.atoms.value(aid).incidentBonds) bonds.insert(ib.bondId);
                for (BondId bid : bonds) {
                    const bool inBefore = beforeChem.stereoBondDirections.contains(bid);
                    const bool inAfter = afterChem.stereoBondDirections.contains(bid);
                    if (inBefore != inAfter ||
                        (inBefore && beforeChem.stereoBondDirections.value(bid) != afterChem.stereoBondDirections.value(bid))) {
                        touchedFragments.insert(frag);
                        break;
                    }
                }
            }
        }
        // Fragment chemistry or membership changed.
        for (auto fit = fragAtoms.constBegin(); fit != fragAtoms.constEnd(); ++fit) {
            for (AtomId aid : fit.value()) {
                if (!afterChem.fragmentAtoms.contains(aid) ||
                    !(beforeChem.fragmentAtoms.value(aid) == afterChem.fragmentAtoms.value(aid))) {
                    touchedFragments.insert(fit.key());
                    break;
                }
            }
        }
        for (auto it = afterChem.fragmentByAtom.constBegin(); it != afterChem.fragmentByAtom.constEnd(); ++it) {
            if (beforeChem.fragmentByAtom.contains(it.key())) continue;
            for (auto fit = afterFragsOf.constBegin(); fit != afterFragsOf.constEnd(); ++fit) {
                if (fit.value().contains(it.value())) touchedFragments.insert(fit.key());
            }
        }
        // Orientation-preserving 2D similarity of each remaining fragment.
        for (auto fit = fragAtoms.constBegin(); fit != fragAtoms.constEnd(); ++fit) {
            if (touchedFragments.contains(fit.key())) continue;
            const QList<AtomId>& ids = fit.value();
            if (ids.size() <= 1) continue;
            bool rigidOk = true;
            QPointF c0(0.0, 0.0), c1(0.0, 0.0);
            for (AtomId aid : ids) {
                if (!afterChem.positions.contains(aid)) { rigidOk = false; break; }
                c0 += beforeChem.positions.value(aid);
                c1 += afterChem.positions.value(aid);
            }
            if (rigidOk) {
                const double invN = 1.0 / static_cast<double>(ids.size());
                c0 *= invN;
                c1 *= invN;
                double denom = 0.0, sumDot = 0.0, sumCross = 0.0;
                for (AtomId aid : ids) {
                    const QPointF p = beforeChem.positions.value(aid) - c0;
                    const QPointF q = afterChem.positions.value(aid) - c1;
                    denom += p.x() * p.x() + p.y() * p.y();
                    sumDot += p.x() * q.x() + p.y() * q.y();
                    sumCross += p.x() * q.y() - p.y() * q.x();
                }
                if (denom <= 1e-12) {
                    for (AtomId aid : ids) {
                        const QPointF q = afterChem.positions.value(aid) - c1;
                        if (std::hypot(q.x(), q.y()) > 1e-3) { rigidOk = false; break; }
                    }
                } else {
                    const double a = sumDot / denom;
                    const double b = sumCross / denom;
                    const double scale = std::hypot(a, b);
                    if (scale <= 1e-4) {
                        rigidOk = false;
                    } else {
                        const double tol = 1e-3 * std::max(1.0, scale);
                        for (AtomId aid : ids) {
                            const QPointF p = beforeChem.positions.value(aid) - c0;
                            const QPointF q = afterChem.positions.value(aid) - c1;
                            const double rx = a * p.x() - b * p.y();
                            const double ry = b * p.x() + a * p.y();
                            if (std::hypot(q.x() - rx, q.y() - ry) > tol) {
                                rigidOk = false;
                                break;
                            }
                        }
                    }
                }
            }
            if (!rigidOk) touchedFragments.insert(fit.key());
        }

        // Residues with a stereo atom in a touched fragment (or with no known fragment).
        QList<int> residuesToCheck;
        QSet<int> afterFrags;
        for (int rid : validStereoResidues) {
            const BiopolymerResidue* res = m_biopolymerState.residue(rid);
            if (!res) continue;
            bool touched = false;
            for (AtomId aid : res->ownedAtomIds) {
                if (beforeChem.atoms.value(aid).stereoType <= 0 && afterChem.atoms.value(aid).stereoType <= 0) continue;
                const int frag = beforeChem.fragmentByAtom.value(aid, -1);
                if (frag < 0 || touchedFragments.contains(frag)) { touched = true; break; }
            }
            if (!touched) continue;
            residuesToCheck.append(rid);
            for (AtomId aid : res->ownedAtomIds) {
                if (afterChem.fragmentByAtom.contains(aid)) afterFrags.insert(afterChem.fragmentByAtom.value(aid));
            }
        }

        if (!residuesToCheck.isEmpty() && beforeMolSnap && beforeMolSnap->isValid()) {
            QSet<AtomId> beforeAtoms, afterAtoms;
            for (int rid : residuesToCheck) {
                const BiopolymerResidue* res = m_biopolymerState.residue(rid);
                if (!res) continue;
                for (AtomId aid : res->ownedAtomIds) {
                    const int frag = beforeChem.fragmentByAtom.value(aid, -1);
                    if (frag >= 0) {
                        for (AtomId f : fragAtoms.value(frag)) beforeAtoms.insert(f);
                    }
                }
            }
            for (auto it = afterChem.fragmentByAtom.constBegin(); it != afterChem.fragmentByAtom.constEnd(); ++it) {
                if (afterFrags.contains(it.value())) afterAtoms.insert(it.key());
            }
            const QHash<AtomId, int> afterCips = m_molecule.atomCipDescriptorsFor(afterAtoms);
            const QHash<AtomId, int> beforeCips = m_molecule.atomCipDescriptorsFor(*beforeMolSnap, beforeAtoms);
            for (int rid : residuesToCheck) {
                const BiopolymerResidue* res = m_biopolymerState.residue(rid);
                if (!res) continue;
                for (AtomId aid : res->ownedAtomIds) {
                    if (beforeCips.value(aid, 0) != afterCips.value(aid, 0)) {
                        if (m_biopolymerState.invalidateResidue(rid, QStringLiteral("Stereochemistry altered"))) {
                            changed = true;
                        }
                        break;
                    }
                }
            }
        }
    }

    return changed;
}

bool DocumentState::importBiopolymerReplace(const BiopolymerImportSession& session, QString* outError) {
    if (!session.canCommit()) {
        if (outError) {
            const auto blocking = session.blockingIssues();
            *outError = blocking.isEmpty()
                            ? QStringLiteral("Import draft has blocking validation errors")
                            : blocking.first().toString();
        }
        return false;
    }

    commitPendingLiveTransform();
    EditableMolecule::PendingSnapshotTransaction snapTx(m_molecule);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(m_molecule.snapshot());
    auto beforeBio = std::make_shared<BiopolymerState>(m_biopolymerState);
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    const EditableMolecule::IdCounters savedMolCounters = m_molecule.idCounters();
    const BiopolymerIdCounters idFloor = BiopolymerIdCounters::maxOf(m_bioIdHighWater, m_biopolymerState.biopolymerIdCounters());

    m_molecule.loadFrom(QString(), false, false);
    m_molecule.setIdCounters(savedMolCounters);
    BiopolymerState candidateBio;
    candidateBio.clampIdCounters(idFloor);

    if (!session.commitToState(candidateBio, m_molecule)) {
        m_molecule.restore(*beforeMol);
        if (outError) *outError = QStringLiteral("Failed to commit biopolymer import");
        return false;
    }

    auto afterMol = std::make_shared<MoleculeSnapshot>(m_molecule.snapshot());
    auto afterBio = std::make_shared<BiopolymerState>(candidateBio);
    if (!m_molecule.restore(*beforeMol)) {
        m_molecule.setIdCounters(savedMolCounters);
        if (outError) *outError = QStringLiteral("Failed to restore pre-import molecule snapshot");
        return false;
    }

    auto restoreOk = std::make_shared<bool>(false);
    EditCommand cmd;
    cmd.affectsChemistry = true;
    cmd.biopolymerAuthoritative = true;
    // Molecule snapshot bytes are added from the pending count in executeCommand.
    cmd.estimatedBytes = 256 + beforeBio->estimatedBytes() + afterBio->estimatedBytes();
    cmd.execute = [this, afterMol, afterBio, beforeMol, beforeBio, restoreOk]() {
        *restoreOk = m_molecule.restore(*afterMol);
        if (!*restoreOk) {
            m_molecule.restore(*beforeMol);
            setBiopolymerStateAuthoritative(*beforeBio);
            return;
        }
        setBiopolymerStateAuthoritative(*afterBio);
        m_annotationLinks.clear();
        m_selection.clear();
    };
    cmd.invert = [this, beforeMol, beforeBio, beforeLinks]() {
        m_molecule.restore(*beforeMol);
        setBiopolymerStateAuthoritative(*beforeBio);
        m_annotationLinks = beforeLinks;
        m_selection.clear();
    };
    cmd.changed = [restoreOk]() { return *restoreOk; };
    snapTx.commit();
    executeCommand(std::move(cmd));
    if (!*restoreOk) {
        if (outError) *outError = QStringLiteral("Failed to apply imported molecule snapshot");
        return false;
    }
    return true;
}

bool DocumentState::applyBiopolymerPayloadReplace(const QJsonObject& payload, QString* outError) {
    commitPendingLiveTransform();
    EditableMolecule::PendingSnapshotTransaction snapTx(m_molecule);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(m_molecule.snapshot());
    auto beforeBio = std::make_shared<BiopolymerState>(m_biopolymerState);
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    const EditableMolecule::IdCounters savedMolCounters = m_molecule.idCounters();
    const BiopolymerIdCounters idFloor =
        BiopolymerIdCounters::maxOf(m_bioIdHighWater, m_biopolymerState.biopolymerIdCounters());

    m_molecule.loadFrom(QString(), false, false);
    m_molecule.setIdCounters(savedMolCounters);
    DrawingStyle style = m_drawingStyle;
    PageSettings page = m_pageSettings;
    BiopolymerState candidateBio;
    if (!ProjectFile::fromJsonWithBiopolymer(payload, m_molecule, style, page, candidateBio)) {
        m_molecule.restore(*beforeMol);
        m_molecule.setIdCounters(savedMolCounters);
        if (outError) *outError = QStringLiteral("Failed to deserialize expanded biopolymer");
        return false;
    }
    candidateBio.clampIdCounters(idFloor);

    auto afterMol = std::make_shared<MoleculeSnapshot>(m_molecule.snapshot());
    auto afterBio = std::make_shared<BiopolymerState>(candidateBio);
    if (!m_molecule.restore(*beforeMol)) {
        m_molecule.setIdCounters(savedMolCounters);
        if (outError) *outError = QStringLiteral("Failed to restore pre-import molecule snapshot");
        return false;
    }

    auto restoreOk = std::make_shared<bool>(false);
    EditCommand cmd;
    cmd.affectsChemistry = true;
    cmd.biopolymerAuthoritative = true;
    // Molecule snapshot bytes are added from the pending count in executeCommand.
    cmd.estimatedBytes = 256 + beforeBio->estimatedBytes() + afterBio->estimatedBytes();
    cmd.execute = [this, afterMol, afterBio, beforeMol, beforeBio, restoreOk]() {
        *restoreOk = m_molecule.restore(*afterMol);
        if (!*restoreOk) {
            m_molecule.restore(*beforeMol);
            setBiopolymerStateAuthoritative(*beforeBio);
            return;
        }
        setBiopolymerStateAuthoritative(*afterBio);
        m_annotationLinks.clear();
        m_selection.clear();
    };
    cmd.invert = [this, beforeMol, beforeBio, beforeLinks]() {
        m_molecule.restore(*beforeMol);
        setBiopolymerStateAuthoritative(*beforeBio);
        m_annotationLinks = beforeLinks;
        m_selection.clear();
    };
    cmd.changed = [restoreOk]() { return *restoreOk; };
    snapTx.commit();
    executeCommand(std::move(cmd));
    if (!*restoreOk) {
        if (outError) *outError = QStringLiteral("Failed to apply imported molecule snapshot");
        return false;
    }
    return true;
}

bool DocumentState::importBiopolymerReplace(const QString& text,
                                            const QString& format,
                                            const ImportOptions& options,
                                            QString* outError) {
    BiopolymerImportSession session;
    session.setOptions(options);
    session.setSourceText(text);
    if (!format.trimmed().isEmpty()) {
        const ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) session.setFormat(fmt);
    }
    const ParseResult pr = session.parse();
    if (!pr.success || !session.canCommit()) {
        if (outError) {
            const auto blocking = session.blockingIssues();
            *outError = !blocking.isEmpty() ? blocking.first().toString() : pr.errorMessage;
        }
        return false;
    }
    return importBiopolymerReplace(session, outError);
}

BiopolymerWorkspace* DocumentState::bioWorkspace() {
    return m_bioWorkspace;
}

const BiopolymerWorkspace* DocumentState::bioWorkspace() const {
    return m_bioWorkspace;
}

void DocumentState::setBioWorkspace(BiopolymerWorkspace* workspace) {
    if (m_bioWorkspace == workspace) return;
    // Clean up existing workspace
    if (m_bioWorkspace) {
        delete m_bioWorkspace;
    }
    m_bioWorkspace = workspace;
}

bool DocumentState::hasBiopolymerData() const {
    return m_biopolymerState.hasBiopolymerData();
}

bool DocumentState::isBiopolymerValid() const {
    return m_biopolymerState.isFullyValid();
}

QList<QString> DocumentState::biopolymerValidationIssues() const {
    return m_biopolymerState.allValidationIssues();
}

void DocumentState::changeAtomLabel(AtomId id, const QString& newLabel) {
    EditableMolecule& mol = m_molecule;
    const QString trimmed = newLabel.trimmed();
    if (trimmed.isEmpty()) return;
    const bool hadOldQuery = mol.hasAtomQueryList(id);
    const QString oldLabel = mol.atomSymbol(id);
    if (oldLabel.isEmpty() || (!hadOldQuery && oldLabel == trimmed)) return;
    // Taken before the trial change below: a label change drops the cis/trans mark of a
    // neighbouring double bond, and setting the old label again does not bring it back.
    // A refused label records no command, so its snapshot bytes must not stay pending.
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const bool accepted = mol.setAtomLabel(id, trimmed);
    // Revert immediate validation mutation before recording via executeCommand. A refused label
    // can also have changed something on the way, and there is no undo step for it.
    mol.restore(*before);
    if (!accepted) return;
    EditCommand cmd;
    cmd.execute = [&mol, id, trimmed]() { mol.setAtomLabel(id, trimmed); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    snapTx.commit();
    executeCommand(std::move(cmd));
}

void DocumentState::setAtomMapping(AtomId id, int mappingNumber) {
    EditableMolecule& mol = m_molecule;
    int oldAam = mol.atomAAM(id);
    if (oldAam == mappingNumber) return; // guarded, matches real JS
    EditCommand cmd;
    cmd.execute = [&mol, id, mappingNumber]() { mol.setAtomAAM(id, mappingNumber); };
    cmd.invert = [&mol, id, oldAam]() { mol.setAtomAAM(id, oldAam); };
    executeCommand(std::move(cmd));
}

void DocumentState::changeAtomCharge(AtomId id, int newCharge) {
    newCharge = std::max(-3, std::min(3, newCharge));
    EditableMolecule& mol = m_molecule;
    int oldCharge = mol.atomCharge(id);
    if (oldCharge == newCharge) return; // guarded, matches real JS
    EditCommand cmd;
    cmd.execute = [&mol, id, newCharge]() { mol.setAtomCharge(id, newCharge); };
    cmd.invert = [&mol, id, oldCharge]() { mol.setAtomCharge(id, oldCharge); };
    executeCommand(std::move(cmd));
}

void DocumentState::setAttachmentPoint(AtomId id, int order) {
    EditableMolecule& mol = m_molecule;
    if (mol.atomAttachmentOrder(id) == order) return;
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // setting it reloads the structure
    EditCommand cmd;
    cmd.execute = [&mol, id, order]() { mol.setAtomAttachmentOrder(id, order); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::changeAtomIsotope(AtomId id, int isotope) {
    isotope = std::max(0, isotope);
    EditableMolecule& mol = m_molecule;
    if (mol.hasAtomQueryList(id)) return; // a list atom has no isotope (see setAtomQueryListFromNumbers)
    int oldIsotope = mol.atomIsotope(id);
    if (oldIsotope == isotope) return;
    EditCommand cmd;
    cmd.execute = [&mol, id, isotope]() { mol.setAtomIsotope(id, isotope); };
    cmd.invert = [&mol, id, oldIsotope]() { mol.setAtomIsotope(id, oldIsotope); };
    executeCommand(std::move(cmd));
}

void DocumentState::changeAtomRadical(AtomId id, int radical) {
    // No clamp: unlike charge (-3..3, a real formal-charge range) or isotope
    // (>=0), radical is Indigo's own enum (INDIGO_SINGLET=101/DOUBLET=102/
    // TRIPLET=103, plus 0 for none) -- an [0,3] clamp here (MDL molfile RAD
    // code range, a different, incompatible encoding) would silently
    // truncate every real radical value before it ever reaches
    // EditableMolecule::setAtomRadical, which passes the value straight to
    // indigoSetRadical unmodified (Task 1).
    EditableMolecule& mol = m_molecule;
    if (mol.hasAtomQueryList(id)) return; // a list atom has no radical
    int oldRadical = mol.atomRadical(id);
    if (oldRadical == radical) return;
    EditCommand cmd;
    cmd.execute = [&mol, id, radical]() { mol.setAtomRadical(id, radical); };
    cmd.invert = [&mol, id, oldRadical]() { mol.setAtomRadical(id, oldRadical); };
    executeCommand(std::move(cmd));
}

void DocumentState::changeAtomValence(AtomId id, int valence) {
    EditableMolecule& mol = m_molecule;
    if (mol.hasAtomQueryList(id)) return; // a list atom has no explicit valence
    int oldValence = mol.atomExplicitValence(id);
    if (oldValence == std::max(-1, valence)) return; // any negative value means "not set"
    EditCommand cmd;
    cmd.execute = [&mol, id, valence]() { mol.setAtomExplicitValence(id, valence); };
    cmd.invert = [&mol, id, oldValence]() { mol.setAtomExplicitValence(id, oldValence); };
    executeCommand(std::move(cmd));
}

DocumentState::AtomProperties DocumentState::atomProperties(AtomId id) const {
    AtomProperties props;
    props.label = m_molecule.atomSymbol(id);
    props.charge = m_molecule.atomCharge(id);
    props.isotope = m_molecule.atomIsotope(id);
    props.radical = m_molecule.atomRadical(id);
    props.explicitValence = m_molecule.atomExplicitValence(id);
    return props;
}

void DocumentState::changeBondOrder(BondId id, int newOrder) {
    EditableMolecule& mol = m_molecule;
    int oldOrder = mol.bondOrder(id);
    if (oldOrder == newOrder) return; // guarded, matches real JS's changeBondType
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, id, newOrder]() { mol.setBondOrderValue(id, newOrder); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::changeBondTypeAndStereo(BondId id, int newOrder, int newStereo) {
    EditableMolecule& mol = m_molecule;
    int oldOrder = mol.bondOrder(id);
    EditableMolecule::Direction oldDirection = mol.bondStereoDirectionEnum(id);

    EditableMolecule::Direction newDirection;
    switch (newStereo) {
        case 1: newDirection = EditableMolecule::Direction::Up; break;
        case 6: newDirection = EditableMolecule::Direction::Down; break;
        case 4: newDirection = EditableMolecule::Direction::Either; break;
        default: newDirection = EditableMolecule::Direction::None; break;
    }

    if (oldOrder == newOrder && oldDirection == newDirection) return; // matches real changeBondType's combined guard

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, id, newOrder, newDirection]() {
        mol.setBondOrderValue(id, newOrder);
        mol.setBondStereo(id, newDirection); // no-op if newOrder != 1, matching setBondStereo's own guard
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::setBondStereo(BondId id, EditableMolecule::Direction direction) {
    EditableMolecule& mol = m_molecule;
    if (mol.bondOrder(id) != 1) return; // invalid id or non-single bond: no history entry
    EditableMolecule::Direction oldDirection = mol.bondStereoDirectionEnum(id);
    if (oldDirection == direction) return; // guarded, matches changeAtomCharge/changeBondOrder
    // Undo restores a snapshot. Reversing the single change is not exact: it can lose a center's
    // ABS/AND/OR type, a cis/trans mark, or the bond orders of a ring that was fused onto.
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    EditCommand cmd;
    cmd.execute = [&mol, id, direction]() { mol.setBondStereo(id, direction); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::setAtomQueryList(AtomId id, const QString& labelsCsv, bool notList) {
    EditableMolecule& mol = m_molecule;
    if (mol.atomSymbol(id).isEmpty()) return;
    EditableMolecule::PendingSnapshotTransaction snapTx(mol); // refused/no-op lists record no command
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see changeAtomLabel
    const bool hadList = mol.hasAtomQueryList(id), oldNotList = mol.atomQueryListIsNotList(id);
    const QList<int> oldNumbers = mol.atomQueryListNumbers(id);
    const bool accepted = mol.setAtomQueryList(id, labelsCsv, notList);
    const bool same = hadList && mol.atomQueryListIsNotList(id) == oldNotList && mol.atomQueryListNumbers(id) == oldNumbers;
    mol.restore(*before);
    if (!accepted || same) return;
    EditCommand cmd;
    cmd.execute = [&mol, id, labelsCsv, notList]() { mol.setAtomQueryList(id, labelsCsv, notList); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    snapTx.commit();
    executeCommand(std::move(cmd));
}

void DocumentState::clearAtomQueryList(AtomId id, const QString& fallbackLabel) {
    EditableMolecule& mol = m_molecule;
    if (!mol.hasAtomQueryList(id)) return;
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, id, fallbackLabel]() { mol.clearAtomQueryList(id, fallbackLabel); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

// A flip mirrors the drawing, so wedge and hash bonds that lie fully inside the selection are
// swapped too; otherwise the mirrored picture would describe the opposite enantiomer.
void DocumentState::applyDiscreteTransform(DiscreteTransform mode) {
    EditableMolecule& mol = m_molecule;

    // Atoms only, exactly like the real transformSelection.
    struct SavedPos { AtomId id; double x, y; };
    QList<SavedPos> oldPos;
    double cx = 0, cy = 0;
    const QSet<AtomId> selected = selectedAtomsWithGroupMembers();
    for (AtomId id : selected) {
        double x = 0, y = 0;
        if (!mol.atomPos(id, x, y)) continue;
        oldPos.append({id, x, y});
        cx += x; cy += y;
    }
    if (oldPos.size() < 2) return;   // matches the real ids.length < 2 guard
    cx /= oldPos.size();
    cy /= oldPos.size();

    QList<QPair<BondId, EditableMolecule::Direction>> swappedWedges;
    if (mode == DiscreteTransform::FlipH || mode == DiscreteTransform::FlipV) {
        for (BondId bid : mol.bondIds()) {
            const EditableMolecule::Direction dir = mol.bondStereoDirectionEnum(bid);
            if (dir != EditableMolecule::Direction::Up && dir != EditableMolecule::Direction::Down) continue;
            AtomId a = -1, b = -1;
            if (!mol.bondEndpoints(bid, a, b) || !selected.contains(a) || !selected.contains(b)) continue;
            swappedWedges.append({bid, dir == EditableMolecule::Direction::Up ? EditableMolecule::Direction::Down
                                                                              : EditableMolecule::Direction::Up});
        }
    }
    QList<SavedPos> newPos;
    bool moves = false;
    for (const SavedPos& p : oldPos) {
        double nx = p.x, ny = p.y;
        switch (mode) {
            case DiscreteTransform::RotateCW:  nx = cx + (p.y - cy); ny = cy - (p.x - cx); break;
            case DiscreteTransform::RotateCCW: nx = cx - (p.y - cy); ny = cy + (p.x - cx); break;
            case DiscreteTransform::FlipH:     nx = 2 * cx - p.x;    ny = p.y;             break;
            case DiscreteTransform::FlipV:     nx = p.x;             ny = 2 * cy - p.y;    break;
        }
        newPos.append({p.id, nx, ny});
        moves = moves || isMove(nx - p.x, ny - p.y);
    }
    if (!moves && swappedWedges.isEmpty()) return; // for example a horizontal chain of two atoms flipped vertically
    auto before = swappedWedges.isEmpty() ? nullptr : std::make_shared<MoleculeSnapshot>(mol.snapshot());

    EditCommand cmd;
    cmd.execute = [&mol, newPos, swappedWedges]() {
        for (const SavedPos& p : newPos) mol.setAtomPos(p.id, p.x, p.y);
        // After the move: setBondStereos re-reads the stereocenters from the new coordinates.
        if (!swappedWedges.isEmpty()) mol.setBondStereos(swappedWedges);
    };
    cmd.invert = [&mol, oldPos, before]() {
        if (before) { mol.restore(*before); return; }
        for (const SavedPos& p : oldPos) mol.setAtomPos(p.id, p.x, p.y);
    };
    executeCommand(std::move(cmd));
}

void DocumentState::rotateSelection90CW()      { applyDiscreteTransform(DiscreteTransform::RotateCW); }
void DocumentState::rotateSelection90CCW()     { applyDiscreteTransform(DiscreteTransform::RotateCCW); }
void DocumentState::flipSelectionHorizontal()  { applyDiscreteTransform(DiscreteTransform::FlipH); }
void DocumentState::flipSelectionVertical()    { applyDiscreteTransform(DiscreteTransform::FlipV); }

void DocumentState::moveImage(ImageId id, double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    EditableMolecule& mol = m_molecule;
    double x = 0, y = 0, w = 0, h = 0;
    if (!mol.imageRect(id, x, y, w, h)) return;   // matches the real `if (!img) return`

    double nx = x + dx;
    double ny = y + dy;
    if (w <= kPlaceMaxX - kPlaceMinX) nx = std::clamp(nx, kPlaceMinX, kPlaceMaxX - w);
    if (h <= kPlaceMaxY - kPlaceMinY) ny = std::clamp(ny, kPlaceMinY, kPlaceMaxY - h);
    if (!std::isfinite(nx) || !std::isfinite(ny) || (nx == x && ny == y)) return;

    EditCommand cmd;
    cmd.execute = [&mol, id, nx, ny, w, h]() {
        mol.setImageRect(id, nx, ny, w, h);
    };
    cmd.invert = [&mol, id, x, y, w, h]() {
        mol.setImageRect(id, x, y, w, h);
    };
    executeCommand(std::move(cmd));
}

void DocumentState::resizeImage(ImageId id, double scaleFactor) {
    double x = 0, y = 0, w = 0, h = 0;
    if (!m_molecule.imageRect(id, x, y, w, h)) return;
    resizeImage(id, scaleFactor, x + w * 0.5, y + h * 0.5);
}

void DocumentState::resizeImage(ImageId id, double scaleFactor, double anchorX, double anchorY) {
    // DELIBERATE ADDITION, not in the real JS: a zero or non-finite factor would
    // permanently corrupt the image's stored size. ImageRef holds plain doubles
    // with no validation of its own.
    if (!std::isfinite(scaleFactor) || scaleFactor <= 0.0 ||
        !std::isfinite(anchorX) || !std::isfinite(anchorY) ||
        std::abs(scaleFactor - 1.0) < 1e-9) return;

    EditableMolecule& mol = m_molecule;
    double x = 0, y = 0, w = 0, h = 0;
    if (!mol.imageRect(id, x, y, w, h)) return;

    const double nx = anchorX + (x - anchorX) * scaleFactor;
    const double ny = anchorY + (y - anchorY) * scaleFactor;
    const double nw = w * scaleFactor;
    const double nh = h * scaleFactor;
    if (!std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nw) || !std::isfinite(nh)) return;
    if (nw < 0.05 || nh < 0.05) return;
    if (nx < kPlaceMinX || nx + nw > kPlaceMaxX || ny < kPlaceMinY || ny + nh > kPlaceMaxY) return;

    EditCommand cmd;
    cmd.execute = [&mol, id, nx, ny, nw, nh]() {
        mol.setImageRect(id, nx, ny, nw, nh);
    };
    cmd.invert = [&mol, id, x, y, w, h]() {
        mol.setImageRect(id, x, y, w, h);
    };
    executeCommand(std::move(cmd));
}

ImageId DocumentState::addImage(const QByteArray& pngData, double cx, double cy, double halfW, double halfH) {
    if (pngData.isEmpty() || !std::isfinite(cx) || !std::isfinite(cy) ||
        !std::isfinite(halfW) || !std::isfinite(halfH) || halfW <= 0.0 || halfH <= 0.0) return -1;
    const double clampedCx = std::clamp(cx, kPlaceMinX, kPlaceMaxX);
    const double clampedCy = std::clamp(cy, kPlaceMinY, kPlaceMaxY);

    auto idBox = std::make_shared<ImageId>(-1);
    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    // Counted as a shared payload: later snapshots of the document hold this same buffer.
    cmd.retainedPayloads.addBytes(pngData);
    cmd.execute = [&mol, idBox, pngData, clampedCx, clampedCy, halfW, halfH]() {
        *idBox = mol.addImage(clampedCx, clampedCy, halfW, halfH, pngData);
    };
    cmd.invert = [&mol, idBox]() { mol.removeImage(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

void DocumentState::deleteImage(ImageId id) {
    EditableMolecule& mol = m_molecule;
    double x = 0, y = 0, w = 0, h = 0; QByteArray png;
    if (!mol.imageData(id, x, y, w, h, png)) return;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see deleteAtom
    EditCommand cmd;
    cmd.execute = [&mol, id]() { mol.removeImage(id); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

static QString defaultArrowModeForStyle(DrawingStyle::ArrowHeadStyle style) {
    switch (style) {
        case DrawingStyle::ArrowHeadStyle::Open: return QStringLiteral("hollow-triangle");
        case DrawingStyle::ArrowHeadStyle::Angled: return QStringLiteral("open-angle");
        case DrawingStyle::ArrowHeadStyle::Filled:
        default: return QStringLiteral("filled-triangle");
    }
}

RxnArrowId DocumentState::addRxnArrow(double cx, double cy, const QString& mode) {
    if (!std::isfinite(cx) || !std::isfinite(cy)) return -1;
    const double x1 = std::clamp(cx, kPlaceMinX, kPlaceMaxX);
    const double y1 = std::clamp(cy, kPlaceMinY, kPlaceMaxY);
    auto idBox = std::make_shared<RxnArrowId>(-1);
    EditableMolecule& mol = m_molecule;
    const double x2 = std::clamp(x1 + m_drawingStyle.bondLength * 2.5, kPlaceMinX, kPlaceMaxX);
    const double y2 = y1;
    const QString effMode = mode.isEmpty() ? defaultArrowModeForStyle(m_drawingStyle.arrowHeadStyle) : mode;

    EditCommand cmd;
    cmd.execute = [&mol, idBox, x1, y1, x2, y2, effMode]() {
        *idBox = mol.addRxnArrow(x1, y1, x2, y2);
        if (effMode != QStringLiteral("filled-triangle")) mol.setRxnArrowMode(*idBox, effMode);
        if (effMode == QStringLiteral("curved-mechanism")) {
            const double ctrlX = (x1 + x2) * 0.5;
            const double ctrlY = std::clamp(y1 - (x2 - x1) * 0.38, kPlaceMinY, kPlaceMaxY);
            mol.setRxnArrowCurvature(*idBox, ctrlX, ctrlY);
        }
    };
    cmd.invert = [&mol, idBox]() { mol.removeRxnArrow(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

RxnArrowId DocumentState::addCurvedArrow(double x1, double y1, double ctrlX, double ctrlY, double x2, double y2) {
    if (!std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(ctrlX) ||
        !std::isfinite(ctrlY) || !std::isfinite(x2) || !std::isfinite(y2)) return -1;
    const double cx1 = std::clamp(x1, kPlaceMinX, kPlaceMaxX);
    const double cy1 = std::clamp(y1, kPlaceMinY, kPlaceMaxY);
    const double cctrlX = std::clamp(ctrlX, kPlaceMinX, kPlaceMaxX);
    const double cctrlY = std::clamp(ctrlY, kPlaceMinY, kPlaceMaxY);
    const double cx2 = std::clamp(x2, kPlaceMinX, kPlaceMaxX);
    const double cy2 = std::clamp(y2, kPlaceMinY, kPlaceMaxY);
    auto idBox = std::make_shared<RxnArrowId>(-1);
    EditableMolecule& mol = m_molecule;

    EditCommand cmd;
    cmd.execute = [&mol, idBox, cx1, cy1, cctrlX, cctrlY, cx2, cy2]() {
        *idBox = mol.addRxnArrow(cx1, cy1, cx2, cy2);
        mol.setRxnArrowMode(*idBox, QStringLiteral("curved-mechanism"));
        mol.setRxnArrowCurvature(*idBox, cctrlX, cctrlY);
    };
    cmd.invert = [&mol, idBox]() { mol.removeRxnArrow(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

void DocumentState::setRxnArrowMode(RxnArrowId id, const QString& newMode) {
    EditableMolecule& mol = m_molecule;
    QString oldMode = mol.rxnArrowMode(id);
    if (!mol.rxnArrowIds().contains(id) || oldMode == newMode) return;

    EditCommand cmd;
    cmd.execute = [&mol, id, newMode]() { mol.setRxnArrowMode(id, newMode); };
    cmd.invert = [&mol, id, oldMode]() { mol.setRxnArrowMode(id, oldMode); };
    executeCommand(std::move(cmd));
}

void DocumentState::setRxnArrowConditions(RxnArrowId id, const QString& above, const QString& below) {
    EditableMolecule& mol = m_molecule;
    if (!mol.rxnArrowIds().contains(id)) return;
    QString oldAbove = mol.rxnArrowConditionsAbove(id);
    QString oldBelow = mol.rxnArrowConditionsBelow(id);
    if (oldAbove == above && oldBelow == below) return;

    EditCommand cmd;
    cmd.execute = [&mol, id, above, below]() { mol.setRxnArrowConditions(id, above, below); };
    cmd.invert = [&mol, id, oldAbove, oldBelow]() { mol.setRxnArrowConditions(id, oldAbove, oldBelow); };
    executeCommand(std::move(cmd));
}

void DocumentState::deleteRxnArrow(RxnArrowId id) {
    EditableMolecule& mol = m_molecule;
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    if (!mol.rxnArrowEndpoints(id, x1, y1, x2, y2)) return;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see deleteAtom
    EditCommand cmd;
    cmd.execute = [&mol, id]() { mol.removeRxnArrow(id); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

RxnPlusId DocumentState::addRxnPlus(double cx, double cy) {
    if (!std::isfinite(cx) || !std::isfinite(cy)) return -1;
    const double clampedX = std::clamp(cx, kPlaceMinX, kPlaceMaxX);
    const double clampedY = std::clamp(cy, kPlaceMinY, kPlaceMaxY);
    auto idBox = std::make_shared<RxnPlusId>(-1);
    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.execute = [&mol, idBox, clampedX, clampedY]() { *idBox = mol.addRxnPlus(clampedX, clampedY); };
    cmd.invert = [&mol, idBox]() { mol.removeRxnPlus(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

void DocumentState::deleteRxnPlus(RxnPlusId id) {
    EditableMolecule& mol = m_molecule;
    double x = 0, y = 0;
    if (!mol.rxnPlusPos(id, x, y)) return;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see deleteAtom
    EditCommand cmd;
    cmd.execute = [&mol, id]() { mol.removeRxnPlus(id); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

MultitailArrowId DocumentState::addMultitailArrow(double cx, double cy) {
    if (!std::isfinite(cx) || !std::isfinite(cy)) return -1;
    const double headX = std::clamp(cx + getMultitailHeadOffsetX(), kPlaceMinX, kPlaceMaxX);
    const double headY = std::clamp(cy, kPlaceMinY, kPlaceMaxY);

    auto idBox = std::make_shared<MultitailArrowId>(-1);
    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.execute = [&mol, idBox, headX, headY]() {
        *idBox = mol.addMultitailArrow(QList<double>{headX, headY});
    };
    cmd.invert = [&mol, idBox]() { mol.removeMultitailArrow(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

void DocumentState::deleteMultitailArrow(MultitailArrowId id) {
    EditableMolecule& mol = m_molecule;
    if (mol.multitailArrowPoints(id).isEmpty()) return;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see deleteAtom
    EditCommand cmd;
    cmd.execute = [&mol, id]() { mol.removeMultitailArrow(id); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::addMultitailArrowTail(MultitailArrowId id) {
    EditableMolecule& mol = m_molecule;
    QList<double> pts = mol.multitailArrowPoints(id);
    if (pts.size() < 2) return;

    double headX = pts[0], headY = pts[1];
    QList<double> allY;
    allY.append(headY);
    allY.append(headY + getMultitailHeight());
    for (int i = 3; i < pts.size(); i += 2) allY.append(pts[i]);
    std::sort(allY.begin(), allY.end());

    double maxGap = 0.0, gapY = allY.first();
    for (int i = 1; i < allY.size(); ++i) {
        double gap = allY[i] - allY[i - 1];
        if (gap > maxGap) { maxGap = gap; gapY = (allY[i] + allY[i - 1]) / 2.0; }
    }

    double tailX = headX - getMultitailTailInset();
    QList<double> newPts = pts;
    newPts.append(tailX);
    newPts.append(gapY);

    EditCommand cmd;
    cmd.execute = [&mol, id, newPts]() { mol.setMultitailArrowPoints(id, newPts); };
    cmd.invert = [&mol, id, pts]() { mol.setMultitailArrowPoints(id, pts); };
    executeCommand(std::move(cmd));
}

void DocumentState::setStereoFlags(const QString& type, int groupId) {
    EditableMolecule& mol = m_molecule;
    QString newType = type.isEmpty() ? QStringLiteral("abs") : type;
    int newGroupId = groupId;
    QString oldType = mol.stereoFlagsType();
    int oldGroupId = mol.stereoFlagsGroupId();
    if (oldType == newType && oldGroupId == newGroupId) return;

    EditCommand cmd;
    cmd.execute = [&mol, newType, newGroupId]() { mol.setStereoFlagsDocument(newType, newGroupId); };
    cmd.invert = [&mol, oldType, oldGroupId]() { mol.setStereoFlagsDocument(oldType, oldGroupId); };
    executeCommand(std::move(cmd));
}

bool DocumentState::invertStereo() {
    EditableMolecule& mol = m_molecule;
    const bool hasSel = !m_selection.atoms.isEmpty() || !m_selection.bonds.isEmpty();
    const QSet<AtomId> selAtoms = selectedAtomsWithGroupMembers();

    QList<QPair<BondId, EditableMolecule::Direction>> changes;
    const auto collect = [&](bool bondFallback) {
        for (BondId bid : mol.bondIds()) {
            if (mol.bondOrder(bid) != 1) continue;
            const EditableMolecule::Direction dir = mol.bondStereoDirectionEnum(bid);
            if (dir != EditableMolecule::Direction::Up && dir != EditableMolecule::Direction::Down) continue;
            AtomId a = -1, b = -1;
            if (!mol.bondEndpoints(bid, a, b)) continue;
            bool include = false;
            if (!hasSel) include = true;
            else if (bondFallback) include = m_selection.bonds.contains(bid);
            else if (selAtoms.contains(a)) include = true;
            else if (selAtoms.isEmpty() && m_selection.bonds.contains(bid)) include = true;
            if (!include) continue;
            const auto flipped = (dir == EditableMolecule::Direction::Up)
                ? EditableMolecule::Direction::Down
                : EditableMolecule::Direction::Up;
            changes.append({bid, flipped});
        }
    };

    collect(false);
    if (hasSel && changes.isEmpty() && !m_selection.bonds.isEmpty()) {
        collect(true);
    }
    if (changes.isEmpty()) return false;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    EditCommand cmd;
    cmd.execute = [&mol, changes]() { mol.setBondStereos(changes); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
    return true;
}

bool DocumentState::assignStereoGroup(const QString& groupKind, int groupNumber) {
    EditableMolecule& mol = m_molecule;
    const QString kind = groupKind.trimmed().toLower();
    int newType = 0;
    if (kind == QLatin1String("abs")) newType = 1;       // INDIGO_ABS
    else if (kind == QLatin1String("or")) newType = 2;   // INDIGO_OR
    else if (kind == QLatin1String("and")) newType = 3;  // INDIGO_AND
    else return false;

    const int grp = (newType == 1) ? 0 : std::max(1, groupNumber);
    const bool hasSel = !m_selection.atoms.isEmpty() || !m_selection.bonds.isEmpty();
    QList<AtomId> candidates;
    if (hasSel) {
        const QSet<AtomId> selSet = StructureScope::selectionAtoms(mol, m_selection);
        candidates = selSet.values();
        std::sort(candidates.begin(), candidates.end());
    } else {
        candidates = mol.atomIds();
        std::sort(candidates.begin(), candidates.end());
    }

    struct SavedStereoGroup {
        AtomId id;
        int oldType;
        int oldGroup;
    };
    QList<SavedStereoGroup> targets;
    bool anyChanged = false;
    for (AtomId id : candidates) {
        const int curT = mol.stereocenterType(id);
        if (curT != 1 && curT != 2 && curT != 3) continue;
        const int curG = mol.stereocenterGroup(id);
        targets.append({id, curT, curG});
        if (curT != newType || (newType != 1 && curG != grp)) anyChanged = true;
    }
    if (targets.isEmpty()) return false;
    if (!anyChanged) return true;

    // A refused group change records no command, so its snapshot bytes must not stay pending.
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    for (const SavedStereoGroup& t : targets) {
        if (!mol.setStereocenterGroup(t.id, newType, grp)) {
            mol.restore(*before);
            return false;
        }
    }
    auto after = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*before);
    EditCommand cmd;
    cmd.execute = [&mol, after]() {
        mol.restore(*after);
    };
    cmd.invert = [&mol, before]() {
        mol.restore(*before);
    };
    snapTx.commit();
    executeCommand(std::move(cmd));
    return true;
}

bool DocumentState::addRGroup(int rgroupNumber) {
    EditableMolecule& mol = m_molecule;
    if (mol.rgroupNumbers().contains(rgroupNumber)) return false;

    EditCommand cmd;
    cmd.execute = [&mol, rgroupNumber]() { mol.addRGroupEntry(rgroupNumber); };
    cmd.invert = [&mol, rgroupNumber]() { mol.removeRGroupEntry(rgroupNumber); };
    executeCommand(std::move(cmd));
    return true;
}

bool DocumentState::deleteRGroup(int rgroupNumber) {
    EditableMolecule& mol = m_molecule;
    if (!mol.rgroupNumbers().contains(rgroupNumber)) return false;

    QString range; bool resth = false; int ifthen = 0;
    mol.rgroupLogic(rgroupNumber, range, resth, ifthen);
    QList<int> fragIds = mol.rgroupFragmentIds(rgroupNumber);

    EditCommand cmd;
    cmd.execute = [&mol, rgroupNumber]() { mol.removeRGroupEntry(rgroupNumber); };
    cmd.invert = [&mol, rgroupNumber, range, resth, ifthen, fragIds]() {
        mol.addRGroupEntry(rgroupNumber);
        mol.setRGroupLogic(rgroupNumber, range, resth, ifthen);
        for (int fid : fragIds) mol.addRGroupFragment(rgroupNumber, fid);
    };
    executeCommand(std::move(cmd));
    return true;
}

void DocumentState::setRGroupLogic(int rgroupNumber, const QString& range, bool resth, int ifthen) {
    EditableMolecule& mol = m_molecule;
    QString oldRange; bool oldResth = false; int oldIfthen = 0;
    if (!mol.rgroupLogic(rgroupNumber, oldRange, oldResth, oldIfthen)) return;
    if (oldRange == range && oldResth == resth && oldIfthen == ifthen) return;

    EditCommand cmd;
    cmd.execute = [&mol, rgroupNumber, range, resth, ifthen]() { mol.setRGroupLogic(rgroupNumber, range, resth, ifthen); };
    cmd.invert = [&mol, rgroupNumber, oldRange, oldResth, oldIfthen]() {
        mol.setRGroupLogic(rgroupNumber, oldRange, oldResth, oldIfthen);
    };
    executeCommand(std::move(cmd));
}

void DocumentState::addRGroupMember(int rgroupNumber) {
    EditableMolecule& mol = m_molecule;
    if (!mol.rgroupNumbers().contains(rgroupNumber)) return;

    QList<int> existing = mol.rgroupFragmentIds(rgroupNumber);
    QList<int> newFragIds;
    for (AtomId aid : m_selection.atoms) {
        int fragId = mol.atomFragmentIndex(aid);
        if (fragId >= 0 && !existing.contains(fragId) && !newFragIds.contains(fragId)) {
            newFragIds.append(fragId);
        }
    }
    if (newFragIds.isEmpty()) return;

    EditCommand cmd;
    cmd.execute = [&mol, rgroupNumber, newFragIds]() {
        for (int fid : newFragIds) mol.addRGroupFragment(rgroupNumber, fid);
    };
    cmd.invert = [&mol, rgroupNumber, newFragIds]() {
        for (int fid : newFragIds) mol.removeRGroupFragment(rgroupNumber, fid);
    };
    executeCommand(std::move(cmd));
}

void DocumentState::removeRGroupMember(int rgroupNumber, int fragId) {
    EditableMolecule& mol = m_molecule;
    if (!mol.rgroupFragmentIds(rgroupNumber).contains(fragId)) return;

    EditCommand cmd;
    cmd.execute = [&mol, rgroupNumber, fragId]() { mol.removeRGroupFragment(rgroupNumber, fragId); };
    cmd.invert = [&mol, rgroupNumber, fragId]() { mol.addRGroupFragment(rgroupNumber, fragId); };
    executeCommand(std::move(cmd));
}

static bool docTextAnnotationEquals(const TextAnnotation& a, const TextAnnotation& b) {
    return a.content == b.content &&
           a.bold == b.bold &&
           a.italic == b.italic &&
           a.underline == b.underline &&
           a.fontFamily == b.fontFamily &&
           std::abs(a.fontSize - b.fontSize) < 1e-9 &&
           a.color == b.color &&
           a.align == b.align;
}

TextId DocumentState::addText(const QString& plainStr, double x, double y, bool bold, bool italic) {
    TextAnnotation ann;
    ann.x = x;
    ann.y = y;
    ann.content = plainStr;
    ann.bold = bold;
    ann.italic = italic;
    return addText(ann);
}

TextId DocumentState::addText(const TextAnnotation& ann) {
    if (ann.content.trimmed().isEmpty() || !std::isfinite(ann.x) || !std::isfinite(ann.y)) return -1;
    TextAnnotation clean = ann;
    clean.x = std::clamp(ann.x, kPlaceMinX, kPlaceMaxX);
    clean.y = std::clamp(ann.y, kPlaceMinY, kPlaceMaxY);

    auto idBox = std::make_shared<TextId>(-1);
    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.execute = [&mol, idBox, clean]() {
        *idBox = mol.addTextAnnotation(clean);
    };
    cmd.invert = [&mol, idBox]() { mol.removeTextAnnotation(*idBox); };
    executeCommand(std::move(cmd));
    return *idBox;
}

void DocumentState::updateText(TextId id, const QString& plainStr, bool bold, bool italic) {
    TextAnnotation cur;
    if (!m_molecule.textAnnotation(id, cur)) return;
    cur.content = plainStr;
    cur.bold = bold;
    cur.italic = italic;
    updateText(id, cur);
}

static void normalizeDocTextAnnotationFields(TextAnnotation& ann) {
    if (!std::isfinite(ann.fontSize) || ann.fontSize <= 0.0) {
        ann.fontSize = 0.0;
    } else {
        ann.fontSize = std::clamp(ann.fontSize, 4.0, 144.0);
    }
    if (ann.align != QLatin1String("center") && ann.align != QLatin1String("right")) {
        ann.align = QStringLiteral("left");
    }
    ann.fontFamily = ann.fontFamily.trimmed();
    ann.color = ann.color.trimmed();
    if (!ann.color.isEmpty() && !QColor::isValidColorName(ann.color)) {
        ann.color.clear();
    }
}

void DocumentState::updateText(TextId id, const TextAnnotation& updated) {
    EditableMolecule& mol = m_molecule;
    TextAnnotation oldAnn;
    if (!mol.textAnnotation(id, oldAnn)) return;
    normalizeDocTextAnnotationFields(oldAnn);
    TextAnnotation nextAnn = updated;
    nextAnn.x = oldAnn.x;
    nextAnn.y = oldAnn.y;
    normalizeDocTextAnnotationFields(nextAnn);
    if (docTextAnnotationEquals(oldAnn, nextAnn)) return;

    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.execute = [&mol, id, nextAnn]() { mol.setTextAnnotation(id, nextAnn); };
    cmd.invert = [&mol, id, oldAnn]() { mol.setTextAnnotation(id, oldAnn); };
    executeCommand(std::move(cmd));
}

void DocumentState::setTextStyle(TextId id, const QVariantMap& patch) {
    if (patch.isEmpty()) return;
    TextAnnotation cur;
    if (!m_molecule.textAnnotation(id, cur)) return;
    if (patch.contains(QStringLiteral("bold"))) cur.bold = patch.value(QStringLiteral("bold")).toBool();
    if (patch.contains(QStringLiteral("italic"))) cur.italic = patch.value(QStringLiteral("italic")).toBool();
    if (patch.contains(QStringLiteral("underline"))) cur.underline = patch.value(QStringLiteral("underline")).toBool();
    if (patch.contains(QStringLiteral("fontFamily"))) cur.fontFamily = patch.value(QStringLiteral("fontFamily")).toString();
    if (patch.contains(QStringLiteral("fontSize"))) cur.fontSize = patch.value(QStringLiteral("fontSize")).toDouble();
    if (patch.contains(QStringLiteral("color"))) cur.color = patch.value(QStringLiteral("color")).toString();
    if (patch.contains(QStringLiteral("align"))) cur.align = patch.value(QStringLiteral("align")).toString();
    updateText(id, cur);
}

void DocumentState::moveText(TextId id, double x, double y) {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    EditableMolecule& mol = m_molecule;
    double oldX = 0, oldY = 0; QString content; bool bold = false, italic = false;
    if (!mol.textAnnotationContent(id, oldX, oldY, content, bold, italic)) return;
    const double cx = std::clamp(x, kPlaceMinX, kPlaceMaxX);
    const double cy = std::clamp(y, kPlaceMinY, kPlaceMaxY);
    if (std::abs(oldX - cx) < 1e-12 && std::abs(oldY - cy) < 1e-12) return;

    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.execute = [&mol, id, cx, cy]() { mol.setTextAnnotationPos(id, cx, cy); };
    cmd.invert = [&mol, id, oldX, oldY]() { mol.setTextAnnotationPos(id, oldX, oldY); };
    executeCommand(std::move(cmd));
}

static double annotationJaccard(const QList<AtomId>& a, const QList<AtomId>& b) {
    if (a.isEmpty() || b.isEmpty()) return 0.0;
    const QSet<AtomId> setA(a.begin(), a.end());
    const QSet<AtomId> setB(b.begin(), b.end());
    int inter = 0;
    for (AtomId id : setA) {
        if (setB.contains(id)) ++inter;
    }
    if (inter == 0) return 0.0;
    const int uni = setA.size() + setB.size() - inter;
    return static_cast<double>(inter) / static_cast<double>(uni);
}

bool DocumentState::effectiveAnnotationBold(AnnotationKind kind, const QList<AtomId>& atomIds) const {
    if (atomIds.isEmpty()) return m_drawingStyle.captionFontBold;
    QList<AtomId> sortedAtoms = atomIds;
    std::sort(sortedAtoms.begin(), sortedAtoms.end());
    sortedAtoms.erase(std::unique(sortedAtoms.begin(), sortedAtoms.end()), sortedAtoms.end());

    const QList<TextId> liveTextList = m_molecule.textAnnotationIds();
    const QSet<TextId> liveTexts(liveTextList.begin(), liveTextList.end());
    int bestIdx = -1;
    double bestScore = 0.0;
    for (int i = 0; i < m_annotationLinks.size(); ++i) {
        const AnnotationLink& link = m_annotationLinks[i];
        if (link.kind != kind || !liveTexts.contains(link.textId)) continue;
        const double score = annotationJaccard(link.lastAtomIds, sortedAtoms);
        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }
    if (bestIdx >= 0) {
        TextAnnotation curAnn;
        if (m_molecule.textAnnotation(m_annotationLinks[bestIdx].textId, curAnn)) {
            return curAnn.bold;
        }
    }
    return m_drawingStyle.captionFontBold;
}

QList<TextId> DocumentState::placeStructureAnnotations(AnnotationKind kind, const QList<AnnotationItem>& items) {
    constexpr double kUserMovedTol = 0.05;
    QList<TextId> resultIds;
    resultIds.reserve(items.size());
    if (items.isEmpty()) return resultIds;

    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    const QList<TextId> liveTextList = m_molecule.textAnnotationIds();
    const QSet<TextId> liveTexts(liveTextList.begin(), liveTextList.end());

    QList<AnnotationLink> nextLinks;
    nextLinks.reserve(beforeLinks.size() + items.size());
    for (const AnnotationLink& link : beforeLinks) {
        if (liveTexts.contains(link.textId)) nextLinks.append(link);
    }

    const double effBL = StructureScope::effectiveBondLength(m_molecule, m_drawingStyle.bondLength);

    struct CreateOp {
        int linkIndex = -1;
        int itemIndex = -1;
        double x = 0.0;
        double y = 0.0;
        QString content;
    };
    struct UpdateOp {
        TextId textId = -1;
        TextAnnotation oldAnn;
        QString newContent;
    };
    struct MoveOp {
        TextId textId = -1;
        double oldX = 0.0;
        double oldY = 0.0;
        double newX = 0.0;
        double newY = 0.0;
    };

    QList<CreateOp> creates;
    QList<UpdateOp> updates;
    QList<MoveOp> moves;
    QSet<int> claimedSameKind;
    QSet<int> claimedPropShift;

    auto findBestLink = [&](AnnotationKind k, const QList<AtomId>& atoms, const QSet<int>* exclude) -> int {
        int bestIdx = -1;
        double bestScore = 0.0;
        for (int i = 0; i < nextLinks.size(); ++i) {
            if (nextLinks[i].kind != k) continue;
            if (exclude && exclude->contains(i)) continue;
            const double score = annotationJaccard(nextLinks[i].lastAtomIds, atoms);
            if (score > bestScore) {
                bestScore = score;
                bestIdx = i;
            }
        }
        return bestIdx;
    };

    QList<int> itemToLinkIndex;
    itemToLinkIndex.reserve(items.size());

    for (int i = 0; i < items.size(); ++i) {
        const AnnotationItem& item = items[i];
        if (item.text.trimmed().isEmpty() || item.atomIds.isEmpty()) {
            itemToLinkIndex.append(-1);
            continue;
        }

        const QRectF bbox = StructureScope::visibleAtomBBox(m_molecule, item.atomIds);
        if (!std::isfinite(bbox.left()) || !std::isfinite(bbox.right()) ||
            !std::isfinite(bbox.top()) || !std::isfinite(bbox.bottom())) {
            itemToLinkIndex.append(-1);
            continue;
        }

        QList<AtomId> sortedAtoms = item.atomIds;
        std::sort(sortedAtoms.begin(), sortedAtoms.end());
        sortedAtoms.erase(std::unique(sortedAtoms.begin(), sortedAtoms.end()), sortedAtoms.end());

        const double lh = std::max(0.0, item.lineHeight);
        const double w = std::max(0.0, item.width);
        const int lineCount = item.text.count(QLatin1Char('\n')) + 1;
        const double blockH = lineCount * lh;
        const double gap = effBL + 0.5 * lh;
        const double maxX = std::max(kPlaceMinX, kPlaceMaxX - w);
        const double maxY = std::max(kPlaceMinY, kPlaceMaxY - blockH);
        const double slotX = std::clamp(bbox.center().x() - 0.5 * w, kPlaceMinX, maxX);

        double slotY = bbox.bottom() + gap;
        bool flippedAbove = false;
        if (slotY > maxY && (bbox.top() - gap - blockH) >= kPlaceMinY) {
            slotY = bbox.top() - gap - blockH;
            flippedAbove = true;
        } else {
            slotY = std::clamp(slotY, kPlaceMinY, maxY);
        }

        if (kind == AnnotationKind::Properties) {
            const int nameIdx = findBestLink(AnnotationKind::Name, sortedAtoms, nullptr);
            if (nameIdx >= 0) {
                double nx = 0.0, ny = 0.0;
                QString nContent;
                bool nBold = false, nItalic = false;
                if (m_molecule.textAnnotationContent(nextLinks[nameIdx].textId, nx, ny, nContent, nBold, nItalic)) {
                    const int nLines = nContent.count(QLatin1Char('\n')) + 1;
                    if (ny + nLines * lh <= bbox.top() + 1e-6) {
                        slotY = std::clamp(ny - 0.5 * lh - blockH, kPlaceMinY, maxY);
                        flippedAbove = true;
                    } else {
                        double y2 = ny + nLines * lh + 0.5 * lh;
                        if (y2 > maxY && (bbox.top() - gap - blockH) >= kPlaceMinY) {
                            y2 = bbox.top() - gap - blockH;
                            flippedAbove = true;
                        } else {
                            y2 = std::clamp(y2, kPlaceMinY, maxY);
                        }
                        slotY = y2;
                    }
                }
            }
        }

        const int matchIdx = findBestLink(kind, sortedAtoms, &claimedSameKind);
        double finalX = slotX;
        double finalY = slotY;
        bool itemUserMoved = false;

        if (matchIdx >= 0) {
            claimedSameKind.insert(matchIdx);
            AnnotationLink& link = nextLinks[matchIdx];
            TextAnnotation curAnn;
            m_molecule.textAnnotation(link.textId, curAnn);
            const double curX = curAnn.x;
            const double curY = curAnn.y;

            itemUserMoved = std::hypot(curX - link.placedAt.x(), curY - link.placedAt.y()) > kUserMovedTol;
            if (itemUserMoved) {
                finalX = curX;
                finalY = curY;
            } else if (std::abs(curX - slotX) > 1e-9 || std::abs(curY - slotY) > 1e-9) {
                moves.append({link.textId, curX, curY, slotX, slotY});
            }
            if (curAnn.content != item.text) {
                updates.append({link.textId, curAnn, item.text});
            }
            link.lastAtomIds = sortedAtoms;
            if (!itemUserMoved) link.placedAt = QPointF(slotX, slotY);
            itemToLinkIndex.append(matchIdx);
        } else {
            const int newLinkIdx = nextLinks.size();
            nextLinks.append({-1, kind, sortedAtoms, QPointF(slotX, slotY)});
            claimedSameKind.insert(newLinkIdx);
            creates.append({newLinkIdx, i, slotX, slotY, item.text});
            itemToLinkIndex.append(newLinkIdx);
        }

        if (kind == AnnotationKind::Name) {
            const int propIdx = findBestLink(AnnotationKind::Properties, sortedAtoms, &claimedPropShift);
            if (propIdx >= 0) {
                claimedPropShift.insert(propIdx);
                AnnotationLink& pLink = nextLinks[propIdx];
                double px = 0.0, py = 0.0;
                QString pContent;
                bool pBold = false, pItalic = false;
                if (m_molecule.textAnnotationContent(pLink.textId, px, py, pContent, pBold, pItalic)) {
                    const bool propUserMoved =
                        std::hypot(px - pLink.placedAt.x(), py - pLink.placedAt.y()) > kUserMovedTol;
                    if (!propUserMoved) {
                        const int pLines = pContent.count(QLatin1Char('\n')) + 1;
                        const double pBlockH = pLines * lh;
                        const double pMaxY = std::max(kPlaceMinY, kPlaceMaxY - pBlockH);
                        const bool nameAbove = (finalY + lineCount * lh <= bbox.top() + 1e-6);
                        double py2 = nameAbove
                            ? std::clamp(finalY - 0.5 * lh - pBlockH, kPlaceMinY, pMaxY)
                            : finalY + lineCount * lh + 0.5 * lh;
                        if (!nameAbove && py2 > pMaxY && (bbox.top() - gap - pBlockH) >= kPlaceMinY) {
                            py2 = bbox.top() - gap - pBlockH;
                        } else if (!nameAbove) {
                            py2 = std::clamp(py2, kPlaceMinY, pMaxY);
                        }
                        if (std::abs(py - py2) > 1e-9) {
                            moves.append({pLink.textId, px, py, px, py2});
                            pLink.placedAt = QPointF(px, py2);
                        }
                    }
                }
            }
        }
    }

    auto linksEqual = [](const QList<AnnotationLink>& a, const QList<AnnotationLink>& b) {
        if (a.size() != b.size()) return false;
        for (int i = 0; i < a.size(); ++i) {
            if (a[i].textId != b[i].textId || a[i].kind != b[i].kind ||
                a[i].lastAtomIds != b[i].lastAtomIds ||
                std::abs(a[i].placedAt.x() - b[i].placedAt.x()) > 1e-12 ||
                std::abs(a[i].placedAt.y() - b[i].placedAt.y()) > 1e-12) {
                return false;
            }
        }
        return true;
    };

    if (creates.isEmpty() && updates.isEmpty() && moves.isEmpty() && linksEqual(beforeLinks, nextLinks)) {
        for (int idx : itemToLinkIndex) resultIds.append(idx >= 0 ? nextLinks[idx].textId : -1);
        return resultIds;
    }

    const bool captionBold = m_drawingStyle.captionFontBold;
    auto createdIds = std::make_shared<QVector<TextId>>(creates.size(), -1);
    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.execute = [this, &mol, creates, updates, moves, createdIds, nextLinks, captionBold]() {
        QList<AnnotationLink> updatedLinks = nextLinks;
        for (int c = 0; c < creates.size(); ++c) {
            const CreateOp& op = creates[c];
            const TextId tid = mol.addTextAnnotation(op.x, op.y, op.content);
            if (captionBold && tid >= 0) {
                TextAnnotation ann;
                if (mol.textAnnotation(tid, ann)) {
                    ann.bold = true;
                    mol.setTextAnnotation(tid, ann);
                }
            }
            (*createdIds)[c] = tid;
            updatedLinks[op.linkIndex].textId = tid;
        }
        for (const UpdateOp& op : updates) {
            TextAnnotation nextAnn = op.oldAnn;
            nextAnn.content = op.newContent;
            mol.setTextAnnotation(op.textId, nextAnn);
        }
        for (const MoveOp& op : moves) {
            mol.setTextAnnotationPos(op.textId, op.newX, op.newY);
        }
        m_annotationLinks = updatedLinks;
    };
    cmd.invert = [this, &mol, creates, updates, moves, createdIds, beforeLinks]() {
        for (int i = moves.size() - 1; i >= 0; --i) {
            mol.setTextAnnotationPos(moves[i].textId, moves[i].oldX, moves[i].oldY);
        }
        for (int i = updates.size() - 1; i >= 0; --i) {
            mol.setTextAnnotation(updates[i].textId, updates[i].oldAnn);
        }
        for (int c = creates.size() - 1; c >= 0; --c) {
            if ((*createdIds)[c] >= 0) mol.removeTextAnnotation((*createdIds)[c]);
        }
        m_annotationLinks = beforeLinks;
    };
    executeCommand(std::move(cmd));

    for (int idx : itemToLinkIndex) resultIds.append(idx >= 0 ? m_annotationLinks[idx].textId : -1);
    return resultIds;
}

void DocumentState::remapAnnotationLinks(const QList<AnnotationLinkRemap>& remaps) {
    if (remaps.isEmpty() || m_annotationLinks.isEmpty()) return;
    for (AnnotationLink& link : m_annotationLinks) {
        int bestIdx = -1;
        double bestScore = 0.0;
        for (int i = 0; i < remaps.size(); ++i) {
            const double score = annotationJaccard(link.lastAtomIds, remaps[i].oldAtomIds);
            if (score > bestScore) {
                bestScore = score;
                bestIdx = i;
            }
        }
        if (bestIdx >= 0) {
            QList<AtomId> sorted = remaps[bestIdx].newAtomIds;
            std::sort(sorted.begin(), sorted.end());
            sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
            link.lastAtomIds = sorted;
        }
    }
}

bool DocumentState::spliceStructures(const QList<StructureInfo>& oldStructures, const QString& molfile) {
    if (oldStructures.isEmpty() || molfile.trimmed().isEmpty()) return false;
    EditableMolecule probe(molfile);
    if (!probe.isValid() || probe.atomCount() == 0) return false;

    const double bl = m_drawingStyle.bondLength;
    const QList<StructureInfo> probeStructs = StructureScope::structures(probe, bl);
    if (probeStructs.isEmpty()) return false;

    auto combinedRect = [](const QList<QRectF>& rects) -> QRectF {
        double minX = std::numeric_limits<double>::infinity();
        double maxX = -std::numeric_limits<double>::infinity();
        double minY = std::numeric_limits<double>::infinity();
        double maxY = -std::numeric_limits<double>::infinity();
        bool any = false;
        for (const QRectF& r : rects) {
            if (!std::isfinite(r.left()) || !std::isfinite(r.right()) ||
                !std::isfinite(r.top()) || !std::isfinite(r.bottom())) continue;
            minX = std::min(minX, r.left());
            maxX = std::max(maxX, r.right());
            minY = std::min(minY, r.top());
            maxY = std::max(maxY, r.bottom());
            any = true;
        }
        return any ? QRectF(QPointF(minX, minY), QSizeF(maxX - minX, maxY - minY)) : QRectF();
    };

    QList<QRectF> oldVisibleRects;
    QList<QRectF> oldRawRects;
    oldVisibleRects.reserve(oldStructures.size());
    oldRawRects.reserve(oldStructures.size());
    for (const StructureInfo& s : oldStructures) {
        oldVisibleRects.append(s.bbox);
        oldRawRects.append(StructureScope::rawAtomBBox(m_molecule, s.atomIds));
    }

    const QRectF oldVisibleCombined = combinedRect(oldVisibleRects);
    const QRectF oldRawCombined = combinedRect(oldRawRects);
    const QRectF probeRawCombined = StructureScope::rawAtomBBox(probe, probe.atomIds());
    if (!std::isfinite(oldVisibleCombined.center().x()) || !std::isfinite(oldVisibleCombined.center().y()) ||
        !std::isfinite(oldRawCombined.center().x()) || !std::isfinite(oldRawCombined.center().y()) ||
        !std::isfinite(probeRawCombined.center().x()) || !std::isfinite(probeRawCombined.center().y())) {
        return false;
    }

    QSet<AtomId> oldAtomSet;
    for (const StructureInfo& s : oldStructures) {
        for (AtomId aid : s.atomIds) oldAtomSet.insert(aid);
    }

    struct SavedSGroup {
        bool expanded = true;
        QString label;
        QPointF centroid;
    };
    QList<SavedSGroup> savedSGroups;
    for (SGroupId sgId : m_molecule.sgroupIds()) {
        const QList<AtomId> members = m_molecule.sgroupMemberAtomIds(sgId);
        bool overlaps = false;
        double sx = 0.0, sy = 0.0;
        int n = 0;
        for (AtomId aid : members) {
            if (oldAtomSet.contains(aid)) overlaps = true;
            double ax = 0.0, ay = 0.0;
            if (m_molecule.atomPos(aid, ax, ay)) { sx += ax; sy += ay; ++n; }
        }
        if (overlaps) {
            savedSGroups.append({
                m_molecule.sgroupExpanded(sgId),
                m_molecule.sgroupLabel(sgId),
                n > 0 ? QPointF(sx / n, sy / n) : QPointF()
            });
        }
    }

    struct CrossBond {
        AtomId insideId = -1;
        AtomId outside = -1;
        int order = 0;
        QString insideSymbol;
        QPointF insidePos;
    };
    QList<CrossBond> crossBonds;
    for (BondId bid : m_molecule.bondIds()) {
        AtomId a = -1, b = -1;
        if (!m_molecule.bondEndpoints(bid, a, b)) continue;
        const bool aIn = oldAtomSet.contains(a);
        const bool bIn = oldAtomSet.contains(b);
        if (aIn == bIn) continue;
        const AtomId inside = aIn ? a : b;
        const AtomId outside = aIn ? b : a;
        double ix = 0.0, iy = 0.0;
        if (!m_molecule.atomPos(inside, ix, iy)) continue;
        crossBonds.append({inside, outside, m_molecule.bondOrder(bid), m_molecule.atomSymbol(inside), QPointF(ix, iy)});
    }

    struct SavedBondRC { int ordA = -1; int ordB = -1; int rc = 0; };
    struct SavedQueryList { QList<int> atomicNumbers; bool notList = false; };
    struct SavedScopedMeta {
        QList<AtomId> oldOrder;
        QStringList oldSymbols;
        QHash<QPair<int, int>, int> oldBonds;
        QMap<int, int> aams;
        QMap<int, int> rxnRoles;
        QMap<int, SavedQueryList> queryLists;
        QList<SavedBondRC> bondRCs;
    };
    SavedScopedMeta savedMeta;
    {
        QList<AtomId> sortedOld(oldAtomSet.begin(), oldAtomSet.end());
        std::sort(sortedOld.begin(), sortedOld.end());
        QList<AtomId> metaOrder;
        const StringResult metaSr = StructureScope::structureMolfile(m_molecule, sortedOld, false, &metaOrder, nullptr);
        if (metaSr.success && !metaOrder.isEmpty()) {
            savedMeta.oldOrder = metaOrder;
            QHash<AtomId, int> oldToOrd;
            for (int i = 0; i < metaOrder.size(); ++i) {
                const AtomId aid = metaOrder[i];
                oldToOrd.insert(aid, i);
                savedMeta.oldSymbols.append(m_molecule.atomSymbol(aid));
                const int aam = m_molecule.atomAAM(aid);
                if (aam > 0) savedMeta.aams.insert(i, aam);
                const int role = m_molecule.atomRxnRole(aid);
                if (role >= 0) savedMeta.rxnRoles.insert(i, role);
                const QList<int> ql = m_molecule.atomQueryListNumbers(aid);
                if (!ql.isEmpty()) savedMeta.queryLists.insert(i, SavedQueryList{ql, m_molecule.atomQueryListIsNotList(aid)});
            }
            for (BondId bid : m_molecule.bondIds()) {
                AtomId ea = -1, eb = -1;
                if (!m_molecule.bondEndpoints(bid, ea, eb)) continue;
                const int oa = oldToOrd.value(ea, -1), ob = oldToOrd.value(eb, -1);
                if (oa < 0 || ob < 0) continue;
                const int lo = std::min(oa, ob), hi = std::max(oa, ob);
                savedMeta.oldBonds.insert(qMakePair(lo, hi), m_molecule.bondOrder(bid));
                const int rc = m_molecule.bondReactingCenter(bid);
                if (rc != 0) savedMeta.bondRCs.append({lo, hi, rc});
            }
        }
    }

    EditableMolecule& mol = m_molecule;
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;

    for (AtomId aid : oldAtomSet) mol.removeAtom(aid);

    const QPointF delta = oldRawCombined.center() - probeRawCombined.center();
    const EditableMolecule::InsertResult ins = mol.insertStructure(
        molfile, [delta](double x, double y) { return QPointF(x + delta.x(), y + delta.y()); });

    if (ins.createdAtoms.isEmpty()) {
        mol.restore(*before);
        return false;
    }

    // Restore atom/bond extension metadata (AAM, rxnRole, queryList, reactingCenter) when
    // the replacement preserves a verified 1:1 atom or heavy-atom correspondence.
    const bool hasMeta = !savedMeta.aams.isEmpty() || !savedMeta.rxnRoles.isEmpty() ||
                         !savedMeta.queryLists.isEmpty() || !savedMeta.bondRCs.isEmpty();
    if (hasMeta && !savedMeta.oldOrder.isEmpty() && !ins.sourceIndexToNewAtomId.isEmpty()) {
        QList<AtomId> newOrder;
        newOrder.reserve(ins.sourceIndexToNewAtomId.size());
        QStringList newSymbols;
        QHash<AtomId, int> newToOrd;
        bool contiguous = true;
        for (int i = 0; i < ins.sourceIndexToNewAtomId.size(); ++i) {
            const auto it = ins.sourceIndexToNewAtomId.constFind(i);
            if (it == ins.sourceIndexToNewAtomId.constEnd()) { contiguous = false; break; }
            newOrder.append(it.value());
            newSymbols.append(mol.atomSymbol(it.value()));
            newToOrd.insert(it.value(), i);
        }
        if (contiguous) {
            auto keysMatch = [](const QHash<QPair<int, int>, int>& lhs, const QHash<QPair<int, int>, int>& rhs) {
                if (lhs.size() != rhs.size()) return false;
                for (auto it = lhs.constBegin(); it != lhs.constEnd(); ++it) {
                    if (!rhs.contains(it.key())) return false;
                }
                return true;
            };
            auto ordersMatch = [](int a, int b) {
                return a == b || (a == 4 && (b == 1 || b == 2)) || (b == 4 && (a == 1 || a == 2));
            };
            QVector<int> atomMap(savedMeta.oldSymbols.size(), -1);
            bool ok = false;
            if (newSymbols.size() == savedMeta.oldSymbols.size()) {
                ok = true;
                for (int i = 0; i < atomMap.size() && ok; ++i) {
                    ok = (savedMeta.oldSymbols[i] == newSymbols[i]);
                    atomMap[i] = i;
                }
                if (ok) {
                    QHash<QPair<int, int>, int> newBonds;
                    for (BondId bid : ins.createdBonds) {
                        AtomId ea = -1, eb = -1;
                        if (!mol.bondEndpoints(bid, ea, eb)) continue;
                        const int na = newToOrd.value(ea, -1), nb = newToOrd.value(eb, -1);
                        if (na < 0 || nb < 0) continue;
                        newBonds.insert(qMakePair(std::min(na, nb), std::max(na, nb)), mol.bondOrder(bid));
                    }
                    ok = keysMatch(savedMeta.oldBonds, newBonds);
                }
            } else {
                QList<int> oldHeavy, newHeavy;
                for (int i = 0; i < savedMeta.oldSymbols.size(); ++i)
                    if (savedMeta.oldSymbols[i] != QLatin1String("H")) oldHeavy.append(i);
                for (int i = 0; i < newSymbols.size(); ++i)
                    if (newSymbols[i] != QLatin1String("H")) newHeavy.append(i);
                ok = (oldHeavy.size() == newHeavy.size());
                for (int k = 0; ok && k < oldHeavy.size(); ++k) {
                    ok = (savedMeta.oldSymbols[oldHeavy[k]] == newSymbols[newHeavy[k]]);
                    if (ok) atomMap[oldHeavy[k]] = newHeavy[k];
                }
                if (ok) {
                    QHash<QPair<int, int>, int> mappedOld, newBonds;
                    for (auto it = savedMeta.oldBonds.constBegin(); it != savedMeta.oldBonds.constEnd(); ++it) {
                        const int ma = atomMap[it.key().first], mb = atomMap[it.key().second];
                        if (ma >= 0 && mb >= 0) mappedOld.insert(qMakePair(std::min(ma, mb), std::max(ma, mb)), it.value());
                    }
                    for (BondId bid : ins.createdBonds) {
                        AtomId ea = -1, eb = -1;
                        if (!mol.bondEndpoints(bid, ea, eb)) continue;
                        const int na = newToOrd.value(ea, -1), nb = newToOrd.value(eb, -1);
                        if (na < 0 || nb < 0 || newSymbols[na] == QLatin1String("H") || newSymbols[nb] == QLatin1String("H")) continue;
                        newBonds.insert(qMakePair(std::min(na, nb), std::max(na, nb)), mol.bondOrder(bid));
                    }
                    ok = keysMatch(mappedOld, newBonds);
                }
            }
            if (ok) {
                for (auto it = savedMeta.aams.constBegin(); it != savedMeta.aams.constEnd(); ++it) {
                    if (atomMap[it.key()] >= 0) mol.setAtomAAM(newOrder[atomMap[it.key()]], it.value());
                }
                for (auto it = savedMeta.rxnRoles.constBegin(); it != savedMeta.rxnRoles.constEnd(); ++it) {
                    if (atomMap[it.key()] >= 0) mol.setAtomRxnRole(newOrder[atomMap[it.key()]], it.value());
                }
                for (auto it = savedMeta.queryLists.constBegin(); it != savedMeta.queryLists.constEnd(); ++it) {
                    if (atomMap[it.key()] >= 0) {
                        mol.setAtomQueryListFromNumbers(newOrder[atomMap[it.key()]], it.value().atomicNumbers, it.value().notList);
                    }
                }
                for (const SavedBondRC& brc : savedMeta.bondRCs) {
                    const int ma = atomMap[brc.ordA], mb = atomMap[brc.ordB];
                    if (ma < 0 || mb < 0) continue;
                    const BondId nbid = mol.findBond(newOrder[ma], newOrder[mb]);
                    const int oldOrd = savedMeta.oldBonds.value(qMakePair(brc.ordA, brc.ordB));
                    if (nbid >= 0 && ordersMatch(oldOrd, mol.bondOrder(nbid))) {
                        mol.setBondReactingCenter(nbid, brc.rc);
                    }
                }
            }
        }
    }

    // Restore contracted state and M SMT display labels on recreated superatom S-groups.
    if (!savedSGroups.isEmpty() && !ins.createdSGroups.isEmpty()) {
        QSet<int> usedSaved;
        for (SGroupId newSg : ins.createdSGroups) {
            const QList<AtomId> members = mol.sgroupMemberAtomIds(newSg);
            double sx = 0.0, sy = 0.0;
            int n = 0;
            for (AtomId aid : members) {
                double ax = 0.0, ay = 0.0;
                if (mol.atomPos(aid, ax, ay)) { sx += ax; sy += ay; ++n; }
            }
            const QPointF curCenter = n > 0 ? QPointF(sx / n, sy / n) : QPointF();
            int bestIdx = -1;
            double bestDist = std::numeric_limits<double>::infinity();
            for (int i = 0; i < savedSGroups.size(); ++i) {
                if (usedSaved.contains(i)) continue;
                const QPointF d = curCenter - savedSGroups[i].centroid;
                const double dist = std::hypot(d.x(), d.y());
                if (dist < bestDist) {
                    bestDist = dist;
                    bestIdx = i;
                }
            }
            if (bestIdx >= 0) {
                usedSaved.insert(bestIdx);
                mol.setSGroupExpanded(newSg, savedSGroups[bestIdx].expanded);
                if (!savedSGroups[bestIdx].label.isEmpty()) {
                    mol.setSGroupLabel(newSg, savedSGroups[bestIdx].label);
                }
            }
        }
    }

    // Re-centre strictly over replacement atoms so unselected atoms (such as nearby
    // counterions) keep their exact coordinates while replacement structures retain
    // their original visible centres after superatom contraction is restored.
    const QSet<AtomId> createdSet(ins.createdAtoms.begin(), ins.createdAtoms.end());
    const QList<StructureInfo> createdStructs = StructureScope::structuresForAtoms(mol, createdSet, bl);

    // Policy: keep unselected atoms (such as nearby counterions) at their exact coordinates and
    // re-centre only the replacement structures onto their corresponding old visible centres,
    // preserving the spatial relationship originally drawn on the canvas.
    if (createdStructs.size() == oldStructures.size() && !createdStructs.isEmpty()) {
        QSet<int> usedOld;
        for (const StructureInfo& ns : createdStructs) {
            int bestOld = -1;
            double bestDist = std::numeric_limits<double>::infinity();
            for (int i = 0; i < oldStructures.size(); ++i) {
                if (usedOld.contains(i)) continue;
                const QPointF d = ns.bbox.center() - oldStructures[i].bbox.center();
                const double dist = std::hypot(d.x(), d.y());
                if (dist < bestDist) {
                    bestDist = dist;
                    bestOld = i;
                }
            }
            if (bestOld >= 0) {
                usedOld.insert(bestOld);
                const QPointF shift = oldStructures[bestOld].bbox.center() - ns.bbox.center();
                if (std::abs(shift.x()) > 1e-9 || std::abs(shift.y()) > 1e-9) {
                    for (AtomId aid : ns.atomIds) {
                        double ax = 0.0, ay = 0.0;
                        if (mol.atomPos(aid, ax, ay)) mol.setAtomPos(aid, ax + shift.x(), ay + shift.y());
                    }
                }
            }
        }
    } else {
        const QRectF curVisible = StructureScope::visibleAtomBBox(mol, ins.createdAtoms);
        if (std::isfinite(curVisible.center().x()) && std::isfinite(curVisible.center().y())) {
            const QPointF shift = oldVisibleCombined.center() - curVisible.center();
            if (std::abs(shift.x()) > 1e-9 || std::abs(shift.y()) > 1e-9) {
                for (AtomId aid : ins.createdAtoms) {
                    double ax = 0.0, ay = 0.0;
                    if (mol.atomPos(aid, ax, ay)) mol.setAtomPos(aid, ax + shift.x(), ay + shift.y());
                }
            }
        }
    }

    // Restore cross-boundary bonds (for example, order-10 hydrogen bonds to unselected
    // components) with a 1:1 mapping from each original inside atom to a distinct
    // matching replacement atom. Reject the splice if any bond cannot be preserved.
    if (!crossBonds.isEmpty()) {
        const double maxMatchDist = std::max(0.75 * bl, 1.0);
        struct InsideTarget {
            AtomId insideId = -1;
            QString symbol;
            QPointF pos;
        };
        QList<InsideTarget> targets;
        QSet<AtomId> seenInside;
        for (const CrossBond& cb : crossBonds) {
            if (!seenInside.contains(cb.insideId)) {
                seenInside.insert(cb.insideId);
                targets.append({cb.insideId, cb.insideSymbol, cb.insidePos});
            }
        }
        struct MatchEdge {
            AtomId newAtom = -1;
            double dist = 0.0;
        };
        QVector<QList<MatchEdge>> adj(targets.size());
        for (int ti = 0; ti < targets.size(); ++ti) {
            for (AtomId newAid : ins.createdAtoms) {
                if (mol.atomSymbol(newAid) != targets[ti].symbol) continue;
                double nx = 0.0, ny = 0.0;
                if (!mol.atomPos(newAid, nx, ny)) continue;
                const double d = std::hypot(nx - targets[ti].pos.x(), ny - targets[ti].pos.y());
                if (d <= maxMatchDist) adj[ti].append({newAid, d});
            }
            std::sort(adj[ti].begin(), adj[ti].end(), [](const MatchEdge& a, const MatchEdge& b) {
                if (a.dist != b.dist) return a.dist < b.dist;
                return a.newAtom < b.newAtom;
            });
        }
        // Kuhn's augmenting-path bipartite matching guarantees finding a complete
        // distinct assignment whenever one exists within maxMatchDist.
        QHash<AtomId, int> ownerOfNew;
        auto tryAugment = [&](auto&& self, int ti, QSet<AtomId>& visited) -> bool {
            for (const MatchEdge& e : adj[ti]) {
                if (visited.contains(e.newAtom)) continue;
                visited.insert(e.newAtom);
                if (!ownerOfNew.contains(e.newAtom) || self(self, ownerOfNew.value(e.newAtom), visited)) {
                    ownerOfNew.insert(e.newAtom, ti);
                    return true;
                }
            }
            return false;
        };
        bool allMatched = true;
        for (int ti = 0; ti < targets.size(); ++ti) {
            QSet<AtomId> visited;
            if (!tryAugment(tryAugment, ti, visited)) {
                allMatched = false;
                break;
            }
        }
        if (!allMatched) {
            mol.restore(*before);
            m_annotationLinks = beforeLinks;
            return false;
        }
        QHash<AtomId, AtomId> matchedInside;
        for (auto it = ownerOfNew.constBegin(); it != ownerOfNew.constEnd(); ++it) {
            matchedInside.insert(targets[it.value()].insideId, it.key());
        }
        for (const CrossBond& cb : crossBonds) {
            const AtomId newInside = matchedInside.value(cb.insideId, -1);
            if (newInside < 0 || mol.findBond(newInside, cb.outside) >= 0 ||
                mol.addBond(newInside, cb.outside, cb.order) < 0) {
                mol.restore(*before);
                m_annotationLinks = beforeLinks;
                return false;
            }
        }
    }

    // Compute salt-merged new structures overlapping the created atoms so annotation links
    // stay synchronized with document-wide StructureScope::structures.
    QList<StructureInfo> newStructs;
    for (const StructureInfo& s : StructureScope::structures(mol, bl)) {
        for (AtomId aid : s.atomIds) {
            if (createdSet.contains(aid)) {
                newStructs.append(s);
                break;
            }
        }
    }

    // Remap annotation links from each old structure to its nearest new salt-merged structure.
    QList<AnnotationLinkRemap> remaps;
    for (const StructureInfo& os : oldStructures) {
        int bestNew = -1;
        double bestDist = std::numeric_limits<double>::infinity();
        for (int j = 0; j < newStructs.size(); ++j) {
            const QPointF d = newStructs[j].bbox.center() - os.bbox.center();
            const double dist = std::hypot(d.x(), d.y());
            if (dist < bestDist) {
                bestDist = dist;
                bestNew = j;
            }
        }
        if (bestNew >= 0) remaps.append({os.atomIds, newStructs[bestNew].atomIds});
    }
    remapAnnotationLinks(remaps);
    const QList<AnnotationLink> afterLinks = m_annotationLinks;

    auto after = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*before);
    m_annotationLinks = beforeLinks;

    const QList<AtomId> createdAtoms = ins.createdAtoms;
    const QList<BondId> createdBonds = ins.createdBonds;
    EditCommand cmd;
    cmd.execute = [this, &mol, after, afterLinks, createdAtoms, createdBonds]() {
        mol.restore(*after);
        m_annotationLinks = afterLinks;
        m_selection.clear();
        for (AtomId a : createdAtoms) m_selection.atoms.insert(a);
        for (BondId b : createdBonds) m_selection.bonds.insert(b);
    };
    cmd.invert = [this, &mol, before, beforeLinks]() {
        mol.restore(*before);
        m_annotationLinks = beforeLinks;
    };
    snapTx.commit();
    executeCommand(std::move(cmd));
    return true;
}

DocumentState::CoordinateJobBuild DocumentState::buildCoordinateJob(const QString& kind) const {
    CoordinateJobBuild out;
    if (m_molecule.rxnArrowCount() > 0 || m_molecule.atomCount() == 0) {
        out.status = CoordinateJobStatus::WholeDocFallback;
        return out;
    }

    CoordinateJob job;
    job.atomOrder = m_molecule.atomIdsInIndigoOrder();
    job.elements.reserve(job.atomOrder.size());
    for (AtomId aid : job.atomOrder) job.elements.append(m_molecule.atomSymbol(aid));

    QList<StructureInfo> raw = StructureScope::rawComponents(m_molecule);
    for (StructureInfo& comp : raw) {
        comp.bbox = StructureScope::rawAtomBBox(m_molecule, comp.atomIds);
    }

    const bool isLayout = (kind == QStringLiteral("layout"));
    bool isSel = false;
    if (!isLayout) {
        StructureScope::scopeStructures(m_molecule, m_selection, m_drawingStyle.bondLength, &isSel);
    }

    if (isLayout || !isSel) {
        for (AtomId aid : job.atomOrder) job.movable.insert(aid);
        job.recentre = raw;
        job.targetBondLength = isLayout
            ? StructureScope::effectiveBondLength(m_molecule, m_drawingStyle.bondLength)
            : 0.0;
        out.status = CoordinateJobStatus::Ready;
        out.job = std::move(job);
        out.isSelectionClean = false;
        return out;
    }

    job.movable = StructureScope::movableCleanAtoms(m_molecule, m_selection);
    if (job.movable.isEmpty()) {
        out.status = CoordinateJobStatus::EmptySelectionNoOp;
        out.isSelectionClean = true;
        return out;
    }

    for (const StructureInfo& comp : raw) {
        bool allMovable = true;
        for (AtomId aid : comp.atomIds) {
            if (!job.movable.contains(aid)) {
                allMovable = false;
                break;
            }
        }
        if (allMovable) job.recentre.append(comp);
    }
    job.targetBondLength = 0.0;
    out.status = CoordinateJobStatus::Ready;
    out.job = std::move(job);
    out.isSelectionClean = true;
    return out;
}

bool DocumentState::applyCoordinateJob(const CoordinateJob& job, const QString& molfile) {
    if (job.atomOrder.isEmpty() || molfile.trimmed().isEmpty()) return false;
    EditableMolecule scratch(molfile);
    if (!scratch.isValid()) return false;

    const QList<AtomId> scratchOrder = scratch.atomIdsInIndigoOrder();
    if (scratchOrder.size() != job.atomOrder.size() || job.elements.size() != job.atomOrder.size()) {
        return false;
    }
    for (int i = 0; i < scratchOrder.size(); ++i) {
        if (scratch.atomSymbol(scratchOrder[i]) != job.elements[i]) return false;
    }
    if (scratch.bondCount() != m_molecule.bondCount()) return false;

    const int n = scratchOrder.size();
    QVector<QPointF> newPos(n);
    QHash<AtomId, int> idxByDocAtom;
    QHash<AtomId, AtomId> docAtomForScratch;
    idxByDocAtom.reserve(n);
    docAtomForScratch.reserve(n);
    for (int i = 0; i < n; ++i) {
        double x = 0.0, y = 0.0;
        if (!scratch.atomPos(scratchOrder[i], x, y) || !std::isfinite(x) || !std::isfinite(y)) {
            return false;
        }
        newPos[i] = QPointF(x, y);
        idxByDocAtom.insert(job.atomOrder[i], i);
        docAtomForScratch.insert(scratchOrder[i], job.atomOrder[i]);
    }

    // Scale-then-translate for layout (Indigo layout always outputs ~1.0 bond length).
    if (job.targetBondLength > 0.0) {
        const double cleanedBL = StructureScope::effectiveBondLength(scratch, 0.0);
        if (cleanedBL > 1e-6) {
            const double factor = job.targetBondLength / cleanedBL;
            if (std::abs(factor - 1.0) > 1e-6) {
                double sx = 0.0, sy = 0.0;
                for (const QPointF& p : newPos) { sx += p.x(); sy += p.y(); }
                const QPointF c(sx / n, sy / n);
                for (QPointF& p : newPos) {
                    p.setX(c.x() + (p.x() - c.x()) * factor);
                    p.setY(c.y() + (p.y() - c.y()) * factor);
                }
            }
        }
    }

    // Re-centre each eligible component using raw atom min/max bbox to match buildCoordinateJob.
    for (const StructureInfo& comp : job.recentre) {
        double minX = std::numeric_limits<double>::infinity();
        double maxX = -std::numeric_limits<double>::infinity();
        double minY = std::numeric_limits<double>::infinity();
        double maxY = -std::numeric_limits<double>::infinity();
        bool any = false;
        for (AtomId aid : comp.atomIds) {
            auto it = idxByDocAtom.constFind(aid);
            if (it == idxByDocAtom.constEnd()) continue;
            const QPointF& p = newPos[it.value()];
            minX = std::min(minX, p.x());
            maxX = std::max(maxX, p.x());
            minY = std::min(minY, p.y());
            maxY = std::max(maxY, p.y());
            any = true;
        }
        if (!any) continue;
        const QPointF newCenter(0.5 * (minX + maxX), 0.5 * (minY + maxY));
        const QPointF shift = comp.bbox.center() - newCenter;
        for (AtomId aid : comp.atomIds) {
            auto it = idxByDocAtom.constFind(aid);
            if (it != idxByDocAtom.constEnd()) newPos[it.value()] += shift;
        }
    }

    QHash<AtomId, QPointF> beforePos;
    QHash<AtomId, QPointF> afterPos;
    for (AtomId aid : job.movable) {
        auto it = idxByDocAtom.constFind(aid);
        if (it == idxByDocAtom.constEnd()) continue;
        double ox = 0.0, oy = 0.0;
        if (!m_molecule.atomPos(aid, ox, oy)) continue;
        // V2000 molfiles round coordinates to 4 decimal places, so match that tolerance
        // to avoid dirtying the document or pushing an undo entry on a no-op round-trip.
        const QPointF np = newPos[it.value()];
        if (std::abs(np.x() - ox) <= 1e-4 && std::abs(np.y() - oy) <= 1e-4) continue;
        beforePos.insert(aid, QPointF(ox, oy));
        afterPos.insert(aid, np);
    }
    QList<QPair<BondId, EditableMolecule::Direction>> beforeStereos;
    QList<QPair<BondId, EditableMolecule::Direction>> afterStereos;
    for (BondId sb : scratch.bondIdsInIndigoOrder()) {
        AtomId sa = -1, sbEnd = -1;
        if (!scratch.bondEndpoints(sb, sa, sbEnd)) return false;
        const AtomId mappedA = docAtomForScratch.value(sa, -1);
        const AtomId mappedB = docAtomForScratch.value(sbEnd, -1);
        if (mappedA < 0 || mappedB < 0) return false;
        const BondId db = m_molecule.findBond(mappedA, mappedB);
        if (db < 0) return false;
        if (!job.movable.contains(mappedA) && !job.movable.contains(mappedB)) continue;
        const EditableMolecule::Direction oldDir = m_molecule.bondStereoDirectionEnum(db);
        const EditableMolecule::Direction newDir = scratch.bondStereoDirectionEnum(sb);
        if (newDir == oldDir) continue;
        if (m_molecule.bondOrder(db) != 1) return false;
        AtomId da = -1, dbEnd = -1;
        if (!m_molecule.bondEndpoints(db, da, dbEnd)) return false;
        if (newDir != EditableMolecule::Direction::None && (da != mappedA || dbEnd != mappedB)) {
            return false;
        }
        beforeStereos.append({db, oldDir});
        afterStereos.append({db, newDir});
    }
    if (afterPos.isEmpty() && afterStereos.isEmpty()) return true;

    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.affectsChemistry = !afterStereos.isEmpty();
    cmd.execute = [&mol, afterPos, afterStereos]() {
        for (auto it = afterPos.constBegin(); it != afterPos.constEnd(); ++it) {
            mol.setAtomPos(it.key(), it.value().x(), it.value().y());
        }
        if (!afterStereos.isEmpty()) {
            mol.setBondStereos(afterStereos);
        }
    };
    cmd.invert = [&mol, beforePos, beforeStereos]() {
        for (auto it = beforePos.constBegin(); it != beforePos.constEnd(); ++it) {
            mol.setAtomPos(it.key(), it.value().x(), it.value().y());
        }
        if (!beforeStereos.isEmpty()) {
            mol.setBondStereos(beforeStereos);
        }
    };
    executeCommand(std::move(cmd));
    return true;
}

void DocumentState::deleteText(TextId id) {
    EditableMolecule& mol = m_molecule;
    TextAnnotation oldAnn;
    if (!mol.textAnnotation(id, oldAnn)) return;

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see deleteAtom
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    QList<AnnotationLink> afterLinks;
    afterLinks.reserve(beforeLinks.size());
    for (const AnnotationLink& link : beforeLinks) {
        if (link.textId != id) afterLinks.append(link);
    }

    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.execute = [this, &mol, id, afterLinks]() {
        mol.removeTextAnnotation(id);
        m_annotationLinks = afterLinks;
    };
    cmd.invert = [this, before, beforeLinks]() {
        m_molecule.restore(*before);
        m_annotationLinks = beforeLinks;
    };
    executeCommand(std::move(cmd));
}

void DocumentState::addBracketSelection() {
    if (m_selection.atoms.isEmpty() && m_selection.bonds.isEmpty()) return;

    EditableMolecule& mol = m_molecule;
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    bool has = false;

    auto accumulate = [&](AtomId aid) {
        double x = 0, y = 0;
        if (!mol.atomPos(aid, x, y)) return;
        minX = std::min(minX, x); maxX = std::max(maxX, x);
        minY = std::min(minY, y); maxY = std::max(maxY, y);
        has = true;
    };
    for (AtomId aid : m_selection.atoms) accumulate(aid);
    for (BondId bid : m_selection.bonds) {
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        accumulate(a);
        accumulate(b);
    }
    if (!has) return;

    const double pad = 0.8;
    double bMinX = minX - pad, bMinY = minY - pad, bMaxX = maxX + pad, bMaxY = maxY + pad;

    EditCommand cmd;
    cmd.execute = [&mol, bMinX, bMinY, bMaxX, bMaxY]() { mol.pushBracket(bMinX, bMinY, bMaxX, bMaxY); };
    cmd.invert = [&mol]() { mol.popBracket(); };
    executeCommand(std::move(cmd));
}

void DocumentState::applyMoveDelta(const QList<AtomId>& atomIds, const QList<RxnArrowId>& arrowIds,
                                   const QList<RxnPlusId>& plusIds, const QList<MultitailArrowId>& mtaIds,
                                   double dx, double dy) {
    for (AtomId id : atomIds) {
        double x = 0, y = 0;
        if (m_molecule.atomPos(id, x, y)) m_molecule.setAtomPos(id, x + dx, y + dy);
    }
    for (RxnArrowId id : arrowIds) {
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (m_molecule.rxnArrowEndpoints(id, x1, y1, x2, y2)) {
            m_molecule.setRxnArrowEndpoints(id, x1 + dx, y1 + dy, x2 + dx, y2 + dy);
            double cx = 0, cy = 0;
            if (m_molecule.rxnArrowCurvature(id, cx, cy)) {
                m_molecule.setRxnArrowCurvature(id, cx + dx, cy + dy, true);
            }
        }
    }
    for (RxnPlusId id : plusIds) {
        double x = 0, y = 0;
        if (m_molecule.rxnPlusPos(id, x, y)) m_molecule.setRxnPlusPos(id, x + dx, y + dy);
    }
    for (MultitailArrowId id : mtaIds) {
        // The real code moves only chem-core's spineTopX/spineTopY anchor; our
        // MultitailArrow stores absolute points with no anchor, so translating
        // every point is the representation-equivalent result.
        QList<double> pts = m_molecule.multitailArrowPoints(id);
        for (int i = 0; i + 1 < pts.size(); i += 2) { pts[i] += dx; pts[i + 1] += dy; }
        m_molecule.setMultitailArrowPoints(id, pts);
    }
}

void DocumentState::resetMoveDragState() {
    m_moveGestureActive = false;
    m_dragDeltaX = 0.0;
    m_dragDeltaY = 0.0;
    m_dragAtomIds.clear();
    m_dragArrowIds.clear();
    m_dragPlusIds.clear();
    m_dragMultitailIds.clear();
    m_dragHasOrigBBox = false;
}

void DocumentState::moveSelectionLive(double dx, double dy) {
    if (!std::isfinite(dx) || !std::isfinite(dy)) return;
    if (m_selection.atoms.isEmpty() && m_selection.bonds.isEmpty() && m_selection.rxnArrows.isEmpty()
        && m_selection.rxnPluses.isEmpty() && m_selection.multitailArrows.isEmpty()) return;
    // First call of the gesture: resolve movable targets before mutating gesture/dirty state.
    if (!m_moveGestureActive) {
        QList<AtomId> atomIds;
        for (AtomId id : selectedAtomsWithGroupMembers()) {
            double x = 0, y = 0;
            if (m_molecule.atomPos(id, x, y)) atomIds.append(id);
        }
        // Explicitly selected bonds move with both endpoints; bonds selected solely because a
        // rectangle edge crossed them do not pull outside endpoints along.
        for (BondId bid : m_selection.bonds) {
            if (m_selection.rectCrossingBonds.contains(bid)) continue;
            AtomId a = -1, b = -1;
            if (!m_molecule.bondEndpoints(bid, a, b)) continue;
            double x = 0, y = 0;
            if (m_molecule.atomPos(a, x, y) && !atomIds.contains(a)) atomIds.append(a);
            if (m_molecule.atomPos(b, x, y) && !atomIds.contains(b)) atomIds.append(b);
        }
        QList<RxnArrowId> arrowIds;
        for (RxnArrowId id : m_selection.rxnArrows) {
            double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (m_molecule.rxnArrowEndpoints(id, x1, y1, x2, y2)) arrowIds.append(id);
        }
        QList<RxnPlusId> plusIds;
        for (RxnPlusId id : m_selection.rxnPluses) {
            double x = 0, y = 0;
            if (m_molecule.rxnPlusPos(id, x, y)) plusIds.append(id);
        }
        QList<MultitailArrowId> multitailIds;
        for (MultitailArrowId id : m_selection.multitailArrows) {
            if (!m_molecule.multitailArrowPoints(id).isEmpty()) multitailIds.append(id);
        }
        if (atomIds.isEmpty() && arrowIds.isEmpty() && plusIds.isEmpty() && multitailIds.isEmpty()) return;

        if (!m_rotateOrigPos.isEmpty()) commitRotate();
        if (!m_scaleOrigPos.isEmpty()) commitScale();

        m_dirtyBeforeLiveDrag = m_dirty;
        captureLiveDragBioBaselineIfNeeded();
        m_moveGestureActive = true;
        m_dragAtomIds = std::move(atomIds);
        m_dragArrowIds = std::move(arrowIds);
        m_dragPlusIds = std::move(plusIds);
        m_dragMultitailIds = std::move(multitailIds);

        m_dragHasOrigBBox = false;
        double minX = 0, minY = 0, maxX = 0, maxY = 0;
        bool any = false;
        auto includePt = [&](double px, double py) {
            if (!any) { minX = maxX = px; minY = maxY = py; any = true; }
            else {
                if (px < minX) minX = px;
                if (px > maxX) maxX = px;
                if (py < minY) minY = py;
                if (py > maxY) maxY = py;
            }
        };
        for (AtomId id : m_dragAtomIds) {
            double x = 0, y = 0;
            if (m_molecule.atomPos(id, x, y)) includePt(x, y);
        }
        for (RxnArrowId id : m_dragArrowIds) {
            double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (m_molecule.rxnArrowEndpoints(id, x1, y1, x2, y2)) {
                includePt(x1, y1);
                includePt(x2, y2);
            }
        }
        for (RxnPlusId id : m_dragPlusIds) {
            double x = 0, y = 0;
            if (m_molecule.rxnPlusPos(id, x, y)) includePt(x, y);
        }
        for (MultitailArrowId id : m_dragMultitailIds) {
            const QList<double> pts = m_molecule.multitailArrowPoints(id);
            for (int i = 0; i + 1 < pts.size(); i += 2) includePt(pts[i], pts[i + 1]);
        }
        if (any) {
            m_dragHasOrigBBox = true;
            m_dragBBoxMinX = minX; m_dragBBoxMinY = minY;
            m_dragBBoxMaxX = maxX; m_dragBBoxMaxY = maxY;
        }
    }

    // Page-boundary hard clamp: cap the CUMULATIVE delta against the ORIGINAL
    // bbox so the whole selection stops together at the edge, like dragging a
    // window against a screen edge, rather than each item clamping
    // independently and flattening the shape. A selection wider/taller than the
    // page leaves that axis unclamped rather than fighting it.
    double newDeltaX = m_dragDeltaX + dx;
    double newDeltaY = m_dragDeltaY + dy;
    if (m_dragHasOrigBBox) {
        double minDx = kPlaceMinX - m_dragBBoxMinX, maxDx = kPlaceMaxX - m_dragBBoxMaxX;
        double minDy = kPlaceMinY - m_dragBBoxMinY, maxDy = kPlaceMaxY - m_dragBBoxMaxY;
        if (minDx <= maxDx) newDeltaX = std::max(minDx, std::min(maxDx, newDeltaX));
        if (minDy <= maxDy) newDeltaY = std::max(minDy, std::min(maxDy, newDeltaY));
    }
    double appliedDx = newDeltaX - m_dragDeltaX;
    double appliedDy = newDeltaY - m_dragDeltaY;
    m_dragDeltaX = newDeltaX;
    m_dragDeltaY = newDeltaY;

    applyMoveDelta(m_dragAtomIds, m_dragArrowIds, m_dragPlusIds, m_dragMultitailIds, appliedDx, appliedDy);
    m_dirty = (m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0) ? true : m_dirtyBeforeLiveDrag;
    ++m_editRevision;
    ++m_chemistryRevision;
}

void DocumentState::commitMove() {
    if (m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0) {
        double dx = m_dragDeltaX, dy = m_dragDeltaY;
        QList<AtomId> atomIds = m_dragAtomIds;
        QList<RxnArrowId> arrowIds = m_dragArrowIds;
        QList<RxnPlusId> plusIds = m_dragPlusIds;
        QList<MultitailArrowId> mtaIds = m_dragMultitailIds;
        auto isFirst = std::make_shared<bool>(true);
        DocumentState* self = this;   // safe: m_history is a member, so `this` outlives every command in it

        EditCommand cmd;
        cmd.estimatedBytes = 256
            + static_cast<size_t>(atomIds.size()) * sizeof(AtomId)
            + static_cast<size_t>(arrowIds.size()) * sizeof(RxnArrowId)
            + static_cast<size_t>(plusIds.size()) * sizeof(RxnPlusId)
            + static_cast<size_t>(mtaIds.size()) * sizeof(MultitailArrowId);
        cmd.execute = [self, isFirst, atomIds, arrowIds, plusIds, mtaIds, dx, dy]() {
            // The live calls already applied the delta, so executeCommand's own
            // synchronous first execute() must be a no-op -- exactly the real
            // commitMove's isFirst guard.
            if (*isFirst) { *isFirst = false; return; }
            self->applyMoveDelta(atomIds, arrowIds, plusIds, mtaIds, dx, dy);
        };
        cmd.invert = [self, isFirst, atomIds, arrowIds, plusIds, mtaIds, dx, dy]() {
            *isFirst = false;
            self->applyMoveDelta(atomIds, arrowIds, plusIds, mtaIds, -dx, -dy);
        };
        resetMoveDragState();
        m_pendingCommittedLiveDragBio = std::exchange(m_bioBeforeLiveDrag, std::nullopt);
        executeCommand(std::move(cmd));
    } else {
        if (m_moveGestureActive) m_dirty = m_dirtyBeforeLiveDrag;
        m_bioBeforeLiveDrag.reset();
        resetMoveDragState();
    }
}

bool DocumentState::rollbackMove() {
    const bool active = m_moveGestureActive || m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0;
    if (m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0) {
        applyMoveDelta(m_dragAtomIds, m_dragArrowIds, m_dragPlusIds, m_dragMultitailIds,
                       -m_dragDeltaX, -m_dragDeltaY);
    }
    resetMoveDragState();
    return active;
}

bool DocumentState::rollbackRotate() {
    const bool active = !m_rotateOrigPos.isEmpty();
    if (active && m_rotateTotalAngle != 0.0) {
        for (const TransformPoint& p : m_rotateOrigPos) {
            writeTransformPoint(m_molecule, p, p.x, p.y);
        }
    }
    m_rotateOrigPos.clear();
    m_rotateTotalAngle = 0.0;
    m_rotateCenterX = 0.0;
    m_rotateCenterY = 0.0;
    return active;
}

bool DocumentState::rollbackScale() {
    const bool active = !m_scaleOrigPos.isEmpty();
    if (active && m_scaleTotalFactor != 1.0) {
        for (const TransformPoint& p : m_scaleOrigPos) {
            writeTransformPoint(m_molecule, p, p.x, p.y);
        }
    }
    m_scaleOrigPos.clear();
    m_scaleAnchorX = 0.0;
    m_scaleAnchorY = 0.0;
    m_scaleTotalFactor = 1.0;
    return active;
}

bool DocumentState::rollbackLiveDrag() {
    const bool mv = rollbackMove();
    const bool rt = rollbackRotate();
    const bool sc = rollbackScale();
    if (mv || rt || sc) {
        m_dirty = m_dirtyBeforeLiveDrag;
    }
    m_bioBeforeLiveDrag.reset();
    m_pendingCommittedLiveDragBio.reset();
    return mv || rt || sc;
}

QList<DocumentState::TransformPoint> DocumentState::snapshotSelectionPoints() const {
    QList<TransformPoint> pts;
    for (AtomId id : selectedAtomsWithGroupMembers()) {
        double x = 0, y = 0;
        if (m_molecule.atomPos(id, x, y)) pts.append({TransformPoint::Kind::Atom, id, x, y});
    }
    for (RxnArrowId id : m_selection.rxnArrows) {
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (!m_molecule.rxnArrowEndpoints(id, x1, y1, x2, y2)) continue;
        pts.append({TransformPoint::Kind::RxnArrowP1, id, x1, y1});
        pts.append({TransformPoint::Kind::RxnArrowP2, id, x2, y2});
        double cx = 0, cy = 0;
        if (m_molecule.rxnArrowCurvature(id, cx, cy)) {
            pts.append({TransformPoint::Kind::RxnArrowCurvature, id, cx, cy});
        }
    }
    for (RxnPlusId id : m_selection.rxnPluses) {
        double x = 0, y = 0;
        if (m_molecule.rxnPlusPos(id, x, y)) pts.append({TransformPoint::Kind::RxnPlus, id, x, y});
    }
    // Multitail arrows deliberately omitted -- see the header's limitation note.
    return pts;
}

void DocumentState::writeTransformPoint(EditableMolecule& mol, const TransformPoint& pt, double nx, double ny) {
    switch (pt.kind) {
        case TransformPoint::Kind::Atom:
            mol.setAtomPos(pt.id, nx, ny);
            break;
        case TransformPoint::Kind::RxnArrowP1: {
            double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (mol.rxnArrowEndpoints(pt.id, x1, y1, x2, y2)) mol.setRxnArrowEndpoints(pt.id, nx, ny, x2, y2);
            break;
        }
        case TransformPoint::Kind::RxnArrowP2: {
            double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            if (mol.rxnArrowEndpoints(pt.id, x1, y1, x2, y2)) mol.setRxnArrowEndpoints(pt.id, x1, y1, nx, ny);
            break;
        }
        case TransformPoint::Kind::RxnArrowCurvature:
            mol.setRxnArrowCurvature(pt.id, nx, ny, true);
            break;
        case TransformPoint::Kind::RxnPlus:
            mol.setRxnPlusPos(pt.id, nx, ny);
            break;
    }
}

void DocumentState::rotateSelectionLive(double angleDelta) {
    if (!std::isfinite(angleDelta)) return;
    if (m_moveGestureActive || m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0) commitMove();
    if (!m_scaleOrigPos.isEmpty()) commitScale();
    if (m_rotateOrigPos.isEmpty()) {
        QList<TransformPoint> pts = snapshotSelectionPoints();
        int pivotCount = 0;
        double cx = 0, cy = 0;
        for (const TransformPoint& p : pts) {
            if (p.kind == TransformPoint::Kind::RxnArrowCurvature) continue;
            cx += p.x;
            cy += p.y;
            ++pivotCount;
        }
        if (pivotCount < 2) return;   // matches QML's endpoint/atom pivot guard
        const double centerX = cx / pivotCount;
        const double centerY = cy / pivotCount;
        bool hasRadius = false;
        for (const TransformPoint& p : pts) {
            if (p.x != centerX || p.y != centerY) { hasRadius = true; break; }
        }
        if (!hasRadius) return;
        m_dirtyBeforeLiveDrag = m_dirty;
        captureLiveDragBioBaselineIfNeeded();
        m_rotateOrigPos = pts;
        m_rotateCenterX = centerX;
        m_rotateCenterY = centerY;
        m_rotateTotalAngle = 0.0;
    }
    const double cx = m_rotateCenterX, cy = m_rotateCenterY;
    const double candidateTotal = m_rotateTotalAngle + angleDelta;
    const double cosA = std::cos(candidateTotal), sinA = std::sin(candidateTotal);

    // Page-boundary hard clamp: freeze before any point moves outward past ±5000,
    // while still permitting inward rotation if a point already sat slightly past the edge.
    for (const TransformPoint& op : m_rotateOrigPos) {
        const double odx = op.x - cx, ody = op.y - cy;
        const double nx = cx + odx * cosA - ody * sinA;
        const double ny = cy + odx * sinA + ody * cosA;
        if ((nx < kPlaceMinX && nx < op.x) || (nx > kPlaceMaxX && nx > op.x) ||
            (ny < kPlaceMinY && ny < op.y) || (ny > kPlaceMaxY && ny > op.y)) return;
    }

    m_rotateTotalAngle = candidateTotal;
    for (const TransformPoint& p : m_rotateOrigPos) {
        const double dx = p.x - cx, dy = p.y - cy;
        writeTransformPoint(m_molecule, p, cx + dx * cosA - dy * sinA, cy + dx * sinA + dy * cosA);
    }
    m_dirty = (m_rotateTotalAngle != 0.0) ? true : m_dirtyBeforeLiveDrag;
    ++m_editRevision;
    ++m_chemistryRevision;
}

namespace {
template <typename Pt>
bool readStoredTransformPoint(const EditableMolecule& mol, const Pt& pt, double& x, double& y) {
    double o1 = 0, o2 = 0;
    using Kind = decltype(pt.kind);
    switch (pt.kind) {
        case Kind::Atom: return mol.atomPos(pt.id, x, y);
        case Kind::RxnArrowP1: return mol.rxnArrowEndpoints(pt.id, x, y, o1, o2);
        case Kind::RxnArrowP2: return mol.rxnArrowEndpoints(pt.id, o1, o2, x, y);
        case Kind::RxnArrowCurvature: return mol.rxnArrowCurvature(pt.id, x, y);
        case Kind::RxnPlus: return mol.rxnPlusPos(pt.id, x, y);
    }
    return false;
}
} // namespace

void DocumentState::commitRotate() {
    if (!m_rotateOrigPos.isEmpty() && m_rotateTotalAngle != 0.0) {
        const double cx = m_rotateCenterX, cy = m_rotateCenterY;
        const double cosA = std::cos(m_rotateTotalAngle), sinA = std::sin(m_rotateTotalAngle);
        bool anyMoved = false;
        for (const TransformPoint& p : m_rotateOrigPos) {
            const double dx = p.x - cx, dy = p.y - cy;
            if (isMove(cx + dx * cosA - dy * sinA - p.x, cy + dx * sinA + dy * cosA - p.y)) {
                anyMoved = true;
                break;
            }
        }
        if (!anyMoved) {
            bool restoredAny = false;
            for (const TransformPoint& p : m_rotateOrigPos) {
                double bx = p.x, by = p.y, ax = p.x, ay = p.y;
                const bool hadBefore = readStoredTransformPoint(m_molecule, p, bx, by);
                writeTransformPoint(m_molecule, p, p.x, p.y);
                if (hadBefore && readStoredTransformPoint(m_molecule, p, ax, ay) && (bx != ax || by != ay))
                    restoredAny = true;
            }
            if (restoredAny) {
                ++m_editRevision;
                ++m_chemistryRevision;
            }
            m_dirty = m_dirtyBeforeLiveDrag;
            m_bioBeforeLiveDrag.reset();
            m_rotateOrigPos.clear();
            m_rotateTotalAngle = 0.0;
            m_rotateCenterX = 0.0;
            m_rotateCenterY = 0.0;
            return;
        }
        QList<TransformPoint> origPos = m_rotateOrigPos;
        const double totalAngle = m_rotateTotalAngle;
        EditableMolecule& mol = m_molecule;
        auto isFirst = std::make_shared<bool>(true);

        // applyAngle(0) writes every point back to its snapshot position
        // (cos0=1, sin0=0 is the identity about the centre) -- that is exactly
        // how the real commitRotate implements its undo.
        auto applyAngle = [&mol, origPos, cx, cy](double angle) {
            const double c = std::cos(angle), s = std::sin(angle);
            for (const TransformPoint& p : origPos) {
                const double dx = p.x - cx, dy = p.y - cy;
                writeTransformPoint(mol, p, cx + dx * c - dy * s, cy + dx * s + dy * c);
            }
        };

        EditCommand cmd;
        cmd.estimatedBytes = 256 + static_cast<size_t>(origPos.size()) * sizeof(TransformPoint);
        cmd.execute = [isFirst, applyAngle, totalAngle]() {
            if (*isFirst) { *isFirst = false; return; }
            applyAngle(totalAngle);
        };
        cmd.invert = [isFirst, applyAngle]() {
            *isFirst = false;
            applyAngle(0.0);
        };
        m_rotateOrigPos.clear();
        m_rotateTotalAngle = 0.0;
        m_rotateCenterX = 0.0;
        m_rotateCenterY = 0.0;
        m_pendingCommittedLiveDragBio = std::exchange(m_bioBeforeLiveDrag, std::nullopt);
        executeCommand(std::move(cmd));
        return;
    }
    if (!m_rotateOrigPos.isEmpty()) m_dirty = m_dirtyBeforeLiveDrag;
    m_bioBeforeLiveDrag.reset();
    m_rotateOrigPos.clear();
    m_rotateTotalAngle = 0.0;
    m_rotateCenterX = 0.0;
    m_rotateCenterY = 0.0;
}

void DocumentState::scaleSelectionLive(double factor, double anchorX, double anchorY) {
    if (!std::isfinite(factor) || !std::isfinite(anchorX) || !std::isfinite(anchorY)) return;
    if (m_moveGestureActive || m_dragDeltaX != 0.0 || m_dragDeltaY != 0.0) commitMove();
    if (!m_rotateOrigPos.isEmpty()) commitRotate();
    if (m_scaleOrigPos.isEmpty()) {
        QList<TransformPoint> pts = snapshotSelectionPoints();
        if (pts.size() < 2) return;   // matches the real pts.length < 2 guard
        bool hasDistance = false;
        for (const TransformPoint& p : pts) {
            if (p.x != anchorX || p.y != anchorY) { hasDistance = true; break; }
        }
        if (!hasDistance) return;
        m_dirtyBeforeLiveDrag = m_dirty;
        captureLiveDragBioBaselineIfNeeded();
        m_scaleOrigPos = pts;
        m_scaleAnchorX = anchorX;
        m_scaleAnchorY = anchorY;
        m_scaleTotalFactor = 1.0;
    }
    // Guard against a handle dragged through its own anchor (collapse/invert).
    const double candidateFactor = std::max(0.05, factor);
    const double ax = m_scaleAnchorX, ay = m_scaleAnchorY;

    // Page-boundary hard clamp: freeze before any point moves outward past ±5000,
    // while permitting inward shrink if a point already sat slightly past the edge.
    for (const TransformPoint& op : m_scaleOrigPos) {
        const double nx = ax + (op.x - ax) * candidateFactor;
        const double ny = ay + (op.y - ay) * candidateFactor;
        if ((nx < kPlaceMinX && nx < op.x) || (nx > kPlaceMaxX && nx > op.x) ||
            (ny < kPlaceMinY && ny < op.y) || (ny > kPlaceMaxY && ny > op.y)) return;
    }

    m_scaleTotalFactor = candidateFactor;
    for (const TransformPoint& p : m_scaleOrigPos)
        writeTransformPoint(m_molecule, p, ax + (p.x - ax) * candidateFactor, ay + (p.y - ay) * candidateFactor);
    m_dirty = (m_scaleTotalFactor != 1.0) ? true : m_dirtyBeforeLiveDrag;
    ++m_editRevision;
    ++m_chemistryRevision;
}

void DocumentState::commitScale() {
    if (!m_scaleOrigPos.isEmpty() && m_scaleTotalFactor != 1.0) {
        const double ax = m_scaleAnchorX, ay = m_scaleAnchorY;
        const double totalFactor = m_scaleTotalFactor;
        bool anyMoved = false;
        for (const TransformPoint& p : m_scaleOrigPos) {
            if (isMove((p.x - ax) * (totalFactor - 1.0), (p.y - ay) * (totalFactor - 1.0))) {
                anyMoved = true;
                break;
            }
        }
        if (!anyMoved) {
            bool restoredAny = false;
            for (const TransformPoint& p : m_scaleOrigPos) {
                double bx = p.x, by = p.y, ax = p.x, ay = p.y;
                const bool hadBefore = readStoredTransformPoint(m_molecule, p, bx, by);
                writeTransformPoint(m_molecule, p, p.x, p.y);
                if (hadBefore && readStoredTransformPoint(m_molecule, p, ax, ay) && (bx != ax || by != ay))
                    restoredAny = true;
            }
            if (restoredAny) {
                ++m_editRevision;
                ++m_chemistryRevision;
            }
            m_dirty = m_dirtyBeforeLiveDrag;
            m_bioBeforeLiveDrag.reset();
            m_scaleOrigPos.clear();
            m_scaleAnchorX = 0.0;
            m_scaleAnchorY = 0.0;
            m_scaleTotalFactor = 1.0;
            return;
        }
        QList<TransformPoint> origPos = m_scaleOrigPos;
        EditableMolecule& mol = m_molecule;
        auto isFirst = std::make_shared<bool>(true);

        // applyFactor(1) writes every point back to its snapshot position --
        // exactly how the real commitScale implements its undo.
        auto applyFactor = [&mol, origPos, ax, ay](double factor) {
            for (const TransformPoint& p : origPos)
                writeTransformPoint(mol, p, ax + (p.x - ax) * factor, ay + (p.y - ay) * factor);
        };

        EditCommand cmd;
        cmd.estimatedBytes = 256 + static_cast<size_t>(origPos.size()) * sizeof(TransformPoint);
        cmd.execute = [isFirst, applyFactor, totalFactor]() {
            if (*isFirst) { *isFirst = false; return; }
            applyFactor(totalFactor);
        };
        cmd.invert = [isFirst, applyFactor]() {
            *isFirst = false;
            applyFactor(1.0);
        };
        m_scaleOrigPos.clear();
        m_scaleAnchorX = 0.0;
        m_scaleAnchorY = 0.0;
        m_scaleTotalFactor = 1.0;
        m_pendingCommittedLiveDragBio = std::exchange(m_bioBeforeLiveDrag, std::nullopt);
        executeCommand(std::move(cmd));
        return;
    }
    if (!m_scaleOrigPos.isEmpty()) m_dirty = m_dirtyBeforeLiveDrag;
    m_bioBeforeLiveDrag.reset();
    m_scaleOrigPos.clear();
    m_scaleAnchorX = 0.0;
    m_scaleAnchorY = 0.0;
    m_scaleTotalFactor = 1.0;
}

void DocumentState::alignAtoms(const QString& direction) {
    if (m_selection.atoms.size() < 2) return;

    const bool horizontal = (direction == QStringLiteral("left") || direction == QStringLiteral("right")
                              || direction == QStringLiteral("centerH"));
    const bool vertical = (direction == QStringLiteral("top") || direction == QStringLiteral("bottom")
                            || direction == QStringLiteral("centerV"));
    if (!horizontal && !vertical) return;

    QList<AtomId> ids;
    QList<QPointF> oldPos;
    double minV = 0, maxV = 0, sumV = 0;
    for (AtomId id : m_selection.atoms) {
        double x = 0, y = 0;
        if (!m_molecule.atomPos(id, x, y)) continue;
        double v = horizontal ? x : y;
        if (ids.isEmpty()) { minV = maxV = v; }
        else {
            if (v < minV) minV = v;
            if (v > maxV) maxV = v;
        }
        sumV += v;
        ids.append(id);
        oldPos.append(QPointF(x, y));
    }
    if (ids.size() < 2) return;

    double target;
    if (direction == QStringLiteral("left") || direction == QStringLiteral("top")) target = minV;
    else if (direction == QStringLiteral("right") || direction == QStringLiteral("bottom")) target = maxV;
    else target = sumV / ids.size();
    if (!isMove(maxV - target, target - minV)) return; // already in line

    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.execute = [&mol, ids, oldPos, horizontal, target]() {
        for (int i = 0; i < ids.size(); ++i) {
            double x = oldPos[i].x(), y = oldPos[i].y();
            if (horizontal) x = target; else y = target;
            mol.setAtomPos(ids[i], x, y);
        }
    };
    cmd.invert = [&mol, ids, oldPos]() {
        for (int i = 0; i < ids.size(); ++i) mol.setAtomPos(ids[i], oldPos[i].x(), oldPos[i].y());
    };
    executeCommand(std::move(cmd));
}

void DocumentState::distributeAtoms(const QString& direction) {
    if (m_selection.atoms.size() < 3) return;

    const bool horizontal = (direction == QStringLiteral("horizontal"));

    QList<AtomId> ids;
    QList<QPointF> oldPos;
    QList<double> coordFor;
    for (AtomId id : m_selection.atoms) {
        double x = 0, y = 0;
        if (!m_molecule.atomPos(id, x, y)) continue;
        ids.append(id);
        oldPos.append(QPointF(x, y));
        coordFor.append(horizontal ? x : y);
    }
    if (ids.size() < 3) return;

    QList<int> order;
    for (int i = 0; i < ids.size(); ++i) order.append(i);
    std::sort(order.begin(), order.end(), [&coordFor](int a, int b) { return coordFor[a] < coordFor[b]; });

    const double minC = coordFor[order.first()];
    const double maxC = coordFor[order.last()];
    const double step = (maxC - minC) / (order.size() - 1);

    QList<AtomId> sortedIds;
    QList<QPointF> sortedOldPos;
    QList<double> newCoord;
    bool moves = false;
    for (int i = 0; i < order.size(); ++i) {
        sortedIds.append(ids[order[i]]);
        sortedOldPos.append(oldPos[order[i]]);
        newCoord.append(minC + step * i);
        moves = moves || isMove(newCoord[i] - coordFor[order[i]], 0);
    }
    if (!moves) return; // already evenly spaced

    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.execute = [&mol, sortedIds, sortedOldPos, newCoord, horizontal]() {
        for (int i = 0; i < sortedIds.size(); ++i) {
            double x = sortedOldPos[i].x(), y = sortedOldPos[i].y();
            if (horizontal) x = newCoord[i]; else y = newCoord[i];
            mol.setAtomPos(sortedIds[i], x, y);
        }
    };
    cmd.invert = [&mol, sortedIds, sortedOldPos]() {
        for (int i = 0; i < sortedIds.size(); ++i) mol.setAtomPos(sortedIds[i], sortedOldPos[i].x(), sortedOldPos[i].y());
    };
    executeCommand(std::move(cmd));
}

double DocumentState::largestEmptyAngleAt(AtomId id) const {
    const double kPi = 3.14159265358979323846;
    double ax = 0, ay = 0;
    if (!m_molecule.atomPos(id, ax, ay)) return 0.0;

    QList<double> neighborAngles;
    for (AtomId nid : m_molecule.neighborAtomIds(id)) {
        double nx = 0, ny = 0;
        if (!m_molecule.atomPos(nid, nx, ny)) continue;
        neighborAngles.append(std::atan2(ny - ay, nx - ax));
    }

    if (neighborAngles.isEmpty()) return 0.0;
    if (neighborAngles.size() == 1) return neighborAngles.first() + 2.61799;

    std::sort(neighborAngles.begin(), neighborAngles.end());
    double maxGap = 0.0, bestAngle = 0.0;
    for (int i = 0; i < neighborAngles.size(); ++i) {
        double a1 = neighborAngles[i];
        double a2 = neighborAngles[(i + 1) % neighborAngles.size()];
        double gap = a2 - a1;
        while (gap <= 0) gap += 2.0 * kPi;
        if (gap > maxGap) {
            maxGap = gap;
            bestAngle = a1 + gap / 2.0;
        }
    }
    return bestAngle;
}

void DocumentState::layoutSelectedChain() {
    QList<AtomId> sel;
    for (AtomId id : m_selection.atoms) sel.append(id);
    if (sel.isEmpty()) return;

    // Gate 1: classify every bond touching the selection. Both ends selected -> internal
    // (builds the chain graph). Exactly one end selected -> a candidate attachment point to
    // the rest of the structure. Exactly one such attachment bond must exist.
    QHash<AtomId, QList<AtomId>> internalAdj;
    for (AtomId id : sel) internalAdj[id] = QList<AtomId>();

    struct Anchor { AtomId insideId; AtomId outsideId; };
    QList<Anchor> anchorBonds;

    for (BondId bid : m_molecule.bondIds()) {
        AtomId a = -1, b = -1;
        if (!m_molecule.bondEndpoints(bid, a, b)) continue;
        bool aSel = m_selection.atoms.contains(a);
        bool bSel = m_selection.atoms.contains(b);
        if (aSel && bSel) {
            internalAdj[a].append(b);
            internalAdj[b].append(a);
        } else if (aSel != bSel) {
            anchorBonds.append(aSel ? Anchor{a, b} : Anchor{b, a});
        }
    }

    if (anchorBonds.size() != 1) return;

    // Gate 2: no selected atom may have more than 2 internal neighbors (rules out branching).
    for (AtomId id : sel) {
        if (internalAdj.value(id).size() > 2) return;
    }

    // Gate 3: walk the chain from the atom adjacent to the anchor, refusing to revisit any
    // atom. Must visit every selected atom exactly once. NOTE: this does not reject a clean
    // cycle (every atom at or under the degree-2 cap already enforced by gate 2) -- the walk
    // simply traces once around the ring and stops once it has visited sel.size() atoms,
    // without ever needing the ring-closing bond. Only a genuinely disconnected sub-group
    // (unreachable atoms) makes chain.size() end up short of sel.size(). This matches the real
    // code's actual behavior exactly -- see spec precision note.
    Anchor anchor = anchorBonds.first();
    QList<AtomId> chain;
    chain.append(anchor.insideId);
    QSet<AtomId> visited;
    visited.insert(anchor.insideId);
    AtomId prevId = -1;
    AtomId curId = anchor.insideId;
    while (chain.size() < sel.size()) {
        AtomId nextId = -1;
        for (AtomId n : internalAdj.value(curId)) {
            if (n != prevId && !visited.contains(n)) { nextId = n; break; }
        }
        if (nextId < 0) break;
        chain.append(nextId);
        visited.insert(nextId);
        prevId = curId;
        curId = nextId;
    }
    if (chain.size() != sel.size()) return;

    // Gate 4: re-fetch the anchor's outside atom (real code re-fetches anchorAtom after the
    // walk and bails if missing). In practice this atom always exists since it came from a
    // real bond endpoint found in gate 1, but the check doubles as fetching the coordinates
    // needed for placement, so it's not dead weight to skip.
    double ax = 0, ay = 0;
    if (!m_molecule.atomPos(anchor.outsideId, ax, ay)) return;

    const double kPi = 3.14159265358979323846;
    double theta = largestEmptyAngleAt(anchor.outsideId);
    double half = kPi / 6.0;

    QList<QPointF> oldPositions;
    for (AtomId id : chain) {
        double x = 0, y = 0;
        m_molecule.atomPos(id, x, y);
        oldPositions.append(QPointF(x, y));
    }

    QList<QPointF> newPositions;
    double px = ax, py = ay;
    for (int k = 0; k < chain.size(); ++k) {
        double ang = theta + ((k % 2 == 0) ? half : -half);
        px += m_drawingStyle.bondLength * std::cos(ang);
        py += m_drawingStyle.bondLength * std::sin(ang);
        newPositions.append(QPointF(px, py));
    }

    EditableMolecule& mol = m_molecule;
    EditCommand cmd;
    cmd.execute = [&mol, chain, newPositions]() {
        for (int i = 0; i < chain.size(); ++i) mol.setAtomPos(chain[i], newPositions[i].x(), newPositions[i].y());
    };
    cmd.invert = [&mol, chain, oldPositions]() {
        for (int i = 0; i < chain.size(); ++i) mol.setAtomPos(chain[i], oldPositions[i].x(), oldPositions[i].y());
    };
    executeCommand(std::move(cmd));
}

void DocumentState::resetAllDragState() {
    resetMoveDragState();
    m_rotateOrigPos.clear();
    m_rotateTotalAngle = 0.0;
    m_rotateCenterX = 0.0;
    m_rotateCenterY = 0.0;
    m_scaleOrigPos.clear();
    m_scaleAnchorX = 0.0;
    m_scaleAnchorY = 0.0;
    m_scaleTotalFactor = 1.0;
}

void DocumentState::applyRingAlternation(const QList<AtomId>& ringAtoms, const QList<OldBondType>& oldBonds, bool aromatic) {
    int n = ringAtoms.size();
    if (n < 3) return;
    EditableMolecule& mol = m_molecule;

    auto findOldOrder = [&oldBonds](AtomId a, AtomId b) -> int {
        for (const OldBondType& ob : oldBonds) {
            if ((ob.a == a && ob.b == b) || (ob.a == b && ob.b == a)) return ob.order;
        }
        return -1;
    };

    QList<BondId> edgeBondIds;
    QList<int> edgeAnchorType;
    int anchorIdx = -1;
    for (int k = 0; k < n; ++k) {
        AtomId a1 = ringAtoms[k], a2 = ringAtoms[(k + 1) % n];
        edgeBondIds.append(mol.findBond(a1, a2));
        int anchorType = findOldOrder(a1, a2);
        edgeAnchorType.append(anchorType);
        if (anchorType != -1 && anchorIdx == -1) anchorIdx = k;
    }

    if (anchorIdx == -1) {
        // Freestanding ring: no fusion seam.
        if (!aromatic) return;
        if (n != 6) return;
        for (int k = 0; k < n; ++k) {
            if (edgeBondIds[k] >= 0) mol.setBondOrderValue(edgeBondIds[k], (k % 2 == 0) ? 2 : 1);
        }
        return;
    }

    // Fused, but explicitly non-aromatic: every new edge was already created
    // single, and the anchor edge keeps its own pre-existing type untouched
    // below -- nothing to alternate.
    if (!aromatic) return;

    // Only a clean single-seam alternation is handled; odd-sized fused rings
    // keep whichever pre-existing bonds they already had.
    if (n % 2 != 0) return;

    // Walk the new edges from the seam and make an edge double only when neither endpoint
    // already carries a multiple bond. A fixed 1,2,1,2,1 pattern is right only when the
    // seam atoms are already double-bonded (a double seam, or a single seam inside an
    // alternating ring such as naphthalene's); fusing onto a plain single bond (a
    // cyclohexane edge) needs 2,1,2,1,2, otherwise the new ring gets only two double bonds.
    // Aromatic (order 4) bonds count as multiple, so aromatic seams keep 1,2,1,2,1.
    auto hasMultipleBond = [&mol](AtomId atom) {
        for (AtomId nb : mol.neighborAtomIds(atom)) {
            if (mol.bondOrder(mol.findBond(atom, nb)) >= 2) return true;
        }
        return false;
    };
    for (int step = 1; step < n; ++step) {
        int k = (anchorIdx + step) % n;
        if (edgeAnchorType[k] != -1) continue;   // another pre-existing edge: leave untouched
        if (edgeBondIds[k] >= 0) mol.setBondOrderValue(edgeBondIds[k], 1);
    }
    for (int step = 1; step < n; ++step) {
        int k = (anchorIdx + step) % n;
        if (edgeAnchorType[k] != -1) continue;
        if (edgeBondIds[k] < 0) continue;
        AtomId a1 = ringAtoms[k], a2 = ringAtoms[(k + 1) % n];
        if (!hasMultipleBond(a1) && !hasMultipleBond(a2))
            mol.setBondOrderValue(edgeBondIds[k], 2);
    }
}

void DocumentState::addRing(const QList<double>& coords, bool aromatic) {
    if (coords.size() < 6 || coords.size() % 2 != 0) return;   // need >= 3 points, even length
    commitPendingLiveTransform();

    EditableMolecule& mol = m_molecule;
    auto createdAtoms = std::make_shared<QList<AtomId>>();
    auto createdBonds = std::make_shared<QList<BondId>>();

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [this, &mol, coords, aromatic, createdAtoms, createdBonds]() {
        createdAtoms->clear();
        createdBonds->clear();

        // Bond types the ring might fuse onto, captured from the structure
        // as it stood BEFORE this ring is added.
        QList<OldBondType> oldBonds;
        for (BondId bid : mol.bondIds()) {
            AtomId a = -1, b = -1;
            if (mol.bondEndpoints(bid, a, b)) oldBonds.append({a, b, mol.bondOrder(bid)});
        }

        int n = coords.size() / 2;
        QList<AtomId> ringAtoms;
        for (int i = 0; i < n; ++i) {
            AtomId aid = mol.addAtom(QStringLiteral("C"), coords[i * 2], coords[i * 2 + 1]);
            ringAtoms.append(aid);
            createdAtoms->append(aid);
        }
        // All ring bonds start single; correct alternation is derived after
        // fusion, once we know whether any edge coincides with a pre-existing
        // bond.
        for (int i = 0; i < n; ++i) {
            BondId bid = mol.addBond(ringAtoms[i], ringAtoms[(i + 1) % n], 1);
            if (bid >= 0) createdBonds->append(bid);
        }

        EditableMolecule::MergeResult mergeResult = mol.mergeOverlappingAtoms(0.1, *createdAtoms);
        QList<AtomId> survivors;
        for (AtomId a : *createdAtoms) {
            if (!mergeResult.mergedAway.contains(a)) survivors.append(a);
        }
        *createdAtoms = survivors;
        for (BondId b : mergeResult.createdBonds) createdBonds->append(b);

        QList<AtomId> finalRingAtoms;
        for (AtomId a : ringAtoms) finalRingAtoms.append(mergeResult.mergedAway.value(a, a));

        applyRingAlternation(finalRingAtoms, oldBonds, aromatic);

        // Post-placement cleanup: normalize bond lengths for newly added atoms
        double targetBondLength = m_drawingStyle.bondLength;
        EditableMolecule::MergeResult cleanupMerge;
        PlacementCleanup::cleanupPlacement(mol, *createdAtoms, targetBondLength, &cleanupMerge);
        if (!cleanupMerge.mergedAway.isEmpty()) {
            QList<AtomId> cleanSurvivors;
            for (AtomId a : *createdAtoms) {
                if (!cleanupMerge.mergedAway.contains(a)) cleanSurvivors.append(a);
            }
            *createdAtoms = cleanSurvivors;
        }
        for (BondId b : cleanupMerge.createdBonds) createdBonds->append(b);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    // Placed exactly on top of the same structure, it merges away completely.
    cmd.changed = [&mol, was = skeletonOf(mol)]() { return skeletonOf(mol) != was; };
    executeCommand(std::move(cmd));
}

void DocumentState::addChain(double x1, double y1, double x2, double y2) {
    if (!std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(x2) || !std::isfinite(y2)) return;
    commitPendingLiveTransform();
    // Page-boundary clamp of the two INPUT endpoints, before any geometry is
    // derived -- matches the real addChain's _clampToPage(x1,y1)/_clampToPage(x2,y2).
    x1 = std::max(kPlaceMinX, std::min(kPlaceMaxX, x1));
    y1 = std::max(kPlaceMinY, std::min(kPlaceMaxY, y1));
    x2 = std::max(kPlaceMinX, std::min(kPlaceMaxX, x2));
    y2 = std::max(kPlaceMinY, std::min(kPlaceMaxY, y2));

    const double kPi = 3.14159265358979323846;
    double dx = x2 - x1, dy = y2 - y1;
    double dist = std::sqrt(dx * dx + dy * dy);
    const double effBondLen = (std::isfinite(m_drawingStyle.bondLength) && m_drawingStyle.bondLength > 0.0)
                                  ? m_drawingStyle.bondLength
                                  : 1.5;
    const double rawBonds = std::isfinite(dist) ? std::round(dist / effBondLen) : 1.0;
    const int kMaxChainBonds = 200;
    int nBonds = static_cast<int>(std::clamp(rawBonds, 1.0, static_cast<double>(kMaxChainBonds)));
    const double effAngle = std::clamp(
        std::isfinite(m_drawingStyle.chainAngleDeg) ? m_drawingStyle.chainAngleDeg : 120.0,
        60.0, 150.0);
    double theta = std::atan2(dy, dx);
    double half = ((180.0 - effAngle) * 0.5) * (kPi / 180.0);

    EditableMolecule& mol = m_molecule;
    auto createdAtoms = std::make_shared<QList<AtomId>>();
    auto createdBonds = std::make_shared<QList<BondId>>();

    double bondLength = effBondLen;
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, x1, y1, nBonds, theta, half, bondLength, createdAtoms, createdBonds]() {
        createdAtoms->clear();
        createdBonds->clear();

        QList<AtomId> chainAtoms;
        double px = x1, py = y1;
        for (int i = 0; i <= nBonds; ++i) {
            AtomId aid = mol.addAtom(QStringLiteral("C"), px, py);
            chainAtoms.append(aid);
            createdAtoms->append(aid);
            if (i > 0) {
                BondId bid = mol.addBond(chainAtoms[i - 1], chainAtoms[i], 1);
                if (bid >= 0) createdBonds->append(bid);
            }
            double ang = theta + ((i % 2 == 0) ? half : -half);
            px += bondLength * std::cos(ang);
            py += bondLength * std::sin(ang);
        }

        EditableMolecule::MergeResult mergeResult = mol.mergeOverlappingAtoms(0.1, *createdAtoms);
        QList<AtomId> survivors;
        for (AtomId a : *createdAtoms) {
            if (!mergeResult.mergedAway.contains(a)) survivors.append(a);
        }
        *createdAtoms = survivors;
        for (BondId b : mergeResult.createdBonds) createdBonds->append(b);

        // Post-placement cleanup: normalize bond lengths for newly added atoms
        EditableMolecule::MergeResult cleanupMerge;
        PlacementCleanup::cleanupPlacement(mol, *createdAtoms, bondLength, &cleanupMerge);
        if (!cleanupMerge.mergedAway.isEmpty()) {
            QList<AtomId> cleanSurvivors;
            for (AtomId a : *createdAtoms) {
                if (!cleanupMerge.mergedAway.contains(a)) cleanSurvivors.append(a);
            }
            *createdAtoms = cleanSurvivors;
        }
        for (BondId b : cleanupMerge.createdBonds) createdBonds->append(b);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    // Placed exactly on top of the same structure, it merges away completely.
    cmd.changed = [&mol, was = skeletonOf(mol)]() { return skeletonOf(mol) != was; };
    executeCommand(std::move(cmd));
}

static int resolveTemplateHandle(const TemplateLibrary& lib, const QString& nameOrToolId) {
    if (nameOrToolId.startsWith(QLatin1String("FG_"))) {
        return lib.functionalGroup(nameOrToolId.mid(3));
    }
    if (nameOrToolId.startsWith(QLatin1String("SS_"))) {
        return lib.saltOrSolvent(nameOrToolId.mid(3));
    }
    if (nameOrToolId.startsWith(QLatin1String("LIB_"))) {
        return lib.libraryTemplate(nameOrToolId.mid(4));
    }
    int h = lib.functionalGroup(nameOrToolId);
    if (h < 0) h = lib.saltOrSolvent(nameOrToolId);
    if (h < 0) h = lib.libraryTemplate(nameOrToolId);
    return h;
}

static QString stripTemplateCategoryPrefix(const QString& nameOrToolId) {
    if (nameOrToolId.startsWith(QLatin1String("LIB_"))) return nameOrToolId.mid(4);
    if (nameOrToolId.startsWith(QLatin1String("FG_")) || nameOrToolId.startsWith(QLatin1String("SS_"))) {
        return nameOrToolId.mid(3);
    }
    return nameOrToolId;
}

DocumentState::FunctionalGroupPlacement DocumentState::computeFunctionalGroupPlacement(
    const TemplateLibrary& lib, const QString& fgName, double cx, double cy, AtomId targetAtomId) {
    cx = std::max(kPlaceMinX, std::min(kPlaceMaxX, cx));
    cy = std::max(kPlaceMinY, std::min(kPlaceMaxY, cy));

    FunctionalGroupPlacement result;

    int fgHandle = resolveTemplateHandle(lib, fgName);

    if (fgHandle < 0 || indigoCountAtoms(fgHandle) == 0) return result;   // valid stays false

    EditableMolecule& mol = m_molecule;

    // IMPORTANT (see Global Constraints, "sequencing consequence for Tasks
    // 4/5"): TemplateLibrary owns its own Indigo session, separate from
    // m_molecule's. Every direct indigo* call against fgHandle below MUST
    // happen before the first call into `mol` (mol.atomPos, below) --
    // EditableMolecule's own methods activate THEIR session on entry, which
    // would silently invalidate fgHandle for any later indigo* call in this
    // scope. So: find the attach point, compute the template's own bounding
    // box, AND capture the Molfile text (the only thing safe to carry across
    // the session boundary and into the command lambda, which may run again
    // much later via redo()) all first -- only then touch `mol`.

    int templateAttachIdx = -1;
    if (indigoCountSuperatoms(fgHandle) > 0) {
        int sup = indigoGetSuperatom(fgHandle, 0);
        if (sup >= 0) {
            int apIter = indigoIterateSGroupAttachmentPoints(sup);
            if (apIter >= 0) {
                int ap = indigoNext(apIter);
                if (ap > 0) { templateAttachIdx = indigoGetSGroupAttachmentPointAtomIdx(ap); indigoFree(ap); }
                indigoFree(apIter);
            }
            indigoFree(sup);
        }
    }

    double minX = 0, maxX = 0, minY = 0, maxY = 0, attachX = 0, attachY = 0;
    bool haveAttachPos = false;
    {
        int aIter = indigoIterateAtoms(fgHandle);
        if (aIter >= 0) {
            bool any = false;
            int a;
            while ((a = indigoNext(aIter)) > 0) {
                float* xyz = indigoXYZ(a);
                if (xyz) {
                    if (!any) { minX = maxX = xyz[0]; minY = maxY = xyz[1]; any = true; }
                    else {
                        if (xyz[0] < minX) minX = xyz[0];
                        if (xyz[0] > maxX) maxX = xyz[0];
                        if (xyz[1] < minY) minY = xyz[1];
                        if (xyz[1] > maxY) maxY = xyz[1];
                    }
                    if (indigoIndex(a) == templateAttachIdx) { attachX = xyz[0]; attachY = xyz[1]; haveAttachPos = true; }
                }
                indigoFree(a);
            }
            indigoFree(aIter);
        }
    }

    // Find the attach atom's overall bonded-neighbor direction within the template itself, to
    // know which direction the template's own substituent "points" by default. "First bonded
    // neighbor" is only well-defined when the attach atom has exactly one template-internal bond;
    // when it has two or more (common: 39/61 real templates), picking just the first one is
    // arbitrary (whichever bond happens to come first in molfile atom order) and was found to
    // systematically place a grafted branch on top of an already-existing bond at the target atom
    // in many real cases -- defeating the point of this feature. Instead, accumulate ALL of the
    // attach atom's internal-bond unit-vector directions and use their mean direction (average
    // unit vector, re-normalized via atan2). With exactly one bond this reduces to the original
    // single-bond direction; with 2+ bonds it points along the group's overall "bulk" direction
    // instead of an arbitrary single bond.
    // std::nullopt (not 0.0) when the attach atom has no template-internal bonds at all -- a
    // genuinely atom-only template, no known real case, but this must not silently rotate by a
    // meaningless 0-degree angle in that case. Also std::nullopt if every neighbor direction
    // happens to cancel out exactly (a symmetric case, unlikely but possible) -- translate-only
    // is the safe fallback rather than dividing by ~zero into a meaningless angle.
    std::optional<double> templateAngle;
    if (templateAttachIdx >= 0) {
        double sumX = 0, sumY = 0;
        bool anyNeighbor = false;
        int bIter = indigoIterateBonds(fgHandle);
        if (bIter >= 0) {
            int b;
            while ((b = indigoNext(bIter)) > 0) {
                int src = indigoSource(b), dst = indigoDestination(b);
                int srcIdx = indigoIndex(src), dstIdx = indigoIndex(dst);
                int neighborAtomHandle = -1;
                if (srcIdx == templateAttachIdx) neighborAtomHandle = dst;
                else if (dstIdx == templateAttachIdx) neighborAtomHandle = src;
                if (neighborAtomHandle >= 0) {
                    float* nxyz = indigoXYZ(neighborAtomHandle);
                    if (nxyz) {
                        double a = std::atan2(nxyz[1] - attachY, nxyz[0] - attachX);
                        sumX += std::cos(a);
                        sumY += std::sin(a);
                        anyNeighbor = true;
                    }
                }
                indigoFree(src); indigoFree(dst); indigoFree(b);
                // do NOT break -- must visit every bond touching the attach atom, not just the first
            }
            indigoFree(bIter);
        }
        if (anyNeighbor && std::hypot(sumX, sumY) > 1e-6) {
            templateAngle = std::atan2(sumY, sumX);
        }
    }

    QVector<double> internalBondLengths;
    {
        int bLenIter = indigoIterateBonds(fgHandle);
        if (bLenIter >= 0) {
            int b;
            while ((b = indigoNext(bLenIter)) > 0) {
                int src = indigoSource(b), dst = indigoDestination(b);
                double sx = 0.0, sy = 0.0;
                bool haveSrc = false;
                if (src >= 0) {
                    if (float* sxyz = indigoXYZ(src)) {
                        sx = static_cast<double>(sxyz[0]);
                        sy = static_cast<double>(sxyz[1]);
                        haveSrc = true;
                    }
                }
                double dxAtom = 0.0, dyAtom = 0.0;
                bool haveDst = false;
                if (dst >= 0) {
                    if (float* dxyz = indigoXYZ(dst)) {
                        dxAtom = static_cast<double>(dxyz[0]);
                        dyAtom = static_cast<double>(dxyz[1]);
                        haveDst = true;
                    }
                }
                if (haveSrc && haveDst) {
                    const double bl = std::hypot(dxAtom - sx, dyAtom - sy);
                    if (std::isfinite(bl) && bl > 1e-4) {
                        internalBondLengths.append(bl);
                    }
                }
                if (src >= 0) indigoFree(src);
                if (dst >= 0) indigoFree(dst);
                indigoFree(b);
            }
            indigoFree(bLenIter);
        }
    }
    double medianInternalBondLen = 0.0;
    if (!internalBondLengths.isEmpty()) {
        std::sort(internalBondLengths.begin(), internalBondLengths.end());
        const int mid = internalBondLengths.size() / 2;
        medianInternalBondLen = (internalBondLengths.size() % 2 == 1)
            ? internalBondLengths[mid]
            : 0.5 * (internalBondLengths[mid - 1] + internalBondLengths[mid]);
    }

    // Last thing done against TemplateLibrary's session: capture the
    // structure as Molfile text. Everything from here on touches only `mol`
    // (a different session) and plain captured values.
    QString fgMolfile = lib.molfileText(fgHandle);

    bool graft = (targetAtomId >= 0) && templateAttachIdx >= 0;
    double targetX = 0, targetY = 0;
    if (graft) graft = mol.atomPos(targetAtomId, targetX, targetY);

    // Reuse BondAngleSuggester::suggestAngle (1-or-2-neighbor targets) or, when it returns
    // nullopt (0-or-3-plus-neighbor targets), suggestFallbackAngle -- build both functions'
    // atomsById/bondsList inputs from EditableMolecule directly (mol already has full graph
    // access) rather than threading V8Process's m_primitives down into DocumentState, which has
    // no existing dependency on it. This is needed whenever `graft` is true now, regardless of
    // whether templateAngle has a value -- the placement-offset angle below no longer depends on
    // templateAngle at all (only whether the TEMPLATE'S OWN SHAPE gets rotated, via useRotation,
    // still does).
    //
    // NOTE: this graft-path angle computation reads directly from EditableMolecule (the real,
    // uncollapsed molecule graph), while the separate live-preview computation in
    // AppController.cpp / V8Process::suggestFragmentAttachPoint reads from m_primitives (the
    // rendered view, where a collapsed superatom group appears as a single synthetic atom at the
    // group's centroid with no internal bonds/grandparents visible). These two views can disagree
    // for a target atom adjacent to a collapsed group, so the live drag/hover preview angle and
    // the actual committed graft angle can differ in that specific case. This is a known,
    // currently-undocumented residual gap, not something this fix solves -- just something the
    // next person touching this code needs to know about.
    std::optional<double> suggestedAngle;
    if (graft) {
        QVariantMap atomsById;
        for (AtomId id : mol.atomIds()) {
            double x = 0, y = 0;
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
        suggestedAngle = BondAngleSuggester::suggestAngle(targetAtomId, atomsById, bondsList);
        if (!suggestedAngle.has_value()) {
            suggestedAngle = BondAngleSuggester::suggestFallbackAngle(targetAtomId, atomsById, bondsList);
        }
    }

    // The point the template's attach atom must actually land at: one bond length (m_drawingStyle.bondLength)
    // away from the target along the placement angle above, NOT exactly on top of the target --
    // sprout semantics, not fusion. Falls back to the target's own position (attachTargetX/Y ==
    // targetX/Y) only if graft is false or somehow no angle at all is available (defensive; in
    // practice suggestedAngle always has a value whenever graft is true, since
    // suggestFallbackAngle never returns nullopt for a known atom).
    double attachTargetX = targetX, attachTargetY = targetY;
    if (graft && suggestedAngle.has_value()) {
        attachTargetX = targetX + m_drawingStyle.bondLength * std::cos(*suggestedAngle);
        attachTargetY = targetY + m_drawingStyle.bondLength * std::sin(*suggestedAngle);
    }

    // Compute the placement offset: align attach-atom-to-attachTarget if grafting,
    // else scale free-floating templates to the document bond length and center on (cx, cy).
    const double targetBL = (std::isfinite(m_drawingStyle.bondLength) && m_drawingStyle.bondLength > 1e-4)
        ? m_drawingStyle.bondLength
        : kBondLength;
    const double templateScale = (!graft && medianInternalBondLen > 1e-4)
        ? (targetBL / medianInternalBondLen)
        : 1.0;

    double dx = 0, dy = 0;
    if (graft) {
        dx = attachTargetX - attachX;
        dy = attachTargetY - attachY;
    } else {
        const double centerX = (minX + maxX) / 2.0;
        const double centerY = (minY + maxY) / 2.0;
        dx = cx - centerX * templateScale;
        dy = cy - centerY * templateScale;
    }

    bool useRotation = graft && templateAngle.has_value() && suggestedAngle.has_value() && haveAttachPos;
    double rotateBy = useRotation ? (*suggestedAngle - *templateAngle) : 0.0;

    result.valid = true;
    result.fgMolfile = fgMolfile;
    result.templateAttachIdx = templateAttachIdx;
    result.graft = graft;
    result.useRotation = useRotation;
    result.scale = templateScale;
    result.cosR = std::cos(rotateBy);
    result.sinR = std::sin(rotateBy);
    result.attachX = attachX;
    result.attachY = attachY;
    result.targetX = targetX;
    result.targetY = targetY;
    result.attachTargetX = attachTargetX;
    result.attachTargetY = attachTargetY;
    result.dx = dx;
    result.dy = dy;
    return result;
}

void DocumentState::insertFunctionalGroup(const TemplateLibrary& lib, const QString& fgName,
                                           double cx, double cy, AtomId targetAtomId, bool fullStructure) {
    EditableMolecule& mol = m_molecule;
    const QString bareName = stripTemplateCategoryPrefix(fgName);
    FunctionalGroupPlacement p = computeFunctionalGroupPlacement(lib, fgName, cx, cy, targetAtomId);

    if (!p.valid) {
        // Fallback: a single placeholder atom labeled bareName. Matches
        // computeFunctionalGroupPlacement's own condition for returning valid=false (template not
        // found or structurally empty). cx/cy re-clamped here since
        // computeFunctionalGroupPlacement clamps its own local copy but does not return it.
        double ccx = std::max(kPlaceMinX, std::min(kPlaceMaxX, cx));
        double ccy = std::max(kPlaceMinY, std::min(kPlaceMaxY, cy));
        auto idBox = std::make_shared<AtomId>(-1);
        EditCommand cmd;
        cmd.execute = [&mol, idBox, bareName, ccx, ccy]() { *idBox = mol.addAtom(bareName, ccx, ccy); };
        cmd.invert = [&mol, idBox]() { mol.removeAtom(*idBox); };
        executeCommand(std::move(cmd));
        return;
    }

    auto createdAtoms = std::make_shared<QList<AtomId>>();
    auto createdBonds = std::make_shared<QList<BondId>>();
    auto createdSGroups = std::make_shared<QList<SGroupId>>();

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [this, &mol, fgMolfile = p.fgMolfile, bareName, scale = p.scale, dx = p.dx, dy = p.dy, useRotation = p.useRotation,
                   cosR = p.cosR, sinR = p.sinR, attachX = p.attachX, attachY = p.attachY,
                   attachTargetX = p.attachTargetX, attachTargetY = p.attachTargetY,
                   templateAttachIdx = p.templateAttachIdx,
                   graft = p.graft, targetAtomId, fullStructure,
                   createdAtoms, createdBonds, createdSGroups]() {
        createdAtoms->clear();
        createdBonds->clear();
        createdSGroups->clear();

        EditableMolecule::InsertResult result = useRotation
            ? mol.insertStructure(fgMolfile, [attachX, attachY, cosR, sinR, attachTargetX, attachTargetY](double x, double y) {
                  double rx = x - attachX, ry = y - attachY;
                  double rotX = rx * cosR - ry * sinR;
                  double rotY = rx * sinR + ry * cosR;
                  return QPointF(rotX + attachTargetX, rotY + attachTargetY);
              })
            : mol.insertStructure(fgMolfile, [scale, dx, dy](double x, double y) {
                  return QPointF(x * scale + dx, y * scale + dy);
              });
        *createdAtoms = result.createdAtoms;
        *createdBonds = result.createdBonds;
        *createdSGroups = result.createdSGroups;

        if (graft && templateAttachIdx >= 0) {
            AtomId newAttachAtom = result.sourceIndexToNewAtomId.value(templateAttachIdx, -1);
            if (newAttachAtom >= 0) {
                BondId newBond = mol.addBond(targetAtomId, newAttachAtom, 1);
                if (newBond >= 0) createdBonds->append(newBond);
                // newAttachAtom is NOT removed from createdAtoms -- it survives as its own real
                // atom, connected to the target by one new single bond (sprout semantics), not
                // fused away. For templates whose attach atom itself has 2+ internal bonds, this
                // is a real, visible behavior change from the old fusion model: those used to
                // fuse the target into the template's own ring/branch structure; now they always
                // become a clean single-bond substituent, with the template's own internal
                // multi-bond structure completely untouched.
            }
        }

        for (SGroupId sg : *createdSGroups) {
            mol.setSGroupExpanded(sg, fullStructure);
            mol.setSGroupLabel(sg, bareName);
        }

        // Post-placement cleanup: normalize bond lengths for newly added atoms
        // Use a local variable for bondLength to avoid capturing this
        double targetBondLength = m_drawingStyle.bondLength;
        EditableMolecule::MergeResult cleanupMerge;
        PlacementCleanup::cleanupPlacement(mol, *createdAtoms, targetBondLength, &cleanupMerge,
                                           /*keepNewAtomsApart=*/true);
        if (!cleanupMerge.mergedAway.isEmpty()) {
            QList<AtomId> cleanSurvivors;
            for (AtomId a : *createdAtoms) {
                if (!cleanupMerge.mergedAway.contains(a)) cleanSurvivors.append(a);
            }
            *createdAtoms = cleanSurvivors;
        }
        for (BondId b : cleanupMerge.createdBonds) createdBonds->append(b);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

PlacementResult DocumentState::getFunctionalGroupPreview(
    const TemplateLibrary& lib, const QString& fgName, double cx, double cy, AtomId targetAtomId) {
    FunctionalGroupPlacement p = computeFunctionalGroupPlacement(lib, fgName, cx, cy, targetAtomId);
    PlacementResult result;
    if (!p.valid) return result;

    // Build a throwaway EditableMolecule from the SAME fgMolfile text and the SAME transform
    // insertFunctionalGroup would commit -- mirrors insertStructureAt's own "EditableMolecule
    // tmp(sourceMolfile)" idiom rather than hand-rolling a second, parallel Indigo atom/bond
    // walk. tmp is never attached to m_molecule and is discarded when this function returns --
    // the real document is untouched.
    EditableMolecule tmp;
    auto transform = [&p](double x, double y) {
        if (p.useRotation) {
            double rx = x - p.attachX, ry = y - p.attachY;
            double rotX = rx * p.cosR - ry * p.sinR;
            double rotY = rx * p.sinR + ry * p.cosR;
            return QPointF(rotX + p.attachTargetX, rotY + p.attachTargetY);
        }
        return QPointF(x * p.scale + p.dx, y * p.scale + p.dy);
    };
    tmp.insertStructure(p.fgMolfile, transform);

    for (AtomId id : tmp.atomIds()) {
        double x = 0, y = 0;
        if (!tmp.atomPos(id, x, y)) continue;
        result.atoms.append({QPointF(x, y), tmp.atomSymbol(id)});
    }
    for (BondId id : tmp.bondIds()) {
        AtomId a = -1, b = -1;
        if (!tmp.bondEndpoints(id, a, b)) continue;
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (!tmp.atomPos(a, x1, y1) || !tmp.atomPos(b, x2, y2)) continue;
        result.bonds.append({QPointF(x1, y1), QPointF(x2, y2)});
    }
    // Under sprout semantics the attach atom no longer sits on top of the real target atom --
    // it's offset by one bond length. The ghost's own bonds above only ever cover the template's
    // OWN internal bonds (from tmp), so without this, the hover/drag ghost would show a floating
    // gap between the target and the group instead of the real future connection. Add the
    // not-yet-committed graft bond explicitly, using the same targetX/Y and attachTargetX/Y
    // computeFunctionalGroupPlacement already computed -- both endpoints are guaranteed
    // consistent with where tmp's own transformed attach atom actually landed, by construction
    // (same transform, same inputs).
    if (p.graft) {
        result.bonds.append({QPointF(p.targetX, p.targetY), QPointF(p.attachTargetX, p.attachTargetY)});
    }
    result.valid = true;
    return result;
}

void DocumentState::insertStructureAt(const QString& sourceMolfile, double cx, double cy, const QJsonObject& extras) {
    if (!std::isfinite(cx) || !std::isfinite(cy)) return;
    cx = std::max(kPlaceMinX, std::min(kPlaceMaxX, cx));
    cy = std::max(kPlaceMinY, std::min(kPlaceMaxY, cy));

    EditableMolecule tmp(sourceMolfile);
    if (!tmp.isValid() || tmp.atomCount() == 0) return;

    double minX = 0, maxX = 0, minY = 0, maxY = 0;
    bool any = false;
    for (AtomId id : tmp.atomIds()) {
        double x = 0, y = 0;
        if (!tmp.atomPos(id, x, y)) continue;
        if (!any) { minX = maxX = x; minY = maxY = y; any = true; }
        else {
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
        }
    }
    double dx = cx - (minX + maxX) / 2.0;
    double dy = cy - (minY + maxY) / 2.0;
    if (any && (maxX - minX) <= (kPlaceMaxX - kPlaceMinX)) {
        if (minX + dx < kPlaceMinX) dx = kPlaceMinX - minX;
        else if (maxX + dx > kPlaceMaxX) dx = kPlaceMaxX - maxX;
    }
    if (any && (maxY - minY) <= (kPlaceMaxY - kPlaceMinY)) {
        if (minY + dy < kPlaceMinY) dy = kPlaceMinY - minY;
        else if (maxY + dy > kPlaceMaxY) dy = kPlaceMaxY - maxY;
    }

    EditableMolecule& mol = m_molecule;
    auto createdAtoms = std::make_shared<QList<AtomId>>();
    auto createdBonds = std::make_shared<QList<BondId>>();
    auto createdSGroups = std::make_shared<QList<SGroupId>>();

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, sourceMolfile, dx, dy, createdAtoms, createdBonds, createdSGroups, extras]() {
        EditableMolecule::InsertResult result = mol.insertStructure(sourceMolfile, [dx, dy](double x, double y) {
            return QPointF(x + dx, y + dy);
        });
        EditableMolecule::applyFragmentExtras(mol, result, extras);
        *createdAtoms = result.createdAtoms;
        *createdBonds = result.createdBonds;
        *createdSGroups = result.createdSGroups;
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

namespace {
struct FragmentBondRC {
    int atomOrdA = -1;
    int atomOrdB = -1;
    int rc = 0;
};

struct FragmentBondEz {
    int atomOrdA = -1;
    int atomOrdB = -1;
    int stereo = 0;
};

struct Fragment {
    QString molfile;
    QList<int> atomAAMs;
    QList<FragmentBondRC> bondReactingCenters;
    QList<FragmentBondEz> doubleBondEz;
    double width = 0;
    double height = 0;
    double minX = 0;
    double maxX = 0;
    double minY = 0;
    double maxY = 0;
};

struct ReactionLayoutPlan {
    bool valid = false;
    QList<Fragment> reactants;
    QList<Fragment> products;
    QList<Fragment> catalysts;
    QList<double> reactantCenters;
    QList<double> productCenters;
    QList<double> catalystCenters;
    double catalystYOffset = 0.0;
    double arrowX1 = 0.0;
    double arrowX2 = 0.0;
};

ReactionLayoutPlan buildReactionLayoutPlan(EditableMolecule& mol,
                                           const QString& text,
                                           double bondLength,
                                           double pageMinX,
                                           double pageMaxX) {
    ReactionLayoutPlan plan;
    mol.ensureSession();

    int rxn = loadReactionTolerant(text.toUtf8().constData());
    if (rxn < 0) return plan;

    // Set when a component cannot be exported; the plan then stays invalid so a species is
    // never silently missing from the imported reaction.
    bool componentFailed = false;
    auto collect = [&](int iterHandle, QList<Fragment>& out) {
        int comp;
        while ((comp = indigoNext(iterHandle)) > 0) {
            // Snapshot double-bond E/Z specification BEFORE indigoLayout assigns arbitrary 2D coordinates.
            QHash<int, int> preIdxToOrd;
            int preOrd = 0;
            {
                int preAIter = indigoIterateAtoms(comp);
                if (preAIter >= 0) {
                    int pa;
                    while ((pa = indigoNext(preAIter)) > 0) {
                        preIdxToOrd.insert(indigoIndex(pa), preOrd++);
                        indigoFree(pa);
                    }
                    indigoFree(preAIter);
                }
            }
            if (preOrd == 0) {
                indigoFree(comp);
                continue;
            }
            QList<FragmentBondEz> origDoubleBondEz;
            {
                int preBIter = indigoIterateBonds(comp);
                if (preBIter >= 0) {
                    int pb;
                    while ((pb = indigoNext(preBIter)) > 0) {
                        if (indigoBondOrder(pb) == 2) {
                            int src = indigoSource(pb), dst = indigoDestination(pb);
                            const int oa = (src >= 0) ? preIdxToOrd.value(indigoIndex(src), -1) : -1;
                            const int ob = (dst >= 0) ? preIdxToOrd.value(indigoIndex(dst), -1) : -1;
                            if (src >= 0) indigoFree(src);
                            if (dst >= 0) indigoFree(dst);
                            if (oa >= 0 && ob >= 0) {
                                origDoubleBondEz.append({ oa, ob, indigoBondStereo(pb) });
                            }
                        }
                        indigoFree(pb);
                    }
                    indigoFree(preBIter);
                }
            }
            indigoLayout(comp);
            const char* mf = indigoMolfile(comp);
            if (!mf) { indigoFree(comp); componentFailed = true; break; }
            Fragment f;
            f.molfile = QString::fromUtf8(mf);
            f.doubleBondEz = origDoubleBondEz;
            double minX = 0, maxX = 0, minY = 0, maxY = 0;
            bool any = false;
            QHash<int, int> compIdxToOrd;
            int atomOrd = 0;
            int aIter = indigoIterateAtoms(comp);
            if (aIter >= 0) {
                int a;
                while ((a = indigoNext(aIter)) > 0) {
                    compIdxToOrd.insert(indigoIndex(a), atomOrd++);
                    float* xyz = indigoXYZ(a);
                    if (xyz) {
                        if (!any) { minX = maxX = xyz[0]; minY = maxY = xyz[1]; any = true; }
                        else {
                            if (xyz[0] < minX) minX = xyz[0];
                            if (xyz[0] > maxX) maxX = xyz[0];
                            if (xyz[1] < minY) minY = xyz[1];
                            if (xyz[1] > maxY) maxY = xyz[1];
                        }
                    }
                    int aam = indigoGetAtomMappingNumber(rxn, a);
                    f.atomAAMs.append(aam > 0 ? aam : 0);
                    indigoFree(a);
                }
                indigoFree(aIter);
            }
            int bIter = indigoIterateBonds(comp);
            if (bIter >= 0) {
                int b;
                while ((b = indigoNext(bIter)) > 0) {
                    int rc = 0;
                    indigoGetReactingCenter(rxn, b, &rc);
                    if (rc != 0) {
                        int src = indigoSource(b);
                        int dst = indigoDestination(b);
                        const int oa = (src >= 0) ? compIdxToOrd.value(indigoIndex(src), -1) : -1;
                        const int ob = (dst >= 0) ? compIdxToOrd.value(indigoIndex(dst), -1) : -1;
                        if (src >= 0) indigoFree(src);
                        if (dst >= 0) indigoFree(dst);
                        if (oa >= 0 && ob >= 0) {
                            f.bondReactingCenters.append({ oa, ob, rc });
                        }
                    }
                    indigoFree(b);
                }
                indigoFree(bIter);
            }
            if (any) {
                f.width = std::max(maxX - minX, bondLength * 0.6);
                f.height = maxY - minY;
                f.minX = minX;
                f.maxX = maxX;
                f.minY = minY;
                f.maxY = maxY;
            }
            out.append(f);
            indigoFree(comp);
        }
        // A negative handle is a read error, not the end of the list: do not drop the species.
        if (comp < 0) componentFailed = true;
    };
    int reactantsIter = indigoIterateReactants(rxn);
    if (reactantsIter >= 0) { collect(reactantsIter, plan.reactants); indigoFree(reactantsIter); }
    int productsIter = indigoIterateProducts(rxn);
    if (productsIter >= 0) {
        if (!componentFailed) collect(productsIter, plan.products);
        indigoFree(productsIter);
    }
    int catalystsIter = indigoIterateCatalysts(rxn);
    if (catalystsIter >= 0) {
        if (!componentFailed) collect(catalystsIter, plan.catalysts);
        indigoFree(catalystsIter);
    }
    indigoFree(rxn);
    if (componentFailed) return ReactionLayoutPlan{};

    if (plan.reactants.isEmpty() && plan.products.isEmpty()) return plan;

    const double gap = bondLength;
    const double arrowGap = bondLength * 2.5;
    double x = 0;
    for (int i = 0; i < plan.reactants.size(); ++i) {
        if (i > 0) x += gap;
        x += plan.reactants[i].width / 2.0;
        plan.reactantCenters.append(x);
        x += plan.reactants[i].width / 2.0;
    }
    const double reactantBlockEnd = x;
    plan.arrowX1 = reactantBlockEnd + gap / 2.0;
    plan.arrowX2 = plan.arrowX1 + arrowGap;
    x = plan.arrowX2 + gap / 2.0;
    for (int i = 0; i < plan.products.size(); ++i) {
        if (i > 0) x += gap;
        x += plan.products[i].width / 2.0;
        plan.productCenters.append(x);
        x += plan.products[i].width / 2.0;
    }

    double maxCatalystHalfHeight = 0.0;
    for (const Fragment& f : plan.catalysts) maxCatalystHalfHeight = std::max(maxCatalystHalfHeight, f.height / 2.0);
    double maxRowHalfHeight = 0.0;
    for (const Fragment& f : plan.reactants) maxRowHalfHeight = std::max(maxRowHalfHeight, f.height / 2.0);
    for (const Fragment& f : plan.products) maxRowHalfHeight = std::max(maxRowHalfHeight, f.height / 2.0);
    plan.catalystYOffset = -(bondLength * 1.5) - maxCatalystHalfHeight - maxRowHalfHeight;
    {
        double catalystBlockWidth = 0;
        for (int i = 0; i < plan.catalysts.size(); ++i) {
            if (i > 0) catalystBlockWidth += gap;
            catalystBlockWidth += plan.catalysts[i].width;
        }
        const double arrowMidX = (plan.arrowX1 + plan.arrowX2) / 2.0;
        double cx = arrowMidX - catalystBlockWidth / 2.0;
        for (int i = 0; i < plan.catalysts.size(); ++i) {
            if (i > 0) cx += gap;
            cx += plan.catalysts[i].width / 2.0;
            plan.catalystCenters.append(cx);
            cx += plan.catalysts[i].width / 2.0;
        }
    }

    double assemblyMinX = plan.reactants.isEmpty() ? plan.arrowX1 : (plan.reactantCenters.first() - plan.reactants.first().width / 2.0);
    double assemblyMaxX = plan.products.isEmpty() ? plan.arrowX2 : (plan.productCenters.last() + plan.products.last().width / 2.0);
    if (!plan.catalysts.isEmpty()) {
        const double catalystMinX = plan.catalystCenters.first() - plan.catalysts.first().width / 2.0;
        const double catalystMaxX = plan.catalystCenters.last() + plan.catalysts.last().width / 2.0;
        assemblyMinX = std::min(assemblyMinX, catalystMinX);
        assemblyMaxX = std::max(assemblyMaxX, catalystMaxX);
    }
    const double targetCx = std::max(pageMinX, std::min(pageMaxX, 0.0));
    const double asmDx = targetCx - (assemblyMinX + assemblyMaxX) / 2.0;

    for (double& c : plan.reactantCenters) c += asmDx;
    for (double& c : plan.productCenters) c += asmDx;
    for (double& c : plan.catalystCenters) c += asmDx;
    plan.arrowX1 += asmDx;
    plan.arrowX2 += asmDx;
    plan.valid = true;
    return plan;
}

void placeReactionPlan(EditableMolecule& mol,
                       const ReactionLayoutPlan& plan,
                       QList<AtomId>* createdAtoms,
                       QList<BondId>* createdBonds,
                       QList<SGroupId>* createdSGroups,
                       QList<RxnArrowId>* createdArrows,
                       QList<RxnPlusId>* createdPluses,
                       const QString& defaultArrowMode = QStringLiteral("filled-triangle")) {
    auto placeFragment = [&](const Fragment& f, int role, double cx, double cy = 0.0) {
        const double centroidX = (f.minX + f.maxX) / 2.0;
        const double centroidY = (f.minY + f.maxY) / 2.0;
        const double dx = cx - centroidX;
        const double dy = cy - centroidY;
        EditableMolecule::InsertResult r = mol.insertStructure(f.molfile, [dx, dy](double ptX, double ptY) {
            return QPointF(ptX + dx, ptY + dy);
        });
        for (AtomId aid : r.createdAtoms) {
            mol.setAtomRxnRole(aid, role);
        }
        for (int k = 0; k < r.createdAtoms.size() && k < f.atomAAMs.size(); ++k) {
            if (f.atomAAMs[k] > 0) mol.setAtomAAM(r.createdAtoms[k], f.atomAAMs[k]);
        }
        for (const FragmentBondRC& brc : f.bondReactingCenters) {
            if (brc.atomOrdA >= 0 && brc.atomOrdA < r.createdAtoms.size() &&
                brc.atomOrdB >= 0 && brc.atomOrdB < r.createdAtoms.size()) {
                const BondId bid = mol.findBond(r.createdAtoms[brc.atomOrdA], r.createdAtoms[brc.atomOrdB]);
                if (bid >= 0) mol.setBondReactingCenter(bid, brc.rc);
            }
        }
        for (const FragmentBondEz& bez : f.doubleBondEz) {
            if (bez.atomOrdA >= 0 && bez.atomOrdA < r.createdAtoms.size() &&
                bez.atomOrdB >= 0 && bez.atomOrdB < r.createdAtoms.size()) {
                const BondId bid = mol.findBond(r.createdAtoms[bez.atomOrdA], r.createdAtoms[bez.atomOrdB]);
                if (bid >= 0) mol.setBondEzSpecified(bid, bez.stereo);
            }
        }
        if (createdAtoms) *createdAtoms += r.createdAtoms;
        if (createdBonds) *createdBonds += r.createdBonds;
        if (createdSGroups) *createdSGroups += r.createdSGroups;
    };
    for (int i = 0; i < plan.reactants.size(); ++i) placeFragment(plan.reactants[i], 0, plan.reactantCenters[i]);
    for (int i = 0; i < plan.products.size(); ++i) placeFragment(plan.products[i], 1, plan.productCenters[i]);
    for (int i = 0; i < plan.catalysts.size(); ++i) placeFragment(plan.catalysts[i], 2, plan.catalystCenters[i], plan.catalystYOffset);
    for (int i = 1; i < plan.reactantCenters.size(); ++i) {
        const double leftEdge = plan.reactantCenters[i - 1] + plan.reactants[i - 1].width / 2.0;
        const double rightEdge = plan.reactantCenters[i] - plan.reactants[i].width / 2.0;
        const RxnPlusId pid = mol.addRxnPlus((leftEdge + rightEdge) / 2.0, 0);
        if (createdPluses) createdPluses->append(pid);
    }
    for (int i = 1; i < plan.productCenters.size(); ++i) {
        const double leftEdge = plan.productCenters[i - 1] + plan.products[i - 1].width / 2.0;
        const double rightEdge = plan.productCenters[i] - plan.products[i].width / 2.0;
        const RxnPlusId pid = mol.addRxnPlus((leftEdge + rightEdge) / 2.0, 0);
        if (createdPluses) createdPluses->append(pid);
    }
    const RxnArrowId aid = mol.addRxnArrow(plan.arrowX1, 0, plan.arrowX2, 0);
    if (defaultArrowMode != QStringLiteral("filled-triangle")) mol.setRxnArrowMode(aid, defaultArrowMode);
    if (createdArrows) createdArrows->append(aid);
}

// True when every non-empty fragment molfile in the plan parses, so placement cannot fail halfway.
bool planFragmentsLoad(const ReactionLayoutPlan& plan) {
    EditableMolecule scratch;
    for (const QList<Fragment>* group : { &plan.reactants, &plan.products, &plan.catalysts }) {
        for (const Fragment& f : *group) {
            if (!f.molfile.isEmpty() && !scratch.loadFrom(f.molfile, false, false)) return false;
        }
    }
    return true;
}

size_t estimateReactionPlanBytes(const ReactionLayoutPlan& plan) {
    size_t bytes = sizeof(ReactionLayoutPlan);
    bytes += static_cast<size_t>(plan.reactantCenters.size() +
                                 plan.productCenters.size() +
                                 plan.catalystCenters.size()) * sizeof(double);
    for (const QList<Fragment>* group : { &plan.reactants, &plan.products, &plan.catalysts }) {
        for (const Fragment& f : *group) {
            bytes += sizeof(Fragment) +
                     static_cast<size_t>(f.molfile.size()) * 2 +
                     static_cast<size_t>(f.atomAAMs.size()) * sizeof(int) +
                     static_cast<size_t>(f.bondReactingCenters.size()) * sizeof(FragmentBondRC) +
                     static_cast<size_t>(f.doubleBondEz.size()) * sizeof(FragmentBondEz);
        }
    }
    return bytes;
}
} // namespace

bool DocumentState::importReaction(const QString& text) {
    EditableMolecule& mol = m_molecule;
    const ReactionLayoutPlan plan = buildReactionLayoutPlan(mol, text, m_drawingStyle.bondLength, kReactionLayoutMinX, kReactionLayoutMaxX);
    if (!plan.valid || !planFragmentsLoad(plan)) return false;

    auto createdAtoms = std::make_shared<QList<AtomId>>();
    auto createdBonds = std::make_shared<QList<BondId>>();
    auto createdSGroups = std::make_shared<QList<SGroupId>>();
    auto createdArrows = std::make_shared<QList<RxnArrowId>>();
    auto createdPluses = std::make_shared<QList<RxnPlusId>>();

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    const QString arrowMode = defaultArrowModeForStyle(m_drawingStyle.arrowHeadStyle);
    EditCommand cmd;
    cmd.execute = [&mol, plan, arrowMode, createdAtoms, createdBonds, createdSGroups, createdArrows, createdPluses]() {
        createdAtoms->clear();
        createdBonds->clear();
        createdSGroups->clear();
        createdArrows->clear();
        createdPluses->clear();
        placeReactionPlan(mol, plan, createdAtoms.get(), createdBonds.get(), createdSGroups.get(),
                          createdArrows.get(), createdPluses.get(), arrowMode);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
    return true;
}

bool DocumentState::replaceWithReaction(const QString& rxnfile) {
    EditableMolecule& mol = m_molecule;
    const ReactionLayoutPlan plan = buildReactionLayoutPlan(mol, rxnfile, m_drawingStyle.bondLength, kReactionLayoutMinX, kReactionLayoutMaxX);
    if (!plan.valid || !planFragmentsLoad(plan)) return false;

    commitPendingLiveTransform();
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    auto beforeBio = std::make_shared<BiopolymerState>(m_biopolymerState);
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    const QString arrowMode = defaultArrowModeForStyle(m_drawingStyle.arrowHeadStyle);
    EditCommand cmd;
    cmd.estimatedBytes = beforeBio->estimatedBytes() + estimateReactionPlanBytes(plan);
    cmd.execute = [this, &mol, plan, arrowMode]() {
        mol.loadFrom(QString(), false, false);
        m_annotationLinks.clear();
        m_biopolymerState = BiopolymerState();
        m_selection.clear();
        placeReactionPlan(mol, plan, nullptr, nullptr, nullptr, nullptr, nullptr, arrowMode);
    };
    cmd.invert = [this, &mol, before, beforeBio, beforeLinks]() {
        mol.restore(*before);
        m_annotationLinks = beforeLinks;
        m_biopolymerState = *beforeBio;
    };
    executeCommand(std::move(cmd));
    return true;
}

void DocumentState::addBondAndAtom(AtomId startId, const QString& label, double x, double y, int type, int stereo) {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    EditableMolecule& mol = m_molecule;
    if (!mol.atomIds().contains(startId)) return;

    double cx = std::max(kPlaceMinX, std::min(kPlaceMaxX, x));
    double cy = std::max(kPlaceMinY, std::min(kPlaceMaxY, y));

    double sx = 0, sy = 0;
    if (mol.atomPos(startId, sx, sy)) {
        const double sd = std::sqrt((cx - sx) * (cx - sx) + (cy - sy) * (cy - sy));
        if (sd < 1e-6) return;
    }

    AtomId collisionId = -1;
    for (AtomId otherId : mol.atomIds()) {
        if (otherId == startId) continue;
        double ox = 0, oy = 0;
        mol.atomPos(otherId, ox, oy);
        double d = std::sqrt((cx - ox) * (cx - ox) + (cy - oy) * (cy - oy));
        if (d < 0.3) { collisionId = otherId; break; }
    }
    if (collisionId != -1) {
        addBond(startId, collisionId, type, stereo);
        return;
    }

    EditableMolecule::Direction dir;
    switch (stereo) {
        case 1: dir = EditableMolecule::Direction::Up; break;
        case 6: dir = EditableMolecule::Direction::Down; break;
        case 4: dir = EditableMolecule::Direction::Either; break;
        default: dir = EditableMolecule::Direction::None; break;
    }

    auto atomIdBox = std::make_shared<AtomId>(-1);
    auto bondIdBox = std::make_shared<BondId>(-1);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, atomIdBox, bondIdBox, label, cx, cy, startId, type, dir]() {
        *atomIdBox = mol.addAtom(label, cx, cy);
        *bondIdBox = mol.addBond(startId, *atomIdBox, type);
        if (dir != EditableMolecule::Direction::None) mol.setBondStereo(*bondIdBox, dir);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::addBondBetweenCoords(double x1, double y1, double x2, double y2, int type, int stereo) {
    EditableMolecule& mol = m_molecule;
    double cx1 = std::max(kPlaceMinX, std::min(kPlaceMaxX, x1));
    double cy1 = std::max(kPlaceMinY, std::min(kPlaceMaxY, y1));
    double cx2 = std::max(kPlaceMinX, std::min(kPlaceMaxX, x2));
    double cy2 = std::max(kPlaceMinY, std::min(kPlaceMaxY, y2));

    EditableMolecule::Direction dir;
    switch (stereo) {
        case 1: dir = EditableMolecule::Direction::Up; break;
        case 6: dir = EditableMolecule::Direction::Down; break;
        case 4: dir = EditableMolecule::Direction::Either; break;
        default: dir = EditableMolecule::Direction::None; break;
    }

    auto atom1IdBox = std::make_shared<AtomId>(-1);
    auto atom2IdBox = std::make_shared<AtomId>(-1);
    auto bondIdBox = std::make_shared<BondId>(-1);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [&mol, atom1IdBox, atom2IdBox, bondIdBox, cx1, cy1, cx2, cy2, type, dir]() {
        *atom1IdBox = mol.addAtom(QStringLiteral("C"), cx1, cy1);
        *atom2IdBox = mol.addAtom(QStringLiteral("C"), cx2, cy2);
        *bondIdBox = mol.addBond(*atom1IdBox, *atom2IdBox, type);
        if (dir != EditableMolecule::Direction::None) mol.setBondStereo(*bondIdBox, dir);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::selectSingleItem(AtomId atomId, BondId bondId, RxnArrowId rxnArrowId,
                                      RxnPlusId rxnPlusId, MultitailArrowId multitailArrowId) {
    clearSelection();
    if (atomId != -1) { selectAtom(atomId); return; }
    if (bondId != -1) { selectBond(bondId); return; }
    if (rxnArrowId != -1) { selectRxnArrow(rxnArrowId); return; }
    if (rxnPlusId != -1) { selectRxnPlus(rxnPlusId); return; }
    if (multitailArrowId != -1) { selectMultitailArrow(multitailArrowId); return; }
}

std::function<QPointF(double, double)> DocumentState::makeSimilarityTransform(
        double p1x, double p1y, double p2x, double p2y, double q1x, double q1y, double q2x, double q2y) {
    double dp = std::sqrt((p2x - p1x) * (p2x - p1x) + (p2y - p1y) * (p2y - p1y));
    if (dp < 1e-9) return nullptr;
    double dq = std::sqrt((q2x - q1x) * (q2x - q1x) + (q2y - q1y) * (q2y - q1y));
    double s = dq / dp;
    double rot = std::atan2(q2y - q1y, q2x - q1x) - std::atan2(p2y - p1y, p2x - p1x);
    double cosR = std::cos(rot), sinR = std::sin(rot);
    return [=](double x, double y) {
        double rx = x - p1x, ry = y - p1y;
        return QPointF(q1x + s * (rx * cosR - ry * sinR), q1y + s * (rx * sinR + ry * cosR));
    };
}

QList<int> DocumentState::shortestRingThroughBond(int moleculeHandle, int bondIdx) {
    int bond = indigoGetBond(moleculeHandle, bondIdx);
    if (bond < 0) return {};
    int src = indigoSource(bond), dst = indigoDestination(bond);
    int start = indigoIndex(src), goal = indigoIndex(dst);
    indigoFree(src); indigoFree(dst); indigoFree(bond);

    QHash<int, QList<int>> adj;
    int bIter = indigoIterateBonds(moleculeHandle);
    if (bIter >= 0) {
        int b;
        while ((b = indigoNext(bIter)) > 0) {
            if (indigoIndex(b) != bondIdx) {
                int s = indigoSource(b), d = indigoDestination(b);
                int si = indigoIndex(s), di = indigoIndex(d);
                indigoFree(s); indigoFree(d);
                adj[si].append(di);
                adj[di].append(si);
            }
            indigoFree(b);
        }
        indigoFree(bIter);
    }

    QHash<int, int> prev;
    prev.insert(start, -2);   // -2: sentinel meaning "no predecessor" (distinct from "unvisited")
    QList<int> queue = { start };
    int qi = 0;
    while (qi < queue.size()) {
        int cur = queue[qi++];
        if (cur == goal) break;
        for (int nb : adj.value(cur)) {
            if (!prev.contains(nb)) { prev.insert(nb, cur); queue.append(nb); }
        }
    }
    if (!prev.contains(goal)) return {};

    QList<int> cycle;
    for (int a = goal; a != -2; a = prev.value(a)) cycle.append(a);
    return cycle;
}

double DocumentState::chooseEmptySide(double qax, double qay, double qbx, double qby, AtomId excludeA, AtomId excludeB,
                                       double cursorX, double cursorY) const {
    double vx = qbx - qax, vy = qby - qay;
    double scorePos = 0, scoreNeg = 0;
    for (AtomId id : m_molecule.atomIds()) {
        if (id == excludeA || id == excludeB) continue;
        double x = 0, y = 0;
        if (!m_molecule.atomPos(id, x, y)) continue;
        double cross = vx * (y - qay) - vy * (x - qax);
        if (cross > 0) scorePos += cross;
        else if (cross < 0) scoreNeg -= cross;
    }
    if (scorePos == 0 && scoreNeg == 0) {
        // Both sides empty: the real code breaks the tie using the live
        // cursor position at drop time. This port has no live cursor input,
        // but insertLibraryTemplateFused's own (cx, cy) parameters ARE the
        // drop-position equivalent, so they are threaded through here and
        // used exactly as the real code's cursorCross tiebreak does.
        double cursorCross = vx * (cursorY - qay) - vy * (cursorX - qax);
        return cursorCross >= 0 ? 1 : -1;
    }
    return scorePos <= scoreNeg ? 1 : -1;
}

void DocumentState::insertLibraryTemplateFused(const TemplateLibrary& lib, const QString& fgName,
                                                double cx, double cy, BondId targetBondId) {
    QString bareName = fgName;
    int fgHandle = -1;
    if (fgName.startsWith(QLatin1String("LIB_"))) {
        const QString stripped = fgName.mid(4);
        fgHandle = lib.libraryTemplate(stripped);
        if (fgHandle >= 0) {
            bareName = stripped;
        } else {
            fgHandle = lib.libraryTemplate(fgName);
            if (fgHandle < 0) bareName = stripped;
        }
    } else {
        fgHandle = lib.libraryTemplate(fgName);
    }
    const QString libToolId = QStringLiteral("LIB_") + bareName;
    int bondIdx = lib.libraryTemplateFusionBondIdx(bareName);
    // Capture as Molfile text immediately -- nothing below ever touches
    // fgHandle (TemplateLibrary's own session) again. See Global Constraints,
    // "sequencing consequence for Tasks 4/5": every subsequent indigo* call
    // on the template's structure uses a LOCAL reparse (localFg, below) made
    // in m_molecule's own session instead, since m_molecule.bondEndpoints
    // (next line) already switches the active session away from
    // TemplateLibrary's.
    QString fgMolfile = (fgHandle >= 0) ? lib.molfileText(fgHandle) : QString();

    AtomId ta = -1, tb = -1;
    bool haveTargetBond = m_molecule.bondEndpoints(targetBondId, ta, tb);   // activates m_molecule's session

    int localFg = -1;
    if (!fgMolfile.isEmpty()) localFg = loadMoleculeTolerant(fgMolfile.toUtf8().constData());

    QList<int> ringCycle;
    if (localFg >= 0 && bondIdx >= 0) ringCycle = shortestRingThroughBond(localFg, bondIdx);

    if (fgHandle < 0 || bondIdx < 0 || !haveTargetBond || ringCycle.isEmpty()) {
        if (localFg >= 0) indigoFree(localFg);
        insertFunctionalGroup(lib, (fgHandle >= 0) ? libToolId : fgName, cx, cy);
        return;
    }

    int fusionBond = indigoGetBond(localFg, bondIdx);
    if (fusionBond < 0) {
        indigoFree(localFg);
        return;
    }
    int paH = indigoSource(fusionBond), pbH = indigoDestination(fusionBond);
    float* paXY = (paH >= 0) ? indigoXYZ(paH) : nullptr;
    double pax = paXY ? paXY[0] : 0.0;
    double pay = paXY ? paXY[1] : 0.0;
    float* pbXY = (pbH >= 0) ? indigoXYZ(pbH) : nullptr;
    double pbx = pbXY ? pbXY[0] : 0.0;
    double pby = pbXY ? pbXY[1] : 0.0;
    const bool validFuseCoords = (paXY != nullptr && pbXY != nullptr);
    if (paH >= 0) indigoFree(paH);
    if (pbH >= 0) indigoFree(pbH);
    indigoFree(fusionBond);
    if (!validFuseCoords) {
        indigoFree(localFg);
        return;
    }
    // Note: the fusion bond's own two atom indices are NOT captured
    // separately here -- shortestRingThroughBond's returned ringCycle
    // already includes both of the fusion bond's endpoints as part of the
    // cycle (it walks from one endpoint to the other through the rest of the
    // ring), so the later sourceIndexToNewAtomId lookup over ringCycle covers
    // them without a separate paIdx/pbIdx variable.

    double qax = 0, qay = 0, qbx = 0, qby = 0;
    m_molecule.atomPos(ta, qax, qay);
    m_molecule.atomPos(tb, qbx, qby);

    // Which side of the fusion bond does the template's own ring mass sit on?
    double ccx = 0, ccy = 0;
    for (int aidx : ringCycle) {
        int a = indigoGetAtom(localFg, aidx);
        float* xyz = indigoXYZ(a);
        ccx += xyz[0]; ccy += xyz[1];
        indigoFree(a);
    }
    ccx /= ringCycle.size(); ccy /= ringCycle.size();
    double templSide = ((pbx - pax) * (ccy - pay) - (pby - pay) * (ccx - pax)) >= 0 ? 1 : -1;
    double targetSide = chooseEmptySide(qax, qay, qbx, qby, ta, tb, cx, cy);

    std::function<QPointF(double, double)> transform;
    if (templSide == targetSide) transform = makeSimilarityTransform(pax, pay, pbx, pby, qax, qay, qbx, qby);
    else transform = makeSimilarityTransform(pax, pay, pbx, pby, qbx, qby, qax, qay);
    if (!transform) {
        indigoFree(localFg);
        insertFunctionalGroup(lib, libToolId, cx, cy);
        return;
    }

    // Derive aromatic from the template's own authored bond types around the
    // ring cycle: any non-single bond -> true; all single -> false. Collect
    // every ring-cycle edge's bond ONCE up front (single pass over the
    // template's bonds), rather than re-scanning all bonds per ring edge.
    bool aromatic = false;
    {
        int n = ringCycle.size();
        int bIter = indigoIterateBonds(localFg);
        if (bIter >= 0) {
            int b;
            while ((b = indigoNext(bIter)) > 0) {
                int s = indigoSource(b), d = indigoDestination(b);
                int si = indigoIndex(s), di = indigoIndex(d);
                indigoFree(s); indigoFree(d);
                for (int k = 0; k < n; ++k) {
                    int a1 = ringCycle[k], a2 = ringCycle[(k + 1) % n];
                    if ((si == a1 && di == a2) || (si == a2 && di == a1)) {
                        if (indigoBondOrder(b) != 1) aromatic = true;
                        break;
                    }
                }
                indigoFree(b);
            }
            indigoFree(bIter);
        }
    }

    // Done with the local working copy -- insertStructure (inside
    // cmd.execute, below) reparses fgMolfile independently, in whatever
    // session is active when the command actually runs (its own first line
    // activates m_molecule's session regardless).
    indigoFree(localFg);

    EditableMolecule& mol = m_molecule;
    auto createdAtoms = std::make_shared<QList<AtomId>>();
    auto createdBonds = std::make_shared<QList<BondId>>();

    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot()); // see setBondStereo
    EditCommand cmd;
    cmd.execute = [this, &mol, fgMolfile, transform, ringCycle, aromatic, createdAtoms, createdBonds]() {
        createdAtoms->clear();
        createdBonds->clear();

        QList<OldBondType> oldBonds;
        for (BondId bid : mol.bondIds()) {
            AtomId a = -1, b = -1;
            if (mol.bondEndpoints(bid, a, b)) oldBonds.append({a, b, mol.bondOrder(bid)});
        }

        EditableMolecule::InsertResult result = mol.insertStructure(fgMolfile, transform);
        *createdAtoms = result.createdAtoms;
        *createdBonds = result.createdBonds;

        EditableMolecule::MergeResult mergeResult = mol.mergeOverlappingAtoms(0.1, *createdAtoms,
                                                                              /*keepCandidatesApart=*/true);
        QList<AtomId> survivors;
        for (AtomId a : *createdAtoms) {
            if (!mergeResult.mergedAway.contains(a)) survivors.append(a);
        }
        *createdAtoms = survivors;
        for (BondId b : mergeResult.createdBonds) createdBonds->append(b);

        QList<AtomId> finalRingAtoms;
        for (int idx : ringCycle) {
            AtomId aid = result.sourceIndexToNewAtomId.value(idx, -1);
            if (aid < 0) continue;
            finalRingAtoms.append(mergeResult.mergedAway.value(aid, aid));
        }
        applyRingAlternation(finalRingAtoms, oldBonds, aromatic);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::toggleSgroupExpanded(SGroupId id) {
    EditableMolecule& mol = m_molecule;
    AtomId probe = -1;
    if (!mol.superatomAttachAtom(id, probe)) return;   // no such sgroup: no-op
    bool wasExpanded = mol.sgroupExpanded(id);

    EditCommand cmd;
    cmd.execute = [&mol, id, wasExpanded]() { mol.setSGroupExpanded(id, !wasExpanded); };
    cmd.invert = [&mol, id, wasExpanded]() { mol.setSGroupExpanded(id, wasExpanded); };
    executeCommand(std::move(cmd));
}

void DocumentState::renameSGroup(SGroupId id, const QString& newLabel) {
    EditableMolecule& mol = m_molecule;
    AtomId probe = -1;
    if (!mol.superatomAttachAtom(id, probe)) return;   // no such sgroup: no-op
    QString oldLabel = mol.sgroupLabel(id);
    if (oldLabel == newLabel) return;

    EditCommand cmd;
    cmd.execute = [&mol, id, newLabel]() { mol.setSGroupLabel(id, newLabel); };
    cmd.invert = [&mol, id, oldLabel]() { mol.setSGroupLabel(id, oldLabel); };
    executeCommand(std::move(cmd));
}

bool DocumentState::deserializeMol(const QString& data, bool centerOnPage, bool preserveExtensions,
                                   const SdfFields& sdfFields) {
    EditableMolecule& mol = m_molecule;
    mol.ensureSession();
    if (!data.isEmpty()) {
        int probe = loadMoleculeTolerant(data.toUtf8().constData());
        if (probe < 0) return false;
        indigoFree(probe);
    }

    commitPendingLiveTransform();
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    auto beforeBio = std::make_shared<BiopolymerState>(m_biopolymerState);
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    EditCommand cmd;
    cmd.biopolymerAuthoritative = true;
    cmd.estimatedBytes = beforeBio->estimatedBytes()
        + static_cast<size_t>(sdfFields.size()) * sizeof(QPair<QString, QString>);
    cmd.retainedPayloads.addString(data);
    for (const auto& field : sdfFields) {
        cmd.retainedPayloads.addString(field.first);
        cmd.retainedPayloads.addString(field.second);
    }
    cmd.execute = [this, &mol, data, centerOnPage, preserveExtensions, sdfFields, beforeLinks]() {
        QHash<AtomId, AtomId> atomRemap;
        mol.loadFrom(data, preserveExtensions, preserveExtensions,
                     (preserveExtensions && !beforeLinks.isEmpty()) ? &atomRemap : nullptr);
        if (!preserveExtensions) {
            m_annotationLinks.clear();
            mol.setSdfFields(sdfFields);
            m_biopolymerState = BiopolymerState();
            syncAndClampBiopolymerHighWater();
        } else {
            if (m_biopolymerState.hasBiopolymerData()) {
                m_biopolymerState.invalidateAllMappingsUnmapped(
                    QStringLiteral("Structure replaced without 1:1 atom mapping"));
                syncAndClampBiopolymerHighWater();
            }
            if (!beforeLinks.isEmpty()) {
                m_annotationLinks.clear();
                if (!atomRemap.isEmpty()) {
                    const QList<StructureInfo> newStructs = StructureScope::structures(mol, m_drawingStyle.bondLength);
                    for (const AnnotationLink& link : beforeLinks) {
                        QList<AtomId> mappedAtoms;
                        for (AtomId oldAid : link.lastAtomIds) {
                            const auto it = atomRemap.constFind(oldAid);
                            if (it != atomRemap.constEnd()) mappedAtoms.append(it.value());
                        }
                        if (mappedAtoms.isEmpty()) continue;
                        int bestIdx = -1;
                        double bestScore = 0.0;
                        for (int i = 0; i < newStructs.size(); ++i) {
                            const double score = annotationJaccard(mappedAtoms, newStructs[i].atomIds);
                            if (score > bestScore) {
                                bestScore = score;
                                bestIdx = i;
                            }
                        }
                        if (bestIdx >= 0) {
                            AnnotationLink updated = link;
                            QList<AtomId> sorted = newStructs[bestIdx].atomIds;
                            std::sort(sorted.begin(), sorted.end());
                            sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
                            updated.lastAtomIds = sorted;
                            m_annotationLinks.append(std::move(updated));
                        }
                    }
                }
            }
        }
        m_selection.clear();
        if (centerOnPage) centerMoleculeOnOrigin();
    };
    cmd.invert = [this, &mol, before, beforeBio, beforeLinks]() {
        mol.restore(*before);
        m_annotationLinks = beforeLinks;
        setBiopolymerStateAuthoritative(*beforeBio);
    };
    executeCommand(std::move(cmd));
    return true;
}

bool DocumentState::applyReactionResult(const QString& rxnfile) {
    EditableMolecule& mol = m_molecule;
    mol.ensureSession();
    int rxn = loadReactionTolerant(rxnfile.toUtf8().constData());
    if (rxn < 0) return false;

    // Partition current molecule components using the shared role-aware helper
    QList<AtomId> expectedAtoms;
    QList<BondId> expectedBonds;
    const QList<EditableMolecule::ReactionComponentSlice> slices = mol.partitionReactionComponents();
    for (int targetRole = 0; targetRole <= 2; ++targetRole) {
        for (const EditableMolecule::ReactionComponentSlice& s : slices) {
            if (s.role != targetRole) continue;
            expectedAtoms += s.atoms;
            expectedBonds += s.bonds;
        }
    }

    QList<int> rxnAAMs;
    QList<QString> rxnAtomSymbols;
    QList<int> rxnRCs;
    QList<int> rxnBondOrders;
    QList<QPair<int, int>> rxnBondEndpointOrds;
    auto collectFromIter = [&](int iterHandle) {
        if (iterHandle < 0) return;
        int comp;
        while ((comp = indigoNext(iterHandle)) > 0) {
            QHash<int, int> compIdxToGlobalOrd;
            int aIter = indigoIterateAtoms(comp);
            if (aIter >= 0) {
                int a;
                while ((a = indigoNext(aIter)) > 0) {
                    compIdxToGlobalOrd.insert(indigoIndex(a), rxnAAMs.size());
                    const int aam = indigoGetAtomMappingNumber(rxn, a);
                    rxnAAMs.append(aam > 0 ? aam : 0);
                    const char* sym = indigoSymbol(a);
                    rxnAtomSymbols.append(sym ? QString::fromUtf8(sym) : QString());
                    indigoFree(a);
                }
                indigoFree(aIter);
            }
            int bIter = indigoIterateBonds(comp);
            if (bIter >= 0) {
                int b;
                while ((b = indigoNext(bIter)) > 0) {
                    int rc = 0;
                    indigoGetReactingCenter(rxn, b, &rc);
                    rxnRCs.append(rc);
                    rxnBondOrders.append(indigoBondOrder(b));
                    int src = indigoSource(b);
                    int dst = indigoDestination(b);
                    const int oa = (src >= 0) ? compIdxToGlobalOrd.value(indigoIndex(src), -1) : -1;
                    const int ob = (dst >= 0) ? compIdxToGlobalOrd.value(indigoIndex(dst), -1) : -1;
                    if (src >= 0) indigoFree(src);
                    if (dst >= 0) indigoFree(dst);
                    rxnBondEndpointOrds.append(qMakePair(std::min(oa, ob), std::max(oa, ob)));
                    indigoFree(b);
                }
                indigoFree(bIter);
            }
            indigoFree(comp);
        }
        indigoFree(iterHandle);
    };
    collectFromIter(indigoIterateReactants(rxn));
    collectFromIter(indigoIterateProducts(rxn));
    collectFromIter(indigoIterateCatalysts(rxn));
    indigoFree(rxn);

    bool correspondent = !expectedAtoms.isEmpty() &&
                         rxnAAMs.size() == expectedAtoms.size() &&
                         rxnRCs.size() == expectedBonds.size();
    if (correspondent) {
        QHash<AtomId, int> expectedAtomToOrd;
        for (int i = 0; i < expectedAtoms.size(); ++i) {
            expectedAtomToOrd.insert(expectedAtoms[i], i);
            if (mol.atomSymbol(expectedAtoms[i]) != rxnAtomSymbols[i]) {
                correspondent = false;
                break;
            }
        }
        if (correspondent) {
            for (int j = 0; j < expectedBonds.size(); ++j) {
                AtomId ea = -1, eb = -1;
                if (!mol.bondEndpoints(expectedBonds[j], ea, eb) ||
                    mol.bondOrder(expectedBonds[j]) != rxnBondOrders[j]) {
                    correspondent = false;
                    break;
                }
                const int oa = expectedAtomToOrd.value(ea, -2);
                const int ob = expectedAtomToOrd.value(eb, -2);
                if (qMakePair(std::min(oa, ob), std::max(oa, ob)) != rxnBondEndpointOrds[j]) {
                    correspondent = false;
                    break;
                }
            }
        }
    }

    if (correspondent) {
        auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
        EditCommand cmd;
        cmd.execute = [&mol, expectedAtoms, expectedBonds, rxnAAMs, rxnRCs]() {
            for (int i = 0; i < expectedAtoms.size(); ++i) {
                mol.setAtomAAM(expectedAtoms[i], rxnAAMs[i]);
            }
            for (int i = 0; i < expectedBonds.size(); ++i) {
                mol.setBondReactingCenter(expectedBonds[i], rxnRCs[i]);
            }
        };
        cmd.invert = [&mol, before]() { mol.restore(*before); };
        executeCommand(std::move(cmd));
        return true;
    }

    // Non-correspondent reaction topology: replace document atomically in one undoable command
    return replaceWithReaction(rxnfile);
}

void DocumentState::centerStructure() {
    const QPointF offset = offsetToOrigin(m_molecule);
    if (!isMove(offset.x(), offset.y())) return; // no atoms, or centered already
    EditableMolecule& mol = m_molecule;
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    EditCommand cmd;
    cmd.execute = [this]() { centerMoleculeOnOrigin(); };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    executeCommand(std::move(cmd));
}

void DocumentState::centerMoleculeOnOrigin() {
    const QPointF offset = offsetToOrigin(m_molecule);
    const double cdx = offset.x(), cdy = offset.y();
    if (cdx == 0 && cdy == 0) return;
    for (AtomId id : m_molecule.atomIds()) {
        double x = 0, y = 0;
        if (m_molecule.atomPos(id, x, y)) m_molecule.setAtomPos(id, x + cdx, y + cdy);
    }
    for (RxnArrowId id : m_molecule.rxnArrowIds()) {
        double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
        if (m_molecule.rxnArrowEndpoints(id, x1, y1, x2, y2)) {
            m_molecule.setRxnArrowEndpoints(id, x1 + cdx, y1 + cdy, x2 + cdx, y2 + cdy);
            double cx = 0, cy = 0;
            if (m_molecule.rxnArrowCurvature(id, cx, cy)) {
                m_molecule.setRxnArrowCurvature(id, cx + cdx, cy + cdy, true);
            }
        }
    }
    for (RxnPlusId id : m_molecule.rxnPlusIds()) {
        double x = 0, y = 0;
        if (m_molecule.rxnPlusPos(id, x, y)) m_molecule.setRxnPlusPos(id, x + cdx, y + cdy);
    }
}

void DocumentState::setMoleculeName(const QString& name) {
    EditableMolecule& mol = m_molecule;
    QString oldName = mol.name();
    if (oldName == name) return;

    EditCommand cmd;
    cmd.execute = [&mol, name]() { mol.setName(name); };
    cmd.invert = [&mol, oldName]() { mol.setName(oldName); };
    executeCommand(std::move(cmd));
}

// ========== Biopolymer Import Methods (M1) ==========

bool DocumentState::importBiopolymerAsNew(const QString& sourceText, const QString& format) {
    ImportOptions options;
    return importBiopolymerAsNew(sourceText, options, format);
}

bool DocumentState::importBiopolymerAsNew(const QString& sourceText, 
                                          const ImportOptions& options,
                                          const QString& format) {
    BiopolymerImportSession session(sourceText, options);
    
    if (!format.isEmpty()) {
        ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) {
            session.setFormat(fmt);
        }
    }
    
    return importBiopolymerFromSession(session, BiopolymerImportMode::OpenAsNew);
}

bool DocumentState::importBiopolymerReplace(const QString& sourceText,
                                           const ImportOptions& options,
                                           const QString& format) {
    BiopolymerImportSession session(sourceText, options);
    
    if (!format.isEmpty()) {
        ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) {
            session.setFormat(fmt);
        }
    }
    
    return importBiopolymerFromSession(session, BiopolymerImportMode::Replace);
}

bool DocumentState::importBiopolymerFromSession(BiopolymerImportSession& session,
                                                BiopolymerImportMode::Type mode) {
    // Validate
    if (!session.isParsed()) {
        session.parse();
    }
    
    if (!session.canCommit()) {
        return false;
    }
    
    // Snapshot full document state (including all extension data) for rollback / undo
    commitPendingLiveTransform();
    EditableMolecule::PendingSnapshotTransaction snapTx(m_molecule);
    auto beforeSnap = std::make_shared<MoleculeSnapshot>(m_molecule.snapshot());
    auto beforeBio = std::make_shared<BiopolymerState>(m_biopolymerState);
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;

    // Build the new content inside m_molecule itself: a scratch EditableMolecule has its own
    // Indigo session, so its snapshots cannot be restored into the document. Both modes start
    // from an empty molecule.
    auto nextBio = std::make_shared<BiopolymerState>();
    const BiopolymerIdCounters idFloor =
        BiopolymerIdCounters::maxOf(m_bioIdHighWater, m_biopolymerState.biopolymerIdCounters());
    nextBio->clampIdCounters(idFloor);
    m_molecule.loadFrom(QString(), false, false);
    if (!session.commitToState(*nextBio, m_molecule)) {
        m_molecule.restore(*beforeSnap);
        (void)m_molecule.takePendingSnapshotBytes();
        return false;
    }

    auto afterSnap = std::make_shared<MoleculeSnapshot>(m_molecule.snapshot());
    if (mode == BiopolymerImportMode::OpenAsNew) {
        m_annotationLinks.clear();
        setBiopolymerStateAuthoritative(*nextBio);
        m_selection.clear();
        m_history.clear();
        m_historyPointer = -1;
        m_historyBytes = 0;
        (void)m_molecule.takePendingSnapshotBytes();
        resetAllDragState();
        m_dirty = true;
        ++m_editRevision;
        ++m_chemistryRevision;
        return true;
    }

    // Go back to the pre-import state; the command below re-applies afterSnap.
    m_molecule.restore(*beforeSnap);

    EditCommand cmd;
    cmd.biopolymerAuthoritative = true;
    cmd.estimatedBytes = beforeBio->estimatedBytes() + nextBio->estimatedBytes();
    cmd.execute = [this, afterSnap, nextBio]() {
        m_molecule.restore(*afterSnap);
        m_annotationLinks.clear();
        setBiopolymerStateAuthoritative(*nextBio);
        m_selection.clear();
    };
    cmd.invert = [this, beforeSnap, beforeBio, beforeLinks]() {
        m_molecule.restore(*beforeSnap);
        m_annotationLinks = beforeLinks;
        setBiopolymerStateAuthoritative(*beforeBio);
    };
    snapTx.commit();
    executeCommand(std::move(cmd));
    return true;
}

ParseResult DocumentState::validateBiopolymerInput(const QString& text,
                                                                          const QString& format) {
    BiopolymerImportSession session;
    session.setSourceText(text);
    
    if (!format.isEmpty()) {
        ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) {
            session.setFormat(fmt);
        }
    }
    
    return session.parse();
}

bool DocumentState::canImportBiopolymer(const QString& text, const QString& format) {
    ParseResult result = validateBiopolymerInput(text, format);
    return result.success && result.canAttemptCommit();
}

QString DocumentState::detectBiopolymerFormat(const QString& text) {
    BiopolymerImportSession session;
    session.setSourceText(text);
    FormatDetection detection = session.detectFormat();
    return ImportFormatRegistry::formatName(detection.format);
}

QList<QString> DocumentState::supportedBiopolymerImportFormats() {
    QList<QString> formats;
    for (ImportFormat fmt : ImportFormatRegistry::allFormats()) {
        formats.append(ImportFormatRegistry::formatName(fmt));
    }
    return formats;
}

// ========== Biopolymer Residue Editing Methods (M3) ==========

int DocumentState::addBiopolymerChain(const QString& name, PolymerType type) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    auto [cmd, chainId] = mutator.addChain(name, type);
    if (!cmd.execute || !cmd.invert) return -1;
    executeCommand(std::move(cmd));
    return chainId;
}

void DocumentState::removeBiopolymerChain(int chainId) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.removeChain(chainId);
    executeCommand(std::move(cmd));
}

void DocumentState::renameBiopolymerChain(int chainId, const QString& newName) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.renameChain(chainId, newName);
    executeCommand(std::move(cmd));
}

int DocumentState::addBiopolymerResidue(int chainId, const QString& symbol) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    auto [cmd, residueId] = mutator.addResidue(chainId, symbol);
    if (!cmd.execute || !cmd.invert) return -1;
    executeCommand(std::move(cmd));
    return residueId;
}

int DocumentState::insertBiopolymerResidueBefore(int chainId, int beforeResidueId, const QString& symbol) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    auto [cmd, residueId] = mutator.insertResidueBefore(chainId, beforeResidueId, symbol);
    if (!cmd.execute || !cmd.invert) return -1;
    executeCommand(std::move(cmd));
    return residueId;
}

int DocumentState::insertBiopolymerResidueAfter(int chainId, int afterResidueId, const QString& symbol) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    auto [cmd, residueId] = mutator.insertResidueAfter(chainId, afterResidueId, symbol);
    if (!cmd.execute || !cmd.invert) return -1;
    executeCommand(std::move(cmd));
    return residueId;
}

void DocumentState::replaceBiopolymerResidue(int residueId, const QString& newSymbol) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.replaceResidue(residueId, newSymbol);
    executeCommand(std::move(cmd));
}

QList<int> DocumentState::replaceBiopolymerResidueRange(int chainId, int startPosition, int endPosition,
                                                        const QStringList& newSymbols) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    auto [cmd, newResIds] = mutator.replaceResidueRange(chainId, startPosition, endPosition, newSymbols);
    if (!cmd.execute || !cmd.invert) return {};
    executeCommand(std::move(cmd));
    return newResIds;
}

void DocumentState::deleteBiopolymerResidue(int residueId) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.deleteResidue(residueId);
    executeCommand(std::move(cmd));
}

void DocumentState::deleteBiopolymerResidueRange(int chainId, int startPosition, int endPosition) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.deleteResidueRange(chainId, startPosition, endPosition);
    executeCommand(std::move(cmd));
}

int DocumentState::buildBiopolymerResidueFromTemplate(int chainId, const QString& symbol, double x, double y) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    auto [cmd, residueId] = mutator.buildResidueFromTemplate(chainId, symbol, x, y);
    if (!cmd.execute || !cmd.invert) return -1;
    executeCommand(std::move(cmd));
    return residueId;
}

void DocumentState::connectBiopolymerResidues(int fromResidueId, int toResidueId, BondId bondId, const QString& connectionType) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.connectResidues(fromResidueId, toResidueId, bondId, connectionType);
    executeCommand(std::move(cmd));
}

void DocumentState::setBiopolymerResidueAtoms(int residueId, const QList<AtomId>& atomIds) {
    commitPendingLiveTransform();
    BiopolymerStateMutator mutator(*this);
    EditCommand cmd = mutator.setResidueAtoms(residueId, atomIds);
    executeCommand(std::move(cmd));
}

// ========== Biopolymer Helper Methods ==========

BiopolymerResidue* DocumentState::biopolymerResidue(int residueId) {
    return m_biopolymerState.residue(residueId);
}

const BiopolymerResidue* DocumentState::biopolymerResidue(int residueId) const {
    return m_biopolymerState.residue(residueId);
}

BiopolymerChain* DocumentState::biopolymerChain(int chainId) {
    return m_biopolymerState.chain(chainId);
}

const BiopolymerChain* DocumentState::biopolymerChain(int chainId) const {
    return m_biopolymerState.chain(chainId);
}

QList<int> DocumentState::biopolymerChainIds() const {
    return m_biopolymerState.chainIds();
}

QList<int> DocumentState::biopolymerResidueIdsInChain(int chainId) const {
    return m_biopolymerState.residueIdsInChain(chainId);
}

QList<AtomId> DocumentState::biopolymerAtomsInResidue(int residueId) const {
    return m_biopolymerState.atomsOwnedByResidue(residueId);
}

QString DocumentState::analyzeReactionJson() const {
    QList<ReactionNameLink> nameLinks;
    QSet<TextId> captionTextIds;
    for (const AnnotationLink& link : m_annotationLinks) {
        if (link.textId >= 0) captionTextIds.insert(link.textId);
        if (link.kind != AnnotationKind::Name) continue;
        double tx = 0.0, ty = 0.0;
        QString content;
        bool bold = false, italic = false;
        if (m_molecule.textAnnotationContent(link.textId, tx, ty, content, bold, italic) &&
            !content.trimmed().isEmpty()) {
            nameLinks.append({link.lastAtomIds, content});
        }
    }
    const ReactionAnalysisResult res = ReactionAnalysis::analyzeWithLinks(m_molecule, m_drawingStyle.bondLength, nameLinks, captionTextIds);
    return QString::fromUtf8(QJsonDocument(res.toJson()).toJson(QJsonDocument::Compact));
}


