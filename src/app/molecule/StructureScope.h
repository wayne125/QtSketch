// src/app/molecule/StructureScope.h
#ifndef STRUCTURESCOPE_H
#define STRUCTURESCOPE_H

#include "EditableMolecule.h"
#include "SelectionState.h"
#include <QList>
#include <QRectF>
#include <QSet>

struct StructureInfo {
    QList<AtomId> atomIds;   // ascending AtomId (all atoms, including hidden superatom members)
    QRectF bbox;             // explicit min/max over visible atom/pill positions (never QRectF::united)
    int netCharge = 0;       // sum of atomCharge over atomIds
};

namespace StructureScope {
    constexpr double kSaltMergeFactor = 3.0;

    // Median Euclidean bond length of non-H bonds outside contracted superatoms, or fallback.
    double effectiveBondLength(const EditableMolecule& mol, double fallbackBondLength);

    // Explicit min/max bbox over visible positions (contracted S-group members map to pill anchor).
    QRectF visibleAtomBBox(const EditableMolecule& mol, const QList<AtomId>& atomIds);

    // Mean visible position (contracted S-group members map to pill anchor).
    QPointF visibleAtomCentroid(const EditableMolecule& mol, const QList<AtomId>& atomIds);

    // Explicit min/max bbox over raw atom positions (used by CoordinateJob re-centring).
    QRectF rawAtomBBox(const EditableMolecule& mol, const QList<AtomId>& atomIds);

    // Connected components ignoring order-10 hydrogen bonds (keeping order-9 coordinate bonds), sorted.
    QList<StructureInfo> rawComponents(const EditableMolecule& mol);

    // Raw components merged into salt/ion-pair structures via fixpoint opposite-sign net-charge union-find, sorted.
    QList<StructureInfo> structures(const EditableMolecule& mol, double bondLength);

    // Salt-merged structures computed strictly over atoms in `atomSubset` (using `mol`'s effective bond length).
    QList<StructureInfo> structuresForAtoms(const EditableMolecule& mol, const QSet<AtomId>& atomSubset,
                                            double bondLength);

    // Selected chemical atoms: expands contracted SGroupIds, includes sel.atoms and endpoints of sel.bonds.
    QSet<AtomId> selectionAtoms(const EditableMolecule& mol, const SelectionState& sel);

    // Ascending indices into `list` of every structure containing at least one of `atoms`.
    QList<int> structuresTouching(const QList<StructureInfo>& list, const QSet<AtomId>& atoms);

    // Touched structures when selection has chemical atoms, else all structures.
    QList<StructureInfo> scopeStructures(const EditableMolecule& mol, const SelectionState& sel,
                                         double bondLength, bool* isSelectionScope = nullptr);

    // Serializes one structure (or union of structures) with deterministic atomOrder/bondOrder maps.
    StringResult structureMolfile(const EditableMolecule& mol, const QList<AtomId>& atomIds,
                                  bool forNaming, QList<AtomId>* atomOrder,
                                  QList<BondId>* bondOrder = nullptr);

    // Atoms Clean 2D may move for a selection (ChemDraw ring rule: ring movable only if all bonds selected).
    QSet<AtomId> movableCleanAtoms(const EditableMolecule& mol, const SelectionState& sel);
}

#endif // STRUCTURESCOPE_H
