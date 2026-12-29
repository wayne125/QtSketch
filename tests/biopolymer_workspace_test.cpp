#include <QtTest/QtTest>
#include <QMap>
#include <QPointF>
#include <memory>

#include "BiopolymerTabHost.h"
#include "BiopolymerWorkspace.h"
#include "DocumentState.h"
#include "EditableMolecule.h"

namespace {

class MockTabHost : public BiopolymerTabHost {
public:
    MockTabHost() {
        m_tabs.emplace(1, std::make_unique<DocumentState>());
        m_activeId = 1;
        m_nextId = 2;
    }

    int activeTabId() const override { return m_activeId; }

    DocumentState* documentStateForTab(int tabId) override {
        auto it = m_tabs.find(tabId);
        return (it != m_tabs.end()) ? it->second.get() : nullptr;
    }

    int createFreshTab() override {
        m_prevActive = m_activeId;
        const int id = m_nextId++;
        m_tabs.emplace(id, std::make_unique<DocumentState>());
        m_activeId = id;
        return id;
    }

    void dropFreshTab(int tabId) override {
        m_tabs.erase(tabId);
        if (m_prevActive >= 0 && m_tabs.count(m_prevActive) > 0) {
            m_activeId = m_prevActive;
        } else if (!m_tabs.empty()) {
            m_activeId = m_tabs.begin()->first;
        } else {
            m_activeId = -1;
        }
        m_prevActive = -1;
    }

    void activateTab(int tabId) override {
        if (m_tabs.count(tabId) > 0) m_activeId = tabId;
        m_prevActive = -1;
    }

    int tabCount() const { return static_cast<int>(m_tabs.size()); }

private:
    std::map<int, std::unique_ptr<DocumentState>> m_tabs;
    int m_nextId = 1;
    int m_activeId = -1;
    int m_prevActive = -1;
};

} // namespace

