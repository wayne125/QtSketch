// tests/biopolymer_adapter_test.cpp
#include <QtTest/QtTest>
#include <QJsonObject>
#include <QSet>
#include <QHash>
#include <QPointF>
#include <cmath>
#include <memory>

#include "IndigoMonomerAdapter.h"
#include "BiopolymerState.h"
#include "DocumentState.h"
#include "EditableMolecule.h"
#include "ProjectFile.h"
#include "DrawingStyle.h"
#include "PageSettings.h"

namespace {

QStringList splitSymbols(const QString& seq) {
    QStringList out;
    out.reserve(seq.size());
    for (QChar c : seq) out.append(QString(c));
    return out;
}

QSet<AtomId> allOwnedAtoms(const BiopolymerState& state) {
    QSet<AtomId> out;
    for (int cid : state.chainIds()) {
        const BiopolymerChain* ch = state.chain(cid);
        if (!ch) continue;
        for (int rid : ch->residueIds) {
            const BiopolymerResidue* r = state.residue(rid);
            if (!r) continue;
            for (AtomId aid : r->ownedAtomIds) out.insert(aid);
        }
    }
    return out;
}

bool atomExists(const EditableMolecule& mol, AtomId id) {
    double x = 0.0, y = 0.0;
    return id >= 0 && mol.atomPos(id, x, y);
}

int countElement(const EditableMolecule& mol, const QList<AtomId>& ids, const QString& el) {
    int count = 0;
    for (AtomId id : ids) {
        if (mol.atomSymbol(id) == el) ++count;
    }
    return count;
}

QHash<AtomId, QPointF> captureAtomCoords(const EditableMolecule& mol, const QList<AtomId>& ids) {
    QHash<AtomId, QPointF> out;
    for (AtomId id : ids) {
        double x = 0.0, y = 0.0;
        if (mol.atomPos(id, x, y)) {
            out.insert(id, QPointF(x, y));
        }
    }
    return out;
}

} // namespace

class BiopolymerAdapterTest : public QObject {
    Q_OBJECT

private slots:
    void testAll20PeptidesStandaloneAnd20MerChain() {
        const IndigoMonomerAdapter adapter;
        const QString seq20 = QStringLiteral("ACDEFGHIKLMNPQRSTVWY");

        // Standalone expansion of all 20 L-amino acids
        for (const QString& sym : splitSymbols(seq20)) {
            EditableMolecule mol;
            const ExpansionResult res = adapter.expandMonomer(mol, sym, PolymerType::Peptide, 0.0, 0.0);
            QVERIFY2(res.success, qPrintable(QStringLiteral("Failed %1: %2").arg(sym, res.errorMessage)));
            QVERIFY(adapter.validateExpansion(mol, res, sym, PolymerType::Peptide));
            QCOMPARE(res.createdAtomIds.size(), mol.atomCount());
            QVERIFY(res.r1AtomId >= 0);
            QVERIFY(res.r2AtomId >= 0);
        }

        // Single 20-mer chain expansion
        EditableMolecule chainMol;
        BiopolymerState state;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("P20");
        opts.bondLength = 1.5;
        const ChainExpansionResult chainRes = adapter.expandChain(chainMol, state, PolymerType::Peptide, splitSymbols(seq20), opts);
        QVERIFY2(chainRes.success, qPrintable(chainRes.errorMessage));
        QCOMPARE(chainRes.residueIds.size(), 20);
        QCOMPARE(allOwnedAtoms(state).size(), chainMol.atomCount());
        QCOMPARE(state.allConnections().size(), 19);

        QString err;
        QVERIFY2(adapter.validateChainExpansion(chainMol, state, chainRes.chainId, &err), qPrintable(err));
    }

