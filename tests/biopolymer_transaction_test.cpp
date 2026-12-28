// tests/biopolymer_transaction_test.cpp
#include "BiopolymerConnectionExtended.h"
#include "BiopolymerEditCommandWrapper.h"
#include "BiopolymerExportSession.h"
#include "BiopolymerModification.h"
#include "BiopolymerState.h"
#include "BiopolymerTerminal.h"
#include "BiopolymerTerminalCommands.h"
#include "DocumentState.h"
#include "EditableMolecule.h"
#include "IndigoMonomerAdapter.h"

#include <QHash>
#include <QPointF>
#include <QSet>
#include <QStringList>
#include <cmath>
#include <cstdio>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, name)                                                                \
    do {                                                                                 \
        if (cond) {                                                                      \
            ++g_pass;                                                                    \
            std::printf("[PASS] %s\n", name);                                            \
        } else {                                                                         \
            ++g_fail;                                                                    \
            std::printf("[FAIL] %s (line %d)\n", name, __LINE__);                        \
        }                                                                                \
    } while (0)

namespace {

QString chainSeq(const BiopolymerState& state, int chainId) {
    QString out;
    const BiopolymerChain* c = state.chain(chainId);
    if (!c) return out;
    for (int rid : c->residueIds) {
        const BiopolymerResidue* r = state.residue(rid);
        if (r) out += r->identity.symbol;
    }
    return out;
}

QHash<AtomId, QPointF> captureAtomCoords(const EditableMolecule& mol, const QList<AtomId>& ids) {
    QHash<AtomId, QPointF> out;
    for (AtomId aid : ids) {
        double x = 0.0, y = 0.0;
        if (mol.atomPos(aid, x, y)) out.insert(aid, QPointF(x, y));
    }
    return out;
}

bool coordsUnchanged(const EditableMolecule& mol, const QHash<AtomId, QPointF>& before) {
    for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
        double x = 0.0, y = 0.0;
        if (!mol.atomPos(it.key(), x, y)) return false;
        if (std::abs(x - it.value().x()) > 1e-9 || std::abs(y - it.value().y()) > 1e-9) return false;
    }
    return true;
}

bool allResidueAtomsIntact(const DocumentState& doc, int chainId) {
    const IndigoMonomerAdapter adapter;
    QString err;
    return adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), chainId, &err);
}

void test_insertUndoInsertHighWaterAllTypes() {
    std::printf("--- Test: insert -> undo -> insert HWM monotonicity (Peptide, DNA, RNA) ---\n");
    const struct TypedCase {
        const char* label;
        PolymerType type;
        QStringList init;
        QString ins;
        QString expect;
    } tcases[] = {
        {"Peptide HWM", PolymerType::Peptide, {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("D")}, QStringLiteral("G"), QStringLiteral("AGCD")},
        {"DNA HWM",     PolymerType::DNA,     {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("G")}, QStringLiteral("T"), QStringLiteral("ATCG")},
        {"RNA HWM",     PolymerType::RNA,     {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("G")}, QStringLiteral("U"), QStringLiteral("AUCG")},
    };

    for (const auto& tc : tcases) {
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState initBio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("C");
        const auto exp = adapter.expandChain(doc.molecule(), initBio, tc.type, tc.init, opts);
        CHECK(exp.success, tc.label);
        doc.setBiopolymerStateAuthoritative(initBio);

        const int cid = exp.chainId;
        const QList<int> baseResIds = doc.biopolymerResidueIdsInChain(cid);
        const QHash<AtomId, QPointF> baseCoords = captureAtomCoords(doc.molecule(), doc.molecule().atomIds());

        // First internal insert before residue #2
        const int r1 = doc.insertBiopolymerResidueBefore(cid, baseResIds[1], tc.ins);
        CHECK(r1 >= 0, "first insert returns valid ResidueId");
        CHECK(chainSeq(doc.biopolymerState(), cid) == tc.expect, "sequence matches after first insert");
        CHECK(allResidueAtomsIntact(doc, cid), "chain validates after first insert");
        const int hwmAfter1 = doc.biopolymerIdHighWater().nextResidueId;
        const int connHwm1 = doc.biopolymerIdHighWater().nextConnectionId;

        doc.undo();
        CHECK(doc.biopolymerResidueIdsInChain(cid) == baseResIds, "undo restores exact base ResidueIds");
        CHECK(coordsUnchanged(doc.molecule(), baseCoords), "undo restores exact coordinates");
        CHECK(doc.biopolymerIdHighWater().nextResidueId == hwmAfter1, "undo never lowers residue HWM");
        CHECK(doc.biopolymerIdHighWater().nextConnectionId == connHwm1, "undo never lowers connection HWM");

        // Second insert after undo MUST allocate strictly above HWM
        const int r2 = doc.insertBiopolymerResidueBefore(cid, baseResIds[1], tc.ins);
        CHECK(r2 >= hwmAfter1 && r2 != r1, "second insert after undo allocates fresh ResidueId above HWM");
        CHECK(allResidueAtomsIntact(doc, cid), "chain validates after second insert");

        doc.undo();
        doc.redo();
        CHECK(doc.biopolymerResidueIdsInChain(cid).contains(r2), "redo restores exact second ResidueId");
        CHECK(allResidueAtomsIntact(doc, cid), "chain validates after redo");
    }
}

