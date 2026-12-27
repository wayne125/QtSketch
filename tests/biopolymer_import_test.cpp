// tests/biopolymer_import_test.cpp
#include <QCoreApplication>
#include <QEventLoop>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <cstdio>
#include <memory>

#include "BiopolymerImportCommands.h"
#include "BiopolymerImportSession.h"
#include "BiopolymerTabHost.h"
#include "DocumentState.h"
#include "IndigoMonomerAdapter.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg)                                                                 \
    do {                                                                                 \
        if (cond) {                                                                      \
            ++g_pass;                                                                    \
            std::printf("[PASS] %s\n", (msg));                                           \
        } else {                                                                         \
            ++g_fail;                                                                    \
            std::printf("[FAIL] %s (line %d)\n", (msg), __LINE__);                       \
        }                                                                                \
    } while (0)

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

static void test_draftPreservedAcrossFormatSwitches() {
    std::printf("--- Test: draft preserved across format switches & draftRevision increments ---\n");
    BiopolymerImportSession session;
    const quint64 r0 = session.draftRevision();
    const QString draft = QStringLiteral(">Seq1\nACDEFG");
    session.setSourceText(draft);
    const quint64 r1 = session.draftRevision();
    CHECK(r1 > r0, "setSourceText bumps draftRevision");

    session.setFormat(ImportFormat::Sequence);
    CHECK(session.sourceText() == draft, "switching to Sequence preserves draft text");
    CHECK(session.draftRevision() > r1, "setFormat bumps draftRevision");

    const quint64 r2 = session.draftRevision();
    session.setFormat(ImportFormat::HELM);
    CHECK(session.sourceText() == draft, "switching to HELM preserves draft text");
    session.setFormat(ImportFormat::IDT);
    CHECK(session.sourceText() == draft, "switching to IDT preserves draft text");
    session.setFormat(ImportFormat::AxoLabs);
    CHECK(session.sourceText() == draft, "switching to AxoLabs preserves draft text");
    session.setFormat(ImportFormat::FASTA);
    CHECK(session.sourceText() == draft, "switching back to FASTA preserves draft text");
    CHECK(session.draftRevision() > r2, "format switches keep bumping draftRevision");

    session.parse();
    const quint64 r3 = session.draftRevision();
    session.reparse();
    CHECK(session.draftRevision() > r3, "reparse advances draftRevision after prior parse");
}

static void test_multiFastaBoundariesAndLocations() {
    std::printf("--- Test: multi-FASTA named chains, disjoint ownership, CIP & line/col errors ---\n");
    const QString fasta = QStringLiteral(
        ">ChainAlpha peptide\n"
        "ACDEF\n"
        ">ChainBeta dna\n"
        "ACGT\n"
        ">ChainGamma rna\n"
        "ACGU\n");
    ImportOptions opts;
    opts.defaultPolymerType = PolymerType::Unknown;
    BiopolymerImportSession session(fasta, opts);
    CHECK(session.canCommit(), "valid multi-FASTA can commit");
    CHECK(session.parsedChains().size() == 3, "3 FASTA records parsed");

    DocumentState doc;
    QString err;
    CHECK(doc.importBiopolymerReplace(session, &err), "multi-FASTA importBiopolymerReplace succeeds");
    CHECK(doc.biopolymerState().chainCount() == 3, "3 chains created in BiopolymerState");

    const IndigoMonomerAdapter adapter;
    const QList<int> cids = doc.biopolymerState().chainIds();
    CHECK(doc.biopolymerState().chain(cids[0])->name == QStringLiteral("ChainAlpha"), "chain 1 name kept");
    CHECK(doc.biopolymerState().chain(cids[0])->polymerType == PolymerType::Peptide, "chain 1 is Peptide");
    CHECK(doc.biopolymerState().chain(cids[1])->name == QStringLiteral("ChainBeta"), "chain 2 name kept");
    CHECK(doc.biopolymerState().chain(cids[1])->polymerType == PolymerType::DNA, "chain 2 is DNA");
    CHECK(doc.biopolymerState().chain(cids[2])->name == QStringLiteral("ChainGamma"), "chain 3 name kept");
    CHECK(doc.biopolymerState().chain(cids[2])->polymerType == PolymerType::RNA, "chain 3 is RNA");

    for (int cid : cids) {
        QString valErr;
        CHECK(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), cid, &valErr),
              "expanded FASTA chain passes full chemistry & CIP validation");
    }
    const ImportProvenance prov = doc.biopolymerState().getImportProvenance();
    CHECK(prov.fullyMapped && prov.sourceFormat == QStringLiteral("FASTA"), "provenance recorded");

    // Invalid symbol in record #2 must report exact line=4, col=3, recordIndex=1, recordId="Beta"
    const QString badFasta = QStringLiteral(">Alpha\nACDE\n>Beta\nAC1GT\n");
    BiopolymerImportSession badSession(badFasta, opts);
    CHECK(!badSession.canCommit(), "invalid char in record #2 blocks commit");
    const auto blocking = badSession.blockingIssues();
    CHECK(!blocking.isEmpty(), "blocking issue emitted");
    if (!blocking.isEmpty()) {
        const SourceLocation loc = blocking.first().location;
        CHECK(loc.line == 4 && loc.column == 3, "exact line=4, col=3 reported");
        CHECK(loc.recordIndex == 1 && loc.recordId == QStringLiteral("Beta"), "exact recordIndex/recordId reported");
    }
}

