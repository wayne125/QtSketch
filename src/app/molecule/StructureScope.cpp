// src/app/molecule/StructureScope.cpp
#include "StructureScope.h"

#include <QHash>
#include <QPointF>
#include <QQueue>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace StructureScope {
namespace detail {

constexpr int kHydrogenBondOrder = 10;

struct ContractedInfo {
    QHash<AtomId, QPointF> visiblePos;
    QHash<AtomId, SGroupId> atomToSgroup;
};

ContractedInfo buildContractedInfo(const EditableMolecule& mol) {
    ContractedInfo info;
    for (SGroupId sgId : mol.sgroupIds()) {
        if (mol.sgroupExpanded(sgId)) continue;
        AtomId attach = -1;
        mol.superatomAttachAtom(sgId, attach);
        const QList<AtomId> members = mol.sgroupMemberAtomIds(sgId);
        double px = 0.0, py = 0.0;
        if (attach >= 0 && mol.atomPos(attach, px, py)) {
            // anchor resolved directly from attachment atom
        } else if (!members.isEmpty()) {
            double sx = 0.0, sy = 0.0;
            int n = 0;
            for (AtomId aid : members) {
                double ax = 0.0, ay = 0.0;
                if (mol.atomPos(aid, ax, ay)) {
                    sx += ax;
                    sy += ay;
                    ++n;
                }
            }
            if (n > 0) {
                px = sx / n;
                py = sy / n;
            }
        }
        const QPointF anchor(px, py);
        for (AtomId aid : members) {
            info.visiblePos.insert(aid, anchor);
            info.atomToSgroup.insert(aid, sgId);
        }
    }
    return info;
}

bool atomVisiblePos(const EditableMolecule& mol, const ContractedInfo& info, AtomId id, QPointF& out) {
    auto it = info.visiblePos.constFind(id);
    if (it != info.visiblePos.constEnd()) {
        out = it.value();
        return true;
    }
    double x = 0.0, y = 0.0;
    if (!mol.atomPos(id, x, y)) return false;
    out = QPointF(x, y);
    return true;
}

QRectF computeExplicitBBox(const EditableMolecule& mol, const QList<AtomId>& atomIds,
                           const ContractedInfo* contracted) {
    if (atomIds.isEmpty()) return QRectF();
    double minX = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    bool hasAny = false;
    for (AtomId aid : atomIds) {
        QPointF p;
        if (contracted) {
            if (!atomVisiblePos(mol, *contracted, aid, p)) continue;
            hasAny = true;
        } else {
            double x = 0.0, y = 0.0;
            if (!mol.atomPos(aid, x, y)) continue;
            p = QPointF(x, y);
            hasAny = true;
        }
        if (p.x() < minX) minX = p.x();
        if (p.x() > maxX) maxX = p.x();
        if (p.y() < minY) minY = p.y();
        if (p.y() > maxY) maxY = p.y();
    }
    if (!hasAny) return QRectF();
    return QRectF(QPointF(minX, minY), QSizeF(maxX - minX, maxY - minY));
}

inline double quantize(double v, double scale) {
    if (!std::isfinite(v)) return 0.0;
    const double r = std::round(v * scale);
    return (r == 0.0) ? 0.0 : r;
}

bool structureLessThan(const StructureInfo& a, const StructureInfo& b) {
    const double qxA = quantize(a.bbox.center().x(), 1e6);
    const double qxB = quantize(b.bbox.center().x(), 1e6);
    if (qxA != qxB) return qxA < qxB;
    const double qyA = quantize(a.bbox.center().y(), 1e6);
    const double qyB = quantize(b.bbox.center().y(), 1e6);
    if (qyA != qyB) return qyA < qyB;
    return a.atomIds.value(0, -1) < b.atomIds.value(0, -1);
}

double minComponentDistance(const EditableMolecule& mol, const ContractedInfo& info,
                            const StructureInfo& a, const StructureInfo& b) {
    double bestSq = std::numeric_limits<double>::infinity();
    for (AtomId ia : a.atomIds) {
        QPointF pa;
        if (!atomVisiblePos(mol, info, ia, pa)) continue;
        for (AtomId ib : b.atomIds) {
            QPointF pb;
            if (!atomVisiblePos(mol, info, ib, pb)) continue;
            const double dx = pa.x() - pb.x();
            const double dy = pa.y() - pb.y();
            const double dSq = dx * dx + dy * dy;
            if (dSq < bestSq) bestSq = dSq;
        }
    }
    return std::sqrt(bestSq);
}

struct UnionFind {
    std::vector<int> parent;
    std::vector<int> charge;
    explicit UnionFind(int n) : parent(n), charge(n, 0) {
        std::iota(parent.begin(), parent.end(), 0);
    }
    int find(int x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    }
    void unite(int a, int b) {
        int ra = find(a);
        int rb = find(b);
        if (ra == rb) return;
        if (ra > rb) std::swap(ra, rb);
        parent[rb] = ra;
        charge[ra] += charge[rb];
    }
};

QList<StructureInfo> rawComponentsImpl(const EditableMolecule& mol,
                                       const QSet<AtomId>* subsetFilter,
                                       const ContractedInfo& contracted) {
    const QList<AtomId> allAtoms = mol.atomIds();
    if (allAtoms.isEmpty()) return {};

    QHash<AtomId, QList<AtomId>> adj;
    for (BondId bid : mol.bondIds()) {
        if (mol.bondOrder(bid) == kHydrogenBondOrder) continue;
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        if (subsetFilter && (!subsetFilter->contains(a) || !subsetFilter->contains(b))) continue;
        adj[a].append(b);
        adj[b].append(a);
    }

    QSet<AtomId> visited;
    QList<StructureInfo> out;
    for (AtomId start : allAtoms) {
        if (subsetFilter && !subsetFilter->contains(start)) continue;
        if (visited.contains(start)) continue;
        QList<AtomId> comp;
        QQueue<AtomId> q;
        visited.insert(start);
        q.enqueue(start);
        while (!q.isEmpty()) {
            const AtomId cur = q.dequeue();
            comp.append(cur);
            const auto it = adj.constFind(cur);
            if (it == adj.constEnd()) continue;
            for (AtomId nxt : it.value()) {
                if (!visited.contains(nxt)) {
                    visited.insert(nxt);
                    q.enqueue(nxt);
                }
            }
        }
        std::sort(comp.begin(), comp.end());
        StructureInfo s;
        s.atomIds = comp;
        s.bbox = computeExplicitBBox(mol, comp, &contracted);
        for (AtomId aid : comp) s.netCharge += mol.atomCharge(aid);
        out.append(std::move(s));
    }

    std::sort(out.begin(), out.end(), structureLessThan);
    return out;
}

QList<StructureInfo> mergeSaltComponents(const EditableMolecule& mol,
                                         const QList<StructureInfo>& comps,
                                         double effBL,
                                         const ContractedInfo& contracted) {
    if (comps.size() <= 1) return comps;

    const double threshold = kSaltMergeFactor * effBL;

    struct Candidate {
        int i = 0;
        int j = 0;
        double d = 0.0;
        double qd = 0.0;
    };
    QList<Candidate> candidates;
    for (int i = 0; i < comps.size(); ++i) {
        if (comps[i].netCharge == 0) continue;
        for (int j = i + 1; j < comps.size(); ++j) {
            if (comps[j].netCharge == 0) continue;
            const double d = minComponentDistance(mol, contracted, comps[i], comps[j]);
            if (d <= threshold) candidates.append({i, j, d, quantize(d, 1e12)});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        if (a.qd != b.qd) return a.qd < b.qd;
        if (a.i != b.i) return a.i < b.i;
        return a.j < b.j;
    });

    UnionFind uf(comps.size());
    for (int i = 0; i < comps.size(); ++i) uf.charge[i] = comps[i].netCharge;

    bool merged = true;
    while (merged) {
        merged = false;
        for (const Candidate& c : candidates) {
            const int gi = uf.find(c.i);
            const int gj = uf.find(c.j);
            if (gi == gj) continue;
            if (uf.charge[gi] == 0 || uf.charge[gj] == 0) continue;
            if (1LL * uf.charge[gi] * uf.charge[gj] >= 0) continue;
            uf.unite(gi, gj);
            merged = true;
        }
    }

    QHash<int, QList<AtomId>> grouped;
    QHash<int, int> groupCharge;
    for (int i = 0; i < comps.size(); ++i) {
        const int r = uf.find(i);
        grouped[r].append(comps[i].atomIds);
        groupCharge[r] = uf.charge[r];
    }

    QList<StructureInfo> out;
    out.reserve(grouped.size());
    for (auto it = grouped.begin(); it != grouped.end(); ++it) {
        std::sort(it.value().begin(), it.value().end());
        StructureInfo s;
        s.atomIds = it.value();
        s.bbox = computeExplicitBBox(mol, s.atomIds, &contracted);
        s.netCharge = groupCharge.value(it.key(), 0);
        out.append(std::move(s));
    }
    std::sort(out.begin(), out.end(), structureLessThan);
    return out;
}

} // namespace detail