class BiopolymerWorkspaceTest : public QObject {
    Q_OBJECT

private slots:
    void testMixedPeptideAndDnaProjection() {
        DocumentState doc;
        QString err;
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        const QString fasta = QStringLiteral(">Pep peptide\nACD\n>Oligo dna\nACGT");
        QVERIFY2(doc.importBiopolymerReplace(fasta, QStringLiteral("FASTA"), opts, &err),
                 qPrintable(err));

        BiopolymerWorkspace ws(doc);
        const QVariantList chains = ws.chains();
        QCOMPARE(chains.size(), 2);

        const int pepCid = chains[0].toMap().value("chainId").toInt();
        const int dnaCid = chains[1].toMap().value("chainId").toInt();
        QCOMPARE(chains[0].toMap().value("polymerType").toString(), QStringLiteral("PEPTIDE"));
        QCOMPARE(chains[0].toMap().value("directionLabel").toString(), QString::fromUtf8("N\u2192C"));
        QCOMPARE(chains[1].toMap().value("polymerType").toString(), QStringLiteral("DNA"));
        QCOMPARE(chains[1].toMap().value("directionLabel").toString(), QString::fromUtf8("5'\u21923'"));

        ws.setActiveChainId(pepCid);
        QCOMPARE(ws.activePolymerType(), QStringLiteral("PEPTIDE"));
        QCOMPARE(ws.activeDirectionLabel(), QString::fromUtf8("N\u2192C"));
        BiopolymerResidueListModel* model = ws.residueModel();
        QVERIFY(model != nullptr);
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(model->data(model->index(0, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("A"));
        QCOMPARE(model->data(model->index(1, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("C"));
        QCOMPARE(model->data(model->index(2, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("D"));
        QCOMPARE(model->data(model->index(0, 0), BiopolymerResidueListModel::AliasRole).toString(), QStringLiteral("Ala"));
        QCOMPARE(model->data(model->index(1, 0), BiopolymerResidueListModel::AliasRole).toString(), QStringLiteral("Cys"));
        QCOMPARE(model->data(model->index(2, 0), BiopolymerResidueListModel::AliasRole).toString(), QStringLiteral("Asp"));

        ws.setActiveChainId(dnaCid);
        QCOMPARE(ws.activePolymerType(), QStringLiteral("DNA"));
        QCOMPARE(ws.activeDirectionLabel(), QString::fromUtf8("5'\u21923'"));
        QCOMPARE(model->rowCount(), 4);
        QCOMPARE(model->data(model->index(0, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("A"));
        QCOMPARE(model->data(model->index(1, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("C"));
        QCOMPARE(model->data(model->index(2, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("G"));
        QCOMPARE(model->data(model->index(3, 0), BiopolymerResidueListModel::SymbolRole).toString(), QStringLiteral("T"));
    }

    void testBidirectionalSelectionSync() {
        DocumentState doc;
        QString err;
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        const QString fasta = QStringLiteral(">Pep peptide\nACD\n>Oligo dna\nACGT");
        QVERIFY2(doc.importBiopolymerReplace(fasta, QStringLiteral("FASTA"), opts, &err),
                 qPrintable(err));

        BiopolymerWorkspace ws(doc);
        const QVariantList chains = ws.chains();
        QCOMPARE(chains.size(), 2);
        const int pepCid = chains[0].toMap().value("chainId").toInt();
        const int dnaCid = chains[1].toMap().value("chainId").toInt();

        ws.setActiveChainId(pepCid);
        ws.selectPosition(1, false, false);
        ws.selectPosition(3, true, false);
        QCOMPARE(ws.selectedCount(), 3);

        QSet<AtomId> expectedAtoms;
        for (int rid : doc.biopolymerState().residueIdsInChain(pepCid)) {
            const BiopolymerResidue* r = doc.biopolymerState().residue(rid);
            QVERIFY(r != nullptr);
            for (AtomId aid : r->ownedAtomIds) expectedAtoms.insert(aid);
        }
        QVERIFY(!expectedAtoms.isEmpty());
        QCOMPARE(doc.selection().atoms, expectedAtoms);

        // Canvas atom selection on second chain auto-switches activeChainId
        const QList<int> dnaRids = doc.biopolymerState().residueIdsInChain(dnaCid);
        QVERIFY(dnaRids.size() >= 2);
        const BiopolymerResidue* dnaRes2 = doc.biopolymerState().residue(dnaRids[1]);
        QVERIFY(dnaRes2 != nullptr && !dnaRes2->ownedAtomIds.isEmpty());
        const AtomId targetAtom = dnaRes2->ownedAtomIds.first();

        doc.clearSelection();
        doc.selection().atoms.insert(targetAtom);
        ws.onDocumentChanged();
        QCOMPARE(ws.activeChainId(), dnaCid);
        QVERIFY(ws.residueModel()->data(ws.residueModel()->index(1, 0), BiopolymerResidueListModel::IsSelectedRole).toBool());
    }

    void testInvalidationPausesSyncAndUndoRestores() {
        DocumentState doc;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral("ACD"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));

        BiopolymerWorkspace ws(doc);
        QVERIFY(ws.activeChainValid());
        QVERIFY(ws.canSynchronize());

        const int cid = ws.activeChainId();
        const QList<int> rids = doc.biopolymerState().residueIdsInChain(cid);
        QVERIFY(rids.size() == 3);
        const BiopolymerResidue* firstRes = doc.biopolymerState().residue(rids[0]);
        QVERIFY(firstRes != nullptr && !firstRes->ownedAtomIds.isEmpty());
        const AtomId mutatedAtom = firstRes->ownedAtomIds.first();

        doc.changeAtomLabel(mutatedAtom, QStringLiteral("S"));
        ws.onDocumentChanged();
        QVERIFY(!ws.activeChainValid());
        QVERIFY(!ws.canSynchronize());
        QVERIFY(!ws.validationIssues().isEmpty());

        doc.clearSelection();
        ws.selectPosition(1, false, false);
        QVERIFY(doc.selection().atoms.isEmpty());

        doc.undo();
        ws.onDocumentChanged();
        QVERIFY(ws.activeChainValid());
        QVERIFY(ws.canSynchronize());
    }

    void testUndoableSnakeLayout() {
        DocumentState doc;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral("ACDEF"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));

        BiopolymerWorkspace ws(doc);
        const EditableMolecule& mol = doc.molecule();
        QMap<AtomId, QPointF> beforePos;
        for (AtomId aid : mol.atomIds()) {
            double x = 0.0, y = 0.0;
            QVERIFY(mol.atomPos(aid, x, y));
            beforePos.insert(aid, QPointF(x, y));
        }

        doc.clearHistory();
        ws.applySnakeLayout();
        QVERIFY(doc.canUndo());
        QVERIFY(ws.isFullyValid());

        bool anyMoved = false;
        for (auto it = beforePos.constBegin(); it != beforePos.constEnd(); ++it) {
            double x = 0.0, y = 0.0;
            QVERIFY(mol.atomPos(it.key(), x, y));
            if (QLineF(it.value(), QPointF(x, y)).length() > 1e-4) {
                anyMoved = true;
                break;
            }
        }
        QVERIFY(anyMoved);

        doc.undo();
        for (auto it = beforePos.constBegin(); it != beforePos.constEnd(); ++it) {
            double x = 0.0, y = 0.0;
            QVERIFY(mol.atomPos(it.key(), x, y));
            QVERIFY(QLineF(it.value(), QPointF(x, y)).length() < 1e-4);
        }
    }

    void testSpaceSeparatedSequenceTypoIsAnError() {
        {
            // A typo in a three-letter list is an error, not a per-character re-read (A,L,A,G,Y,L).
            DocumentState doc;
            BiopolymerWorkspace ws(doc);
            const QVariantMap typoCreate = ws.createChainWithSequence(QStringLiteral("Typo"), QStringLiteral("Peptide"), QStringLiteral("Ala Gyl"));
            QVERIFY(!typoCreate.value("ok").toBool());
            QVERIFY2(typoCreate.value("error").toString().contains(QStringLiteral("GYL")),
                     qPrintable(typoCreate.value("error").toString()));
            QVERIFY(!doc.canUndo());
        }
        {
            DocumentState doc;
            BiopolymerWorkspace ws(doc);
            const QVariantMap ok = ws.createChainWithSequence(QStringLiteral("Tri"), QStringLiteral("Peptide"), QStringLiteral("Ala Gly"));
            QVERIFY2(ok.value("ok").toBool(), qPrintable(ok.value("error").toString()));
            QCOMPARE(ws.activeResidueCount(), 2);
        }
        {
            // Grouped one-letter input is still read per character.
            DocumentState doc;
            BiopolymerWorkspace ws(doc);
            const QVariantMap ok = ws.createChainWithSequence(QStringLiteral("Grp"), QStringLiteral("Peptide"), QStringLiteral("ACDE FGHI"));
            QVERIFY2(ok.value("ok").toBool(), qPrintable(ok.value("error").toString()));
            QCOMPARE(ws.activeResidueCount(), 8);
        }
    }

    // The create command retains a before and an after BiopolymerState; the undo budget must count them.
    void testCreateChainChargesRetainedBiopolymerStates() {
        DocumentState doc;
        BiopolymerWorkspace ws(doc);
        const size_t beforeBioBytes = doc.biopolymerState().estimatedBytes();
        const size_t beforeMolBytes = doc.molecule().untrackedSnapshot().estimatedUnsharedBytes();
        const QVariantMap created = ws.createChainWithSequence(QStringLiteral("A"), QStringLiteral("Peptide"),
                                                               QStringLiteral("ACDEFGHIKLMNPQRSTVWY"));
        QVERIFY2(created.value("ok").toBool(), qPrintable(created.value("error").toString()));
        QCOMPARE(doc.historyCount(), 1);
        const size_t afterBioBytes = doc.biopolymerState().estimatedBytes();
        const size_t afterMolBytes = doc.molecule().untrackedSnapshot().estimatedUnsharedBytes();
        QVERIFY2(doc.currentHistoryBytes() >= beforeBioBytes + afterBioBytes + beforeMolBytes + afterMolBytes,
                 "createChainWithSequence must charge both retained BiopolymerState copies");
    }

    void testTransactionalQmlEditActions() {
        DocumentState doc;
        BiopolymerWorkspace ws(doc);

        const QVariantMap badCreate = ws.createChainWithSequence(QStringLiteral("Bad"), QStringLiteral("Peptide"), QStringLiteral("AXD"));
        QVERIFY(!badCreate.value("ok").toBool());
        QVERIFY(!doc.isDirty());
        QVERIFY(!doc.canUndo());

        const QVariantMap created = ws.createChainWithSequence(QStringLiteral("A"), QStringLiteral("Peptide"), QStringLiteral("ACD"));
        QVERIFY2(created.value("ok").toBool(), qPrintable(created.value("error").toString()));
        QCOMPARE(created.value("focusPos").toInt(), 1);
        QCOMPARE(ws.activeResidueCount(), 3);

        const quint64 revBeforeBad = doc.editRevision();
        const QVariantMap badIns = ws.insertResidueAt(2, QStringLiteral("X"));
        QVERIFY(!badIns.value("ok").toBool());
        QCOMPARE(doc.editRevision(), revBeforeBad);

        const QVariantMap ins = ws.insertResidueAt(2, QStringLiteral("G"));
        QVERIFY2(ins.value("ok").toBool(), qPrintable(ins.value("error").toString()));
        QCOMPARE(ins.value("focusPos").toInt(), 2);
        const int insertedRid = ins.value("residueId").toInt();
        QCOMPARE(ws.activeResidueCount(), 4);

        const BiopolymerIdCounters hwmBeforeUndo = doc.biopolymerIdHighWater();
        doc.undo();
        QVERIFY(doc.biopolymerIdHighWater().nextResidueId >= hwmBeforeUndo.nextResidueId);
        QVERIFY(doc.biopolymerIdHighWater().nextResidueId > insertedRid);
        doc.redo();
        QCOMPARE(ws.activeResidueCount(), 4);

        ws.selectPosition(2, false, false);
        const QVariantMap rep = ws.replaceSelectedRange(QStringLiteral("K"));
        QVERIFY2(rep.value("ok").toBool(), qPrintable(rep.value("error").toString()));
        QCOMPARE(rep.value("focusPos").toInt(), 2);
        QVERIFY(doc.biopolymerState().residueIdsInChain(ws.activeChainId())[1] != insertedRid);

        ws.selectPosition(2, false, false);
        const QVariantMap del = ws.deleteSelectedRange();
        QVERIFY2(del.value("ok").toBool(), qPrintable(del.value("error").toString()));
        QCOMPARE(del.value("focusPos").toInt(), 2);
        QCOMPARE(ws.activeResidueCount(), 3);
    }

    void testTabHostOpenAsNewAndFailureRollback() {
        MockTabHost host;
        DocumentState* tab1 = host.documentStateForTab(1);
        QVERIFY(tab1 != nullptr);
        tab1->addAtom(QStringLiteral("C"), 0.0, 0.0);
        QVERIFY(tab1->isDirty());
        QCOMPARE(host.tabCount(), 1);

        BiopolymerWorkspace ws(*tab1);
        ws.setTabHost(&host);

        // Failed/blocked open_as_new leaves tab count and active tab unchanged.
        const QVariantMap failRes = ws.commitImport(QStringLiteral("AXD"), QStringLiteral("Sequence"), QStringLiteral("Peptide"), QStringLiteral("open_as_new"));
        QVERIFY(!failRes.value("ok").toBool());
        QCOMPARE(host.tabCount(), 1);
        QCOMPARE(host.activeTabId(), 1);

        // Valid open_as_new creates Tab 2 and leaves dirty Tab 1 untouched.
        const QVariantMap okRes = ws.commitImport(QStringLiteral(">New\nACDE"), QStringLiteral("FASTA"), QStringLiteral("Peptide"), QStringLiteral("open_as_new"));
        QVERIFY2(okRes.value("ok").toBool(), qPrintable(okRes.value("error").toString()));
        QCOMPARE(host.tabCount(), 2);
        QVERIFY(host.activeTabId() != 1);
        QCOMPARE(tab1->molecule().atomCount(), 1);
        QVERIFY(!tab1->hasBiopolymerData());
        DocumentState* tab2 = host.documentStateForTab(host.activeTabId());
        QVERIFY(tab2 != nullptr && tab2->hasBiopolymerData());
        QCOMPARE(tab2->biopolymerState().allResidueIds().size(), 4);
    }

    void testNonContiguousSelectionRejected() {
        DocumentState doc;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral("ACDEF"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));

        BiopolymerWorkspace ws(doc);
        ws.selectPosition(1, false, false);
        ws.selectPosition(3, false, true); // Ctrl-select pos 3 leaving gap at pos 2
        QCOMPARE(ws.selectedCount(), 2);
        QVERIFY(!ws.inspectorData().value("isContiguous").toBool());

        const quint64 revBefore = doc.editRevision();
        const QVariantMap delRes = ws.deleteSelectedRange();
        QVERIFY(!delRes.value("ok").toBool());
        QCOMPARE(ws.activeResidueCount(), 5);
        QCOMPARE(doc.editRevision(), revBefore);

        const QVariantMap repRes = ws.replaceSelectedRange(QStringLiteral("G"));
        QVERIFY(!repRes.value("ok").toBool());
        QCOMPARE(ws.activeResidueCount(), 5);
        QCOMPARE(doc.editRevision(), revBefore);
    }

    void testWorkspaceChangedOnSelectionChainSwitch() {
        DocumentState doc;
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral(">C1 peptide\nACD\n>C2 dna\nACGT"),
                                             QStringLiteral("FASTA"), opts, &err),
                 qPrintable(err));

        const QList<int> cids = doc.biopolymerState().chainIds();
        QCOMPARE(cids.size(), 2);
        const int c1 = cids[0];
        const int c2 = cids[1];
        const int r1 = doc.biopolymerState().residueIdsInChain(c1).first();
        const int r2 = doc.biopolymerState().residueIdsInChain(c2).first();

        BiopolymerWorkspace ws(doc);
        WorkspaceSyncOptions syncOff = ws.syncOptions();
        syncOff.syncSelection = false;
        ws.setSyncOptions(syncOff);
        QCOMPARE(ws.activeChainId(), c1);

        QSignalSpy wsSpy(&ws, &BiopolymerWorkspace::workspaceChanged);
        ws.selectResidueById(r2, false, false);
        QCOMPARE(ws.activeChainId(), c2);
        QCOMPARE(ws.activeChainName(), QStringLiteral("C2"));
        QVERIFY(wsSpy.count() >= 1);

        // Re-enable syncSelection and switch back via canvas chemistry selection
        WorkspaceSyncOptions syncOn = ws.syncOptions();
        syncOn.syncSelection = true;
        ws.setSyncOptions(syncOn);
        wsSpy.clear();
        const BiopolymerResidue* res1 = doc.biopolymerState().residue(r1);
        QVERIFY(res1 != nullptr && !res1->ownedAtomIds.isEmpty());
        doc.selection().clear();
        doc.selection().atoms.insert(res1->ownedAtomIds.first());
        ws.syncSelectionFromChemistry();
        QCOMPARE(ws.activeChainId(), c1);
        QCOMPARE(ws.activeChainName(), QStringLiteral("C1"));
        QVERIFY(wsSpy.count() >= 1);
    }

    void testMultiChainLayoutSingleUndoAndInspectorChanged() {
        DocumentState doc;
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral(">C1 peptide\nACD\n>C2 dna\nACGT"),
                                             QStringLiteral("FASTA"), opts, &err),
                 qPrintable(err));

        const QList<int> cids = doc.biopolymerState().chainIds();
        QCOMPARE(cids.size(), 2);
        const int r1 = doc.biopolymerState().residueIdsInChain(cids[0]).first();
        const int r2 = doc.biopolymerState().residueIdsInChain(cids[1]).first();
        const AtomId a1 = doc.biopolymerState().residue(r1)->ownedAtomIds.first();
        const AtomId a2 = doc.biopolymerState().residue(r2)->ownedAtomIds.first();

        const auto captureChainPos = [&](int chainId) {
            QMap<AtomId, QPointF> positions;
            for (int rid : doc.biopolymerState().residueIdsInChain(chainId)) {
                const BiopolymerResidue* res = doc.biopolymerState().residue(rid);
                if (!res) continue;
                for (AtomId aid : res->ownedAtomIds) {
                    double x = 0.0, y = 0.0;
                    doc.molecule().atomPos(aid, x, y);
                    positions.insert(aid, QPointF(x, y));
                }
            }
            return positions;
        };
        const auto anyAtomMoved = [&](const QMap<AtomId, QPointF>& before) {
            for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
                double x = 0.0, y = 0.0;
                doc.molecule().atomPos(it.key(), x, y);
                if (QLineF(it.value(), QPointF(x, y)).length() > 1e-4) return true;
            }
            return false;
        };
        const auto allAtomsRestored = [&](const QMap<AtomId, QPointF>& before) {
            for (auto it = before.constBegin(); it != before.constEnd(); ++it) {
                double x = 0.0, y = 0.0;
                doc.molecule().atomPos(it.key(), x, y);
                if (QLineF(it.value(), QPointF(x, y)).length() >= 1e-6) return false;
            }
            return true;
        };
        doc.clearHistory();
        const QMap<AtomId, QPointF> c1Before = captureChainPos(cids[0]);
        const QMap<AtomId, QPointF> c2Before = captureChainPos(cids[1]);
        QVERIFY(!c1Before.isEmpty() && !c2Before.isEmpty());

        BiopolymerWorkspace ws(doc);
        ws.applyCircleLayout();
        QVERIFY(doc.canUndo());
        QVERIFY(anyAtomMoved(c1Before));
        QVERIFY(anyAtomMoved(c2Before));

        // Single undo must revert both chains back to pre-layout coordinates
        doc.undo();
        QVERIFY(!doc.canUndo());
        QVERIFY(allAtomsRestored(c1Before));
        QVERIFY(allAtomsRestored(c2Before));

        // inspectorChanged fires on document change even when selection is unchanged
        doc.selection().clear();
        doc.selection().atoms.insert(a1);
        ws.syncSelectionFromChemistry();
        QVERIFY(ws.inspectorData().value("isValid").toBool());
        QSignalSpy inspSpy(&ws, &BiopolymerWorkspace::inspectorChanged);
        QSignalSpy selSpy(&ws, &BiopolymerWorkspace::selectionChanged);
        const DocumentState& cdoc = doc;
        BiopolymerState modified(cdoc.biopolymerState());
        modified.invalidateResidue(r1, QStringLiteral("element mutated"));
        doc.setBiopolymerStateAuthoritative(modified);
        ws.onDocumentChanged();
        QCOMPARE(selSpy.count(), 0);
        QVERIFY(inspSpy.count() >= 1);
        QVERIFY(!ws.inspectorData().value("isValid").toBool());

        // Wrapped canonical sequence splits into individual symbols
        const QVariantMap wrapRes = ws.createChainWithSequence(QStringLiteral("Wrap"),
                                                               QStringLiteral("DNA"),
                                                               QStringLiteral("ACGT\nACGT"));
        QVERIFY2(wrapRes.value("ok").toBool(), qPrintable(wrapRes.value("error").toString()));
        QCOMPARE(ws.activeResidueCount(), 8);
    }
};

QTEST_MAIN(BiopolymerWorkspaceTest)
#include "biopolymer_workspace_test.moc"