    void testAll4DnaStandaloneAnd4MerChain() {
        const IndigoMonomerAdapter adapter;
        const QString seq = QStringLiteral("ACGT");

        // Standalone 5'-OH nucleosides (no phosphorus atom)
        for (const QString& sym : splitSymbols(seq)) {
            EditableMolecule mol;
            const ExpansionResult res = adapter.expandMonomer(mol, sym, PolymerType::DNA, 0.0, 0.0, false);
            QVERIFY2(res.success, qPrintable(QStringLiteral("Failed DNA %1: %2").arg(sym, res.errorMessage)));
            QVERIFY(adapter.validateExpansion(mol, res, sym, PolymerType::DNA));
            QCOMPARE(countElement(mol, res.createdAtomIds, QStringLiteral("P")), 0);
            const int expectedDnaO = (sym == QLatin1String("A")) ? 3 : ((sym == QLatin1String("T")) ? 5 : 4);
            QCOMPARE(countElement(mol, res.createdAtomIds, QStringLiteral("O")), expectedDnaO);
            QVERIFY(res.o5PrimeAtomId >= 0);
            QVERIFY(res.r2AtomId >= 0);
        }

        // 4-mer with default 5'-OH
        {
            EditableMolecule mol;
            BiopolymerState state;
            ChainExpansionOptions opts;
            opts.chainName = QStringLiteral("D4");
            opts.has5PrimePhosphate = false;
            const ChainExpansionResult res = adapter.expandChain(mol, state, PolymerType::DNA, splitSymbols(seq), opts);
            QVERIFY2(res.success, qPrintable(res.errorMessage));
            QCOMPARE(allOwnedAtoms(state).size(), mol.atomCount());
            QCOMPARE(state.allConnections().size(), 3);
            QCOMPARE(countElement(mol, mol.atomIds(), QStringLiteral("P")), 3);
            QCOMPARE(state.getPhosphate5Prime(res.chainId).name, QStringLiteral("5'-OH"));
            QCOMPARE(state.getPhosphate3Prime(res.chainId).name, QStringLiteral("3'-OH"));
            QString err;
            QVERIFY2(adapter.validateChainExpansion(mol, state, res.chainId, &err), qPrintable(err));
        }

        // 4-mer with explicit 5'-PO4
        {
            EditableMolecule mol;
            BiopolymerState state;
            ChainExpansionOptions opts;
            opts.chainName = QStringLiteral("D4P");
            opts.has5PrimePhosphate = true;
            const ChainExpansionResult res = adapter.expandChain(mol, state, PolymerType::DNA, splitSymbols(seq), opts);
            QVERIFY2(res.success, qPrintable(res.errorMessage));
            QCOMPARE(allOwnedAtoms(state).size(), mol.atomCount());
            QCOMPARE(countElement(mol, mol.atomIds(), QStringLiteral("P")), 4);
            QCOMPARE(state.getPhosphate5Prime(res.chainId).name, QStringLiteral("5'-PO4"));
            QString err;
            QVERIFY2(adapter.validateChainExpansion(mol, state, res.chainId, &err), qPrintable(err));
        }
    }

    void testAll4RnaStandaloneAnd4MerChain() {
        const IndigoMonomerAdapter adapter;
        const QString seq = QStringLiteral("ACGU");

        for (const QString& sym : splitSymbols(seq)) {
            EditableMolecule mol;
            const ExpansionResult res = adapter.expandMonomer(mol, sym, PolymerType::RNA, 0.0, 0.0, false);
            QVERIFY2(res.success, qPrintable(QStringLiteral("Failed RNA %1: %2").arg(sym, res.errorMessage)));
            QVERIFY(adapter.validateExpansion(mol, res, sym, PolymerType::RNA));
            QCOMPARE(countElement(mol, res.createdAtomIds, QStringLiteral("P")), 0);
        }

        EditableMolecule mol;
        BiopolymerState state;
        ChainExpansionOptions opts;
        opts.chainName = QStringLiteral("R4");
        opts.has5PrimePhosphate = false;
        const ChainExpansionResult res = adapter.expandChain(mol, state, PolymerType::RNA, splitSymbols(seq), opts);
        QVERIFY2(res.success, qPrintable(res.errorMessage));
        QCOMPARE(allOwnedAtoms(state).size(), mol.atomCount());
        QCOMPARE(state.allConnections().size(), 3);
        QCOMPARE(countElement(mol, mol.atomIds(), QStringLiteral("P")), 3);
        QString err;
        QVERIFY2(adapter.validateChainExpansion(mol, state, res.chainId, &err), qPrintable(err));
    }

