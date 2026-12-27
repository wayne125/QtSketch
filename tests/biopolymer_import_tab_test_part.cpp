// Tab-level and async coordinator tests split from biopolymer_import_test.cpp.
#include "biopolymer_import_test_common.h"
#include "BiopolymerImportCommands.h"
#include "BiopolymerImportSession.h"
#include "BiopolymerTabHost.h"
#include "DocumentState.h"
#include "IndigoMonomerAdapter.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <cstdio>
#include <memory>

namespace {

class InMemoryTabHost : public BiopolymerTabHost {
public:
    InMemoryTabHost() {
        createFreshTab();
    }

    int activeTabId() const override { return m_activeId; }

    DocumentState* documentStateForTab(int tabId) override {
        auto it = m_tabs.find(tabId);
        return (it != m_tabs.end()) ? it.value().get() : nullptr;
    }

    int createFreshTab() override {
        m_prevActiveId = m_activeId;
        const int id = m_nextId++;
        m_tabs.insert(id, std::make_shared<DocumentState>());
        m_activeId = id;
        return id;
    }

    void dropFreshTab(int tabId) override {
        m_tabs.remove(tabId);
        if (m_activeId == tabId) {
            if (m_tabs.contains(m_prevActiveId)) {
                m_activeId = m_prevActiveId;
            } else {
                m_activeId = m_tabs.isEmpty() ? -1 : m_tabs.firstKey();
            }
        }
    }

    void activateTab(int tabId) override {
        if (m_tabs.contains(tabId)) m_activeId = tabId;
    }

    void closeTab(int tabId) {
        m_tabs.remove(tabId);
        if (m_activeId == tabId) m_activeId = m_tabs.isEmpty() ? -1 : m_tabs.firstKey();
    }

    int tabCount() const { return m_tabs.size(); }

private:
    int m_nextId = 1;
    int m_activeId = -1;
    int m_prevActiveId = -1;
    QMap<int, std::shared_ptr<DocumentState>> m_tabs;
};

bool waitForSignal(BiopolymerAsyncImportCoordinator& coord,
                   bool& outCommitted, bool& outDiscarded, QString& outErr, int& outTabId,
                   int timeoutMs = 10000) {
    QEventLoop loop;
    bool fired = false;
    QObject::connect(&coord, &BiopolymerAsyncImportCoordinator::importCompleted, &loop,
                     [&](quint64, bool committed, bool discarded, const QString& err, int tabId) {
                         outCommitted = committed;
                         outDiscarded = discarded;
                         outErr = err;
                         outTabId = tabId;
                         fired = true;
                         loop.quit();
                     });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    loop.exec();
    return fired;
}

} // namespace


void test_tabLevelOpenAsNewAndUndoableReplaceWithHighWater() {
    std::printf("--- Test: tab-level OpenAsNew, undoable Replace, and m_bioIdHighWater ---\n");
    InMemoryTabHost host;
    const int tab1 = host.activeTabId();
    DocumentState* doc1 = host.documentStateForTab(tab1);
    doc1->molecule().addBenzeneRing(0.0, 0.0);
    const TextId txtId = doc1->addText(QStringLiteral("KeepMe"), 5.0, 5.0, true, false);
    CHECK(doc1->isDirty() && doc1->molecule().atomCount() == 6, "tab 1 setup dirty benzene + text");

    // Failed OpenAsNew must leave tab 1 active and tab count == 1
    BiopolymerImportManager mgr;
    {
        BiopolymerImportSession bad(QStringLiteral("ACXDEF"));
        const auto res = mgr.importWithTabHost(host, bad, BiopolymerImportManager::ImportMode::OpenAsNew);
        CHECK(!res.success && host.tabCount() == 1 && host.activeTabId() == tab1,
              "failed OpenAsNew keeps tab count 1 and tab 1 active");
    }

    // Valid OpenAsNew creates tab 2 and keeps tab 1 dirty & intact
    {
        BiopolymerImportSession good(QStringLiteral("ACDEF"));
        const auto res = mgr.importWithTabHost(host, good, BiopolymerImportManager::ImportMode::OpenAsNew);
        CHECK(res.success && host.tabCount() == 2 && host.activeTabId() != tab1,
              "valid OpenAsNew opens in new tab 2");
        CHECK(host.documentStateForTab(host.activeTabId())->isDirty(),
              "imported OpenAsNew tab marked dirty for unsaved prompt");
        CHECK(doc1->isDirty() && doc1->molecule().atomCount() == 6 && doc1->biopolymerState().chainCount() == 0,
              "dirty tab 1 completely untouched");
    }

    // Undoable Replace on tab 1 preserves benzene + styled text on undo and enforces monotonic HWM
    host.activateTab(tab1);
    CHECK(doc1->importBiopolymerReplace(QStringLiteral("ACD")), "Replace succeeds on tab 1");
    const BiopolymerIdCounters afterFirst = doc1->biopolymerIdHighWater();
    const int firstChainId = doc1->biopolymerState().chainIds().first();
    const QList<int> firstResIds = doc1->biopolymerState().residueIdsInChain(firstChainId);

    doc1->undo();
    CHECK(doc1->molecule().atomCount() == 6 && !doc1->hasBiopolymerData(), "undo restores benzene & clears bio");
    TextAnnotation restoredAnn;
    CHECK(doc1->molecule().textAnnotation(txtId, restoredAnn) && restoredAnn.bold && restoredAnn.content == QStringLiteral("KeepMe"),
          "undo preserves styled text annotation");
    CHECK(doc1->biopolymerIdHighWater() == afterFirst, "m_bioIdHighWater never rolls back on undo");

    doc1->redo();
    CHECK(doc1->biopolymerState().chainIds().first() == firstChainId &&
              doc1->biopolymerState().residueIdsInChain(firstChainId) == firstResIds,
          "redo restores exact IDs");

    doc1->undo();
    CHECK(doc1->importBiopolymerReplace(QStringLiteral("EFG")), "second Replace after undo succeeds");
    CHECK(doc1->biopolymerState().chainIds().first() >= afterFirst.nextChainId,
          "new chain ID strictly above high-water mark after import->undo->import");
    CHECK(doc1->biopolymerState().residueIdsInChain(doc1->biopolymerState().chainIds().first()).first() >= afterFirst.nextResidueId,
          "new residue ID strictly above high-water mark after import->undo->import");
}

