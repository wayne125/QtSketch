// src/app/molecule/IndigoMonomerAdapter.cpp
#include "IndigoMonomerAdapter.h"
#include "BiopolymerConnectionExtended.h"
#include "EditableMolecule.h"
#include "indigo.h"

#include <QPointF>
#include <QSet>
#include <cmath>

namespace {

// RAII guard for an isolated Indigo session so raw handles never cross into
// EditableMolecule's session and all scratch objects are freed cleanly.
class ScratchIndigoSession {
public:
    explicit ScratchIndigoSession(EditableMolecule* restoreTarget = nullptr)
        : m_restoreTarget(restoreTarget),
          m_sid(indigoAllocSessionId()) {
        indigoSetSessionId(m_sid);
    }

    ~ScratchIndigoSession() {
        indigoSetSessionId(m_sid);
        indigoFreeAllObjects();
        indigoReleaseSessionId(m_sid);
        if (m_restoreTarget) {
            m_restoreTarget->ensureSession();
        }
    }

    ScratchIndigoSession(const ScratchIndigoSession&) = delete;
    ScratchIndigoSession& operator=(const ScratchIndigoSession&) = delete;

private:
    EditableMolecule* m_restoreTarget = nullptr;
    unsigned long long m_sid = 0;
};

// Inspect a SMILES string inside a scratch session to get exact Indigo atom
// symbols in 0..n-1 index order.
QList<QString> extractAtomLabelsFromSmiles(const QString& smiles) {
    QList<QString> labels;
    if (smiles.isEmpty()) return labels;
    ScratchIndigoSession session;
    const int mol = indigoLoadMoleculeFromString(smiles.toUtf8().constData());
    if (mol < 0) return labels;
    const int count = indigoCountAtoms(mol);
    labels.reserve(count);
    for (int i = 0; i < count; ++i) {
        const int a = indigoGetAtom(mol, i);
        if (a >= 0) {
            const char* sym = indigoSymbol(a);
            labels.append(sym ? QString::fromUtf8(sym) : QString());
            indigoFree(a);
        } else {
            labels.append(QString());
        }
    }
    indigoFree(mol);
    return labels;
}

MonomerTemplate makePeptideTemplate(const char* symbol,
                                    const char* alias,
                                    const char* smiles,
                                    int alphaIdx,
                                    const char* stereo,
                                    const QMap<int, int>& expectedCip) {
    MonomerTemplate tpl;
    tpl.symbol = QString::fromLatin1(symbol);
    tpl.alias = QString::fromLatin1(alias);
    tpl.monomerClass = QStringLiteral("AminoAcid");
    tpl.ambiguous = false;
    tpl.smiles = QString::fromLatin1(smiles);
    tpl.atomLabels = extractAtomLabelsFromSmiles(tpl.smiles);
    const int n = tpl.atomLabels.size();
    tpl.r1AtomIndex = 0;
    tpl.r2AtomIndex = n - 3;
    tpl.r2LeavingIndices = {n - 1};
    tpl.attachmentPoints = {tpl.r1AtomIndex, tpl.r2AtomIndex};
    tpl.stereochemistry = QString::fromLatin1(stereo);
    tpl.expectedCipByIndex = expectedCip;
    tpl.chiralAtomIndices = expectedCip.keys();
    tpl.atomRoles.reserve(n);
    for (int i = 0; i < n; ++i) {
        if (i == 0) {
            tpl.atomRoles.append(AtomRole::Amine);
        } else if (i == alphaIdx) {
            tpl.atomRoles.append(AtomRole::AlphaCarbon);
        } else if (i >= n - 3) {
            tpl.atomRoles.append(AtomRole::Carbonyl);
        } else {
            tpl.atomRoles.append(AtomRole::SideChain);
        }
    }
    return tpl;
}

MonomerTemplate makeNucleotideTemplate(const char* symbol,
                                       const char* alias,
                                       const char* smiles,
                                       int o3PrimeIdx,
                                       const QMap<int, int>& expectedCip) {
    MonomerTemplate tpl;
    tpl.symbol = QString::fromLatin1(symbol);
    tpl.alias = QString::fromLatin1(alias);
    tpl.monomerClass = QStringLiteral("Base");
    tpl.ambiguous = false;
    tpl.smiles = QString::fromLatin1(smiles);
    tpl.atomLabels = extractAtomLabelsFromSmiles(tpl.smiles);
    const int n = tpl.atomLabels.size();
    tpl.r1AtomIndex = 1;       // P
    tpl.r2AtomIndex = o3PrimeIdx; // O3'
    tpl.o5PrimeAtomIndex = 4;  // O5'
    tpl.r1LeavingIndices = {0};
    tpl.no5PrimePhosphateDropIndices = {0, 1, 2, 3};
    tpl.attachmentPoints = {tpl.r1AtomIndex, tpl.r2AtomIndex};
    tpl.expectedCipByIndex = expectedCip;
    tpl.chiralAtomIndices = expectedCip.keys();
    tpl.phosphateAtomIndices = {0, 1, 2, 3};
    for (int i = 4; i <= o3PrimeIdx; ++i) tpl.sugarAtomIndices.append(i);
    for (int i = o3PrimeIdx + 1; i < n; ++i) tpl.baseAtomIndices.append(i);
    tpl.atomRoles.reserve(n);
    for (int i = 0; i < n; ++i) {
        if (i <= 3) {
            tpl.atomRoles.append(AtomRole::Phosphorus);
        } else if (i <= o3PrimeIdx) {
            tpl.atomRoles.append(AtomRole::Sugar);
        } else {
            tpl.atomRoles.append(AtomRole::Base);
        }
    }
    return tpl;
}

struct LayoutExport {
    bool ok = false;
    QString molfile;
    QHash<int, int> scratchIdxToCtabOrd;
    double cx = 0.0;
    double cy = 0.0;
    double meanBondLength = 1.0;
};

// Lays out `mol` in the active scratch session, marks stereobonds, records the
// surviving scratch atom index -> sequential CTAB ordinal map (crucial after
// indigoRemove leaves index gaps), and computes centroid + mean bond length.
LayoutExport exportLaidOutMolfile(int mol) {
    LayoutExport out;
    if (mol < 0) return out;
    if (indigoLayout(mol) < 0) return out;
    indigoMarkStereobonds(mol);

    // Build scratchIdx -> ctabOrd and centroid (copying indigoXYZ immediately
    // because indigo.dll reuses a single static float[3] return buffer).
    double sumX = 0.0;
    double sumY = 0.0;
    int ord = 0;
    const int aIter = indigoIterateAtoms(mol);
    if (aIter >= 0) {
        int a;
        while ((a = indigoNext(aIter)) > 0) {
            out.scratchIdxToCtabOrd.insert(indigoIndex(a), ord++);
            if (float* xyz = indigoXYZ(a)) {
                const double x = xyz[0];
                const double y = xyz[1];
                sumX += x;
                sumY += y;
            }
            indigoFree(a);
        }
        indigoFree(aIter);
    }
    if (ord <= 0) return out;
    out.cx = sumX / static_cast<double>(ord);
    out.cy = sumY / static_cast<double>(ord);

    double bondLenSum = 0.0;
    int bondLenCount = 0;
    const int bIter = indigoIterateBonds(mol);
    if (bIter >= 0) {
        int b;
        while ((b = indigoNext(bIter)) > 0) {
            const int s = indigoSource(b);
            const int d = indigoDestination(b);
            if (s >= 0 && d >= 0) {
                double sx = 0.0, sy = 0.0, dx = 0.0, dy = 0.0;
                bool hasS = false, hasD = false;
                if (float* xyz = indigoXYZ(s)) { sx = xyz[0]; sy = xyz[1]; hasS = true; }
                if (float* xyz = indigoXYZ(d)) { dx = xyz[0]; dy = xyz[1]; hasD = true; }
                if (hasS && hasD) {
                    const double len = std::hypot(dx - sx, dy - sy);
                    if (len > 1e-6) {
                        bondLenSum += len;
                        ++bondLenCount;
                    }
                }
            }
            if (s >= 0) indigoFree(s);
            if (d >= 0) indigoFree(d);
            indigoFree(b);
        }
        indigoFree(bIter);
    }
    out.meanBondLength = (bondLenCount > 0) ? (bondLenSum / static_cast<double>(bondLenCount)) : 1.0;

    const char* mf = indigoMolfile(mol);
    if (!mf) return out;
    out.molfile = QString::fromUtf8(mf);
    out.ok = !out.molfile.isEmpty();
    return out;
}

bool removeScratchAtoms(int mol, const QList<int>& indices) {
    QList<int> handles;
    handles.reserve(indices.size());
    for (int idx : indices) {
        const int a = indigoGetAtom(mol, idx);
        if (a < 0) {
            for (int h : handles) indigoFree(h);
            return false;
        }
        handles.append(a);
    }
    bool ok = true;
    for (int h : handles) {
        if (indigoRemove(h) < 0) ok = false;
        indigoFree(h);
    }
    return ok;
}

BondId findBondBetween(const EditableMolecule& molecule, AtomId a, AtomId b) {
    if (a < 0 || b < 0) return -1;
    return molecule.findBond(a, b);
}

bool atomExists(const EditableMolecule& molecule, AtomId id) {
    double x = 0.0, y = 0.0;
    return id >= 0 && molecule.atomPos(id, x, y);
}

QHash<QString, int> elementCountsOf(const EditableMolecule& molecule, const QList<AtomId>& atomIds) {
    QHash<QString, int> counts;
    for (AtomId aid : atomIds) {
        counts[molecule.atomSymbol(aid)] += 1;
    }
    return counts;
}

QHash<QString, int> expectedElementCounts(const MonomerTemplate& tpl, const QSet<int>& droppedIndices) {
    QHash<QString, int> counts;
    for (int i = 0; i < tpl.atomLabels.size(); ++i) {
        if (!droppedIndices.contains(i)) {
            counts[tpl.atomLabels[i]] += 1;
        }
    }
    return counts;
}

bool isOwnedBySet(const QSet<AtomId>& ownedSet, AtomId id) {
    return id >= 0 && ownedSet.contains(id);
}

QList<AtomId> ownedNeighbors(const EditableMolecule& molecule, const QSet<AtomId>& ownedSet, AtomId id) {
    QList<AtomId> out;
    for (AtomId nei : molecule.neighborAtomIds(id)) {
        if (isOwnedBySet(ownedSet, nei)) out.append(nei);
    }
    return out;
}

BondId bondOrderBetween(const EditableMolecule& molecule, AtomId a, AtomId b) {
    const BondId bid = findBondBetween(molecule, a, b);
    return (bid >= 0) ? molecule.bondOrder(bid) : -1;
}

QPointF offsetFrom(const QPointF& anchor, const QPointF& ref, double dist) {
    double dx = anchor.x() - ref.x();
    double dy = anchor.y() - ref.y();
    const double len = std::hypot(dx, dy);
    if (len < 1e-6) {
        return QPointF(anchor.x() + dist, anchor.y());
    }
    dx /= len;
    dy /= len;
    return QPointF(anchor.x() + dx * dist, anchor.y() + dy * dist);
}

// Structural landmarks discovered directly from a residue's live owned atoms
// and bonds (works both immediately after import and after .qtsketch reload).
struct PeptideLandmarks {
    AtomId amineN = -1;
    AtomId cAlpha = -1;
    AtomId cBeta = -1;
    AtomId carbonylC = -1;
    AtomId cTermOh = -1;
};

struct NucleotideLandmarks {
    AtomId pAtom = -1;
    AtomId o5Prime = -1;
    AtomId c5Prime = -1;
    AtomId c4Prime = -1;
    AtomId o4Prime = -1;
    AtomId c3Prime = -1;
    AtomId o3Prime = -1;
    AtomId c2Prime = -1;
    AtomId c1Prime = -1;
    AtomId p3Prime = -1;
    QList<AtomId> p3PrimeAtoms;
};

PeptideLandmarks findPeptideLandmarks(const EditableMolecule& molecule,
                                      const BiopolymerResidue& res,
                                      AtomId knownAmineN = -1,
                                      AtomId knownCarbonylC = -1) {
    PeptideLandmarks lm;
    const QSet<AtomId> owned(res.ownedAtomIds.begin(), res.ownedAtomIds.end());
    lm.amineN = isOwnedBySet(owned, knownAmineN) ? knownAmineN : -1;
    lm.carbonylC = isOwnedBySet(owned, knownCarbonylC) ? knownCarbonylC : -1;

    auto isCarbonylCarbon = [&](AtomId c) -> bool {
        if (!isOwnedBySet(owned, c) || molecule.atomSymbol(c) != QLatin1String("C")) return false;
        for (AtomId nei : ownedNeighbors(molecule, owned, c)) {
            if (molecule.atomSymbol(nei) == QLatin1String("O") && bondOrderBetween(molecule, c, nei) == 2) {
                return true;
            }
        }
        return false;
    };

    auto terminalOhOfCarbonyl = [&](AtomId c) -> AtomId {
        for (AtomId nei : ownedNeighbors(molecule, owned, c)) {
            if (molecule.atomSymbol(nei) == QLatin1String("O") &&
                bondOrderBetween(molecule, c, nei) == 1 &&
                molecule.neighborAtomIds(nei).size() == 1) {
                return nei;
            }
        }
        return -1;
    };

    if (lm.amineN >= 0 && lm.carbonylC >= 0) {
        // Common neighbor C is C-alpha.
        for (AtomId nei : ownedNeighbors(molecule, owned, lm.amineN)) {
            if (molecule.atomSymbol(nei) == QLatin1String("C") &&
                ownedNeighbors(molecule, owned, nei).contains(lm.carbonylC)) {
                lm.cAlpha = nei;
                break;
            }
        }
    } else if (lm.amineN >= 0) {
        for (AtomId ca : ownedNeighbors(molecule, owned, lm.amineN)) {
            if (molecule.atomSymbol(ca) != QLatin1String("C")) continue;
            for (AtomId c : ownedNeighbors(molecule, owned, ca)) {
                if (isCarbonylCarbon(c) && terminalOhOfCarbonyl(c) >= 0) {
                    lm.cAlpha = ca;
                    lm.carbonylC = c;
                    break;
                }
            }
            if (lm.carbonylC >= 0) break;
        }
    } else if (lm.carbonylC >= 0) {
        for (AtomId ca : ownedNeighbors(molecule, owned, lm.carbonylC)) {
            if (molecule.atomSymbol(ca) != QLatin1String("C")) continue;
            for (AtomId n : ownedNeighbors(molecule, owned, ca)) {
                if (molecule.atomSymbol(n) == QLatin1String("N")) {
                    lm.cAlpha = ca;
                    lm.amineN = n;
                    break;
                }
            }
            if (lm.amineN >= 0) break;
        }
    } else {
        // Standalone single residue: unique N - C - C(=O)O path.
        for (AtomId n : res.ownedAtomIds) {
            if (molecule.atomSymbol(n) != QLatin1String("N")) continue;
            for (AtomId ca : ownedNeighbors(molecule, owned, n)) {
                if (molecule.atomSymbol(ca) != QLatin1String("C")) continue;
                for (AtomId c : ownedNeighbors(molecule, owned, ca)) {
                    if (isCarbonylCarbon(c) && terminalOhOfCarbonyl(c) >= 0) {
                        lm.amineN = n;
                        lm.cAlpha = ca;
                        lm.carbonylC = c;
                        break;
                    }
                }
                if (lm.carbonylC >= 0) break;
            }
            if (lm.carbonylC >= 0) break;
        }
    }

    if (lm.carbonylC >= 0) {
        lm.cTermOh = terminalOhOfCarbonyl(lm.carbonylC);
    }
    if (lm.cAlpha >= 0) {
        for (AtomId nei : ownedNeighbors(molecule, owned, lm.cAlpha)) {
            if (nei != lm.amineN && nei != lm.carbonylC && molecule.atomSymbol(nei) == QLatin1String("C")) {
                lm.cBeta = nei;
                break;
            }
        }
    }
    return lm;
}

NucleotideLandmarks findNucleotideLandmarks(const EditableMolecule& molecule,
                                            const BiopolymerResidue& res) {
    NucleotideLandmarks lm;
    const QSet<AtomId> owned(res.ownedAtomIds.begin(), res.ownedAtomIds.end());

    // Find the 5-membered sugar ring (4 C + 1 O) among owned atoms.
    const auto rings = molecule.ringMembership();
    for (const auto& ring : rings) {
        if (ring.atoms.size() != 5) continue;
        bool allOwned = true;
        int oCount = 0;
        int cCount = 0;
        AtomId ringO = -1;
        for (AtomId a : ring.atoms) {
            if (!isOwnedBySet(owned, a)) { allOwned = false; break; }
            const QString lbl = molecule.atomSymbol(a);
            if (lbl == QLatin1String("O")) { ++oCount; ringO = a; }
            else if (lbl == QLatin1String("C")) { ++cCount; }
        }
        if (!allOwned || oCount != 1 || cCount != 4) continue;

        lm.o4Prime = ringO;
        const QSet<AtomId> ringSet(ring.atoms.begin(), ring.atoms.end());
        QList<AtomId> o4RingNeis;
        for (AtomId nei : ownedNeighbors(molecule, owned, ringO)) {
            if (ringSet.contains(nei)) o4RingNeis.append(nei);
        }
        if (o4RingNeis.size() != 2) continue;

        // C1' is bonded to base N; C4' is bonded to exocyclic C5'.
        for (AtomId candidate : o4RingNeis) {
            bool hasBaseN = false;
            bool hasExoC = false;
            AtomId exoC = -1;
            for (AtomId nei : ownedNeighbors(molecule, owned, candidate)) {
                if (ringSet.contains(nei)) continue;
                const QString lbl = molecule.atomSymbol(nei);
                if (lbl == QLatin1String("N")) hasBaseN = true;
                if (lbl == QLatin1String("C")) { hasExoC = true; exoC = nei; }
            }
            if (hasBaseN) lm.c1Prime = candidate;
            if (hasExoC) { lm.c4Prime = candidate; lm.c5Prime = exoC; }
        }
        if (lm.c1Prime < 0 || lm.c4Prime < 0) continue;

        // C3' is the ring neighbor of C4' != O4'; C2' is the ring neighbor of C1' != O4'.
        for (AtomId nei : ownedNeighbors(molecule, owned, lm.c4Prime)) {
            if (ringSet.contains(nei) && nei != lm.o4Prime) lm.c3Prime = nei;
        }
        for (AtomId nei : ownedNeighbors(molecule, owned, lm.c1Prime)) {
            if (ringSet.contains(nei) && nei != lm.o4Prime) lm.c2Prime = nei;
        }

        // O5' is the O attached to C5'; incoming P is attached to O5'.
        if (lm.c5Prime >= 0) {
            for (AtomId nei : ownedNeighbors(molecule, owned, lm.c5Prime)) {
                if (molecule.atomSymbol(nei) == QLatin1String("O")) {
                    lm.o5Prime = nei;
                    break;
                }
            }
            if (lm.o5Prime >= 0) {
                for (AtomId nei : ownedNeighbors(molecule, owned, lm.o5Prime)) {
                    if (molecule.atomSymbol(nei) == QLatin1String("P")) {
                        lm.pAtom = nei;
                        break;
                    }
                }
            }
        }

        // O3' is the exocyclic O attached to C3'.
        if (lm.c3Prime >= 0) {
            for (AtomId nei : ownedNeighbors(molecule, owned, lm.c3Prime)) {
                if (!ringSet.contains(nei) && molecule.atomSymbol(nei) == QLatin1String("O")) {
                    lm.o3Prime = nei;
                    break;
                }
            }
            if (lm.o3Prime >= 0) {
                for (AtomId nei : ownedNeighbors(molecule, owned, lm.o3Prime)) {
                    if (molecule.atomSymbol(nei) == QLatin1String("P")) {
                        lm.p3Prime = nei;
                        lm.p3PrimeAtoms.append(nei);
                        for (AtomId pNei : ownedNeighbors(molecule, owned, nei)) {
                            if (pNei != lm.o3Prime) lm.p3PrimeAtoms.append(pNei);
                        }
                        break;
                    }
                }
            }
        }
        break;
    }

    return lm;
}

// Insert a small fragment (SMILES) into `molecule` via an isolated scratch
// session with Indigo layout rescaled to `bondLength` and centered at `target`.
bool insertFragmentFromSmiles(EditableMolecule& molecule,
                              const QString& smiles,
                              const QPointF& target,
                              double bondLength,
                              EditableMolecule::InsertResult& outInsert,
                              QMap<int, AtomId>& outTemplateToAtomId,
                              QString* outError) {
    LayoutExport layout;
    {
        ScratchIndigoSession session(&molecule);
        const int mol = indigoLoadMoleculeFromString(smiles.toUtf8().constData());
        if (mol < 0) {
            if (outError) *outError = QString::fromUtf8(indigoGetLastError());
            return false;
        }
        layout = exportLaidOutMolfile(mol);
        indigoFree(mol);
    }
    if (!layout.ok) {
        if (outError) *outError = QStringLiteral("Failed to lay out fragment: ") + smiles;
        return false;
    }
    const double safeTargetLen = (bondLength > 1e-3) ? bondLength : 1.5;
    const double scale = (layout.meanBondLength > 1e-6) ? (safeTargetLen / layout.meanBondLength) : 1.0;
    const double cx = layout.cx;
    const double cy = layout.cy;
    outInsert = molecule.insertStructure(layout.molfile, [cx, cy, scale, target](double x, double y) {
        return QPointF((x - cx) * scale + target.x(), (y - cy) * scale + target.y());
    });
    if (outInsert.createdAtoms.isEmpty()) {
        if (outError) *outError = QStringLiteral("Failed to insert fragment into molecule");
        return false;
    }
    outTemplateToAtomId.clear();
    for (auto it = layout.scratchIdxToCtabOrd.constBegin(); it != layout.scratchIdxToCtabOrd.constEnd(); ++it) {
        const AtomId aid = outInsert.sourceIndexToNewAtomId.value(it.value(), -1);
        if (aid >= 0) outTemplateToAtomId.insert(it.key(), aid);
    }
    return true;
}

} // namespace