    void testSymbolCollisionPeptideVsDnaVsRna() {
        const IndigoMonomerAdapter adapter;
        const QStringList shared = {QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("G")};

        {
            EditableMolecule mol;
            BiopolymerState state;
            const auto res = adapter.expandChain(mol, state, PolymerType::Peptide, shared);
            QVERIFY2(res.success, qPrintable(res.errorMessage));
            QCOMPARE(countElement(mol, mol.atomIds(), QStringLiteral("P")), 0);
            QCOMPARE(state.residue(res.residueIds[0])->identity.alias, QStringLiteral("Ala"));
            QCOMPARE(state.residue(res.residueIds[1])->identity.alias, QStringLiteral("Cys"));
            QCOMPARE(state.residue(res.residueIds[2])->identity.alias, QStringLiteral("Gly"));
        }
        {
            EditableMolecule mol;
            BiopolymerState state;
            const auto res = adapter.expandChain(mol, state, PolymerType::DNA, shared);
            QVERIFY2(res.success, qPrintable(res.errorMessage));
            QCOMPARE(countElement(mol, mol.atomIds(), QStringLiteral("P")), 2);
            QCOMPARE(state.residue(res.residueIds[0])->identity.alias, QStringLiteral("dA"));
            QCOMPARE(state.residue(res.residueIds[1])->identity.alias, QStringLiteral("dC"));
            QCOMPARE(state.residue(res.residueIds[2])->identity.alias, QStringLiteral("dG"));
        }
        {
            EditableMolecule mol;
            BiopolymerState state;
            const auto res = adapter.expandChain(mol, state, PolymerType::RNA, shared);
            QVERIFY2(res.success, qPrintable(res.errorMessage));
            QCOMPARE(countElement(mol, mol.atomIds(), QStringLiteral("P")), 2);
            QCOMPARE(state.residue(res.residueIds[0])->identity.alias, QStringLiteral("A"));
            QCOMPARE(state.residue(res.residueIds[1])->identity.alias, QStringLiteral("C"));
            QCOMPARE(state.residue(res.residueIds[2])->identity.alias, QStringLiteral("G"));
        }

        // Cross-type rejection: T invalid for RNA, U invalid for DNA
        {
            EditableMolecule mol;
            QVERIFY(!adapter.expandMonomer(mol, QStringLiteral("T"), PolymerType::RNA, 0.0, 0.0).success);
            QVERIFY(!adapter.expandMonomer(mol, QStringLiteral("U"), PolymerType::DNA, 0.0, 0.0).success);
        }
    }

    void testAmbiguityAndInvalidSymbolsBlockedPreIndigo() {
        const IndigoMonomerAdapter adapter;
        EditableMolecule mol;
        const QList<AtomId> benzene = mol.addBenzeneRing(10.0, 10.0);
        const int baseAtoms = mol.atomCount();
        const int baseBonds = mol.bondCount();
        QCOMPARE(baseAtoms, 6);
        QCOMPARE(baseBonds, 6);

        const QStringList pepAmbig = {QStringLiteral("X"), QStringLiteral("B"), QStringLiteral("Z"), QStringLiteral("J")};
        for (const QString& sym : pepAmbig) {
            BiopolymerState state;
            QVERIFY(!adapter.expandMonomer(mol, sym, PolymerType::Peptide, 0.0, 0.0).success);
            QVERIFY(!adapter.expandChain(mol, state, PolymerType::Peptide, {QStringLiteral("A"), sym}).success);
            QVERIFY(!state.hasBiopolymerData());
        }

        const QStringList nucAmbig = {QStringLiteral("N"), QStringLiteral("R"), QStringLiteral("Y"),
                                      QStringLiteral("S"), QStringLiteral("W"), QStringLiteral("K"),
                                      QStringLiteral("M"), QStringLiteral("B"), QStringLiteral("D"),
                                      QStringLiteral("H"), QStringLiteral("V")};
        for (const QString& sym : nucAmbig) {
            BiopolymerState state;
            QVERIFY(!adapter.expandMonomer(mol, sym, PolymerType::DNA, 0.0, 0.0).success);
            QVERIFY(!adapter.expandMonomer(mol, sym, PolymerType::RNA, 0.0, 0.0).success);
            QVERIFY(!adapter.expandChain(mol, state, PolymerType::DNA, {QStringLiteral("A"), sym}).success);
            QVERIFY(!adapter.expandChain(mol, state, PolymerType::RNA, {QStringLiteral("A"), sym}).success);
            QVERIFY(!state.hasBiopolymerData());
        }

        QCOMPARE(mol.atomCount(), baseAtoms);
        QCOMPARE(mol.bondCount(), baseBonds);
        for (AtomId id : benzene) QVERIFY(atomExists(mol, id));
    }

