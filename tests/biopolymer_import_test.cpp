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

#include "biopolymer_import_test_common.h"

int g_pass = 0;
int g_fail = 0;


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
    {
        // Auto (PolymerType::Unknown) infers DNA for ACGT FASTA record.
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        BiopolymerImportSession dnaAuto(QStringLiteral(">seq\nACGT"), opts);
        const ImportPreview preview = dnaAuto.generatePreview();
        CHECK(dnaAuto.canCommit() && preview.chains.size() == 1 &&
                  preview.chains[0].polymerType == PolymerType::DNA &&
                  preview.chains[0].residueCount == 4,
              "Auto FASTA ACGT infers PolymerType::DNA with 4 residues");
    }
    {
        // Trailing '*' stop codon on peptide FASTA is trimmed with STOP_CODON_TRIMMED warning.
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Peptide;
        BiopolymerImportSession stopPep(QStringLiteral(">p\nACDE*"), opts);
        const ImportPreview preview = stopPep.generatePreview();
        bool sawStopWarning = false;
        for (const ImportIssue& w : preview.warnings) {
            if (w.code == QLatin1String("STOP_CODON_TRIMMED")) {
                sawStopWarning = true;
                break;
            }
        }
        CHECK(stopPep.canCommit() && preview.chains.size() == 1 &&
                  preview.chains[0].residueCount == 4 && sawStopWarning,
              "Peptide FASTA ACDE* trims stop codon to 4 residues with STOP_CODON_TRIMMED warning");
    }
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    std::printf("Running BiopolymerImport tests...\n");
    test_draftPreservedAcrossFormatSwitches();
    test_multiFastaBoundariesAndLocations();
    test_helmIdtAxoLabsLinearAndBlocking();
    test_ambiguityPreviewBlocksCommitAndTypeAwareness();
    runBiopolymerImportTabTests();
    std::printf("Summary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