double effectiveBondLength(const EditableMolecule& mol, double fallbackBondLength) {
    const detail::ContractedInfo contracted = detail::buildContractedInfo(mol);
    std::vector<double> lengths;
    for (BondId bid : mol.bondIds()) {
        if (mol.bondOrder(bid) == detail::kHydrogenBondOrder) continue;
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        auto sga = contracted.atomToSgroup.constFind(a);
        auto sgb = contracted.atomToSgroup.constFind(b);
        if (sga != contracted.atomToSgroup.constEnd() && sgb != contracted.atomToSgroup.constEnd()
            && sga.value() == sgb.value()) {
            continue;
        }
        double ax = 0.0, ay = 0.0, bx = 0.0, by = 0.0;
        if (!mol.atomPos(a, ax, ay) || !mol.atomPos(b, bx, by)) continue;
        const double len = std::hypot(bx - ax, by - ay);
        if (std::isfinite(len) && len > 1e-6) lengths.push_back(len);
    }
    if (lengths.empty()) return fallbackBondLength;
    std::sort(lengths.begin(), lengths.end());
    const std::size_t n = lengths.size();
    if (n % 2 == 1) return lengths[n / 2];
    return 0.5 * (lengths[n / 2 - 1] + lengths[n / 2]);
}

QRectF visibleAtomBBox(const EditableMolecule& mol, const QList<AtomId>& atomIds) {
    const detail::ContractedInfo contracted = detail::buildContractedInfo(mol);
    return detail::computeExplicitBBox(mol, atomIds, &contracted);
}