void test_replaceResidueRangeFreshIds() {
    std::printf("--- Test: replaceResidue & replaceResidueRange allocate fresh IDs above HWM ---\n");
    // Peptide partial 1-for-1, 2-for-3, and full-chain
    {
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState initBio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("P");
        const auto exp = adapter.expandChain(
            doc.molecule(), initBio, PolymerType::Peptide,
            {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("D"), QStringLiteral("E")}, opts);
        CHECK(exp.success, "peptide ACDE setup");
        doc.setBiopolymerStateAuthoritative(initBio);

        const int cid = exp.chainId;
        const QList<int> origIds = doc.biopolymerResidueIdsInChain(cid);
        const QList<AtomId> keepAtoms = doc.biopolymerAtomsInResidue(origIds[0]) +
                                        doc.biopolymerAtomsInResidue(origIds[3]);
        const QHash<AtomId, QPointF> keepCoords = captureAtomCoords(doc.molecule(), keepAtoms);
        const int hwmBefore = doc.biopolymerIdHighWater().nextResidueId;

        // Replace internal range [2..3] ("CD") with 3 residues ("GSV")
        const QList<int> newIds = doc.replaceBiopolymerResidueRange(
            cid, 2, 3, {QStringLiteral("G"), QStringLiteral("S"), QStringLiteral("V")});
        CHECK(newIds.size() == 3, "replace 2-for-3 returns 3 new ResidueIds");
        bool allFresh = true;
        for (int nid : newIds) if (nid < hwmBefore) allFresh = false;
        CHECK(allFresh, "all replacement ResidueIds strictly above HWM");
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("AGSVE"), "sequence updated to AGSVE");
        CHECK(doc.biopolymerResidueIdsInChain(cid).first() == origIds[0] &&
                  doc.biopolymerResidueIdsInChain(cid).last() == origIds[3],
              "unaffected boundary ResidueIds preserved");
        CHECK(coordsUnchanged(doc.molecule(), keepCoords), "unaffected boundary atoms keep coords");
        CHECK(allResidueAtomsIntact(doc, cid), "AGSVE passes full CIP & bond validation");

        doc.undo();
        CHECK(doc.biopolymerResidueIdsInChain(cid) == origIds, "undo restores exact ACDE ResidueIds");
        CHECK(allResidueAtomsIntact(doc, cid), "undo ACDE validates");
        doc.redo();
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("AGSVE"), "redo restores AGSVE");
        CHECK(doc.biopolymerResidueIdsInChain(cid)[1] == newIds[0], "redo restores exact new ResidueIds");

        // Full-chain replace keeps chainId alive and allocates fresh ResidueIds
        const int hwmFull = doc.biopolymerIdHighWater().nextResidueId;
        const QList<int> fullIds = doc.replaceBiopolymerResidueRange(
            cid, 1, 5, {QStringLiteral("W"), QStringLiteral("Y")});
        CHECK(fullIds.size() == 2 && fullIds[0] >= hwmFull && fullIds[1] >= hwmFull,
              "full-chain replace allocates fresh ResidueIds above HWM");
        CHECK(doc.biopolymerChainIds() == QList<int>({cid}), "full-chain replace preserves chainId");
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("WY"), "full-chain sequence is WY");
        CHECK(allResidueAtomsIntact(doc, cid), "full-chain WY validates CIP & ownership");

        // Single replaceResidue helper
        const int oldW = fullIds[0];
        doc.replaceBiopolymerResidue(oldW, QStringLiteral("F"));
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("FY"), "replaceResidue updates W -> F");
        CHECK(doc.biopolymerResidueIdsInChain(cid)[0] != oldW, "replaceResidue allocates fresh ResidueId");
        CHECK(allResidueAtomsIntact(doc, cid), "FY validates CIP & ownership");
    }

    // DNA 5'-PO4 / 3'-PO4 full-chain replace preserves phosphates
    {
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState initBio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("D");
        opts.has5PrimePhosphate = true;
        opts.has3PrimePhosphate = true;
        const auto exp = adapter.expandChain(
            doc.molecule(), initBio, PolymerType::DNA,
            {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("G")}, opts);
        CHECK(exp.success, "DNA 5P/3P ACG setup");
        doc.setBiopolymerStateAuthoritative(initBio);

        const QList<int> newIds = doc.replaceBiopolymerResidueRange(
            exp.chainId, 1, 3, {QStringLiteral("T"), QStringLiteral("A")});
        CHECK(newIds.size() == 2, "DNA full-chain replace returns 2 fresh IDs");
        CHECK(doc.biopolymerState().getPhosphate5Prime(exp.chainId).name == QLatin1String("5'-PO4") &&
                  doc.biopolymerState().getPhosphate3Prime(exp.chainId).name == QLatin1String("3'-PO4"),
              "DNA full-chain replace preserves 5'-PO4 and 3'-PO4");
        CHECK(allResidueAtomsIntact(doc, exp.chainId), "DNA 5P/3P TA validates");
    }
}