void test_asyncImportCoordinatorGuards() {
    std::printf("--- Test: async coordinator cancel, stale draftRev, stale docRev & closed tab ---\n");
    InMemoryTabHost host;
    const int tab1 = host.activeTabId();
    DocumentState* doc1 = host.documentStateForTab(tab1);
    doc1->molecule().addBenzeneRing(0.0, 0.0);

    BiopolymerAsyncImportCoordinator coord;
    bool committed = false, discarded = false;
    QString err;
    int resultTab = -1;

    // 1. Cancel discards result
    {
        BiopolymerImportSession s(QStringLiteral("ACDEF"));
        coord.submit(host, s, BiopolymerImportManager::ImportMode::Replace);
        coord.cancel();
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "cancel signal received");
        CHECK(!committed && discarded && doc1->molecule().atomCount() == 6, "cancelled request discarded cleanly");
    }

    // 2. Stale draftRev discards result
    {
        BiopolymerImportSession s(QStringLiteral("ACDEF"));
        coord.submit(host, s, BiopolymerImportManager::ImportMode::Replace);
        coord.setDraftRevision(s.draftRevision() + 1);
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "stale draftRev signal received");
        CHECK(!committed && discarded && doc1->molecule().atomCount() == 6, "stale draftRev discarded cleanly");
    }

    // 3. Stale docRev (document edited while worker ran) discards Replace
    {
        BiopolymerImportSession s(QStringLiteral("ACDEF"));
        coord.submit(host, s, BiopolymerImportManager::ImportMode::Replace);
        doc1->addText(QStringLiteral("concurrent"), 1.0, 1.0, false, false);
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "stale docRev signal received");
        CHECK(!committed && discarded && doc1->molecule().atomCount() == 6, "stale docRev discarded cleanly");
    }

    // 4. Closed target tab discards Replace
    {
        const int tab2 = host.createFreshTab();
        BiopolymerImportSession s(QStringLiteral("ACDEF"));
        coord.submit(host, s, BiopolymerImportManager::ImportMode::Replace);
        host.closeTab(tab2);
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "closed tab signal received");
        CHECK(!committed && discarded, "closed tab Replace discarded cleanly");
    }

    // 5. Successful async OpenAsNew and Replace
    {
        host.activateTab(tab1);
        BiopolymerImportSession s(QStringLiteral("ACDEF"));
        coord.submit(host, s, BiopolymerImportManager::ImportMode::OpenAsNew);
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "async OpenAsNew signal received");
        CHECK(committed && !discarded && resultTab != tab1 && doc1->molecule().atomCount() == 6,
              "async OpenAsNew opens fresh tab & preserves tab 1");
    }
    {
        host.activateTab(tab1);
        doc1->selectAll();
        CHECK(!doc1->selection().atoms.isEmpty(), "selection populated before async Replace");
        BiopolymerImportSession s(QStringLiteral("ACD"));
        coord.submit(host, s, BiopolymerImportManager::ImportMode::Replace);
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "async Replace signal received");
        CHECK(committed && !discarded && resultTab == tab1 && doc1->biopolymerState().chainCount() == 1,
              "async Replace commits into matching tab");
        CHECK(doc1->molecule().atomCount() != 6 && doc1->molecule().atomCount() > 10,
              "async Replace updates molecule in document session (not stuck on benzene)");
        CHECK(doc1->selection().atoms.isEmpty() && doc1->selection().bonds.isEmpty(),
              "async Replace clears selection from replaced molecule");
        doc1->undo();
        CHECK(doc1->molecule().atomCount() == 6 && !doc1->hasBiopolymerData(),
              "undo after async Replace restores previous benzene molecule");
    }

    // 6. Manual ambiguity resolution restores canCommit() and survives async submit
    {
        host.activateTab(tab1);
        ImportOptions noAuto;
        noAuto.autoResolveAmbiguous = false;
        noAuto.defaultPolymerType = PolymerType::Peptide;
        BiopolymerImportSession s(QStringLiteral("ACXDE"), noAuto);
        s.parse();
        CHECK(!s.canCommit(), "unresolved ambiguity blocks commit");
        CHECK(s.resolveAmbiguousSymbol(0, 2, QStringLiteral("G")), "manual resolve X->G succeeds");
        CHECK(s.canCommit(), "canCommit restored after resolving last ambiguity");
        coord.submit(host, s, BiopolymerImportManager::ImportMode::Replace);
        CHECK(waitForSignal(coord, committed, discarded, err, resultTab), "resolved async import signal received");
        CHECK(committed && !discarded, "resolved async import commits without reparsing ambiguity");
        const int cid = doc1->biopolymerState().chainIds().first();
        const QList<int> rids = doc1->biopolymerState().residueIdsInChain(cid);
        CHECK(rids.size() == 5 && doc1->biopolymerState().residue(rids[2])->identity.symbol == QStringLiteral("G"),
              "manual resolution G preserved in committed biopolymer state");

        // Independent error remains blocked even after ambiguity is resolved
        BiopolymerImportSession bad(QStringLiteral("ACX!DE"), noAuto);
        bad.setFormat(ImportFormat::Sequence);
        bad.parse();
        CHECK(bad.resolveAmbiguousSymbol(0, 2, QStringLiteral("G")), "resolve X->G on draft with independent error");
        CHECK(!bad.canCommit(), "draft stays blocked while independent UNSUPPORTED_SYMBOL remains");

        // autoResolveAmbiguous=true actually replaces ambiguous symbols and commits cleanly
        ImportOptions autoOpts;
        autoOpts.autoResolveAmbiguous = true;
        autoOpts.defaultPolymerType = PolymerType::Unknown;
        BiopolymerImportSession autoDna(QStringLiteral(">D dna\nACNGT"), autoOpts);
        autoDna.parse();
        CHECK(autoDna.canCommit(), "autoResolve DNA FASTA can commit");
        DocumentState autoDoc;
        QString autoErr;
        CHECK(autoDoc.importBiopolymerReplace(autoDna, &autoErr), "autoResolve DNA commits through expandChain");
        const int dnaCid = autoDoc.biopolymerState().chainIds().first();
        const QList<int> dnaRids = autoDoc.biopolymerState().residueIdsInChain(dnaCid);
        CHECK(dnaRids.size() == 5 && autoDoc.biopolymerState().residue(dnaRids[2])->identity.symbol == QStringLiteral("A"),
              "autoResolve replaced DNA N with canonical A before commit");

        ImportOptions autoPepOpts;
        autoPepOpts.autoResolveAmbiguous = true;
        autoPepOpts.defaultPolymerType = PolymerType::Peptide;
        BiopolymerImportSession autoPep(QStringLiteral("ACXDE"), autoPepOpts);
        autoPep.setFormat(ImportFormat::Sequence);
        autoPep.parse();
        CHECK(autoPep.canCommit(), "autoResolve Peptide sequence can commit");
        CHECK(autoDoc.importBiopolymerReplace(autoPep, &autoErr), "autoResolve Peptide commits through expandChain");
        const int pepCid = autoDoc.biopolymerState().chainIds().first();
        const QList<int> pepRids = autoDoc.biopolymerState().residueIdsInChain(pepCid);
        CHECK(pepRids.size() == 5 && autoDoc.biopolymerState().residue(pepRids[2])->identity.symbol == QStringLiteral("A"),
              "autoResolve replaced Peptide X with canonical A before commit");
    }
}


void runBiopolymerImportTabTests() {
    test_tabLevelOpenAsNewAndUndoableReplaceWithHighWater();
    test_asyncImportCoordinatorGuards();
}