QPointF visibleAtomCentroid(const EditableMolecule& mol, const QList<AtomId>& atomIds) {
    const detail::ContractedInfo contracted = detail::buildContractedInfo(mol);
    double sx = 0.0, sy = 0.0;
    int n = 0;
    for (AtomId aid : atomIds) {
        QPointF pt;
        if (detail::atomVisiblePos(mol, contracted, aid, pt)) {
            sx += pt.x();
            sy += pt.y();
            ++n;
        }
    }
    return n > 0 ? QPointF(sx / n, sy / n) : QPointF(0.0, 0.0);
}

QRectF rawAtomBBox(const EditableMolecule& mol, const QList<AtomId>& atomIds) {
    return detail::computeExplicitBBox(mol, atomIds, nullptr);
}

QList<StructureInfo> rawComponents(const EditableMolecule& mol) {
    const detail::ContractedInfo contracted = detail::buildContractedInfo(mol);
    return detail::rawComponentsImpl(mol, nullptr, contracted);
}

QList<StructureInfo> structures(const EditableMolecule& mol, double bondLength) {
    const detail::ContractedInfo contracted = detail::buildContractedInfo(mol);
    const QList<StructureInfo> comps = detail::rawComponentsImpl(mol, nullptr, contracted);
    const double effBL = effectiveBondLength(mol, bondLength);
    return detail::mergeSaltComponents(mol, comps, effBL, contracted);
}

QList<StructureInfo> structuresForAtoms(const EditableMolecule& mol, const QSet<AtomId>& atomSubset,
                                        double bondLength) {
    if (atomSubset.isEmpty()) return {};
    const detail::ContractedInfo contracted = detail::buildContractedInfo(mol);
    const QList<StructureInfo> comps = detail::rawComponentsImpl(mol, &atomSubset, contracted);
    const double effBL = effectiveBondLength(mol, bondLength);
    return detail::mergeSaltComponents(mol, comps, effBL, contracted);
}