void test_deleteResidueRangeSpliceCapAndDrop() {
    std::printf("--- Test: deleteResidueRange splice bond, end caps & drop empty chain ---\n");
    // Peptide: internal delete (splice), prefix delete (N-term), suffix delete (C-term), full delete (drop)
    {
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState initBio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("P");
        const auto exp = adapter.expandChain(
            doc.molecule(), initBio, PolymerType::Peptide,
            {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("D"), QStringLiteral("E"), QStringLiteral("F")},
            opts);
        CHECK(exp.success, "peptide ACDEF setup");
        doc.setBiopolymerStateAuthoritative(initBio);
        const int cid = exp.chainId;
        const QList<int> origIds = doc.biopolymerResidueIdsInChain(cid);

        // Internal delete [2..3] (CD) -> A-E real peptide splice bond
        doc.deleteBiopolymerResidueRange(cid, 2, 3);
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("AEF"), "internal delete gives AEF");
        const BondId splice = doc.biopolymerState().connectionBond(origIds[0], origIds[3]);
        AtomId ea = -1, eb = -1;
        CHECK(splice >= 0 && doc.molecule().bondEndpoints(splice, ea, eb), "real peptide splice bond exists");
        CHECK(allResidueAtomsIntact(doc, cid), "AEF validates after internal splice");

        // Prefix delete [1..1] (A) -> EF with updated N-term
        doc.deleteBiopolymerResidueRange(cid, 1, 1);
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("EF"), "prefix delete gives EF");
        CHECK(allResidueAtomsIntact(doc, cid), "EF validates after prefix delete");

        // Suffix delete [2..2] (F) -> E with capped COOH
        doc.deleteBiopolymerResidueRange(cid, 2, 2);
        CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("E"), "suffix delete gives E");
        CHECK(allResidueAtomsIntact(doc, cid), "E validates with capped COOH");

        // Delete remaining [1..1] -> removes all atoms and drops empty chain
        doc.deleteBiopolymerResidueRange(cid, 1, 1);
        CHECK(doc.biopolymerChainIds().isEmpty() && doc.molecule().atomCount() == 0,
              "deleting all residues drops empty chain and removes all atoms");

        // Undo 4x restores exact ACDEF IDs
        doc.undo(); doc.undo(); doc.undo(); doc.undo();
        CHECK(doc.biopolymerResidueIdsInChain(cid) == origIds, "4x undo restores exact ACDEF ResidueIds");
        CHECK(allResidueAtomsIntact(doc, cid), "restored ACDEF validates");
    }

    // DNA with 5'-OH and 3'-OH: prefix delete strips incoming P, internal splices, suffix keeps 3'-OH
    {
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState initBio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("D0");
        opts.has5PrimePhosphate = false;
        opts.has3PrimePhosphate = false;
        const auto exp = adapter.expandChain(
            doc.molecule(), initBio, PolymerType::DNA,
            {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("G"), QStringLiteral("T")}, opts);
        CHECK(exp.success, "DNA 5OH/3OH ACGT setup");
        doc.setBiopolymerStateAuthoritative(initBio);

        doc.deleteBiopolymerResidueRange(exp.chainId, 1, 1);
        CHECK(chainSeq(doc.biopolymerState(), exp.chainId) == QLatin1String("CGT"), "DNA prefix delete -> CGT");
        CHECK(allResidueAtomsIntact(doc, exp.chainId), "DNA 5'-OH CGT validates");

        doc.deleteBiopolymerResidueRange(exp.chainId, 2, 2);
        CHECK(chainSeq(doc.biopolymerState(), exp.chainId) == QLatin1String("CT"), "DNA internal delete -> CT");
        CHECK(allResidueAtomsIntact(doc, exp.chainId), "DNA CT validates with real phosphodiester splice");

        doc.deleteBiopolymerResidueRange(exp.chainId, 2, 2);
        CHECK(chainSeq(doc.biopolymerState(), exp.chainId) == QLatin1String("C"), "DNA suffix delete -> C");
        CHECK(allResidueAtomsIntact(doc, exp.chainId), "DNA 3'-OH C validates");
    }

    // RNA with 5'-PO4 and 3'-PO4: prefix delete caps 5'-PO4, suffix attaches 3'-PO4
    {
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState initBio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("R1");
        opts.has5PrimePhosphate = true;
        opts.has3PrimePhosphate = true;
        const auto exp = adapter.expandChain(
            doc.molecule(), initBio, PolymerType::RNA,
            {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("G")}, opts);
        CHECK(exp.success, "RNA 5P/3P ACG setup");
        doc.setBiopolymerStateAuthoritative(initBio);

        doc.deleteBiopolymerResidueRange(exp.chainId, 1, 1);
        CHECK(chainSeq(doc.biopolymerState(), exp.chainId) == QLatin1String("CG"), "RNA 5'-PO4 prefix delete -> CG");
        CHECK(allResidueAtomsIntact(doc, exp.chainId), "RNA 5'-PO4/3'-PO4 CG validates");

        doc.deleteBiopolymerResidueRange(exp.chainId, 2, 2);
        CHECK(chainSeq(doc.biopolymerState(), exp.chainId) == QLatin1String("C"), "RNA 3'-PO4 suffix delete -> C");
        CHECK(allResidueAtomsIntact(doc, exp.chainId), "RNA 5'-PO4/3'-PO4 C validates");
    }
}