    void testInternalInsertPreservesIdsCoordsAndUndoRedo() {
        const IndigoMonomerAdapter adapter;

        // 1. Peptide: benzene + "AC" -> internal insert "V" at pos 2 ("AVC")
        {
            DocumentState doc;
            const QList<AtomId> benzene = doc.molecule().addBenzeneRing(20.0, 20.0);
            ChainExpansionOptions opts;
            opts.chainName = QStringLiteral("A");
            const ChainExpansionResult init = adapter.expandChain(
                doc.molecule(), doc.biopolymerState(), PolymerType::Peptide, {QStringLiteral("A"), QStringLiteral("C")}, opts);
            QVERIFY2(init.success, qPrintable(init.errorMessage));

            const QList<AtomId> preAtoms = doc.molecule().atomIds();
            const QHash<AtomId, QPointF> preCoords = captureAtomCoords(doc.molecule(), preAtoms);
            auto beforeMol = std::make_shared<MoleculeSnapshot>(doc.molecule().snapshot());
            const BiopolymerState beforeBio(doc.biopolymerState());

            const ChainExpansionResult ins = adapter.insertResidueInChain(
                doc.molecule(), doc.biopolymerState(), init.chainId, 2, QStringLiteral("V"));
            QVERIFY2(ins.success, qPrintable(ins.errorMessage));
            const QList<int> afterResIds = doc.biopolymerState().residueIdsInChain(init.chainId);
            QCOMPARE(afterResIds.size(), 3);
            QCOMPARE(afterResIds[0], init.residueIds[0]);
            QCOMPARE(afterResIds[2], init.residueIds[1]);

            // Every surviving pre-existing atom (including benzene) keeps exact ID and coords.
            for (AtomId aid : preAtoms) {
                if (!atomExists(doc.molecule(), aid)) continue;
                double x = 0.0, y = 0.0;
                QVERIFY(doc.molecule().atomPos(aid, x, y));
                const QPointF oldP = preCoords.value(aid);
                QVERIFY(std::abs(x - oldP.x()) < 1e-9);
                QVERIFY(std::abs(y - oldP.y()) < 1e-9);
            }
            for (AtomId aid : benzene) QVERIFY(atomExists(doc.molecule(), aid));

            auto afterMol = std::make_shared<MoleculeSnapshot>(doc.molecule().snapshot());
            const BiopolymerState afterBio(doc.biopolymerState());

            // Restore before state and commit through DocumentState undo/redo.
            doc.molecule().restore(*beforeMol);
            doc.biopolymerState() = beforeBio;

            EditCommand cmd;
            cmd.biopolymerAuthoritative = true;
            cmd.execute = [&doc, afterMol, afterBio]() {
                doc.molecule().restore(*afterMol);
                doc.setBiopolymerStateAuthoritative(afterBio);
            };
            cmd.invert = [&doc, beforeMol, beforeBio]() {
                doc.molecule().restore(*beforeMol);
                doc.setBiopolymerStateAuthoritative(beforeBio);
            };
            doc.executeCommand(std::move(cmd));

            QCOMPARE(doc.biopolymerState().residueIdsInChain(init.chainId), afterResIds);
            doc.undo();
            QCOMPARE(doc.biopolymerState().residueIdsInChain(init.chainId), init.residueIds);
            QString err;
            QVERIFY2(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), init.chainId, &err), qPrintable(err));
            doc.redo();
            QCOMPARE(doc.biopolymerState().residueIdsInChain(init.chainId), afterResIds);
            QVERIFY2(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), init.chainId, &err), qPrintable(err));
        }

        // 2. DNA: "CT" -> prepend "A" at pos 1 ("ACT") -> internal insert "G" at pos 3 ("ACGT")
        {
            EditableMolecule mol;
            BiopolymerState state;
            ChainExpansionOptions opts;
            opts.chainName = QStringLiteral("D");
            opts.has5PrimePhosphate = false;
            const ChainExpansionResult init = adapter.expandChain(
                mol, state, PolymerType::DNA, {QStringLiteral("C"), QStringLiteral("T")}, opts);
            QVERIFY2(init.success, qPrintable(init.errorMessage));

            const QList<AtomId> preAtoms1 = mol.atomIds();
            const QHash<AtomId, QPointF> preCoords1 = captureAtomCoords(mol, preAtoms1);
            const ChainExpansionResult prep = adapter.insertResidueInChain(
                mol, state, init.chainId, 1, QStringLiteral("A"));
            QVERIFY2(prep.success, qPrintable(prep.errorMessage));
            for (AtomId aid : preAtoms1) {
                QVERIFY(atomExists(mol, aid));
                double x = 0.0, y = 0.0;
                QVERIFY(mol.atomPos(aid, x, y));
                QVERIFY(std::abs(x - preCoords1[aid].x()) < 1e-9);
                QVERIFY(std::abs(y - preCoords1[aid].y()) < 1e-9);
            }

            const QList<AtomId> preAtoms2 = mol.atomIds();
            const QHash<AtomId, QPointF> preCoords2 = captureAtomCoords(mol, preAtoms2);
            const ChainExpansionResult mid = adapter.insertResidueInChain(
                mol, state, init.chainId, 3, QStringLiteral("G"));
            QVERIFY2(mid.success, qPrintable(mid.errorMessage));
            for (AtomId aid : preAtoms2) {
                QVERIFY(atomExists(mol, aid));
                double x = 0.0, y = 0.0;
                QVERIFY(mol.atomPos(aid, x, y));
                QVERIFY(std::abs(x - preCoords2[aid].x()) < 1e-9);
                QVERIFY(std::abs(y - preCoords2[aid].y()) < 1e-9);
            }

            QCOMPARE(allOwnedAtoms(state).size(), mol.atomCount());
            QString err;
            QVERIFY2(adapter.validateChainExpansion(mol, state, init.chainId, &err), qPrintable(err));
        }
    }

    void testProjectFileV2RoundTripAnd6Counters() {
        const IndigoMonomerAdapter adapter;
        EditableMolecule mol;
        BiopolymerState state;

        ChainExpansionOptions pOpts;
        pOpts.chainName = QStringLiteral("P");
        pOpts.centerX = 0.0;
        const auto pRes = adapter.expandChain(mol, state, PolymerType::Peptide, splitSymbols(QStringLiteral("ACDEF")), pOpts);
        QVERIFY2(pRes.success, qPrintable(pRes.errorMessage));

        ChainExpansionOptions dOpts;
        dOpts.chainName = QStringLiteral("D");
        dOpts.centerX = 30.0;
        const auto dRes = adapter.expandChain(mol, state, PolymerType::DNA, splitSymbols(QStringLiteral("ACGT")), dOpts);
        QVERIFY2(dRes.success, qPrintable(dRes.errorMessage));

        ChainExpansionOptions rOpts;
        rOpts.chainName = QStringLiteral("R");
        rOpts.centerX = 60.0;
        const auto rRes = adapter.expandChain(mol, state, PolymerType::RNA, splitSymbols(QStringLiteral("ACGU")), rOpts);
        QVERIFY2(rRes.success, qPrintable(rRes.errorMessage));

        // Advance all 6 monotonic counters above live IDs.
        BiopolymerIdCounters floor = state.biopolymerIdCounters();
        floor.nextChainId += 5;
        floor.nextResidueId += 7;
        floor.nextConnectionId += 3;
        floor.nextTerminalId += 4;
        floor.nextModificationId += 6;
        floor.nextExtendedConnectionId += 9;
        state.clampIdCounters(floor);
        const BiopolymerIdCounters savedCounters = state.biopolymerIdCounters();

        const DrawingStyle style = DrawingStyle::defaults();
        const PageSettings page = PageSettings::defaults();
        const QJsonObject json = ProjectFile::toJsonWithBiopolymer(mol, style, page, state);
        QVERIFY(!json.isEmpty());

        EditableMolecule loadedMol;
        DrawingStyle loadedStyle;
        PageSettings loadedPage;
        BiopolymerState loadedState;
        QVERIFY(ProjectFile::fromJsonWithBiopolymer(json, loadedMol, loadedStyle, loadedPage, loadedState));

        QCOMPARE(loadedState.chainCount(), 3);
        QCOMPARE(loadedState.biopolymerIdCounters(), savedCounters);
        QCOMPARE(allOwnedAtoms(loadedState).size(), loadedMol.atomCount());
        for (int cid : loadedState.chainIds()) {
            QString err;
            QVERIFY2(adapter.validateChainExpansion(loadedMol, loadedState, cid, &err), qPrintable(err));
        }
    }

    void testTerminalAttachmentValidationAndRollback() {
        const IndigoMonomerAdapter adapter;

        // Missing attachTo >= 0 must fail cleanly without inserting disconnected fragments
        {
            EditableMolecule mol;
            const AtomId c = mol.addAtom(QStringLiteral("C"), 0.0, 0.0);
            QVERIFY(c >= 0);
            const int atoms0 = mol.atomCount();
            const int bonds0 = mol.bondCount();

            const ExpansionResult nBad = adapter.expandNTerminus(mol, 999, 1.5, 0.0);
            QVERIFY(!nBad.success);
            QCOMPARE(mol.atomCount(), atoms0);
            QCOMPARE(mol.bondCount(), bonds0);

            const ExpansionResult cBad = adapter.expandCTerminus(mol, 999, 1.5, 0.0);
            QVERIFY(!cBad.success);
            QCOMPARE(mol.atomCount(), atoms0);
            QCOMPARE(mol.bondCount(), bonds0);

            const ExpansionResult p5Bad = adapter.expandPhosphate5Prime(mol, 999, 1.5, 0.0);
            QVERIFY(!p5Bad.success);
            QCOMPARE(mol.atomCount(), atoms0);
            QCOMPARE(mol.bondCount(), bonds0);

            const ExpansionResult p3Bad = adapter.expandPhosphate3Prime(mol, 999, 1.5, 0.0);
            QVERIFY(!p3Bad.success);
            QCOMPARE(mol.atomCount(), atoms0);
            QCOMPARE(mol.bondCount(), bonds0);

            // Standalone expansion (attachTo < 0) remains supported
            const ExpansionResult nStand = adapter.expandNTerminus(mol, -1, 5.0, 0.0);
            QVERIFY2(nStand.success, qPrintable(nStand.errorMessage));
            QCOMPARE(mol.atomCount(), atoms0 + 1);
            QCOMPARE(mol.bondCount(), bonds0);

            // Valid attachment bonds cleanly
            const ExpansionResult p3Ok = adapter.expandPhosphate3Prime(mol, c, 1.5, 0.0);
            QVERIFY2(p3Ok.success, qPrintable(p3Ok.errorMessage));
            QCOMPARE(mol.bondCount(), bonds0 + p3Ok.createdBondIds.size());
        }
    }

    void test_constitutionalIsomersNotConflatedByTemplateValidation() {
        const IndigoMonomerAdapter adapter;
        EditableMolecule mol;
        const ExpansionResult ile = adapter.expandMonomer(
            mol, QStringLiteral("I"), PolymerType::Peptide, 0.0, 0.0, false, 1.5);
        QVERIFY2(ile.success, qPrintable(ile.errorMessage));
        QVERIFY(adapter.validateResidueAtomsForTemplate(mol, PolymerType::Peptide, QStringLiteral("I"), ile.createdAtomIds));
        QVERIFY(!adapter.validateResidueAtomsForTemplate(mol, PolymerType::Peptide, QStringLiteral("L"), ile.createdAtomIds));
    }
};

QTEST_MAIN(BiopolymerAdapterTest)
#include "biopolymer_adapter_test.moc"