static void test_helmIdtAxoLabsLinearAndBlocking() {
    std::printf("--- Test: linear R1 HELM, IDT, AxoLabs import and modification blocking ---\n");
    const IndigoMonomerAdapter adapter;

    // Valid linear HELM peptide, RNA, DNA
    {
        BiopolymerImportSession s(QStringLiteral("PEPTIDE1{A.C.D}$$$$V2.0"));
        CHECK(s.format() == ImportFormat::HELM && s.canCommit(), "valid linear HELM peptide parses");
        DocumentState doc;
        CHECK(doc.importBiopolymerReplace(s), "HELM peptide commits");
        CHECK(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), doc.biopolymerState().chainIds().first()),
              "HELM peptide validates CIP & ownership");
    }
    {
        BiopolymerImportSession s(QStringLiteral("RNA1{P.R(A)P.R(C)P.R(U)}$$$$"));
        CHECK(s.canCommit(), "valid linear HELM RNA parses");
        CHECK(s.parsedChains().first().has5PrimePhosphate, "HELM leading P sets 5'-PO4");
        DocumentState doc;
        CHECK(doc.importBiopolymerReplace(s), "HELM RNA commits");
        CHECK(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), doc.biopolymerState().chainIds().first()),
              "HELM RNA validates CIP & ownership");
    }
    {
        BiopolymerImportSession s(QStringLiteral("DNA1{[dR](A)P.[dR](T)}$$$$"));
        CHECK(s.canCommit(), "valid linear HELM DNA parses");
        DocumentState doc;
        CHECK(doc.importBiopolymerReplace(s), "HELM DNA commits");
        CHECK(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), doc.biopolymerState().chainIds().first()),
              "HELM DNA validates CIP & ownership");
    }

    // Unsupported HELM cross-link and modified sugar must block commit with locations
    {
        BiopolymerImportSession cross(QStringLiteral("PEPTIDE1{A.C.D}$PEPTIDE1,PEPTIDE1,1:R1-3:R2$$$"));
        CHECK(!cross.canCommit() && !cross.blockingIssues().isEmpty(), "HELM cross-link blocked");
        BiopolymerImportSession mod(QStringLiteral("RNA1{[mR](A)P.R(C)}$$$$"));
        CHECK(!mod.canCommit() && !mod.blockingIssues().isEmpty(), "HELM [mR] modification blocked");
        CHECK(mod.blockingIssues().first().location.column > 1, "HELM error carries column");
    }

    // Valid IDT DNA/RNA with /5Phos/ and /3Phos/, blocked PS '*'
    {
        ImportOptions opts;
        BiopolymerImportSession s(QStringLiteral("/5Phos/ACGT/3Phos/"), opts);
        CHECK(s.format() == ImportFormat::IDT && s.canCommit(), "valid IDT /5Phos/ACGT/3Phos/ parses");
        CHECK(s.parsedChains().first().has5PrimePhosphate && s.parsedChains().first().has3PrimePhosphate,
              "IDT terminal phosphates detected");
        DocumentState doc;
        CHECK(doc.importBiopolymerReplace(s), "IDT DNA with 5'/3' PO4 commits");
        CHECK(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), doc.biopolymerState().chainIds().first()),
              "IDT DNA validates CIP & ownership");

        BiopolymerImportSession badIdt(QStringLiteral("A*C*G*T"));
        badIdt.setFormat(ImportFormat::IDT);
        badIdt.parse();
        CHECK(!badIdt.canCommit() && badIdt.blockingIssues().first().location.column == 2,
              "IDT phosphorothioate '*' blocked at col 2");

        BiopolymerImportSession rnaIdt(QStringLiteral("rArCrGrU"));
        rnaIdt.setFormat(ImportFormat::IDT);
        rnaIdt.parse();
        CHECK(rnaIdt.canCommit() && rnaIdt.parsedChains().first().polymerType == PolymerType::RNA,
              "IDT RNA rArCrGrU parses as RNA");

        // Auto-detect unphosphorylated IDT RNA output (e.g. "rArC") before Sequence fallback
        BiopolymerImportSession autoIdtRna(QStringLiteral("rArC"));
        CHECK(autoIdtRna.format() == ImportFormat::IDT, "unphosphorylated rArC auto-detects as IDT");
        CHECK(autoIdtRna.canCommit() && autoIdtRna.parsedChains().size() == 1 &&
              autoIdtRna.parsedChains().first().polymerType == PolymerType::RNA &&
              autoIdtRna.parsedChains().first().monomers.size() == 2 &&
              autoIdtRna.parsedChains().first().monomers[0].symbol == QStringLiteral("A") &&
              autoIdtRna.parsedChains().first().monomers[1].symbol == QStringLiteral("C"),
              "auto-detected rArC parses as 2 RNA residues A,C");

        BiopolymerImportSession pepRarc(QStringLiteral("RARC"));
        CHECK(pepRarc.format() == ImportFormat::Sequence, "uppercase RARC still auto-detects as Sequence");
        BiopolymerImportSession pepDnac(QStringLiteral("DNAC"));
        CHECK(pepDnac.format() == ImportFormat::Sequence && pepDnac.canCommit() &&
              pepDnac.parsedChains().first().monomers.size() == 4,
              "peptide DNAC auto-detects as Sequence, not HELM");
        BiopolymerImportSession pepMidt(QStringLiteral("MIDT"));
        CHECK(pepMidt.format() == ImportFormat::Sequence && pepMidt.canCommit() &&
              pepMidt.parsedChains().first().monomers.size() == 4,
              "peptide MIDT auto-detects as Sequence, not IDT");
        BiopolymerImportSession sepSeq(QStringLiteral("A.C,D"));
        sepSeq.setFormat(ImportFormat::Sequence);
        sepSeq.parse();
        CHECK(sepSeq.canCommit() && sepSeq.parsedChains().first().monomers.size() == 3,
              "explicit Sequence preserves '.' and ',' separator normalization");

        // Misplaced / duplicate phosphate markers rejected across HELM, IDT, AxoLabs
        for (const QString& badHelm : {
                 QStringLiteral("RNA1{R(A)P.P.R(C)}$$$$V2.0"),
                 QStringLiteral("RNA1{P.P.R(A)}$$$$V2.0"),
                 QStringLiteral("RNA1{R(A)P.P}$$$$V2.0"),
                 QStringLiteral("RNA1{R(A).R(C)}$$$$V2.0"),
                 QStringLiteral("RNA1{R(A)..R(C)}$$$$V2.0")
             }) {
            BiopolymerImportSession sBad(badHelm);
            CHECK(!sBad.canCommit(), "invalid HELM phosphate placement rejected");
        }
        {
            BiopolymerImportSession goodHelm1(QStringLiteral("RNA1{P.R(A)P.R(C)P}$$$$V2.0"));
            CHECK(goodHelm1.canCommit() &&
                  goodHelm1.parsedChains().first().has5PrimePhosphate &&
                  goodHelm1.parsedChains().first().has3PrimePhosphate,
                  "valid HELM with 5' and 3' terminal P succeeds");
            BiopolymerImportSession goodHelm2(QStringLiteral("RNA1{R(A).P.R(C)}$$$$V2.0"));
            CHECK(goodHelm2.canCommit() &&
                  !goodHelm2.parsedChains().first().has5PrimePhosphate &&
                  !goodHelm2.parsedChains().first().has3PrimePhosphate,
                  "valid HELM with dot-separated internal P succeeds without fake terminal flags");
        }
        for (const QString& badIdtStr : {
                 QStringLiteral("A/5Phos/C"),
                 QStringLiteral("A/3Phos/C"),
                 QStringLiteral("/3Phos/AC"),
                 QStringLiteral("/5Phos//5Phos/AC")
             }) {
            BiopolymerImportSession sBad(badIdtStr);
            CHECK(!sBad.canCommit(), "invalid IDT phosphate placement rejected");
            if (!sBad.parsedChains().isEmpty()) {
                CHECK(!sBad.parsedChains().first().has5PrimePhosphate &&
                      !sBad.parsedChains().first().has3PrimePhosphate,
                      "invalid IDT does not set false terminal phosphate flags");
            }
        }
        for (const QString& badAxoStr : {
                 QStringLiteral("5'-ApC-3'"),
                 QStringLiteral("5'-ppAC-3'"),
                 QStringLiteral("5'-ACpp-3'")
             }) {
            BiopolymerImportSession sBad(badAxoStr);
            CHECK(!sBad.canCommit(), "invalid AxoLabs phosphate placement rejected");
            if (!sBad.parsedChains().isEmpty()) {
                CHECK(!sBad.parsedChains().first().has5PrimePhosphate &&
                      !sBad.parsedChains().first().has3PrimePhosphate,
                      "invalid AxoLabs does not set false terminal phosphate flags");
            }
        }
        {
            BiopolymerImportSession goodAxo(QStringLiteral("5'-pACGUp-3'"));
            CHECK(goodAxo.canCommit() &&
                  goodAxo.parsedChains().first().has5PrimePhosphate &&
                  goodAxo.parsedChains().first().has3PrimePhosphate,
                  "valid AxoLabs 5'-pACGUp-3' succeeds with both terminal phosphates");
        }
    }

    // Valid AxoLabs RNA, blocked 2'-F / PS
    {
        BiopolymerImportSession s(QStringLiteral("5'-ACGU-3'"));
        CHECK(s.format() == ImportFormat::AxoLabs && s.canCommit(), "valid AxoLabs 5'-ACGU-3' parses");
        DocumentState doc;
        CHECK(doc.importBiopolymerReplace(s), "AxoLabs RNA commits");
        CHECK(adapter.validateChainExpansion(doc.molecule(), doc.biopolymerState(), doc.biopolymerState().chainIds().first()),
              "AxoLabs RNA validates CIP & ownership");

        BiopolymerImportSession badAxo(QStringLiteral("5'-AfsC-3'"));
        CHECK(!badAxo.canCommit() && !badAxo.blockingIssues().isEmpty(),
              "AxoLabs modified 2'-F/PS strand blocked");
    }
}