void test_chainLifecycleUndoRedoAndArtworkPreserved() {
    std::printf("--- Test: addChain -> addResidue -> removeChain -> undo x2 -> redo x2 ---\n");
    DocumentState doc;
    // Unrelated canvas artwork (benzene + styled text) must survive all chain ops.
    doc.molecule().addBenzeneRing(-10.0, 0.0);
    doc.addText(QStringLiteral("Note"), -10.0, 5.0, false, false);
    const int baseAtoms = doc.molecule().atomCount();

    const int cid = doc.addBiopolymerChain(QStringLiteral("ChainX"), PolymerType::Peptide);
    CHECK(cid >= 1, "addBiopolymerChain returns valid ID");
    const int rid = doc.addBiopolymerResidue(cid, QStringLiteral("A"));
    CHECK(rid >= 1 && allResidueAtomsIntact(doc, cid), "addBiopolymerResidue populates empty chain");
    doc.renameBiopolymerChain(cid, QStringLiteral("ChainY"));
    CHECK(doc.biopolymerChain(cid)->name == QLatin1String("ChainY"), "renameBiopolymerChain updates name");

    doc.removeBiopolymerChain(cid);
    CHECK(doc.biopolymerChainIds().isEmpty() && doc.molecule().atomCount() == baseAtoms,
          "removeBiopolymerChain drops chain and preserves benzene artwork");
    CHECK(doc.molecule().textAnnotationCount() == 1, "removeBiopolymerChain preserves text annotation");

    doc.undo(); // undo remove
    CHECK(doc.biopolymerChainIds() == QList<int>({cid}) &&
              doc.biopolymerResidueIdsInChain(cid) == QList<int>({rid}),
          "undo remove restores exact chain and residue IDs");
    doc.undo(); // undo rename
    CHECK(doc.biopolymerChain(cid)->name == QLatin1String("ChainX"), "undo rename restores ChainX");
    doc.undo(); // undo addResidue
    CHECK(doc.biopolymerResidueIdsInChain(cid).isEmpty() && doc.molecule().atomCount() == baseAtoms,
          "undo addResidue clears chain atoms and keeps benzene");
    doc.undo(); // undo addChain
    CHECK(doc.biopolymerChainIds().isEmpty(), "undo addChain removes chain");

    doc.redo(); // redo addChain
    doc.redo(); // redo addResidue
    CHECK(doc.biopolymerChainIds() == QList<int>({cid}) &&
              doc.biopolymerResidueIdsInChain(cid) == QList<int>({rid}),
          "redo x2 restores exact chain and residue IDs");
    doc.redo(); // redo rename
    doc.redo(); // redo remove
    CHECK(doc.biopolymerChainIds().isEmpty() && doc.molecule().atomCount() == baseAtoms,
          "redo remove removes chain again and keeps artwork");
}