QSet<AtomId> selectionAtoms(const EditableMolecule& mol, const SelectionState& sel) {
    const QList<AtomId> allAtoms = mol.atomIds();
    const QSet<AtomId> existing(allAtoms.begin(), allAtoms.end());
    QSet<AtomId> result;
    for (AtomId id : sel.atoms) {
        if (existing.contains(id)) {
            result.insert(id);
            continue;
        }
        for (AtomId member : mol.sgroupMemberAtomIds(id)) {
            if (existing.contains(member)) result.insert(member);
        }
    }
    for (BondId bid : sel.bonds) {
        AtomId a = -1, b = -1;
        if (mol.bondEndpoints(bid, a, b)) {
            if (existing.contains(a)) result.insert(a);
            if (existing.contains(b)) result.insert(b);
        }
    }
    return result;
}

QList<int> structuresTouching(const QList<StructureInfo>& list, const QSet<AtomId>& atoms) {
    if (atoms.isEmpty()) return {};
    QList<int> touched;
    for (int i = 0; i < list.size(); ++i) {
        for (AtomId aid : list[i].atomIds) {
            if (atoms.contains(aid)) {
                touched.append(i);
                break;
            }
        }
    }
    return touched;
}

QList<StructureInfo> scopeStructures(const EditableMolecule& mol, const SelectionState& sel,
                                     double bondLength, bool* isSelectionScope) {
    const QList<StructureInfo> all = structures(mol, bondLength);
    const QSet<AtomId> selAtoms = selectionAtoms(mol, sel);
    const QList<int> touched = structuresTouching(all, selAtoms);
    if (!selAtoms.isEmpty() && !touched.isEmpty()) {
        if (isSelectionScope) *isSelectionScope = true;
        QList<StructureInfo> sub;
        sub.reserve(touched.size());
        for (int idx : touched) sub.append(all[idx]);
        return sub;
    }
    if (isSelectionScope) *isSelectionScope = false;
    return all;
}

StringResult structureMolfile(const EditableMolecule& mol, const QList<AtomId>& atomIds,
                              bool forNaming, QList<AtomId>* atomOrder,
                              QList<BondId>* bondOrder) {
    const QSet<AtomId> atomSet(atomIds.begin(), atomIds.end());
    QList<BondId> bonds;
    for (BondId bid : mol.bondIds()) {
        AtomId a = -1, b = -1;
        if (mol.bondEndpoints(bid, a, b) && atomSet.contains(a) && atomSet.contains(b)) {
            bonds.append(bid);
        }
    }
    return mol.submoleculeMolfile(atomIds, bonds, forNaming, atomOrder, bondOrder);
}

QSet<AtomId> movableCleanAtoms(const EditableMolecule& mol, const SelectionState& sel) {
    const QSet<AtomId> S = selectionAtoms(mol, sel);
    const QList<AtomId> allAtoms = mol.atomIds();
    const QSet<AtomId> existing(allAtoms.begin(), allAtoms.end());
    QSet<AtomId> explicitOrSGroupAtoms;
    for (AtomId id : sel.atoms) {
        if (existing.contains(id)) {
            explicitOrSGroupAtoms.insert(id);
            continue;
        }
        for (AtomId member : mol.sgroupMemberAtomIds(id)) {
            if (existing.contains(member)) explicitOrSGroupAtoms.insert(member);
        }
    }
    QSet<BondId> selectedBonds = sel.bonds;
    for (BondId bid : mol.bondIds()) {
        AtomId a = -1, b = -1;
        if (mol.bondEndpoints(bid, a, b) &&
            explicitOrSGroupAtoms.contains(a) && explicitOrSGroupAtoms.contains(b)) {
            selectedBonds.insert(bid);
        }
    }
    QSet<AtomId> movable = S;
    for (const EditableMolecule::RingMembership& ring : mol.ringMembership()) {
        bool allBondsSelected = true;
        for (BondId bid : ring.bonds) {
            if (!selectedBonds.contains(bid)) {
                allBondsSelected = false;
                break;
            }
        }
        if (!allBondsSelected) {
            for (AtomId aid : ring.atoms) movable.remove(aid);
        }
    }
    return movable;
}

} // namespace StructureScope