static void test_ambiguityPreviewBlocksCommitAndTypeAwareness() {
    std::printf("--- Test: ambiguity preview blocks commit & type-aware alphabets ---\n");
    {
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Peptide;
        BiopolymerImportSession s(QStringLiteral("ACXDEF"), opts);
        CHECK(!s.canCommit(), "Peptide ACXDEF blocked by 'X'");
        const ImportPreview preview = s.generatePreview();
        CHECK(preview.commitBlocked && preview.chainCount == 1 && !preview.blockingIssues.isEmpty(),
              "ambiguity preview populated while commitBlocked==true");
        CHECK(preview.blockingIssues.first().location.line == 1 && preview.blockingIssues.first().location.column == 3,
              "ambiguity 'X' reported at line 1 col 3");
        DocumentState doc;
        CHECK(!doc.importBiopolymerReplace(s), "commit refused for ambiguous peptide");
        CHECK(!doc.hasBiopolymerData(), "doc unchanged on refused ambiguous commit");
    }
    {
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::DNA;
        BiopolymerImportSession s(QStringLiteral("ACNGT"), opts);
        CHECK(!s.canCommit(), "DNA ACNGT blocked by 'N'");
        const ImportPreview preview = s.generatePreview();
        CHECK(preview.commitBlocked && preview.chainCount == 1, "DNA ambiguity preview populated");
    }
    {
        // U is canonical in RNA (NOT ambiguous!)
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::RNA;
        BiopolymerImportSession rna(QStringLiteral("ACGU"), opts);
        CHECK(rna.canCommit(), "RNA ACGU succeeds ('U' not treated as ambiguous)");
    }
    {
        // R,Y,S,W,K,M,D,H,V are canonical amino acids in Peptide (NOT ambiguous!)
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Peptide;
        BiopolymerImportSession pep(QStringLiteral("RYSWKMDHV"), opts);
        CHECK(pep.canCommit(), "Peptide RYSWKMDHV succeeds (all canonical amino acids)");
    }
}

static void test_tabLevelOpenAsNewAndUndoableReplaceWithHighWater() {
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

static void test_asyncImportCoordinatorGuards() {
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

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    std::printf("Running BiopolymerImport tests...\n");
    test_draftPreservedAcrossFormatSwitches();
    test_multiFastaBoundariesAndLocations();
    test_helmIdtAxoLabsLinearAndBlocking();
    test_ambiguityPreviewBlocksCommitAndTypeAwareness();
    test_tabLevelOpenAsNewAndUndoableReplaceWithHighWater();
    test_asyncImportCoordinatorGuards();
    std::printf("Summary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