void test_failedOpsTokensQuarantineAndExportGuards() {
    std::printf("--- Test: failed ops no-op, edit tokens, M6 quarantine & min export guards ---\n");
    DocumentState doc;
    const IndigoMonomerAdapter adapter;
    BiopolymerState initBio;
    ChainExpansionOptions opts;
    opts.chainName = QStringLiteral("A");
    const auto exp = adapter.expandChain(
        doc.molecule(), initBio, PolymerType::Peptide,
        {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("D")}, opts);
    doc.setBiopolymerStateAuthoritative(initBio);
    doc.clearHistory();
    doc.markClean();

    const quint64 editRev0 = doc.editRevision();
    const quint64 chemRev0 = doc.chemistryRevision();
    const int cid = exp.chainId;
    const QList<int> rids = doc.biopolymerResidueIdsInChain(cid);

    // 1. Failed / ambiguous / out-of-range operations push zero history & dirty state
    CHECK(doc.insertBiopolymerResidueBefore(cid, rids[1], QStringLiteral("X")) == -1, "ambiguous X insert refused");
    CHECK(doc.replaceBiopolymerResidueRange(cid, 1, 99, {QStringLiteral("G")}).isEmpty(), "out-of-range replace refused");
    doc.deleteBiopolymerResidueRange(cid, 2, 1);
    CHECK(!doc.isDirty() && doc.editRevision() == editRev0 && doc.chemistryRevision() == chemRev0 && !doc.canUndo(),
          "failed ops leave dirty, revisions, and undo stack untouched");

    // 2. Shared preview/commit token rejects stale commits
    BiopolymerStateMutator mut(doc);
    const BiopolymerEditPreview prev = mut.previewInsertResidue(cid, 2, QStringLiteral("G"));
    CHECK(prev.valid && prev.netResidueDelta == 1, "previewInsertResidue valid");
    // Intervening edit invalidates token
    doc.renameBiopolymerChain(cid, QStringLiteral("A2"));
    const auto staleRes = mut.commitInsertResidue(prev.token, cid, 2, QStringLiteral("G"));
    CHECK(!staleRes.first.execute && staleRes.second == -1, "stale preview token rejected");

    const BiopolymerEditPreview prev2 = mut.previewDeleteResidueRange(cid, 2, 2);
    CHECK(prev2.valid, "fresh previewDeleteResidueRange valid");
    EditCommand okCmd = mut.commitDeleteResidueRange(prev2.token, cid, 2, 2);
    CHECK(static_cast<bool>(okCmd.execute), "fresh token commit succeeds");
    doc.executeCommand(std::move(okCmd));
    CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("AD"), "committed delete produced AD");
    doc.undo();
    CHECK(chainSeq(doc.biopolymerState(), cid) == QLatin1String("ACD"), "undo restored ACD");

    // 3. M6 quarantine: wrapper rejects all M6 commands; addDisulfideBond returns false
    {
        EditCommand c1 = BiopolymerEditCommandWrapper::wrap(
            new AddTerminalCommand(cid, TerminalType::Acetyl, TerminalPosition::First), doc);
        EditCommand c2 = BiopolymerEditCommandWrapper::wrap(
            new AddModificationCommand(rids[0], ModificationType::Phosphorylation, QStringLiteral("P")), doc);
        EditCommand c3 = BiopolymerEditCommandWrapper::wrap(
            new AddDisulfideBondCommand(rids[1], rids[1] + 1, 1), doc);
        EditCommand c4 = BiopolymerEditCommandWrapper::wrap(
            new AddInterchainConnectionCommand(cid, rids[0], cid + 1, rids[1], 1), doc);
        CHECK(!c1.execute && !c2.execute && !c3.execute && !c4.execute,
              "BiopolymerEditCommandWrapper::wrap quarantines all M6 commands");

        ModificationManager modMgr(doc.biopolymerState());
        CHECK(!modMgr.addDisulfideBond(rids[1], rids[1]), "ModificationManager::addDisulfideBond quarantined");
    }

    // 4. Editing blocked on invalidated residue/chain and on chain with M6 modification
    {
        DocumentState invDoc;
        BiopolymerState bio;
        const auto e = adapter.expandChain(invDoc.molecule(), bio, PolymerType::Peptide,
                                           {QStringLiteral("A"), QStringLiteral("G")}, opts);
        bio.invalidateResidue(e.residueIds[0], QStringLiteral("test invalid"));
        invDoc.setBiopolymerStateAuthoritative(bio);
        invDoc.clearHistory();
        invDoc.markClean();
        CHECK(invDoc.addBiopolymerResidue(e.chainId, QStringLiteral("V")) == -1,
              "insert blocked on invalidated residue/chain");
        CHECK(!invDoc.isDirty() && !invDoc.canUndo(), "blocked invalid edit leaves doc clean");

        // Minimum export guards: invalid map blocked across all formats
        BiopolymerExportSession expSess(invDoc.biopolymerState());
        CHECK(!expSess.assessCapability(ExportFormat::Fasta).canExport() &&
                  expSess.assessCapability(ExportFormat::Fasta).statusMessage == QLatin1String("Unsupported"),
              "export guard blocks invalidated map as Unsupported");
    }
    {
        DocumentState modDoc;
        BiopolymerState bio;
        const auto e = adapter.expandChain(modDoc.molecule(), bio, PolymerType::Peptide,
                                           {QStringLiteral("S"), QStringLiteral("G")}, opts);
        BiopolymerModification m;
        m.modificationId = bio.allocateModificationId();
        m.residueId = e.residueIds[0];
        m.type = ModificationType::Phosphorylation;
        m.name = QStringLiteral("Phospho");
        bio.addModification(m);
        modDoc.setBiopolymerStateAuthoritative(bio);
        CHECK(modDoc.replaceBiopolymerResidueRange(e.chainId, 1, 1, {QStringLiteral("A")}).isEmpty(),
              "edit blocked on chain with M6 modification");
    }

    // 4b. setResidueAtoms must reject dropping an atom that is a connection bond endpoint
    {
        DocumentState connDoc;
        BiopolymerState bio;
        const auto e = adapter.expandChain(connDoc.molecule(), bio, PolymerType::Peptide,
                                           {QStringLiteral("A"), QStringLiteral("G")}, opts);
        connDoc.setBiopolymerStateAuthoritative(bio);
        connDoc.clearHistory();
        connDoc.markClean();
        const int r0 = e.residueIds[0];
        const int r1 = e.residueIds[1];
        const BondId bondId = connDoc.biopolymerState().connectionBond(r0, r1);
        AtomId ea = -1, eb = -1;
        CHECK(bondId >= 0 && connDoc.molecule().bondEndpoints(bondId, ea, eb),
              "peptide connection bond exists before setResidueAtoms test");
        const QList<AtomId> origAtoms = connDoc.biopolymerState().atomsOwnedByResidue(r0);
        QList<AtomId> withoutEndpoint = origAtoms;
        withoutEndpoint.removeAll(ea);
        withoutEndpoint.removeAll(eb);
        CHECK(withoutEndpoint.size() < origAtoms.size(), "removed peptide bond endpoint from candidate atoms");
        connDoc.setBiopolymerResidueAtoms(r0, withoutEndpoint);
        CHECK(connDoc.biopolymerState().atomsOwnedByResidue(r0) == origAtoms,
              "setResidueAtoms rejects omitting connection bond endpoint");
        CHECK(!connDoc.isDirty() && !connDoc.canUndo(),
              "rejected setResidueAtoms leaves doc clean with no undo entry");
        CHECK(connDoc.biopolymerState().validateChain(e.chainId).isValid,
              "chain remains valid after rejected setResidueAtoms");

        // Partial atom subset on standalone residue must also be rejected by setResidueAtoms and addResidue
        DocumentState standaloneDoc;
        const int scid = standaloneDoc.addBiopolymerChain(QStringLiteral("S"), PolymerType::Peptide);
        const int srid = standaloneDoc.addBiopolymerResidue(scid, QStringLiteral("A"));
        const QList<AtomId> fullAla = standaloneDoc.biopolymerState().atomsOwnedByResidue(srid);
        CHECK(srid >= 0 && fullAla.size() > 1, "standalone alanine expanded with multiple heavy atoms");
        standaloneDoc.setBiopolymerResidueAtoms(srid, {fullAla.first()});
        CHECK(standaloneDoc.biopolymerState().atomsOwnedByResidue(srid) == fullAla,
              "setResidueAtoms rejects partial 1-atom set on standalone alanine");
        standaloneDoc.setBiopolymerResidueAtoms(srid, {});
        CHECK(standaloneDoc.biopolymerState().atomsOwnedByResidue(srid) == fullAla,
              "setResidueAtoms rejects empty atom set on standalone alanine");
        const AtomId strayC = standaloneDoc.molecule().addAtom("C", 30.0, 30.0);
        BiopolymerStateMutator mutator(standaloneDoc);
        const auto [badCmd, badRid] = mutator.addResidue(scid, QStringLiteral("A"), {strayC});
        CHECK(badRid == -1 && !badCmd.execute, "addResidue rejects partial 1-carbon atom set for alanine");
    }

    // 5. Export guards: multi-chain Sequence blocked (Unsupported), valid single chain succeeds (Success)
    {
        BiopolymerExportSession singleSess(doc.biopolymerState());
        CHECK(singleSess.assessCapability(ExportFormat::Sequence).canExport() &&
                  singleSess.assessCapability(ExportFormat::Sequence).statusMessage == QLatin1String("Success"),
              "single valid chain Sequence export returns Success");

        EditableMolecule multiMol;
        BiopolymerState multi;
        ChainExpansionOptions opts1;
        opts1.chainName = QStringLiteral("A");
        ChainExpansionOptions opts2;
        opts2.chainName = QStringLiteral("B");
        opts2.centerX = 25.0;
        CHECK(adapter.expandChain(multiMol, multi, PolymerType::Peptide, {QStringLiteral("A"), QStringLiteral("C")}, opts1).success &&
                  adapter.expandChain(multiMol, multi, PolymerType::Peptide, {QStringLiteral("G"), QStringLiteral("V")}, opts2).success,
              "multi-chain export setup succeeds");
        BiopolymerExportSession multiSess(multi);
        CHECK(!multiSess.assessCapability(ExportFormat::Sequence).canExport() &&
                  multiSess.assessCapability(ExportFormat::Sequence).statusMessage == QLatin1String("Unsupported"),
              "multi-chain Sequence export blocked as Unsupported");
        CHECK(multiSess.assessCapability(ExportFormat::Fasta).canExport() &&
                  multiSess.assessCapability(ExportFormat::Fasta).statusMessage == QLatin1String("Success"),
              "multi-chain FASTA export returns Success");
    }
    {
        // Reject disconnected supplied-atom append to a non-empty chain.
        DocumentState doc;
        const IndigoMonomerAdapter adapter;
        BiopolymerState bio;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("A");
        const ChainExpansionResult exp = adapter.expandChain(
            doc.molecule(), bio, PolymerType::Peptide, {QStringLiteral("G")}, opts);
        CHECK(exp.success, "disconnected append setup chain expands");
        doc.setBiopolymerStateAuthoritative(bio);
        const int chainId = doc.biopolymerState().chainIds().first();
        // Expand a standalone glycine disconnected from the existing chain.
        const ExpansionResult iso = adapter.expandMonomer(
            doc.molecule(), QStringLiteral("G"), PolymerType::Peptide, 20.0, 0.0, false, 1.5);
        CHECK(iso.success, "disconnected append standalone glycine expands");
        BiopolymerStateMutator mutator(doc);
        const auto [cmd, newRid] = mutator.addResidue(chainId, QStringLiteral("G"), iso.createdAtomIds);
        CHECK(newRid < 0 && !cmd.execute,
              "addResidue with disconnected supplied atomIds rejected for non-empty chain");
    }
}

} // namespace

int main() {
    std::printf("Running BiopolymerTransaction tests...\n");
    test_insertUndoInsertHighWaterAllTypes();
    test_replaceResidueRangeFreshIds();
    test_deleteResidueRangeSpliceCapAndDrop();
    test_chainLifecycleUndoRedoAndArtworkPreserved();
    test_failedOpsTokensQuarantineAndExportGuards();
    std::printf("Summary: %d passed, %d failed.\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