// ========== Static Template Data ==========

// 20 canonical L-amino acids (verified identical to assets/monomer_library.ket).
const QList<MonomerTemplate> IndigoMonomerAdapter::s_peptideTemplates = []() {
    QList<MonomerTemplate> t;
    t.append(makePeptideTemplate("G", "Gly", "NCC(=O)O",                     1, "",  {}));
    t.append(makePeptideTemplate("A", "Ala", "N[C@@H](C)C(=O)O",             1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("V", "Val", "N[C@@H](C(C)C)C(=O)O",         1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("L", "Leu", "N[C@@H](CC(C)C)C(=O)O",        1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("I", "Ile", "N[C@@H]([C@@H](C)CC)C(=O)O",   1, "L", {{1, kIndigoCipS}, {2, kIndigoCipS}}));
    t.append(makePeptideTemplate("S", "Ser", "N[C@@H](CO)C(=O)O",            1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("T", "Thr", "N[C@@H]([C@H](O)C)C(=O)O",     1, "L", {{1, kIndigoCipS}, {2, kIndigoCipR}}));
    t.append(makePeptideTemplate("C", "Cys", "N[C@@H](CS)C(=O)O",            1, "L", {{1, kIndigoCipR}}));
    t.append(makePeptideTemplate("P", "Pro", "N1CCC[C@H]1C(=O)O",            4, "L", {{4, kIndigoCipS}}));
    t.append(makePeptideTemplate("D", "Asp", "N[C@@H](CC(=O)O)C(=O)O",       1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("N", "Asn", "N[C@@H](CC(=O)N)C(=O)O",       1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("E", "Glu", "N[C@@H](CCC(=O)O)C(=O)O",      1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("Q", "Gln", "N[C@@H](CCC(=O)N)C(=O)O",      1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("M", "Met", "N[C@@H](CCSC)C(=O)O",          1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("K", "Lys", "N[C@@H](CCCCN)C(=O)O",         1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("R", "Arg", "N[C@@H](CCCNC(=N)N)C(=O)O",    1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("H", "His", "N[C@@H](CC1=CNC=N1)C(=O)O",    1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("F", "Phe", "N[C@@H](CC1C=CC=CC=1)C(=O)O",  1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("Y", "Tyr", "N[C@@H](CC1=CC=C(O)C=C1)C(=O)O", 1, "L", {{1, kIndigoCipS}}));
    t.append(makePeptideTemplate("W", "Trp", "N[C@@H](CC1=CNC2C=CC=CC=21)C(=O)O", 1, "L", {{1, kIndigoCipS}}));
    return t;
}();

// Canonical 2'-deoxyribonucleotides (5'-monophosphate form; {0,1,2,3} dropped for 5'-OH).
const QList<MonomerTemplate> IndigoMonomerAdapter::s_dnaTemplates = []() {
    QList<MonomerTemplate> t;
    const QMap<int, int> cip = {{6, kIndigoCipR}, {8, kIndigoCipR}, {10, kIndigoCipS}};
    t.append(makeNucleotideTemplate("A", "dA", "OP(=O)(O)OC[C@H]1O[C@H](C[C@@H]1O)N1C=NC2=C1N=CN=C2N",    11, cip));
    t.append(makeNucleotideTemplate("C", "dC", "OP(=O)(O)OC[C@H]1O[C@H](C[C@@H]1O)N1C=CC(N)=NC1=O",       11, cip));
    t.append(makeNucleotideTemplate("G", "dG", "OP(=O)(O)OC[C@H]1O[C@H](C[C@@H]1O)N1C=NC2=C1N=C(N)NC2=O", 11, cip));
    t.append(makeNucleotideTemplate("T", "dT", "OP(=O)(O)OC[C@H]1O[C@H](C[C@@H]1O)N1C=C(C)C(=O)NC1=O",    11, cip));
    return t;
}();

// Canonical ribonucleotides (5'-monophosphate form; {0,1,2,3} dropped for 5'-OH).
const QList<MonomerTemplate> IndigoMonomerAdapter::s_rnaTemplates = []() {
    QList<MonomerTemplate> t;
    const QMap<int, int> cip = {{6, kIndigoCipR}, {8, kIndigoCipR}, {9, kIndigoCipR}, {11, kIndigoCipS}};
    t.append(makeNucleotideTemplate("A", "A", "OP(=O)(O)OC[C@H]1O[C@H]([C@H](O)[C@@H]1O)N1C=NC2=C1N=CN=C2N",    12, cip));
    t.append(makeNucleotideTemplate("C", "C", "OP(=O)(O)OC[C@H]1O[C@H]([C@H](O)[C@@H]1O)N1C=CC(N)=NC1=O",       12, cip));
    t.append(makeNucleotideTemplate("G", "G", "OP(=O)(O)OC[C@H]1O[C@H]([C@H](O)[C@@H]1O)N1C=NC2=C1N=C(N)NC2=O", 12, cip));
    t.append(makeNucleotideTemplate("U", "U", "OP(=O)(O)OC[C@H]1O[C@H]([C@H](O)[C@@H]1O)N1C=CC(=O)NC1=O",       12, cip));
    return t;
}();

// Ambiguous amino acids (blocked pre-Indigo so indigo.dll never crashes).
const QList<MonomerTemplate> IndigoMonomerAdapter::s_ambiguousPeptideTemplates = []() {
    QList<MonomerTemplate> templates;
    for (const auto& [sym, alias] : QList<QPair<QString, QString>>{
             {QStringLiteral("B"), QStringLiteral("Asx")},
             {QStringLiteral("Z"), QStringLiteral("Glx")},
             {QStringLiteral("J"), QStringLiteral("Xle")},
             {QStringLiteral("X"), QStringLiteral("Xaa")}}) {
        MonomerTemplate tpl;
        tpl.symbol = sym;
        tpl.alias = alias;
        tpl.monomerClass = QStringLiteral("AminoAcid");
        tpl.ambiguous = true;
        tpl.attachmentPoints = {0, 1};
        templates.append(tpl);
    }
    return templates;
}();

// Ambiguous nucleotides (blocked pre-Indigo so indigo.dll never crashes).
const QList<MonomerTemplate> IndigoMonomerAdapter::s_ambiguousNucleotideTemplates = []() {
    QList<MonomerTemplate> templates;
    for (const QString& sym : {QStringLiteral("N"), QStringLiteral("B"), QStringLiteral("V"),
                               QStringLiteral("D"), QStringLiteral("H"), QStringLiteral("K"),
                               QStringLiteral("M"), QStringLiteral("W"), QStringLiteral("Y"),
                               QStringLiteral("R"), QStringLiteral("S")}) {
        MonomerTemplate tpl;
        tpl.symbol = sym;
        tpl.alias = sym;
        tpl.monomerClass = QStringLiteral("Base");
        tpl.ambiguous = true;
        tpl.attachmentPoints = {0, 1};
        templates.append(tpl);
    }
    return templates;
}();

const QList<TerminalGroupTemplate> IndigoMonomerAdapter::s_peptideTerminalGroups = []() {
    QList<TerminalGroupTemplate> templates;
    templates.append({QStringLiteral("NH2"), QStringLiteral("N"), {0}});
    templates.append({QStringLiteral("NH3+"), QStringLiteral("[NH3+]"), {0}});
    templates.append({QStringLiteral("Ac"), QStringLiteral("CC(=O)N"), {2}});
    templates.append({QStringLiteral("COOH"), QStringLiteral("C(=O)O"), {0}});
    templates.append({QStringLiteral("COO-"), QStringLiteral("C(=O)[O-]"), {0}});
    templates.append({QStringLiteral("CONH2"), QStringLiteral("C(=O)N"), {0}});
    return templates;
}();

const QList<TerminalGroupTemplate> IndigoMonomerAdapter::s_nucleotideTerminalGroups = []() {
    QList<TerminalGroupTemplate> templates;
    templates.append({QStringLiteral("5'-PO4"), QStringLiteral("P(=O)(O)O"), {0}});
    templates.append({QStringLiteral("5'-P"), QStringLiteral("P(=O)(O)O"), {0}});
    templates.append({QStringLiteral("3'-PO4"), QStringLiteral("P(=O)(O)O"), {0}});
    templates.append({QStringLiteral("3'-OH"), QStringLiteral("O"), {0}});
    return templates;
}();

// ========== IndigoMonomerAdapter Implementation ==========

IndigoMonomerAdapter::IndigoMonomerAdapter() = default;

IndigoMonomerAdapter::~IndigoMonomerAdapter() = default;

const MonomerTemplate* IndigoMonomerAdapter::templateForSymbol(const QString& symbol, PolymerType type) const {
    const QString normSymbol = normalizeMonomerSymbol(symbol);
    const auto& map = getTemplateMap(type);
    const auto it = map.find(normSymbol);
    return (it != map.end()) ? &it.value() : nullptr;
}

bool IndigoMonomerAdapter::isValidSymbol(const QString& symbol, PolymerType type) const {
    return templateForSymbol(symbol, type) != nullptr;
}

QList<QString> IndigoMonomerAdapter::validSymbols(PolymerType type) const {
    QList<QString> symbols;
    for (const auto& tpl : templates(type)) {
        symbols.append(tpl.symbol);
    }
    return symbols;
}

QList<MonomerTemplate> IndigoMonomerAdapter::templates(PolymerType type) const {
    return templatesForType(type) + ambiguousTemplatesForType(type);
}

const QList<MonomerTemplate>& IndigoMonomerAdapter::templatesForType(PolymerType type) const {
    switch (type) {
    case PolymerType::Peptide: return s_peptideTemplates;
    case PolymerType::DNA: return s_dnaTemplates;
    case PolymerType::RNA: return s_rnaTemplates;
    default: return s_peptideTemplates;
    }
}

const QList<MonomerTemplate>& IndigoMonomerAdapter::ambiguousTemplatesForType(PolymerType type) const {
    switch (type) {
    case PolymerType::Peptide: return s_ambiguousPeptideTemplates;
    case PolymerType::DNA: return s_ambiguousNucleotideTemplates;
    case PolymerType::RNA: return s_ambiguousNucleotideTemplates;
    default: return s_ambiguousPeptideTemplates;
    }
}

ExpansionResult IndigoMonomerAdapter::expandMonomer(EditableMolecule& molecule,
                                                    const QString& symbol,
                                                    PolymerType type,
                                                    double x, double y,
                                                    bool include5PrimePhosphate,
                                                    double bondLength) const {
    ExpansionResult result;
    if (type == PolymerType::Unknown) {
        result.errorMessage = QStringLiteral("Unsupported polymer type");
        return result;
    }
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    if (!tpl) {
        result.errorMessage = QStringLiteral("Unknown monomer symbol: %1 for type %2")
                                  .arg(symbol, polymerTypeToString(type));
        return result;
    }
    if (tpl->ambiguous || tpl->smiles.isEmpty()) {
        result.errorMessage = QStringLiteral("Ambiguous monomer cannot be expanded atomistically: %1").arg(symbol);
        return result;
    }

    const MoleculeSnapshot beforeSnap = molecule.untrackedSnapshot();
    LayoutExport layout;
    {
        ScratchIndigoSession session(&molecule);
        const int mol = indigoLoadMoleculeFromString(tpl->smiles.toUtf8().constData());
        if (mol < 0) {
            result.errorMessage = QString::fromUtf8(indigoGetLastError());
            return result;
        }
        if ((type == PolymerType::DNA || type == PolymerType::RNA) &&
            !include5PrimePhosphate && !tpl->no5PrimePhosphateDropIndices.isEmpty()) {
            if (!removeScratchAtoms(mol, tpl->no5PrimePhosphateDropIndices)) {
                indigoFree(mol);
                result.errorMessage = QStringLiteral("Failed to strip 5' phosphate group");
                return result;
            }
        }
        layout = exportLaidOutMolfile(mol);
        indigoFree(mol);
    }
    if (!layout.ok) {
        result.errorMessage = QStringLiteral("Failed to lay out monomer: %1").arg(symbol);
        return result;
    }

    const double safeTargetLen = (bondLength > 1e-3) ? bondLength : 1.5;
    const double scale = (layout.meanBondLength > 1e-6) ? (safeTargetLen / layout.meanBondLength) : 1.0;
    const double cx = layout.cx;
    const double cy = layout.cy;
    const auto insertRes = molecule.insertStructure(layout.molfile, [cx, cy, scale, x, y](double px, double py) {
        return QPointF((px - cx) * scale + x, (py - cy) * scale + y);
    });
    if (insertRes.createdAtoms.isEmpty()) {
        molecule.restore(beforeSnap);
        result.errorMessage = QStringLiteral("Failed to insert expanded monomer into molecule");
        return result;
    }

    result.success = true;
    result.molfile = layout.molfile;
    result.createdAtomIds = insertRes.createdAtoms;
    result.createdBondIds = insertRes.createdBonds;

    for (auto it = layout.scratchIdxToCtabOrd.constBegin(); it != layout.scratchIdxToCtabOrd.constEnd(); ++it) {
        const int tplIdx = it.key();
        const AtomId aid = insertRes.sourceIndexToNewAtomId.value(it.value(), -1);
        if (aid < 0) continue;
        result.templateIndexToAtomId.insert(tplIdx, aid);
        if (tplIdx >= 0 && tplIdx < tpl->atomRoles.size()) {
            result.atomRolesByAtomId.insert(aid, tpl->atomRoles[tplIdx]);
        }
    }

    result.r1AtomId = result.templateIndexToAtomId.value(tpl->r1AtomIndex, -1);
    result.r2AtomId = result.templateIndexToAtomId.value(tpl->r2AtomIndex, -1);
    result.o5PrimeAtomId = result.templateIndexToAtomId.value(tpl->o5PrimeAtomIndex, -1);
    for (int leaveIdx : tpl->r2LeavingIndices) {
        const AtomId lid = result.templateIndexToAtomId.value(leaveIdx, -1);
        if (lid >= 0) result.r2LeavingAtomIds.append(lid);
    }

    if (type == PolymerType::Peptide) {
        if (result.r1AtomId >= 0) result.attachmentPointAtomIds.insert(0, result.r1AtomId);
        if (result.r2AtomId >= 0) result.attachmentPointAtomIds.insert(1, result.r2AtomId);
    } else {
        const AtomId fiveEnd = (result.r1AtomId >= 0) ? result.r1AtomId : result.o5PrimeAtomId;
        if (fiveEnd >= 0) result.attachmentPointAtomIds.insert(0, fiveEnd);
        if (result.r2AtomId >= 0) result.attachmentPointAtomIds.insert(1, result.r2AtomId);
    }

    if (!validateExpansion(molecule, result, symbol, type)) {
        molecule.restore(beforeSnap);
        result = ExpansionResult{};
        result.errorMessage = QStringLiteral("Expanded monomer failed validation: %1").arg(symbol);
        return result;
    }

    return result;
}

ExpansionResult IndigoMonomerAdapter::expandMonomerWithLabels(EditableMolecule& molecule,
                                                              const QString& symbol,
                                                              PolymerType type,
                                                              const QMap<int, QString>& atomLabelOverrides,
                                                              double x, double y) const {
    ExpansionResult result = expandMonomer(molecule, symbol, type, x, y);
    if (!result.success) return result;
    for (auto it = atomLabelOverrides.constBegin(); it != atomLabelOverrides.constEnd(); ++it) {
        const AtomId aid = result.templateIndexToAtomId.value(it.key(), -1);
        if (aid >= 0) {
            molecule.setAtomLabel(aid, it.value());
        }
    }
    return result;
}

ChainExpansionResult IndigoMonomerAdapter::expandChain(EditableMolecule& molecule,
                                                       BiopolymerState& state,
                                                       PolymerType type,
                                                       const QStringList& symbols,
                                                       const ChainExpansionOptions& options) const {
    ChainExpansionResult result;
    if (!BiopolymerState::isPolymerTypeSupported(type)) {
        result.errorMessage = QStringLiteral("Unsupported polymer type for chain expansion");
        return result;
    }
    if (symbols.isEmpty()) {
        result.errorMessage = QStringLiteral("Cannot expand an empty sequence");
        return result;
    }

    // Pre-validate every symbol before touching Indigo or state.
    QList<const MonomerTemplate*> chainTemplates;
    chainTemplates.reserve(symbols.size());
    for (int i = 0; i < symbols.size(); ++i) {
        const MonomerTemplate* tpl = templateForSymbol(symbols[i], type);
        if (!tpl) {
            result.errorMessage = QStringLiteral("Unknown monomer '%1' at position %2 for %3")
                                      .arg(symbols[i]).arg(i + 1).arg(polymerTypeToString(type));
            return result;
        }
        if (tpl->ambiguous || tpl->smiles.isEmpty()) {
            result.errorMessage = QStringLiteral("Ambiguous monomer '%1' at position %2 cannot be expanded atomistically")
                                      .arg(symbols[i]).arg(i + 1);
            return result;
        }
        chainTemplates.append(tpl);
    }

    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const BiopolymerState beforeBio(state);

    LayoutExport layout;
    QList<QMap<int, int>> resTplToScratchIdx;
    QList<int> p3ScratchIndices;
    resTplToScratchIdx.resize(chainTemplates.size());

    {
        ScratchIndigoSession session(&molecule);
        const int scratchMol = indigoCreateMolecule();
        if (scratchMol < 0) {
            result.errorMessage = QStringLiteral("Failed to create Indigo scratch molecule");
            return result;
        }

        // Merge each monomer template and capture its templateIndex -> scratchIndex mapping.
        for (int i = 0; i < chainTemplates.size(); ++i) {
            const MonomerTemplate* tpl = chainTemplates[i];
            const int sub = indigoLoadMoleculeFromString(tpl->smiles.toUtf8().constData());
            if (sub < 0) {
                indigoFree(scratchMol);
                result.errorMessage = QStringLiteral("Failed to load template SMILES for %1").arg(tpl->symbol);
                return result;
            }
            const int mergeMap = indigoMerge(scratchMol, sub);
            if (mergeMap < 0) {
                indigoFree(sub);
                indigoFree(scratchMol);
                result.errorMessage = QStringLiteral("Failed to merge template for %1").arg(tpl->symbol);
                return result;
            }
            const int subCount = indigoCountAtoms(sub);
            for (int k = 0; k < subCount; ++k) {
                const int sa = indigoGetAtom(sub, k);
                const int da = (sa >= 0) ? indigoMapAtom(mergeMap, sa) : -1;
                if (da >= 0) {
                    resTplToScratchIdx[i].insert(k, indigoIndex(da));
                    indigoFree(da);
                }
                if (sa >= 0) indigoFree(sa);
            }
            indigoFree(mergeMap);
            indigoFree(sub);
        }

        // Collect leaving atoms to remove after creating all backbone bonds.
        QList<int> toDropScratchIdx;
        if (type == PolymerType::Peptide) {
            for (int i = 0; i < chainTemplates.size() - 1; ++i) {
                const int cIdx = resTplToScratchIdx[i].value(chainTemplates[i]->r2AtomIndex, -1);
                const int nIdx = resTplToScratchIdx[i + 1].value(chainTemplates[i + 1]->r1AtomIndex, -1);
                const int ca = indigoGetAtom(scratchMol, cIdx);
                const int na = indigoGetAtom(scratchMol, nIdx);
                const int bond = (ca >= 0 && na >= 0) ? indigoAddBond(ca, na, 1) : -1;
                if (ca >= 0) indigoFree(ca);
                if (na >= 0) indigoFree(na);
                if (bond < 0) {
                    indigoFree(scratchMol);
                    result.errorMessage = QStringLiteral("Failed to form peptide bond at position %1").arg(i + 1);
                    return result;
                }
                indigoFree(bond);
                for (int leaveTplIdx : chainTemplates[i]->r2LeavingIndices) {
                    toDropScratchIdx.append(resTplToScratchIdx[i].value(leaveTplIdx, -1));
                }
            }
        } else {
            if (!options.has5PrimePhosphate) {
                for (int dropTplIdx : chainTemplates[0]->no5PrimePhosphateDropIndices) {
                    toDropScratchIdx.append(resTplToScratchIdx[0].value(dropTplIdx, -1));
                }
            }
            for (int i = 1; i < chainTemplates.size(); ++i) {
                const int o3Idx = resTplToScratchIdx[i - 1].value(chainTemplates[i - 1]->r2AtomIndex, -1);
                const int pIdx = resTplToScratchIdx[i].value(chainTemplates[i]->r1AtomIndex, -1);
                const int oa = indigoGetAtom(scratchMol, o3Idx);
                const int pa = indigoGetAtom(scratchMol, pIdx);
                const int bond = (oa >= 0 && pa >= 0) ? indigoAddBond(oa, pa, 1) : -1;
                if (oa >= 0) indigoFree(oa);
                if (pa >= 0) indigoFree(pa);
                if (bond < 0) {
                    indigoFree(scratchMol);
                    result.errorMessage = QStringLiteral("Failed to form phosphodiester bond at position %1").arg(i);
                    return result;
                }
                indigoFree(bond);
                for (int leaveTplIdx : chainTemplates[i]->r1LeavingIndices) {
                    toDropScratchIdx.append(resTplToScratchIdx[i].value(leaveTplIdx, -1));
                }
            }
            if (options.has3PrimePhosphate) {
                const int pSub = indigoLoadMoleculeFromString("P(=O)(O)O");
                if (pSub >= 0) {
                    const int mergeMap = indigoMerge(scratchMol, pSub);
                    if (mergeMap >= 0) {
                        const int pCount = indigoCountAtoms(pSub);
                        for (int k = 0; k < pCount; ++k) {
                            const int sa = indigoGetAtom(pSub, k);
                            const int da = (sa >= 0) ? indigoMapAtom(mergeMap, sa) : -1;
                            if (da >= 0) {
                                p3ScratchIndices.append(indigoIndex(da));
                                indigoFree(da);
                            }
                            if (sa >= 0) indigoFree(sa);
                        }
                        indigoFree(mergeMap);
                    }
                    indigoFree(pSub);
                }
                if (p3ScratchIndices.size() != 4) {
                    indigoFree(scratchMol);
                    result.errorMessage = QStringLiteral("Failed to attach 3' phosphate group");
                    return result;
                }
                const int lastIdx = chainTemplates.size() - 1;
                const int o3Idx = resTplToScratchIdx[lastIdx].value(chainTemplates[lastIdx]->r2AtomIndex, -1);
                const int oa = indigoGetAtom(scratchMol, o3Idx);
                const int pa = indigoGetAtom(scratchMol, p3ScratchIndices[0]);
                const int bond = (oa >= 0 && pa >= 0) ? indigoAddBond(oa, pa, 1) : -1;
                if (oa >= 0) indigoFree(oa);
                if (pa >= 0) indigoFree(pa);
                if (bond < 0) {
                    indigoFree(scratchMol);
                    result.errorMessage = QStringLiteral("Failed to bond 3' phosphate group");
                    return result;
                }
                indigoFree(bond);
            }
        }

        if (!removeScratchAtoms(scratchMol, toDropScratchIdx)) {
            indigoFree(scratchMol);
            result.errorMessage = QStringLiteral("Failed to remove leaving atoms during chain merge");
            return result;
        }

        layout = exportLaidOutMolfile(scratchMol);
        indigoFree(scratchMol);
    }

    if (!layout.ok) {
        result.errorMessage = QStringLiteral("Failed to lay out expanded chain");
        return result;
    }

    const double safeTargetLen = (options.bondLength > 1e-3) ? options.bondLength : 1.5;
    const double scale = (layout.meanBondLength > 1e-6) ? (safeTargetLen / layout.meanBondLength) : 1.0;
    const double cx = layout.cx;
    const double cy = layout.cy;
    const double tx = options.centerX;
    const double ty = options.centerY;

    const auto insertRes = molecule.insertStructure(layout.molfile, [cx, cy, scale, tx, ty](double x, double y) {
        return QPointF((x - cx) * scale + tx, (y - cy) * scale + ty);
    });
    if (insertRes.createdAtoms.isEmpty()) {
        molecule.restore(beforeMol);
        result.errorMessage = QStringLiteral("Failed to insert expanded chain into document molecule");
        return result;
    }

    // Build BiopolymerState chain, residues, owned atom lists, junctions, and terminals.
    int chainId = options.existingChainId;
    if (chainId >= 0) {
        const BiopolymerChain* existing = state.chain(chainId);
        if (!existing || !existing->residueIds.isEmpty()) {
            molecule.restore(beforeMol);
            result.errorMessage = QStringLiteral("Target existing chain %1 is missing or non-empty").arg(chainId);
            return result;
        }
    } else {
        chainId = state.addChain(options.chainName, type);
    }
    QList<int> residueIds;
    QList<QMap<int, AtomId>> resTplToAtomId(chainTemplates.size());
    residueIds.reserve(chainTemplates.size());

    for (int i = 0; i < chainTemplates.size(); ++i) {
        const MonomerTemplate* tpl = chainTemplates[i];
        MonomerIdentity id;
        id.symbol = tpl->symbol;
        id.alias = tpl->alias;
        id.monomerClass = tpl->monomerClass;
        id.ambiguous = false;
        id.stereochemistry = tpl->stereochemistry;
        id.attachmentPoints = tpl->attachmentPoints;

        const int resId = state.addResidue(chainId, id, i + 1);
        residueIds.append(resId);

        QList<AtomId> owned;
        for (auto it = resTplToScratchIdx[i].constBegin(); it != resTplToScratchIdx[i].constEnd(); ++it) {
            const auto ordIt = layout.scratchIdxToCtabOrd.constFind(it.value());
            if (ordIt == layout.scratchIdxToCtabOrd.constEnd()) continue;
            const AtomId aid = insertRes.sourceIndexToNewAtomId.value(ordIt.value(), -1);
            if (aid >= 0) {
                resTplToAtomId[i].insert(it.key(), aid);
                owned.append(aid);
            }
        }
        if (i == chainTemplates.size() - 1 && !p3ScratchIndices.isEmpty()) {
            for (int scIdx : p3ScratchIndices) {
                const auto ordIt = layout.scratchIdxToCtabOrd.constFind(scIdx);
                if (ordIt == layout.scratchIdxToCtabOrd.constEnd()) continue;
                const AtomId aid = insertRes.sourceIndexToNewAtomId.value(ordIt.value(), -1);
                if (aid >= 0) owned.append(aid);
            }
        }
        state.setResidueAtoms(resId, owned);
    }

    const QString connType = (type == PolymerType::Peptide)
                                 ? QStringLiteral("peptide")
                                 : QStringLiteral("phosphodiester");
    for (int i = 0; i < chainTemplates.size() - 1; ++i) {
        const AtomId fromAtom = resTplToAtomId[i].value(chainTemplates[i]->r2AtomIndex, -1);
        const AtomId toAtom = resTplToAtomId[i + 1].value(chainTemplates[i + 1]->r1AtomIndex, -1);
        const BondId bid = findBondBetween(molecule, fromAtom, toAtom);
        if (bid < 0) {
            molecule.restore(beforeMol);
            state = beforeBio;
            result.errorMessage = QStringLiteral("Failed to locate backbone bond between residues %1 and %2")
                                      .arg(i + 1).arg(i + 2);
            return result;
        }
        state.setResidueConnection(residueIds[i], residueIds[i + 1], bid, connType);
    }

    // Record terminal group metadata.
    const int lastIdx = chainTemplates.size() - 1;
    if (type == PolymerType::Peptide) {
        TerminalGroup nTerm;
        nTerm.position = TerminalGroup::Position::NTerminus;
        nTerm.name = QStringLiteral("NH2");
        nTerm.ownerAtomId = resTplToAtomId[0].value(chainTemplates[0]->r1AtomIndex, -1);
        state.setNTerminus(chainId, nTerm);

        TerminalGroup cTerm;
        cTerm.position = TerminalGroup::Position::CTerminus;
        cTerm.name = QStringLiteral("COOH");
        cTerm.ownerAtomId = resTplToAtomId[lastIdx].value(chainTemplates[lastIdx]->r2AtomIndex, -1);
        state.setCTerminus(chainId, cTerm);
    } else {
        TerminalGroup p5;
        p5.position = TerminalGroup::Position::Phosphate5Prime;
        p5.name = options.has5PrimePhosphate ? QStringLiteral("5'-PO4") : QStringLiteral("5'-OH");
        p5.ownerAtomId = options.has5PrimePhosphate
                             ? resTplToAtomId[0].value(chainTemplates[0]->r1AtomIndex, -1)
                             : resTplToAtomId[0].value(chainTemplates[0]->o5PrimeAtomIndex, -1);
        state.setPhosphate5Prime(chainId, p5);

        TerminalGroup p3;
        p3.position = TerminalGroup::Position::Phosphate3Prime;
        p3.name = options.has3PrimePhosphate ? QStringLiteral("3'-PO4") : QStringLiteral("3'-OH");
        if (options.has3PrimePhosphate && !p3ScratchIndices.isEmpty()) {
            const int p3Ord = layout.scratchIdxToCtabOrd.value(p3ScratchIndices[0], -1);
            p3.ownerAtomId = insertRes.sourceIndexToNewAtomId.value(p3Ord, -1);
        } else {
            p3.ownerAtomId = resTplToAtomId[lastIdx].value(chainTemplates[lastIdx]->r2AtomIndex, -1);
        }
        state.setPhosphate3Prime(chainId, p3);
    }

    QString validationErr;
    if (!validateChainExpansion(molecule, state, chainId, &validationErr)) {
        molecule.restore(beforeMol);
        state = beforeBio;
        result.errorMessage = validationErr;
        return result;
    }

    result.success = true;
    result.chainId = chainId;
    result.residueIds = residueIds;
    result.createdAtomIds = insertRes.createdAtoms;
    result.createdBondIds = insertRes.createdBonds;
    return result;
}

namespace {

struct BondSeg2D {
    AtomId u = -1;
    AtomId v = -1;
    QPointF p1;
    QPointF p2;
};

double pointToSegmentDist2D(const QPointF& p, const QPointF& a, const QPointF& b) {
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 1e-12) return std::hypot(p.x() - a.x(), p.y() - a.y());
    const double t = std::clamp(((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / len2, 0.0, 1.0);
    return std::hypot(p.x() - (a.x() + t * dx), p.y() - (a.y() + t * dy));
}

bool segmentsCross2D(const QPointF& a, const QPointF& b, const QPointF& c, const QPointF& d) {
    auto cross = [](const QPointF& o, const QPointF& u, const QPointF& v) {
        return (u.x() - o.x()) * (v.y() - o.y()) - (u.y() - o.y()) * (v.x() - o.x());
    };
    const double d1 = cross(a, b, c);
    const double d2 = cross(a, b, d);
    const double d3 = cross(c, d, a);
    const double d4 = cross(c, d, b);
    if (((d1 > 1e-7 && d2 < -1e-7) || (d1 < -1e-7 && d2 > 1e-7)) &&
        ((d3 > 1e-7 && d4 < -1e-7) || (d3 < -1e-7 && d4 > 1e-7))) {
        return true;
    }
    return pointToSegmentDist2D(c, a, b) < 1e-4 || pointToSegmentDist2D(d, a, b) < 1e-4 ||
           pointToSegmentDist2D(a, c, d) < 1e-4 || pointToSegmentDist2D(b, c, d) < 1e-4;
}

struct InternalSpliceSpec {
    AtomId prevAttach = -1;
    AtomId r1Attach = -1;
    AtomId r2Attach = -1;
    AtomId nextAttach = -1;
    double safeBondLen = 1.5;
};

// Pure 2D rotation + translation of `newOwned` (preserving pre-existing atom coordinates and
// stereocenters) so r1->r2 aligns with prevAttach->nextAttach and picks the collision-free side.
void orientAndPlaceInsertedResidue(EditableMolecule& molecule,
                                   const QSet<AtomId>& preAtoms,
                                   const QSet<AtomId>& newOwned,
                                   const InternalSpliceSpec& spec) {
    auto ptOf = [&](AtomId id) {
        double x = 0.0, y = 0.0;
        molecule.atomPos(id, x, y);
        return QPointF(x, y);
    };
    const QPointF pPrev = ptOf(spec.prevAttach);
    const QPointF pNext = ptOf(spec.nextAttach);
    const QPointF q1 = ptOf(spec.r1Attach);
    const QPointF q2 = ptOf(spec.r2Attach);
    const QPointF qMid(0.5 * (q1.x() + q2.x()), 0.5 * (q1.y() + q2.y()));

    const double targetAng = std::atan2(pNext.y() - pPrev.y(), pNext.x() - pPrev.x());
    const double curAng = std::atan2(q2.y() - q1.y(), q2.x() - q1.x());
    const double theta = (std::hypot(q2.x() - q1.x(), q2.y() - q1.y()) > 1e-6) ? (targetAng - curAng) : 0.0;
    const double cs = std::cos(theta);
    const double sn = std::sin(theta);

    QHash<AtomId, QPointF> basePos;
    for (AtomId aid : newOwned) {
        const QPointF p = ptOf(aid);
        const double rx = p.x() - qMid.x();
        const double ry = p.y() - qMid.y();
        basePos.insert(aid, QPointF(rx * cs - ry * sn, rx * sn + ry * cs));
    }

    QList<QPointF> existingAtomPts;
    for (AtomId aid : preAtoms) {
        double x = 0.0, y = 0.0;
        if (molecule.atomPos(aid, x, y)) existingAtomPts.append(QPointF(x, y));
    }
    QList<BondSeg2D> existingBonds;
    QList<QPair<AtomId, AtomId>> newInternalBonds;
    for (BondId bid : molecule.bondIds()) {
        AtomId u = -1, v = -1;
        if (!molecule.bondEndpoints(bid, u, v)) continue;
        if (preAtoms.contains(u) && preAtoms.contains(v)) {
            existingBonds.append({u, v, ptOf(u), ptOf(v)});
        } else if (newOwned.contains(u) && newOwned.contains(v)) {
            newInternalBonds.append({u, v});
        }
    }

    const QPointF mid(0.5 * (pPrev.x() + pNext.x()), 0.5 * (pPrev.y() + pNext.y()));
    const double jdx = pNext.x() - pPrev.x();
    const double jdy = pNext.y() - pPrev.y();
    const double jlen = std::hypot(jdx, jdy);
    const QPointF jdir = (jlen > 1e-6) ? QPointF(jdx / jlen, jdy / jlen) : QPointF(1.0, 0.0);
    const QPointF perp(-jdir.y(), jdir.x());

    const double factors[] = {1.9, 2.5, 3.2, 4.0, 4.9};
    const double alongs[] = {0.0, 0.85, -0.85, 1.65, -1.65};
    const double sides[] = {1.0, -1.0};
    QPointF bestTarget = mid + perp * (2.5 * spec.safeBondLen);
    int bestCrossings = 1000000;
    double bestClearance = -1.0;

    for (double f : factors) {
        bool cleanFoundAtThisFactor = false;
        for (double aOff : alongs) {
            for (double s : sides) {
                const QPointF candTarget = mid + jdir * (aOff * spec.safeBondLen) +
                                           perp * (s * f * spec.safeBondLen);
                int crossings = 0;
                QList<BondSeg2D> candBonds;
                candBonds.reserve(newInternalBonds.size() + 2);
                for (const auto& nb : newInternalBonds) {
                    candBonds.append({nb.first, nb.second, candTarget + basePos.value(nb.first), candTarget + basePos.value(nb.second)});
                }
                candBonds.append({spec.prevAttach, spec.r1Attach, pPrev, candTarget + basePos.value(spec.r1Attach)});
                candBonds.append({spec.r2Attach, spec.nextAttach, candTarget + basePos.value(spec.r2Attach), pNext});

                for (const BondSeg2D& cb : candBonds) {
                    for (const BondSeg2D& eb : existingBonds) {
                        if (cb.u == eb.u || cb.u == eb.v || cb.v == eb.u || cb.v == eb.v) continue;
                        if (segmentsCross2D(cb.p1, cb.p2, eb.p1, eb.p2)) ++crossings;
                    }
                }

                double minClr = 1e9;
                for (auto it = basePos.constBegin(); it != basePos.constEnd(); ++it) {
                    const QPointF np = candTarget + it.value();
                    for (const QPointF& ep : existingAtomPts) {
                        minClr = std::min(minClr, std::hypot(np.x() - ep.x(), np.y() - ep.y()));
                    }
                    for (const BondSeg2D& eb : existingBonds) {
                        minClr = std::min(minClr, pointToSegmentDist2D(np, eb.p1, eb.p2));
                    }
                }

                const bool isBetter = (crossings < bestCrossings) ||
                                      (crossings == bestCrossings && minClr > bestClearance);
                if (isBetter) {
                    bestCrossings = crossings;
                    bestClearance = minClr;
                    bestTarget = candTarget;
                }
                if (crossings == 0 && minClr >= 0.90 * spec.safeBondLen) {
                    cleanFoundAtThisFactor = true;
                }
            }
        }
        if (cleanFoundAtThisFactor) break;
    }

    for (auto it = basePos.constBegin(); it != basePos.constEnd(); ++it) {
        const QPointF fp = bestTarget + it.value();
        molecule.setAtomPos(it.key(), fp.x(), fp.y());
    }
}

} // namespace

ChainExpansionResult IndigoMonomerAdapter::insertResidueInChain(EditableMolecule& molecule,
                                                                BiopolymerState& state,
                                                                int chainId,
                                                                int insertPosition1Based,
                                                                const QString& symbol,
                                                                double bondLength) const {
    ChainExpansionResult result;
    const BiopolymerChain* chain = state.chain(chainId);
    if (!chain) {
        result.errorMessage = QStringLiteral("Chain %1 does not exist").arg(chainId);
        return result;
    }
    if (!chain->isValid) {
        result.errorMessage = QStringLiteral("Chain %1 is invalidated and cannot be edited").arg(chainId);
        return result;
    }
    const PolymerType type = chain->polymerType;
    if (!BiopolymerState::isPolymerTypeSupported(type)) {
        result.errorMessage = QStringLiteral("Unsupported polymer type for chain %1").arg(chainId);
        return result;
    }
    const int L = chain->residueIds.size();
    if (L <= 0) {
        result.errorMessage = QStringLiteral("Chain %1 has no existing residues").arg(chainId);
        return result;
    }
    if (insertPosition1Based < 1 || insertPosition1Based > L + 1) {
        result.errorMessage = QStringLiteral("Insert position %1 out of range [1..%2]")
                                  .arg(insertPosition1Based).arg(L + 1);
        return result;
    }
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    if (!tpl || tpl->ambiguous || tpl->smiles.isEmpty()) {
        result.errorMessage = QStringLiteral("Invalid or ambiguous monomer symbol '%1' for %2")
                                  .arg(symbol, polymerTypeToString(type));
        return result;
    }

    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const BiopolymerState beforeBio(state);
    const QList<AtomId> preInsertAtomsList = molecule.atomIds();
    const QSet<AtomId> preInsertAtomIds(preInsertAtomsList.begin(), preInsertAtomsList.end());
    const QList<BondId> preInsertBondsList = molecule.bondIds();
    const QSet<BondId> preInsertBondIds(preInsertBondsList.begin(), preInsertBondsList.end());
    const double safeBondLen = (bondLength > 1e-3) ? bondLength : 1.5;

    auto rollback = [&](const QString& err) -> ChainExpansionResult {
        molecule.restore(beforeMol);
        state = beforeBio;
        ChainExpansionResult fail;
        fail.errorMessage = err;
        return fail;
    };

    const QList<int> existingResIds = chain->residueIds;
    const QString connType = (type == PolymerType::Peptide)
                                 ? QStringLiteral("peptide")
                                 : QStringLiteral("phosphodiester");

    auto getAtomPoint = [&](AtomId id) -> QPointF {
        double x = 0.0, y = 0.0;
        molecule.atomPos(id, x, y);
        return QPointF(x, y);
    };

    MonomerIdentity newIdentity;
    newIdentity.symbol = tpl->symbol;
    newIdentity.alias = tpl->alias;
    newIdentity.monomerClass = tpl->monomerClass;
    newIdentity.ambiguous = false;
    newIdentity.stereochemistry = tpl->stereochemistry;
    newIdentity.attachmentPoints = tpl->attachmentPoints;

    if (type == PolymerType::Peptide) {
        const auto getPeptideLm = [&](int idx) -> PeptideLandmarks {
            const BiopolymerResidue* r = state.residue(existingResIds[idx]);
            if (!r) return {};
            AtomId knownN = -1;
            AtomId knownC = -1;
            if (idx > 0) {
                const BondId b = state.connectionBond(existingResIds[idx - 1], existingResIds[idx]);
                AtomId ea = -1, eb = -1;
                if (b >= 0 && molecule.bondEndpoints(b, ea, eb)) {
                    knownN = r->ownedAtomIds.contains(ea) ? ea : (r->ownedAtomIds.contains(eb) ? eb : -1);
                }
            }
            if (idx < L - 1) {
                const BondId b = state.connectionBond(existingResIds[idx], existingResIds[idx + 1]);
                AtomId ea = -1, eb = -1;
                if (b >= 0 && molecule.bondEndpoints(b, ea, eb)) {
                    knownC = r->ownedAtomIds.contains(ea) ? ea : (r->ownedAtomIds.contains(eb) ? eb : -1);
                }
            }
            return findPeptideLandmarks(molecule, *r, knownN, knownC);
        };

        if (insertPosition1Based == 1) {
            const PeptideLandmarks firstLm = getPeptideLm(0);
            if (firstLm.amineN < 0 || firstLm.cAlpha < 0) {
                return rollback(QStringLiteral("Cannot locate N-terminal amine of first residue"));
            }
            const QPointF place = offsetFrom(getAtomPoint(firstLm.amineN), getAtomPoint(firstLm.cAlpha), 3.0 * safeBondLen);
            const ExpansionResult exp = expandMonomer(molecule, symbol, type, place.x(), place.y(), false, safeBondLen);
            if (!exp.success) return rollback(exp.errorMessage);

            QSet<AtomId> newOwned(exp.createdAtomIds.begin(), exp.createdAtomIds.end());
            for (AtomId lid : exp.r2LeavingAtomIds) {
                molecule.removeAtom(lid);
                newOwned.remove(lid);
            }
            const BondId newBond = molecule.addBond(exp.r2AtomId, firstLm.amineN, 1);
            if (newBond < 0) return rollback(QStringLiteral("Failed to create peptide bond on prepend"));

            const int newResId = state.insertResidueBefore(chainId, existingResIds[0], newIdentity);
            QList<AtomId> ownedList;
            for (AtomId aid : exp.createdAtomIds) if (newOwned.contains(aid)) ownedList.append(aid);
            state.setResidueAtoms(newResId, ownedList);
            state.setResidueConnection(newResId, existingResIds[0], newBond, connType);

            TerminalGroup nTerm = state.getNTerminus(chainId);
            nTerm.position = TerminalGroup::Position::NTerminus;
            if (nTerm.name.isEmpty()) nTerm.name = QStringLiteral("NH2");
            nTerm.ownerAtomId = exp.r1AtomId;
            state.setNTerminus(chainId, nTerm);

            result.createdAtomIds = ownedList;
            result.createdBondIds = exp.createdBondIds;
            result.createdBondIds.append(newBond);
            result.residueIds = {newResId};
        } else if (insertPosition1Based == L + 1) {
            const PeptideLandmarks lastLm = getPeptideLm(L - 1);
            if (lastLm.carbonylC < 0 || lastLm.cAlpha < 0 || lastLm.cTermOh < 0) {
                return rollback(QStringLiteral("Cannot locate C-terminal carboxyl of last residue"));
            }
            const QPointF place = offsetFrom(getAtomPoint(lastLm.carbonylC), getAtomPoint(lastLm.cAlpha), 3.0 * safeBondLen);
            const ExpansionResult exp = expandMonomer(molecule, symbol, type, place.x(), place.y(), false, safeBondLen);
            if (!exp.success) return rollback(exp.errorMessage);

            molecule.removeAtom(lastLm.cTermOh);
            state.removeResidueAtoms(existingResIds[L - 1], {lastLm.cTermOh});
            const BondId newBond = molecule.addBond(lastLm.carbonylC, exp.r1AtomId, 1);
            if (newBond < 0) return rollback(QStringLiteral("Failed to create peptide bond on append"));

            const int newResId = state.insertResidueAfter(chainId, existingResIds[L - 1], newIdentity);
            state.setResidueAtoms(newResId, exp.createdAtomIds);
            state.setResidueConnection(existingResIds[L - 1], newResId, newBond, connType);

            TerminalGroup cTerm = state.getCTerminus(chainId);
            cTerm.position = TerminalGroup::Position::CTerminus;
            if (cTerm.name.isEmpty()) cTerm.name = QStringLiteral("COOH");
            cTerm.ownerAtomId = exp.r2AtomId;
            state.setCTerminus(chainId, cTerm);

            result.createdAtomIds = exp.createdAtomIds;
            result.createdBondIds = exp.createdBondIds;
            result.createdBondIds.append(newBond);
            result.residueIds = {newResId};
        } else {
            const int prevIdx = insertPosition1Based - 2;
            const int nextIdx = insertPosition1Based - 1;
            const int prevResId = existingResIds[prevIdx];
            const int nextResId = existingResIds[nextIdx];
            const BondId oldBond = state.connectionBond(prevResId, nextResId);
            const PeptideLandmarks prevLm = getPeptideLm(prevIdx);
            const PeptideLandmarks nextLm = getPeptideLm(nextIdx);
            if (oldBond < 0 || prevLm.carbonylC < 0 || nextLm.amineN < 0) {
                return rollback(QStringLiteral("Cannot locate peptide junction for internal insert"));
            }
            const ExpansionResult exp = expandMonomer(molecule, symbol, type, 0.0, 0.0, false, safeBondLen);
            if (!exp.success) return rollback(exp.errorMessage);

            molecule.removeBond(oldBond);
            state.removeResidueConnection(prevResId, nextResId);

            QSet<AtomId> newOwned(exp.createdAtomIds.begin(), exp.createdAtomIds.end());
            for (AtomId lid : exp.r2LeavingAtomIds) {
                molecule.removeAtom(lid);
                newOwned.remove(lid);
            }
            orientAndPlaceInsertedResidue(molecule, preInsertAtomIds, newOwned,
                                          {prevLm.carbonylC, exp.r1AtomId, exp.r2AtomId, nextLm.amineN, safeBondLen});
            const BondId bLeft = molecule.addBond(prevLm.carbonylC, exp.r1AtomId, 1);
            const BondId bRight = molecule.addBond(exp.r2AtomId, nextLm.amineN, 1);
            if (bLeft < 0 || bRight < 0) {
                return rollback(QStringLiteral("Failed to splice peptide bonds on internal insert"));
            }

            const int newResId = state.insertResidueBefore(chainId, nextResId, newIdentity);
            QList<AtomId> ownedList;
            for (AtomId aid : exp.createdAtomIds) if (newOwned.contains(aid)) ownedList.append(aid);
            state.setResidueAtoms(newResId, ownedList);
            state.setResidueConnection(prevResId, newResId, bLeft, connType);
            state.setResidueConnection(newResId, nextResId, bRight, connType);

            result.createdAtomIds = ownedList;
            result.createdBondIds = exp.createdBondIds;
            result.createdBondIds.append(bLeft);
            result.createdBondIds.append(bRight);
            result.residueIds = {newResId};
        }
    } else {
        // DNA or RNA
        auto getNucLm = [&](int idx) -> NucleotideLandmarks {
            const BiopolymerResidue* r = state.residue(existingResIds[idx]);
            return r ? findNucleotideLandmarks(molecule, *r) : NucleotideLandmarks{};
        };

        if (insertPosition1Based == 1) {
            const NucleotideLandmarks firstLm = getNucLm(0);
            if (firstLm.o5Prime < 0 || firstLm.c5Prime < 0) {
                return rollback(QStringLiteral("Cannot locate 5' end of first nucleotide"));
            }
            const bool keep5P = (firstLm.pAtom >= 0);
            const QPointF anchor = keep5P ? getAtomPoint(firstLm.pAtom) : getAtomPoint(firstLm.o5Prime);
            const QPointF ref = keep5P ? getAtomPoint(firstLm.o5Prime) : getAtomPoint(firstLm.c5Prime);
            const QPointF place = offsetFrom(anchor, ref, 3.5 * safeBondLen);

            const ExpansionResult exp = expandMonomer(molecule, symbol, type, place.x(), place.y(), keep5P, safeBondLen);
            if (!exp.success) return rollback(exp.errorMessage);

            BondId newBond = -1;
            QList<AtomId> extraCreated;
            QList<BondId> extraBonds;
            AtomId new5Owner = keep5P ? exp.r1AtomId : exp.o5PrimeAtomId;

            if (keep5P) {
                // Remove one single-bonded terminal -OH oxygen from existing 5' phosphate.
                AtomId leavingOh = -1;
                for (AtomId pNei : molecule.neighborAtomIds(firstLm.pAtom)) {
                    if (pNei == firstLm.o5Prime) continue;
                    if (molecule.atomSymbol(pNei) == QLatin1String("O") &&
                        bondOrderBetween(molecule, firstLm.pAtom, pNei) == 1 &&
                        molecule.neighborAtomIds(pNei).size() == 1) {
                        leavingOh = pNei;
                        break;
                    }
                }
                if (leavingOh < 0) return rollback(QStringLiteral("Cannot locate leaving -OH on 5' phosphate"));
                molecule.removeAtom(leavingOh);
                state.removeResidueAtoms(existingResIds[0], {leavingOh});
                newBond = molecule.addBond(exp.r2AtomId, firstLm.pAtom, 1);
            } else {
                // Insert incoming backbone P(=O)(O) group owned by the existing first residue
                // without moving or replacing any of its sugar or base atoms.
                const QPointF pO3 = getAtomPoint(exp.r2AtomId);
                const QPointF pO5 = getAtomPoint(firstLm.o5Prime);
                const QPointF pMid(0.5 * (pO3.x() + pO5.x()), 0.5 * (pO3.y() + pO5.y()));
                EditableMolecule::InsertResult pIns;
                QMap<int, AtomId> pMap;
                QString pErr;
                if (!insertFragmentFromSmiles(molecule, QStringLiteral("P(=O)O"), pMid, safeBondLen, pIns, pMap, &pErr)) {
                    return rollback(pErr);
                }
                const AtomId pId = pMap.value(0, -1);
                const BondId bToO5 = molecule.addBond(pId, firstLm.o5Prime, 1);
                newBond = molecule.addBond(exp.r2AtomId, pId, 1);
                if (pId < 0 || bToO5 < 0 || newBond < 0) {
                    return rollback(QStringLiteral("Failed to bond incoming phosphate on nucleotide prepend"));
                }
                state.addResidueAtoms(existingResIds[0], pIns.createdAtoms);
                extraCreated = pIns.createdAtoms;
                extraBonds = pIns.createdBonds;
                extraBonds.append(bToO5);
            }
            if (newBond < 0) return rollback(QStringLiteral("Failed to form phosphodiester bond on prepend"));

            const int newResId = state.insertResidueBefore(chainId, existingResIds[0], newIdentity);
            state.setResidueAtoms(newResId, exp.createdAtomIds);
            state.setResidueConnection(newResId, existingResIds[0], newBond, connType);

            TerminalGroup p5;
            p5.position = TerminalGroup::Position::Phosphate5Prime;
            p5.name = keep5P ? QStringLiteral("5'-PO4") : QStringLiteral("5'-OH");
            p5.ownerAtomId = new5Owner;
            state.setPhosphate5Prime(chainId, p5);

            result.createdAtomIds = exp.createdAtomIds + extraCreated;
            result.createdBondIds = exp.createdBondIds + extraBonds;
            result.createdBondIds.append(newBond);
            result.residueIds = {newResId};
        } else if (insertPosition1Based == L + 1) {
            const NucleotideLandmarks lastLm = getNucLm(L - 1);
            if (lastLm.o3Prime < 0 || lastLm.c3Prime < 0) {
                return rollback(QStringLiteral("Cannot locate 3'-OH of last nucleotide"));
            }
            const QPointF place = offsetFrom(getAtomPoint(lastLm.o3Prime), getAtomPoint(lastLm.c3Prime), 3.5 * safeBondLen);
            const ExpansionResult exp = expandMonomer(molecule, symbol, type, place.x(), place.y(), true, safeBondLen);
            if (!exp.success) return rollback(exp.errorMessage);

            // Detach existing 3'-PO4 if present so it migrates cleanly to the new 3' end.
            AtomId savedP3 = -1;
            QList<AtomId> savedP3Atoms;
            if (lastLm.p3Prime >= 0) {
                const BondId oldP3Bond = findBondBetween(molecule, lastLm.o3Prime, lastLm.p3Prime);
                if (oldP3Bond >= 0) molecule.removeBond(oldP3Bond);
                savedP3 = lastLm.p3Prime;
                savedP3Atoms = lastLm.p3PrimeAtoms;
                state.removeResidueAtoms(existingResIds[L - 1], savedP3Atoms);
            }

            const AtomId leavingO = exp.templateIndexToAtomId.value(0, -1);
            QSet<AtomId> newOwned(exp.createdAtomIds.begin(), exp.createdAtomIds.end());
            if (leavingO >= 0) {
                molecule.removeAtom(leavingO);
                newOwned.remove(leavingO);
            }
            const BondId newBond = molecule.addBond(lastLm.o3Prime, exp.r1AtomId, 1);
            if (newBond < 0) return rollback(QStringLiteral("Failed to create phosphodiester bond on append"));

            QList<AtomId> ownedList;
            for (AtomId aid : exp.createdAtomIds) if (newOwned.contains(aid)) ownedList.append(aid);
            if (savedP3 >= 0) {
                if (molecule.addBond(exp.r2AtomId, savedP3, 1) < 0) {
                    return rollback(QStringLiteral("Failed to reattach 3' phosphate on append"));
                }
                ownedList.append(savedP3Atoms);
            }

            const int newResId = state.insertResidueAfter(chainId, existingResIds[L - 1], newIdentity);
            state.setResidueAtoms(newResId, ownedList);
            state.setResidueConnection(existingResIds[L - 1], newResId, newBond, connType);

            TerminalGroup p3;
            p3.position = TerminalGroup::Position::Phosphate3Prime;
            p3.name = (savedP3 >= 0) ? QStringLiteral("3'-PO4") : QStringLiteral("3'-OH");
            p3.ownerAtomId = (savedP3 >= 0) ? savedP3 : exp.r2AtomId;
            state.setPhosphate3Prime(chainId, p3);

            result.createdAtomIds = ownedList;
            result.createdBondIds = exp.createdBondIds;
            result.createdBondIds.append(newBond);
            result.residueIds = {newResId};
        } else {
            const int prevIdx = insertPosition1Based - 2;
            const int nextIdx = insertPosition1Based - 1;
            const int prevResId = existingResIds[prevIdx];
            const int nextResId = existingResIds[nextIdx];
            const BondId oldBond = state.connectionBond(prevResId, nextResId);
            const NucleotideLandmarks prevLm = getNucLm(prevIdx);
            const NucleotideLandmarks nextLm = getNucLm(nextIdx);
            if (oldBond < 0 || prevLm.o3Prime < 0 || nextLm.pAtom < 0) {
                return rollback(QStringLiteral("Cannot locate phosphodiester junction for internal insert"));
            }
            const ExpansionResult exp = expandMonomer(molecule, symbol, type, 0.0, 0.0, true, safeBondLen);
            if (!exp.success) return rollback(exp.errorMessage);

            molecule.removeBond(oldBond);
            state.removeResidueConnection(prevResId, nextResId);

            const AtomId leavingO = exp.templateIndexToAtomId.value(0, -1);
            QSet<AtomId> newOwned(exp.createdAtomIds.begin(), exp.createdAtomIds.end());
            if (leavingO >= 0) {
                molecule.removeAtom(leavingO);
                newOwned.remove(leavingO);
            }
            orientAndPlaceInsertedResidue(molecule, preInsertAtomIds, newOwned,
                                          {prevLm.o3Prime, exp.r1AtomId, exp.r2AtomId, nextLm.pAtom, safeBondLen});
            const BondId bLeft = molecule.addBond(prevLm.o3Prime, exp.r1AtomId, 1);
            const BondId bRight = molecule.addBond(exp.r2AtomId, nextLm.pAtom, 1);
            if (bLeft < 0 || bRight < 0) {
                return rollback(QStringLiteral("Failed to splice phosphodiester bonds on internal insert"));
            }

            const int newResId = state.insertResidueBefore(chainId, nextResId, newIdentity);
            QList<AtomId> ownedList;
            for (AtomId aid : exp.createdAtomIds) if (newOwned.contains(aid)) ownedList.append(aid);
            state.setResidueAtoms(newResId, ownedList);
            state.setResidueConnection(prevResId, newResId, bLeft, connType);
            state.setResidueConnection(newResId, nextResId, bRight, connType);

            result.createdAtomIds = ownedList;
            result.createdBondIds = exp.createdBondIds;
            result.createdBondIds.append(bLeft);
            result.createdBondIds.append(bRight);
            result.residueIds = {newResId};
        }
    }

    QString validationErr;
    if (!validateChainExpansion(molecule, state, chainId, &validationErr)) {
        return rollback(validationErr);
    }

    result.createdAtomIds.clear();
    for (AtomId aid : molecule.atomIds()) {
        if (!preInsertAtomIds.contains(aid)) result.createdAtomIds.append(aid);
    }
    result.createdBondIds.clear();
    for (BondId bid : molecule.bondIds()) {
        if (!preInsertBondIds.contains(bid)) result.createdBondIds.append(bid);
    }
    result.success = true;
    result.chainId = chainId;
    return result;
}

namespace {

bool chainHasM6FeaturesForAdapter(const BiopolymerState& state, int chainId, QString* outReason) {
    if (state.hasChainModifications(chainId)) {
        if (outReason) *outReason = QStringLiteral("Chain %1 has M6 modifications and cannot be edited in Release 1").arg(chainId);
        return true;
    }
    if (!state.terminalsForChain(chainId).isEmpty()) {
        if (outReason) *outReason = QStringLiteral("Chain %1 has M6 extended terminals and cannot be edited in Release 1").arg(chainId);
        return true;
    }
    ExtendedConnectionManager connMgr(const_cast<BiopolymerState&>(state));
    if (connMgr.hasChainDisulfides(chainId) ||
        !connMgr.interchainConnectionsForChain(chainId).isEmpty() ||
        connMgr.hasChainBranches(chainId)) {
        if (outReason) *outReason = QStringLiteral("Chain %1 has M6 extended connections and cannot be edited in Release 1").arg(chainId);
        return true;
    }
    const BiopolymerChain* chain = state.chain(chainId);
    if (chain) {
        QSet<int> chainResSet(chain->residueIds.begin(), chain->residueIds.end());
        for (const BiopolymerConnection& conn : state.allConnections()) {
            if (!chainResSet.contains(conn.fromResidueId) && !chainResSet.contains(conn.toResidueId)) continue;
            const QString t = conn.type.trimmed().toLower();
            if (t != QLatin1String("peptide") && t != QLatin1String("phosphodiester")) {
                if (outReason) {
                    *outReason = QStringLiteral("Chain %1 has non-backbone connection '%2' (M6) and cannot be edited in Release 1")
                                     .arg(chainId).arg(conn.type);
                }
                return true;
            }
        }
        for (int rid : chain->residueIds) {
            if (connMgr.isInCyclization(rid)) {
                if (outReason) *outReason = QStringLiteral("Chain %1 participates in an M6 cyclization and cannot be edited in Release 1").arg(chainId);
                return true;
            }
        }
    }
    return false;
}

} // namespace

ChainExpansionResult IndigoMonomerAdapter::deleteResidueRangeInChain(EditableMolecule& molecule,
                                                                     BiopolymerState& state,
                                                                     int chainId,
                                                                     int startPos1Based,
                                                                     int endPos1Based,
                                                                     double bondLength) const {
    ChainExpansionResult result;
    const BiopolymerChain* chain = state.chain(chainId);
    if (!chain) {
        result.errorMessage = QStringLiteral("Chain %1 does not exist").arg(chainId);
        return result;
    }
    if (!chain->isValid) {
        result.errorMessage = QStringLiteral("Chain %1 is invalidated and cannot be edited").arg(chainId);
        return result;
    }
    const PolymerType type = chain->polymerType;
    if (!BiopolymerState::isPolymerTypeSupported(type)) {
        result.errorMessage = QStringLiteral("Unsupported polymer type for chain %1").arg(chainId);
        return result;
    }
    const int L = chain->residueIds.size();
    if (L <= 0 || startPos1Based < 1 || endPos1Based < startPos1Based || endPos1Based > L) {
        result.errorMessage = QStringLiteral("Delete range [%1..%2] out of bounds [1..%3]")
                                  .arg(startPos1Based).arg(endPos1Based).arg(L);
        return result;
    }
    QString m6Err;
    if (chainHasM6FeaturesForAdapter(state, chainId, &m6Err)) {
        result.errorMessage = m6Err;
        return result;
    }
    const QList<int> existingResIds = chain->residueIds;
    for (int rid : existingResIds) {
        const BiopolymerResidue* r = state.residue(rid);
        if (!r || !r->isValid || r->ownedAtomIds.isEmpty()) {
            result.errorMessage = QStringLiteral("Residue %1 is invalidated or unmapped").arg(rid);
            return result;
        }
    }

    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const EditableMolecule::IdCounters beforeMolCounters = molecule.idCounters();
    const BiopolymerState beforeBio(state);
    const double safeBondLen = (bondLength > 1e-3) ? bondLength : 1.5;

    auto rollback = [&](const QString& err) -> ChainExpansionResult {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeMolCounters);
        state = beforeBio;
        ChainExpansionResult fail;
        fail.errorMessage = err;
        return fail;
    };

    auto getAtomPoint = [&](AtomId id) -> QPointF {
        double x = 0.0, y = 0.0;
        molecule.atomPos(id, x, y);
        return QPointF(x, y);
    };

    auto getPeptideLm = [&](int idx) -> PeptideLandmarks {
        const BiopolymerResidue* r = state.residue(existingResIds[idx]);
        if (!r) return {};
        AtomId knownN = -1;
        AtomId knownC = -1;
        if (idx > 0) {
            const BondId b = state.connectionBond(existingResIds[idx - 1], existingResIds[idx]);
            AtomId ea = -1, eb = -1;
            if (b >= 0 && molecule.bondEndpoints(b, ea, eb)) {
                knownN = r->ownedAtomIds.contains(ea) ? ea : (r->ownedAtomIds.contains(eb) ? eb : -1);
            }
        }
        if (idx < L - 1) {
            const BondId b = state.connectionBond(existingResIds[idx], existingResIds[idx + 1]);
            AtomId ea = -1, eb = -1;
            if (b >= 0 && molecule.bondEndpoints(b, ea, eb)) {
                knownC = r->ownedAtomIds.contains(ea) ? ea : (r->ownedAtomIds.contains(eb) ? eb : -1);
            }
        }
        return findPeptideLandmarks(molecule, *r, knownN, knownC);
    };

    auto getNucLm = [&](int idx) -> NucleotideLandmarks {
        const BiopolymerResidue* r = state.residue(existingResIds[idx]);
        return r ? findNucleotideLandmarks(molecule, *r) : NucleotideLandmarks{};
    };

    const QString p5Name = chain->phosphate5Prime.name.trimmed();
    const bool has5P = (p5Name == QLatin1String("5'-PO4") || p5Name == QLatin1String("5'-P"));
    const QString p3Name = chain->phosphate3Prime.name.trimmed();
    const bool has3P = (p3Name == QLatin1String("3'-PO4") || p3Name == QLatin1String("3'-P"));
    const QString connType = (type == PolymerType::Peptide)
                                 ? QStringLiteral("peptide")
                                 : QStringLiteral("phosphodiester");

    // 1. Full-chain delete -> remove all atoms and drop the empty chain.
    if (startPos1Based == 1 && endPos1Based == L) {
        for (int rid : existingResIds) {
            const BiopolymerResidue* r = state.residue(rid);
            if (!r) continue;
            for (AtomId aid : r->ownedAtomIds) {
                molecule.removeAtom(aid);
            }
        }
        state.removeChain(chainId);
        result.success = true;
        result.chainId = -1;
        return result;
    }

    const int startIdx = startPos1Based - 1;
    const int endIdx = endPos1Based - 1;

    // Capture surviving boundary landmarks BEFORE deleting any atoms/bonds.
    const bool isPrefix = (startPos1Based == 1);
    const bool isSuffix = (endPos1Based == L);
    PeptideLandmarks prevPepLm, nextPepLm;
    NucleotideLandmarks prevNucLm, nextNucLm;
    QPointF prevOutPos, nextInPos;
    bool hasPrevOutPos = false, hasNextInPos = false;
    int prevResId = -1, nextResId = -1;

    if (!isPrefix) {
        prevResId = existingResIds[startIdx - 1];
        if (type == PolymerType::Peptide) {
            prevPepLm = getPeptideLm(startIdx - 1);
            const BondId outB = state.connectionBond(prevResId, existingResIds[startIdx]);
            AtomId ea = -1, eb = -1;
            if (outB >= 0 && molecule.bondEndpoints(outB, ea, eb)) {
                const AtomId other = (ea == prevPepLm.carbonylC) ? eb : ea;
                if (other >= 0) { prevOutPos = getAtomPoint(other); hasPrevOutPos = true; }
            }
        } else {
            prevNucLm = getNucLm(startIdx - 1);
            const BondId outB = state.connectionBond(prevResId, existingResIds[startIdx]);
            AtomId ea = -1, eb = -1;
            if (outB >= 0 && molecule.bondEndpoints(outB, ea, eb)) {
                const AtomId other = (ea == prevNucLm.o3Prime) ? eb : ea;
                if (other >= 0) { prevOutPos = getAtomPoint(other); hasPrevOutPos = true; }
            }
        }
    }
    if (!isSuffix) {
        nextResId = existingResIds[endIdx + 1];
        if (type == PolymerType::Peptide) {
            nextPepLm = getPeptideLm(endIdx + 1);
        } else {
            nextNucLm = getNucLm(endIdx + 1);
            if (nextNucLm.pAtom >= 0) {
                const BondId inB = state.connectionBond(existingResIds[endIdx], nextResId);
                AtomId ea = -1, eb = -1;
                if (inB >= 0 && molecule.bondEndpoints(inB, ea, eb)) {
                    const AtomId other = (ea == nextNucLm.pAtom) ? eb : ea;
                    if (other >= 0) { nextInPos = getAtomPoint(other); hasNextInPos = true; }
                }
            }
        }
    }

    // Delete owned atoms of [startIdx .. endIdx] and remove residues from state.
    QList<AtomId> atomsToDelete;
    for (int i = startIdx; i <= endIdx; ++i) {
        const BiopolymerResidue* r = state.residue(existingResIds[i]);
        if (r) atomsToDelete.append(r->ownedAtomIds);
    }
    for (AtomId aid : atomsToDelete) {
        molecule.removeAtom(aid);
    }
    for (int i = endIdx; i >= startIdx; --i) {
        state.deleteResidue(existingResIds[i]);
    }

    // 2. Prefix delete -> update new N-terminus / 5' end cap.
    if (isPrefix) {
        if (type == PolymerType::Peptide) {
            if (nextPepLm.amineN < 0) {
                return rollback(QStringLiteral("Cannot locate N-terminus after prefix delete"));
            }
            TerminalGroup nTerm = state.getNTerminus(chainId);
            nTerm.position = TerminalGroup::Position::NTerminus;
            if (nTerm.name.isEmpty()) nTerm.name = QStringLiteral("NH2");
            nTerm.ownerAtomId = nextPepLm.amineN;
            state.setNTerminus(chainId, nTerm);
        } else {
            if (nextNucLm.o5Prime < 0 || nextNucLm.pAtom < 0) {
                return rollback(QStringLiteral("Cannot locate 5' end after prefix delete"));
            }
            if (!has5P) {
                // Remove incoming backbone phosphate P and its non-O5' oxygens -> clean 5'-OH.
                QList<AtomId> dropP;
                dropP.append(nextNucLm.pAtom);
                for (AtomId nei : molecule.neighborAtomIds(nextNucLm.pAtom)) {
                    if (nei != nextNucLm.o5Prime) dropP.append(nei);
                }
                for (AtomId aid : dropP) molecule.removeAtom(aid);
                state.removeResidueAtoms(nextResId, dropP);

                TerminalGroup p5;
                p5.position = TerminalGroup::Position::Phosphate5Prime;
                p5.name = QStringLiteral("5'-OH");
                p5.ownerAtomId = nextNucLm.o5Prime;
                state.setPhosphate5Prime(chainId, p5);
            } else {
                const QPointF capPos = hasNextInPos
                                           ? nextInPos
                                           : offsetFrom(getAtomPoint(nextNucLm.pAtom), getAtomPoint(nextNucLm.o5Prime), safeBondLen);
                const AtomId capO = molecule.addAtom(QStringLiteral("O"), capPos.x(), capPos.y());
                if (capO < 0 || molecule.addBond(nextNucLm.pAtom, capO, 1) < 0) {
                    return rollback(QStringLiteral("Failed to cap 5' phosphate after prefix delete"));
                }
                state.addResidueAtoms(nextResId, {capO});
                TerminalGroup p5;
                p5.position = TerminalGroup::Position::Phosphate5Prime;
                p5.name = QStringLiteral("5'-PO4");
                p5.ownerAtomId = nextNucLm.pAtom;
                state.setPhosphate5Prime(chainId, p5);
            }
        }
    }
    // 3. Suffix delete -> cap new C-terminus / 3' end.
    else if (isSuffix) {
        if (type == PolymerType::Peptide) {
            if (prevPepLm.carbonylC < 0) {
                return rollback(QStringLiteral("Cannot locate C-terminus carbonyl after suffix delete"));
            }
            const QPointF capPos = hasPrevOutPos
                                       ? prevOutPos
                                       : offsetFrom(getAtomPoint(prevPepLm.carbonylC), getAtomPoint(prevPepLm.cAlpha), safeBondLen);
            const AtomId capOh = molecule.addAtom(QStringLiteral("O"), capPos.x(), capPos.y());
            if (capOh < 0 || molecule.addBond(prevPepLm.carbonylC, capOh, 1) < 0) {
                return rollback(QStringLiteral("Failed to cap C-terminus after suffix delete"));
            }
            state.addResidueAtoms(prevResId, {capOh});
            TerminalGroup cTerm = state.getCTerminus(chainId);
            cTerm.position = TerminalGroup::Position::CTerminus;
            if (cTerm.name.isEmpty()) cTerm.name = QStringLiteral("COOH");
            cTerm.ownerAtomId = prevPepLm.carbonylC;
            state.setCTerminus(chainId, cTerm);
        } else {
            if (prevNucLm.o3Prime < 0) {
                return rollback(QStringLiteral("Cannot locate 3'-OH after suffix delete"));
            }
            if (!has3P) {
                TerminalGroup p3;
                p3.position = TerminalGroup::Position::Phosphate3Prime;
                p3.name = QStringLiteral("3'-OH");
                p3.ownerAtomId = prevNucLm.o3Prime;
                state.setPhosphate3Prime(chainId, p3);
            } else {
                const QPointF capPos = hasPrevOutPos
                                           ? prevOutPos
                                           : offsetFrom(getAtomPoint(prevNucLm.o3Prime), getAtomPoint(prevNucLm.c3Prime), safeBondLen);
                const ExpansionResult p3Exp = expandPhosphate3Prime(molecule, prevNucLm.o3Prime, capPos.x(), capPos.y());
                if (!p3Exp.success) return rollback(p3Exp.errorMessage);
                state.addResidueAtoms(prevResId, p3Exp.createdAtomIds);
                TerminalGroup p3;
                p3.position = TerminalGroup::Position::Phosphate3Prime;
                p3.name = QStringLiteral("3'-PO4");
                p3.ownerAtomId = p3Exp.r1AtomId;
                state.setPhosphate3Prime(chainId, p3);
            }
        }
    }
    // 4. Internal delete -> create real splice bond between surviving neighbors.
    else {
        const AtomId fromAnchor = (type == PolymerType::Peptide) ? prevPepLm.carbonylC : prevNucLm.o3Prime;
        const AtomId toAnchor = (type == PolymerType::Peptide) ? nextPepLm.amineN : nextNucLm.pAtom;
        if (fromAnchor < 0 || toAnchor < 0) {
            return rollback(QStringLiteral("Cannot locate splice anchors after internal delete"));
        }
        const BondId spliceBond = molecule.addBond(fromAnchor, toAnchor, 1);
        if (spliceBond < 0) {
            return rollback(QStringLiteral("Failed to create splice bond after internal delete"));
        }
        state.setResidueConnection(prevResId, nextResId, spliceBond, connType);
        result.createdBondIds.append(spliceBond);
    }

    QString validationErr;
    if (!validateChainExpansion(molecule, state, chainId, &validationErr)) {
        return rollback(validationErr);
    }

    result.success = true;
    result.chainId = chainId;
    return result;
}

ChainExpansionResult IndigoMonomerAdapter::replaceResidueRangeInChain(EditableMolecule& molecule,
                                                                      BiopolymerState& state,
                                                                      int chainId,
                                                                      int startPos1Based,
                                                                      int endPos1Based,
                                                                      const QStringList& newSymbols,
                                                                      double bondLength) const {
    ChainExpansionResult result;
    const BiopolymerChain* chain = state.chain(chainId);
    if (!chain) {
        result.errorMessage = QStringLiteral("Chain %1 does not exist").arg(chainId);
        return result;
    }
    if (!chain->isValid) {
        result.errorMessage = QStringLiteral("Chain %1 is invalidated and cannot be edited").arg(chainId);
        return result;
    }
    const PolymerType type = chain->polymerType;
    if (!BiopolymerState::isPolymerTypeSupported(type)) {
        result.errorMessage = QStringLiteral("Unsupported polymer type for chain %1").arg(chainId);
        return result;
    }
    const int L = chain->residueIds.size();
    if (L <= 0 || startPos1Based < 1 || endPos1Based < startPos1Based || endPos1Based > L) {
        result.errorMessage = QStringLiteral("Replace range [%1..%2] out of bounds [1..%3]")
                                  .arg(startPos1Based).arg(endPos1Based).arg(L);
        return result;
    }
    if (newSymbols.isEmpty()) {
        result.errorMessage = QStringLiteral("Replacement sequence cannot be empty");
        return result;
    }
    for (int i = 0; i < newSymbols.size(); ++i) {
        const MonomerTemplate* tpl = templateForSymbol(newSymbols[i], type);
        if (!tpl || tpl->ambiguous || tpl->smiles.isEmpty()) {
            result.errorMessage = QStringLiteral("Invalid or ambiguous replacement monomer '%1' for %2")
                                      .arg(newSymbols[i], polymerTypeToString(type));
            return result;
        }
    }
    QString m6Err;
    if (chainHasM6FeaturesForAdapter(state, chainId, &m6Err)) {
        result.errorMessage = m6Err;
        return result;
    }
    const QList<int> existingResIds = chain->residueIds;
    for (int rid : existingResIds) {
        const BiopolymerResidue* r = state.residue(rid);
        if (!r || !r->isValid || r->ownedAtomIds.isEmpty()) {
            result.errorMessage = QStringLiteral("Residue %1 is invalidated or unmapped").arg(rid);
            return result;
        }
    }

    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const EditableMolecule::IdCounters beforeMolCounters = molecule.idCounters();
    const BiopolymerState beforeBio(state);
    const double safeBondLen = (bondLength > 1e-3) ? bondLength : 1.5;

    auto rollback = [&](const QString& err) -> ChainExpansionResult {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeMolCounters);
        state = beforeBio;
        ChainExpansionResult fail;
        fail.errorMessage = err;
        return fail;
    };

    // Full-chain replace keeps chainId alive, allocates fresh ResidueIds above HWM,
    // and preserves terminal phosphate state at the existing chain centroid.
    if (startPos1Based == 1 && endPos1Based == L) {
        double sumX = 0.0, sumY = 0.0;
        int atomCount = 0;
        QList<AtomId> atomsToDelete;
        for (int rid : existingResIds) {
            const BiopolymerResidue* r = state.residue(rid);
            if (!r) continue;
            for (AtomId aid : r->ownedAtomIds) {
                double x = 0.0, y = 0.0;
                if (molecule.atomPos(aid, x, y)) {
                    sumX += x;
                    sumY += y;
                    ++atomCount;
                }
                atomsToDelete.append(aid);
            }
        }
        ChainExpansionOptions opts;
        opts.chainName = chain->name;
        opts.existingChainId = chainId;
        const QString p5 = chain->phosphate5Prime.name.trimmed();
        const QString p3 = chain->phosphate3Prime.name.trimmed();
        opts.has5PrimePhosphate = (p5 == QLatin1String("5'-PO4") || p5 == QLatin1String("5'-P"));
        opts.has3PrimePhosphate = (p3 == QLatin1String("3'-PO4") || p3 == QLatin1String("3'-P"));
        opts.centerX = (atomCount > 0) ? (sumX / static_cast<double>(atomCount)) : 0.0;
        opts.centerY = (atomCount > 0) ? (sumY / static_cast<double>(atomCount)) : 0.0;
        opts.bondLength = safeBondLen;

        for (AtomId aid : atomsToDelete) molecule.removeAtom(aid);
        for (int i = existingResIds.size() - 1; i >= 0; --i) {
            state.deleteResidue(existingResIds[i]);
        }

        const ChainExpansionResult exp = expandChain(molecule, state, type, newSymbols, opts);
        if (!exp.success) return rollback(exp.errorMessage);
        return exp;
    }

    const QList<AtomId> preReplaceAtomsList = molecule.atomIds();
    const QSet<AtomId> preReplaceAtomIds(preReplaceAtomsList.begin(), preReplaceAtomsList.end());
    const QList<BondId> preReplaceBondsList = molecule.bondIds();
    const QSet<BondId> preReplaceBondIds(preReplaceBondsList.begin(), preReplaceBondsList.end());

    // Partial-chain replace: delete range (splices/caps cleanly), then insert fresh residues.
    const ChainExpansionResult delRes = deleteResidueRangeInChain(
        molecule, state, chainId, startPos1Based, endPos1Based, safeBondLen);
    if (!delRes.success) return rollback(delRes.errorMessage);

    QList<int> newResIds;
    for (int k = 0; k < newSymbols.size(); ++k) {
        const ChainExpansionResult insRes = insertResidueInChain(
            molecule, state, chainId, startPos1Based + k, newSymbols[k], safeBondLen);
        if (!insRes.success) return rollback(insRes.errorMessage);
        newResIds.append(insRes.residueIds);
    }

    QString validationErr;
    if (!validateChainExpansion(molecule, state, chainId, &validationErr)) {
        return rollback(validationErr);
    }

    QList<AtomId> createdAtoms;
    for (AtomId aid : molecule.atomIds()) {
        if (!preReplaceAtomIds.contains(aid)) createdAtoms.append(aid);
    }
    QList<BondId> createdBonds;
    for (BondId bid : molecule.bondIds()) {
        if (!preReplaceBondIds.contains(bid)) createdBonds.append(bid);
    }

    result.success = true;
    result.chainId = chainId;
    result.residueIds = newResIds;
    result.createdAtomIds = createdAtoms;
    result.createdBondIds = createdBonds;
    return result;
}

// ========== Terminal Group Expansion ==========

ExpansionResult IndigoMonomerAdapter::expandNTerminus(EditableMolecule& molecule, AtomId attachTo, double x, double y) const {
    ExpansionResult result;
    if (attachTo >= 0 && !atomExists(molecule, attachTo)) {
        result.errorMessage = QStringLiteral("Target attachment atom %1 does not exist").arg(attachTo);
        return result;
    }
    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const EditableMolecule::IdCounters beforeCounters = molecule.idCounters();
    EditableMolecule::InsertResult ins;
    QMap<int, AtomId> map;
    if (!insertFragmentFromSmiles(molecule, QStringLiteral("N"), QPointF(x, y), 1.5, ins, map, &result.errorMessage)) {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeCounters);
        return result;
    }
    const AtomId nId = map.value(0, -1);
    if (nId < 0 || ins.createdAtoms.isEmpty()) {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeCounters);
        result.errorMessage = QStringLiteral("Failed to locate N-terminus anchor atom");
        return result;
    }
    if (attachTo >= 0) {
        const BondId bid = molecule.addBond(attachTo, nId, 1);
        if (bid < 0) {
            molecule.restore(beforeMol);
            molecule.setIdCounters(beforeCounters);
            result.errorMessage = QStringLiteral("Failed to bond terminal group to atom %1").arg(attachTo);
            return result;
        }
        result.createdBondIds.append(bid);
    }
    result.success = true;
    result.createdAtomIds = ins.createdAtoms;
    result.createdBondIds.append(ins.createdBonds);
    result.templateIndexToAtomId = map;
    result.r1AtomId = nId;
    return result;
}

ExpansionResult IndigoMonomerAdapter::expandCTerminus(EditableMolecule& molecule, AtomId attachTo, double x, double y) const {
    ExpansionResult result;
    if (attachTo >= 0 && !atomExists(molecule, attachTo)) {
        result.errorMessage = QStringLiteral("Target attachment atom %1 does not exist").arg(attachTo);
        return result;
    }
    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const EditableMolecule::IdCounters beforeCounters = molecule.idCounters();
    EditableMolecule::InsertResult ins;
    QMap<int, AtomId> map;
    if (!insertFragmentFromSmiles(molecule, QStringLiteral("C(=O)O"), QPointF(x, y), 1.5, ins, map, &result.errorMessage)) {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeCounters);
        return result;
    }
    const AtomId cId = map.value(0, -1);
    if (cId < 0 || ins.createdAtoms.isEmpty()) {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeCounters);
        result.errorMessage = QStringLiteral("Failed to locate C-terminus anchor atom");
        return result;
    }
    if (attachTo >= 0) {
        const BondId bid = molecule.addBond(attachTo, cId, 1);
        if (bid < 0) {
            molecule.restore(beforeMol);
            molecule.setIdCounters(beforeCounters);
            result.errorMessage = QStringLiteral("Failed to bond terminal group to atom %1").arg(attachTo);
            return result;
        }
        result.createdBondIds.append(bid);
    }
    result.success = true;
    result.createdAtomIds = ins.createdAtoms;
    result.createdBondIds.append(ins.createdBonds);
    result.templateIndexToAtomId = map;
    result.r2AtomId = cId;
    return result;
}

ExpansionResult IndigoMonomerAdapter::expandPhosphate5Prime(EditableMolecule& molecule, AtomId attachTo, double x, double y) const {
    ExpansionResult result;
    if (attachTo >= 0 && !atomExists(molecule, attachTo)) {
        result.errorMessage = QStringLiteral("Target attachment atom %1 does not exist").arg(attachTo);
        return result;
    }
    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const EditableMolecule::IdCounters beforeCounters = molecule.idCounters();
    EditableMolecule::InsertResult ins;
    QMap<int, AtomId> map;
    if (!insertFragmentFromSmiles(molecule, QStringLiteral("P(=O)(O)O"), QPointF(x, y), 1.5, ins, map, &result.errorMessage)) {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeCounters);
        return result;
    }
    const AtomId pId = map.value(0, -1);
    if (pId < 0 || ins.createdAtoms.isEmpty()) {
        molecule.restore(beforeMol);
        molecule.setIdCounters(beforeCounters);
        result.errorMessage = QStringLiteral("Failed to locate phosphate anchor atom");
        return result;
    }
    if (attachTo >= 0) {
        const BondId bid = molecule.addBond(attachTo, pId, 1);
        if (bid < 0) {
            molecule.restore(beforeMol);
            molecule.setIdCounters(beforeCounters);
            result.errorMessage = QStringLiteral("Failed to bond terminal group to atom %1").arg(attachTo);
            return result;
        }
        result.createdBondIds.append(bid);
    }
    result.success = true;
    result.createdAtomIds = ins.createdAtoms;
    result.createdBondIds.append(ins.createdBonds);
    result.templateIndexToAtomId = map;
    result.r1AtomId = pId;
    return result;
}

ExpansionResult IndigoMonomerAdapter::expandPhosphate3Prime(EditableMolecule& molecule, AtomId attachTo, double x, double y) const {
    return expandPhosphate5Prime(molecule, attachTo, x, y);
}

// ========== Residue Connection ==========

ConnectionResult IndigoMonomerAdapter::connectResidues(EditableMolecule& molecule,
                                                       const QString& fromSymbol, PolymerType fromType,
                                                       const QString& toSymbol, PolymerType toType,
                                                       AtomId fromAtomId, AtomId toAtomId) const {
    return connectByAttachmentPoints(molecule,
                                     {fromSymbol, fromType, 1, fromAtomId},
                                     {toSymbol, toType, 0, toAtomId});
}

ConnectionResult IndigoMonomerAdapter::connectByAttachmentPoints(EditableMolecule& molecule,
                                                                 const AttachmentEndpoint& from,
                                                                 const AttachmentEndpoint& to) const {
    const MonomerTemplate* fromTpl = templateForSymbol(from.symbol, from.type);
    const MonomerTemplate* toTpl = templateForSymbol(to.symbol, to.type);

    if (!fromTpl || !toTpl) {
        return ConnectionResult{false, QStringLiteral("Unknown monomer template"), -1, -1, -1};
    }
    if (fromTpl->ambiguous || toTpl->ambiguous) {
        return ConnectionResult{false, QStringLiteral("Cannot connect ambiguous monomers"), -1, -1, -1};
    }
    if (from.attachmentIndex < 0 || to.attachmentIndex < 0 ||
        from.attachmentIndex >= fromTpl->attachmentPoints.size() ||
        to.attachmentIndex >= toTpl->attachmentPoints.size()) {
        return ConnectionResult{false, QStringLiteral("Invalid attachment point index"), -1, -1, -1};
    }

    const BondId bondId = molecule.addBond(from.atomId, to.atomId, 1);
    ConnectionResult result;
    result.success = (bondId != -1);
    result.errorMessage = (bondId != -1) ? QString() : QStringLiteral("Failed to create bond");
    result.createdBondId = bondId;
    result.fromAtomId = from.atomId;
    result.toAtomId = to.atomId;
    return result;
}

// ========== Validation ==========

bool IndigoMonomerAdapter::validateExpansion(const EditableMolecule& molecule,
                                             const ExpansionResult& result,
                                             const QString& symbol,
                                             PolymerType type) const {
    if (!result.success) return false;
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    if (!tpl || tpl->ambiguous) return false;

    const int fullCount = tpl->atomLabels.size();
    const int no5PCount = fullCount - tpl->no5PrimePhosphateDropIndices.size();
    const int actualCount = result.createdAtomIds.size();
    if (actualCount != fullCount &&
        !((type == PolymerType::DNA || type == PolymerType::RNA) && actualCount == no5PCount)) {
        return false;
    }

    QSet<AtomId> uniqueAtoms;
    for (AtomId aid : result.createdAtomIds) {
        if (!atomExists(molecule, aid) || uniqueAtoms.contains(aid)) return false;
        uniqueAtoms.insert(aid);
    }
    if (result.templateIndexToAtomId.size() != actualCount) return false;

    for (auto it = result.templateIndexToAtomId.constBegin(); it != result.templateIndexToAtomId.constEnd(); ++it) {
        const int idx = it.key();
        const AtomId aid = it.value();
        if (idx < 0 || idx >= fullCount) return false;
        if (!uniqueAtoms.contains(aid)) return false;
        if (molecule.atomSymbol(aid) != tpl->atomLabels[idx]) return false;
    }

    if (!tpl->expectedCipByIndex.isEmpty()) {
        const QHash<AtomId, int> cips = molecule.allAtomCipDescriptors();
        for (auto it = tpl->expectedCipByIndex.constBegin(); it != tpl->expectedCipByIndex.constEnd(); ++it) {
            const AtomId aid = result.templateIndexToAtomId.value(it.key(), -1);
            if (aid < 0 || cips.value(aid, kIndigoCipNone) != it.value()) {
                return false;
            }
        }
    }

    return true;
}

bool IndigoMonomerAdapter::validateResidueAtomsForTemplate(const EditableMolecule& molecule,
                                                           PolymerType type,
                                                           const QString& symbol,
                                                           const QList<AtomId>& atomIds) const {
    if (atomIds.isEmpty()) return false;
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    if (!tpl || tpl->ambiguous) return false;

    QSet<AtomId> seen;
    for (AtomId aid : atomIds) {
        if (!atomExists(molecule, aid) || seen.contains(aid)) return false;
        seen.insert(aid);
    }

    const QHash<QString, int> actual = elementCountsOf(molecule, atomIds);
    QList<QHash<QString, int>> allowed;
    allowed.append(expectedElementCounts(*tpl, {}));
    if (type == PolymerType::Peptide) {
        QSet<int> r2;
        for (int d : tpl->r2LeavingIndices) r2.insert(d);
        if (!r2.isEmpty()) allowed.append(expectedElementCounts(*tpl, r2));
    } else if (type == PolymerType::DNA || type == PolymerType::RNA) {
        QSet<int> no5P;
        for (int d : tpl->no5PrimePhosphateDropIndices) no5P.insert(d);
        QSet<int> r1;
        for (int d : tpl->r1LeavingIndices) r1.insert(d);
        const QList<QSet<int>> baseDrops = {{}, no5P, r1};
        for (const QSet<int>& drop : baseDrops) {
            const QHash<QString, int> base = expectedElementCounts(*tpl, drop);
            allowed.append(base);
            QHash<QString, int> with3P = base;
            with3P[QStringLiteral("P")] += 1;
            with3P[QStringLiteral("O")] += 3;
            allowed.append(with3P);
        }
    }

    bool countsOk = false;
    for (const QHash<QString, int>& exp : allowed) {
        if (actual == exp) { countsOk = true; break; }
    }
    if (!countsOk) return false;

    // Verify heavy-atom bond graph connectivity against allowed template variants so
    // constitutional isomers (e.g., Isoleucine vs Leucine) are never conflated.
    {
        QList<QSet<int>> variantDrops;
        QList<bool> variantWith3P;
        variantDrops.append(QSet<int>{});
        variantWith3P.append(false);
        if (type == PolymerType::Peptide) {
            QSet<int> r2;
            for (int d : tpl->r2LeavingIndices) r2.insert(d);
            if (!r2.isEmpty()) { variantDrops.append(r2); variantWith3P.append(false); }
        } else if (type == PolymerType::DNA || type == PolymerType::RNA) {
            QSet<int> no5P;
            for (int d : tpl->no5PrimePhosphateDropIndices) no5P.insert(d);
            QSet<int> r1;
            for (int d : tpl->r1LeavingIndices) r1.insert(d);
            for (const QSet<int>& drop : QList<QSet<int>>{QSet<int>{}, no5P, r1}) {
                variantDrops.append(drop);
                variantWith3P.append(false);
                variantDrops.append(drop);
                variantWith3P.append(true);
            }
        }

        // Snapshot symbols and internal bonds before entering ScratchIndigoSession because
        // EditableMolecule accessors switch the thread-local Indigo session back to `molecule`.
        struct LocalBond { int a = -1; int b = -1; int order = 1; };
        QList<QByteArray> localSymbols;
        localSymbols.reserve(atomIds.size());
        QHash<AtomId, int> aidToLocalIdx;
        for (int i = 0; i < atomIds.size(); ++i) {
            localSymbols.append(molecule.atomSymbol(atomIds[i]).toUtf8());
            aidToLocalIdx.insert(atomIds[i], i);
        }
        QList<LocalBond> localBonds;
        for (BondId bid : molecule.bondIds()) {
            AtomId ea = -1, eb = -1;
            if (!molecule.bondEndpoints(bid, ea, eb)) continue;
            const auto ia = aidToLocalIdx.constFind(ea);
            const auto ib = aidToLocalIdx.constFind(eb);
            if (ia == aidToLocalIdx.constEnd() || ib == aidToLocalIdx.constEnd()) continue;
            int ord = molecule.bondOrder(bid);
            if (ord < 1 || ord > 4) ord = 1;
            localBonds.append({ia.value(), ib.value(), ord});
        }

        ScratchIndigoSession session(const_cast<EditableMolecule*>(&molecule));
        const int actualMol = indigoCreateMolecule();
        bool graphMatched = false;
        if (actualMol >= 0) {
            QVector<int> idxToHandle(localSymbols.size(), -1);
            for (int i = 0; i < localSymbols.size(); ++i) {
                idxToHandle[i] = indigoAddAtom(actualMol, localSymbols[i].constData());
            }
            for (const LocalBond& lb : localBonds) {
                if (idxToHandle[lb.a] < 0 || idxToHandle[lb.b] < 0) continue;
                const int bh = indigoAddBond(idxToHandle[lb.a], idxToHandle[lb.b], lb.order);
                if (bh >= 0) indigoFree(bh);
            }
            for (int h : idxToHandle) {
                if (h >= 0) indigoFree(h);
            }
            indigoClearStereocenters(actualMol);
            indigoClearCisTrans(actualMol);
            indigoAromatize(actualMol);

            const QByteArray tplSmiles = tpl->smiles.toUtf8();
            for (int vi = 0; vi < variantDrops.size() && !graphMatched; ++vi) {
                const int refMol = indigoLoadMoleculeFromString(tplSmiles.constData());
                if (refMol < 0) continue;
                if (variantWith3P[vi] && tpl->r2AtomIndex >= 0) {
                    const int o3 = indigoGetAtom(refMol, tpl->r2AtomIndex);
                    const int p = indigoAddAtom(refMol, "P");
                    const int ox1 = indigoAddAtom(refMol, "O");
                    const int ox2 = indigoAddAtom(refMol, "O");
                    const int ox3 = indigoAddAtom(refMol, "O");
                    if (o3 >= 0 && p >= 0 && ox1 >= 0 && ox2 >= 0 && ox3 >= 0) {
                        const int b0 = indigoAddBond(o3, p, 1);
                        const int b1 = indigoAddBond(p, ox1, 2);
                        const int b2 = indigoAddBond(p, ox2, 1);
                        const int b3 = indigoAddBond(p, ox3, 1);
                        if (b0 >= 0) indigoFree(b0);
                        if (b1 >= 0) indigoFree(b1);
                        if (b2 >= 0) indigoFree(b2);
                        if (b3 >= 0) indigoFree(b3);
                    }
                    if (o3 >= 0) indigoFree(o3);
                    if (p >= 0) indigoFree(p);
                    if (ox1 >= 0) indigoFree(ox1);
                    if (ox2 >= 0) indigoFree(ox2);
                    if (ox3 >= 0) indigoFree(ox3);
                }
                if (!variantDrops[vi].isEmpty()) {
                    QList<int> dropList = variantDrops[vi].values();
                    removeScratchAtoms(refMol, dropList);
                }
                indigoClearStereocenters(refMol);
                indigoClearCisTrans(refMol);
                indigoAromatize(refMol);
                if (indigoCountAtoms(actualMol) == indigoCountAtoms(refMol) &&
                    indigoCountBonds(actualMol) == indigoCountBonds(refMol)) {
                    const int match = indigoExactMatch(actualMol, refMol, "");
                    if (match > 0) {
                        graphMatched = true;
                        indigoFree(match);
                    }
                }
                indigoFree(refMol);
            }
            indigoFree(actualMol);
        }
        if (!graphMatched) return false;
    }

    if (!tpl->expectedCipByIndex.isEmpty()) {
        QSet<AtomId> compAtoms(atomIds.begin(), atomIds.end());
        QSet<int> frags;
        for (AtomId aid : atomIds) {
            const int f = molecule.atomFragmentIndex(aid);
            if (f >= 0 && !frags.contains(f)) {
                frags.insert(f);
                for (AtomId member : molecule.atomIdsInFragment(f)) compAtoms.insert(member);
            }
        }
        bool cipRefused = false;
        const QHash<AtomId, int> cips = molecule.atomCipDescriptorsFor(compAtoms, &cipRefused);
        if (cipRefused) return false;
        BiopolymerResidue dummy;
        dummy.identity.symbol = tpl->symbol;
        dummy.ownedAtomIds = atomIds;
        if (type == PolymerType::Peptide) {
            const PeptideLandmarks lm = findPeptideLandmarks(molecule, dummy, -1, -1);
            if (lm.cAlpha < 0) return false;
            const int alphaIdx = (tpl->symbol == QLatin1String("P")) ? 4 : 1;
            if (cips.value(lm.cAlpha, kIndigoCipNone) != tpl->expectedCipByIndex.value(alphaIdx, kIndigoCipNone)) {
                return false;
            }
            if (tpl->expectedCipByIndex.contains(2)) {
                if (lm.cBeta < 0 || cips.value(lm.cBeta, kIndigoCipNone) != tpl->expectedCipByIndex.value(2)) {
                    return false;
                }
            } else if (lm.cBeta >= 0 && cips.value(lm.cBeta, kIndigoCipNone) != kIndigoCipNone) {
                return false;
            }
        } else {
            const NucleotideLandmarks lm = findNucleotideLandmarks(molecule, dummy);
            if (lm.c4Prime < 0 || lm.c1Prime < 0 || lm.c3Prime < 0) return false;
            if (type == PolymerType::RNA && lm.c2Prime < 0) return false;
            if (cips.value(lm.c4Prime, kIndigoCipNone) != kIndigoCipR ||
                cips.value(lm.c1Prime, kIndigoCipNone) != kIndigoCipR ||
                cips.value(lm.c3Prime, kIndigoCipNone) != kIndigoCipS) {
                return false;
            }
            if (type == PolymerType::RNA && cips.value(lm.c2Prime, kIndigoCipNone) != kIndigoCipR) {
                return false;
            }
        }
    }
    return true;
}

bool IndigoMonomerAdapter::validateChainExpansion(const EditableMolecule& molecule,
                                                  const BiopolymerState& state,
                                                  int chainId,
                                                  QString* outError) const {
    auto fail = [&](const QString& msg) {
        if (outError) *outError = msg;
        return false;
    };

    const BiopolymerChain* chain = state.chain(chainId);
    if (!chain) return fail(QStringLiteral("Chain %1 not found").arg(chainId));
    if (!BiopolymerState::isPolymerTypeSupported(chain->polymerType)) {
        return fail(QStringLiteral("Unsupported polymer type on chain %1").arg(chainId));
    }
    if (chain->residueIds.isEmpty()) {
        return fail(QStringLiteral("Chain %1 is empty").arg(chainId));
    }

    // Check global disjoint 1:1 atom ownership across the entire BiopolymerState.
    QHash<AtomId, int> seenOwner;
    for (int otherCid : state.chainIds()) {
        const BiopolymerChain* other = state.chain(otherCid);
        if (!other) continue;
        for (int rid : other->residueIds) {
            const BiopolymerResidue* r = state.residue(rid);
            if (!r) return fail(QStringLiteral("Missing residue %1 in chain %2").arg(rid).arg(otherCid));
            for (AtomId aid : r->ownedAtomIds) {
                if (!atomExists(molecule, aid)) {
                    return fail(QStringLiteral("Residue %1 references missing atom %2").arg(rid).arg(aid));
                }
                if (seenOwner.contains(aid)) {
                    return fail(QStringLiteral("Atom %1 owned by multiple residues (%2 and %3)")
                                    .arg(aid).arg(seenOwner.value(aid)).arg(rid));
                }
                seenOwner.insert(aid, rid);
            }
        }
    }

    const int L = chain->residueIds.size();
    const QString p5Name = chain->phosphate5Prime.name.trimmed();
    const bool has5P = (p5Name == QLatin1String("5'-PO4") || p5Name == QLatin1String("5'-P"));
    const QString p3Name = chain->phosphate3Prime.name.trimmed();
    const bool has3P = (p3Name == QLatin1String("3'-PO4") || p3Name == QLatin1String("3'-P"));

    // Compute CIP only on the connected component(s) containing this chain so unrelated
    // components cannot exhaust the ranking budget and invalidate this chain.
    QSet<AtomId> cipScope;
    QSet<int> cipFrags;
    for (int rid : chain->residueIds) {
        const BiopolymerResidue* r = state.residue(rid);
        if (!r) continue;
        for (AtomId aid : r->ownedAtomIds) {
            cipScope.insert(aid);
            const int f = molecule.atomFragmentIndex(aid);
            if (f >= 0 && !cipFrags.contains(f)) {
                cipFrags.insert(f);
                for (AtomId member : molecule.atomIdsInFragment(f)) cipScope.insert(member);
            }
        }
    }
    bool cipRefused = false;
    const QHash<AtomId, int> cips = molecule.atomCipDescriptorsFor(cipScope, &cipRefused);

    for (int i = 0; i < L; ++i) {
        const int rid = chain->residueIds[i];
        const BiopolymerResidue* res = state.residue(rid);
        if (!res) return fail(QStringLiteral("Residue %1 missing").arg(rid));
        if (!res->isValid) return fail(QStringLiteral("Residue %1 is marked invalid").arg(rid));

        const MonomerTemplate* tpl = templateForSymbol(res->identity.symbol, chain->polymerType);
        if (!tpl || tpl->ambiguous) {
            return fail(QStringLiteral("Residue %1 has invalid or ambiguous symbol '%2'")
                            .arg(rid).arg(res->identity.symbol));
        }

        // Verify expected heavy-atom counts and element multiset.
        QSet<int> dropped;
        if (chain->polymerType == PolymerType::Peptide) {
            if (i < L - 1) {
                for (int d : tpl->r2LeavingIndices) dropped.insert(d);
            }
        } else {
            if (i == 0 && !has5P) {
                for (int d : tpl->no5PrimePhosphateDropIndices) dropped.insert(d);
            } else if (i > 0) {
                for (int d : tpl->r1LeavingIndices) dropped.insert(d);
            }
        }
        QHash<QString, int> expected = expectedElementCounts(*tpl, dropped);
        if (chain->polymerType != PolymerType::Peptide && i == L - 1 && has3P) {
            expected[QStringLiteral("P")] += 1;
            expected[QStringLiteral("O")] += 3;
        }
        const QHash<QString, int> actual = elementCountsOf(molecule, res->ownedAtomIds);
        if (actual != expected) {
            return fail(QStringLiteral("Element count mismatch on residue %1 (%2) at position %3")
                            .arg(rid).arg(tpl->symbol).arg(i + 1));
        }

        // Verify backbone junction bond to next residue.
        if (i < L - 1) {
            const int nextRid = chain->residueIds[i + 1];
            const BiopolymerResidue* nextRes = state.residue(nextRid);
            const BondId bid = state.connectionBond(rid, nextRid);
            AtomId ea = -1, eb = -1;
            if (bid < 0 || !molecule.bondEndpoints(bid, ea, eb)) {
                return fail(QStringLiteral("Missing live backbone bond between residues %1 and %2").arg(rid).arg(nextRid));
            }
            if (molecule.bondOrder(bid) != 1) {
                return fail(QStringLiteral("Backbone bond %1 is not a single bond").arg(bid));
            }
            const bool aInPrev = res->ownedAtomIds.contains(ea);
            const bool bInNext = nextRes && nextRes->ownedAtomIds.contains(eb);
            const bool bInPrev = res->ownedAtomIds.contains(eb);
            const bool aInNext = nextRes && nextRes->ownedAtomIds.contains(ea);
            if (!((aInPrev && bInNext) || (bInPrev && aInNext))) {
                return fail(QStringLiteral("Backbone bond %1 does not connect residues %2 and %3").arg(bid).arg(rid).arg(nextRid));
            }
            const AtomId prevEnd = aInPrev ? ea : eb;
            const AtomId nextEnd = aInPrev ? eb : ea;
            const QString expectPrev = (chain->polymerType == PolymerType::Peptide) ? QStringLiteral("C") : QStringLiteral("O");
            const QString expectNext = (chain->polymerType == PolymerType::Peptide) ? QStringLiteral("N") : QStringLiteral("P");
            if (molecule.atomSymbol(prevEnd) != expectPrev || molecule.atomSymbol(nextEnd) != expectNext) {
                return fail(QStringLiteral("Backbone bond %1 connects wrong atom types (%2-%3)")
                                .arg(bid).arg(molecule.atomSymbol(prevEnd), molecule.atomSymbol(nextEnd)));
            }
        }

        // Verify CIP stereochemistry against canonical template expectations.
        if (!tpl->expectedCipByIndex.isEmpty()) {
            if (cipRefused) {
                return fail(QStringLiteral("Stereochemistry could not be verified on residue %1 (%2): CIP ranking budget exceeded")
                                .arg(rid).arg(tpl->symbol));
            }
            if (chain->polymerType == PolymerType::Peptide) {
                AtomId knownN = -1, knownC = -1;
                if (i > 0) {
                    const BondId b = state.connectionBond(chain->residueIds[i - 1], rid);
                    AtomId ea = -1, eb = -1;
                    if (b >= 0 && molecule.bondEndpoints(b, ea, eb)) {
                        knownN = res->ownedAtomIds.contains(ea) ? ea : eb;
                    }
                }
                if (i < L - 1) {
                    const BondId b = state.connectionBond(rid, chain->residueIds[i + 1]);
                    AtomId ea = -1, eb = -1;
                    if (b >= 0 && molecule.bondEndpoints(b, ea, eb)) {
                        knownC = res->ownedAtomIds.contains(ea) ? ea : eb;
                    }
                }
                const PeptideLandmarks lm = findPeptideLandmarks(molecule, *res, knownN, knownC);
                if (lm.cAlpha < 0) {
                    return fail(QStringLiteral("Cannot locate C-alpha on residue %1 (%2)").arg(rid).arg(tpl->symbol));
                }
                const int alphaIdx = (tpl->symbol == QLatin1String("P")) ? 4 : 1;
                const int expectCa = tpl->expectedCipByIndex.value(alphaIdx, kIndigoCipNone);
                if (cips.value(lm.cAlpha, kIndigoCipNone) != expectCa) {
                    return fail(QStringLiteral("CIP mismatch at C-alpha on residue %1 (%2): got %3 expected %4")
                                    .arg(rid).arg(tpl->symbol).arg(cips.value(lm.cAlpha, 0)).arg(expectCa));
                }
                if (tpl->expectedCipByIndex.contains(2)) {
                    const int expectCb = tpl->expectedCipByIndex.value(2);
                    if (lm.cBeta < 0 || cips.value(lm.cBeta, kIndigoCipNone) != expectCb) {
                        return fail(QStringLiteral("CIP mismatch at C-beta on residue %1 (%2): got %3 expected %4")
                                        .arg(rid).arg(tpl->symbol).arg(cips.value(lm.cBeta, 0)).arg(expectCb));
                    }
                }
            } else {
                const NucleotideLandmarks lm = findNucleotideLandmarks(molecule, *res);
                if (lm.c4Prime < 0 || lm.c1Prime < 0 || lm.c3Prime < 0) {
                    return fail(QStringLiteral("Cannot locate sugar ring stereocenters on residue %1 (%2)")
                                    .arg(rid).arg(tpl->symbol));
                }
                if (chain->polymerType == PolymerType::RNA && lm.c2Prime < 0) {
                    return fail(QStringLiteral("Cannot locate ribose C2' stereocenter on RNA nucleotide %1 (%2)")
                                    .arg(rid).arg(tpl->symbol));
                }
                if (cips.value(lm.c4Prime, kIndigoCipNone) != kIndigoCipR ||
                    cips.value(lm.c1Prime, kIndigoCipNone) != kIndigoCipR ||
                    cips.value(lm.c3Prime, kIndigoCipNone) != kIndigoCipS) {
                    return fail(QStringLiteral("Sugar CIP mismatch on nucleotide %1 (%2)").arg(rid).arg(tpl->symbol));
                }
                if (chain->polymerType == PolymerType::RNA &&
                    cips.value(lm.c2Prime, kIndigoCipNone) != kIndigoCipR) {
                    return fail(QStringLiteral("Ribose C2' CIP mismatch on RNA nucleotide %1 (%2)").arg(rid).arg(tpl->symbol));
                }
            }
        }
    }

    return true;
}

bool IndigoMonomerAdapter::validateConnection(const EditableMolecule& molecule,
                                              const ConnectionResult& result,
                                              const QString& fromSymbol, PolymerType fromType,
                                              const QString& toSymbol, PolymerType toType) const {
    Q_UNUSED(fromSymbol);
    Q_UNUSED(fromType);
    Q_UNUSED(toSymbol);
    Q_UNUSED(toType);
    if (!result.success || result.createdBondId == -1) return false;
    AtomId a = -1, b = -1;
    if (!molecule.bondEndpoints(result.createdBondId, a, b)) return false;
    return (a == result.fromAtomId && b == result.toAtomId) ||
           (a == result.toAtomId && b == result.fromAtomId);
}

// ========== Utility Methods ==========

AtomId IndigoMonomerAdapter::getAttachmentPointAtom(const EditableMolecule& molecule,
                                                    const QString& symbol,
                                                    PolymerType type,
                                                    int attachmentIndex,
                                                    const QMap<int, AtomId>& templateIndexToAtomId) const {
    Q_UNUSED(molecule);
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    if (!tpl || attachmentIndex < 0 || attachmentIndex >= tpl->attachmentPoints.size()) {
        return -1;
    }
    const int templateIndex = tpl->attachmentPoints[attachmentIndex];
    return templateIndexToAtomId.value(templateIndex, -1);
}

bool IndigoMonomerAdapter::hasModification(const QString& symbol, PolymerType type, const QString& modification) const {
    Q_UNUSED(symbol);
    Q_UNUSED(type);
    Q_UNUSED(modification);
    return false;
}

QString IndigoMonomerAdapter::getStereochemistry(const QString& symbol, PolymerType type) const {
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    return tpl ? tpl->stereochemistry : QString();
}

int IndigoMonomerAdapter::expectedHeavyAtomCount(const QString& symbol, PolymerType type) const {
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    return tpl ? tpl->atomLabels.size() : 0;
}

QString IndigoMonomerAdapter::atomLabelAtPosition(const QString& symbol, PolymerType type, int position) const {
    const MonomerTemplate* tpl = templateForSymbol(symbol, type);
    if (!tpl || position < 0 || position >= tpl->atomLabels.size()) return QString();
    return tpl->atomLabels[position];
}

// ========== Static Helper Methods ==========

QString IndigoMonomerAdapter::polymerTypeToString(PolymerType type) {
    switch (type) {
    case PolymerType::Peptide: return QStringLiteral("PEPTIDE");
    case PolymerType::DNA: return QStringLiteral("DNA");
    case PolymerType::RNA: return QStringLiteral("RNA");
    default: return QStringLiteral("UNKNOWN");
    }
}

QString IndigoMonomerAdapter::normalizePolymerTypeString(const QString& type) {
    const QString upper = type.toUpper();
    if (upper == QLatin1String("PEPTIDE") || upper == QLatin1String("PROTEIN")) return QStringLiteral("PEPTIDE");
    if (upper == QLatin1String("DNA")) return QStringLiteral("DNA");
    if (upper == QLatin1String("RNA")) return QStringLiteral("RNA");
    return type;
}

QString IndigoMonomerAdapter::normalizeMonomerSymbol(const QString& symbol) {
    return symbol.trimmed().toUpper();
}

bool IndigoMonomerAdapter::supportsModification(PolymerType type, const QString& modification) {
    Q_UNUSED(type);
    Q_UNUSED(modification);
    return false;
}

// ========== Private Methods ==========

QHash<QString, MonomerTemplate> IndigoMonomerAdapter::buildFullTemplateMap(PolymerType type) {
    QHash<QString, MonomerTemplate> map;
    const QList<MonomerTemplate>* templates = nullptr;
    const QList<MonomerTemplate>* ambiguous = nullptr;
    switch (type) {
    case PolymerType::Peptide:
        templates = &s_peptideTemplates;
        ambiguous = &s_ambiguousPeptideTemplates;
        break;
    case PolymerType::DNA:
        templates = &s_dnaTemplates;
        ambiguous = &s_ambiguousNucleotideTemplates;
        break;
    case PolymerType::RNA:
        templates = &s_rnaTemplates;
        ambiguous = &s_ambiguousNucleotideTemplates;
        break;
    default:
        templates = &s_peptideTemplates;
        ambiguous = &s_ambiguousPeptideTemplates;
        break;
    }

    for (const auto& tpl : *templates) {
        map[tpl.symbol.toUpper()] = tpl;
        if (!tpl.alias.isEmpty()) map[tpl.alias.toUpper()] = tpl;
        if (type == PolymerType::RNA && tpl.symbol.size() == 1) {
            map[QStringLiteral("R") + tpl.symbol.toUpper()] = tpl;
        }
    }
    for (const auto& tpl : *ambiguous) {
        map[tpl.symbol.toUpper()] = tpl;
        if (!tpl.alias.isEmpty()) map[tpl.alias.toUpper()] = tpl;
    }
    return map;
}

const QHash<QString, MonomerTemplate>& IndigoMonomerAdapter::getTemplateMap(PolymerType type) const {
    static const QHash<QString, MonomerTemplate> s_peptideMap = buildFullTemplateMap(PolymerType::Peptide);
    static const QHash<QString, MonomerTemplate> s_dnaMap = buildFullTemplateMap(PolymerType::DNA);
    static const QHash<QString, MonomerTemplate> s_rnaMap = buildFullTemplateMap(PolymerType::RNA);
    switch (type) {
    case PolymerType::Peptide: return s_peptideMap;
    case PolymerType::DNA: return s_dnaMap;
    case PolymerType::RNA: return s_rnaMap;
    default: return s_peptideMap;
    }
}

QString IndigoMonomerAdapter::monomerAlias(const QString& symbol, PolymerType type) {
    const QList<MonomerTemplate>* templates = nullptr;
    switch (type) {
    case PolymerType::Peptide: templates = &s_peptideTemplates; break;
    case PolymerType::DNA: templates = &s_dnaTemplates; break;
    case PolymerType::RNA: templates = &s_rnaTemplates; break;
    default: templates = &s_peptideTemplates; break;
    }

    const QString norm = symbol.trimmed();
    for (const MonomerTemplate& tmpl : *templates) {
        if (tmpl.symbol.compare(norm, Qt::CaseInsensitive) == 0 ||
            tmpl.alias.compare(norm, Qt::CaseInsensitive) == 0 ||
            (type == PolymerType::RNA && tmpl.symbol.size() == 1 &&
             (QStringLiteral("r") + tmpl.symbol).compare(norm, Qt::CaseInsensitive) == 0)) {
            return tmpl.alias;
        }
    }
    return QString();
}

QString polymerTypeToString(PolymerType type) {
    return IndigoMonomerAdapter::normalizePolymerTypeString(
        IndigoMonomerAdapter::polymerTypeToString(type));
}
