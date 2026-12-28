#include <QtTest/QtTest>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSignalSpy>

#include "BiopolymerAsyncOperations.h"
#include "BiopolymerConnectionExtended.h"
#include "BiopolymerExportCommands.h"
#include "BiopolymerExportSession.h"
#include "BiopolymerImportSession.h"
#include "BiopolymerPerformanceBenchmark.h"
#include "BiopolymerState.h"
#include "BiopolymerVectorExport.h"
#include "BiopolymerWorkspace.h"
#include "DocumentState.h"
#include "IndigoMonomerAdapter.h"

namespace {

bool verifyRoundTrip(const QString& exported,
                     const QString& formatName,
                     PolymerType fallbackType,
                     int expectedChains,
                     int expectedTotalResidues,
                     bool expect5Phos = false,
                     bool expect3Phos = false,
                     const QStringList& expectedSequences = {},
                     const QList<PolymerType>& expectedTypes = {},
                     const QList<bool>& expect5PhosPerChain = {},
                     const QList<bool>& expect3PhosPerChain = {}) {
    ImportOptions opts;
    opts.defaultPolymerType = fallbackType;
    opts.autoResolveAmbiguous = false;
    BiopolymerImportSession sess(exported, opts);
    const ImportFormat fmt = ImportFormatRegistry::formatByName(formatName);
    if (fmt != ImportFormat::Unknown) sess.setFormat(fmt);
    const ParseResult pr = sess.parse();
    if (!pr.success || !sess.canCommit()) return false;
    const auto chains = sess.parsedChains();
    if (chains.size() != expectedChains) return false;
    if (!expectedSequences.isEmpty() && expectedSequences.size() != chains.size()) return false;
    if (!expectedTypes.isEmpty() && expectedTypes.size() != chains.size()) return false;
    if (!expect5PhosPerChain.isEmpty() && expect5PhosPerChain.size() != chains.size()) return false;
    if (!expect3PhosPerChain.isEmpty() && expect3PhosPerChain.size() != chains.size()) return false;
    int total = 0;
    for (int ci = 0; ci < chains.size(); ++ci) {
        const auto& c = chains[ci];
        total += c.monomers.size();
        if (!expectedSequences.isEmpty()) {
            QString actual;
            for (const auto& m : c.monomers) actual += m.symbol;
            if (actual != expectedSequences[ci]) return false;
        }
        const PolymerType expType = expectedTypes.isEmpty() ? fallbackType : expectedTypes[ci];
        if (expType != PolymerType::Unknown && c.polymerType != expType) return false;
        const bool exp5 = expect5PhosPerChain.isEmpty() ? expect5Phos : expect5PhosPerChain[ci];
        const bool exp3 = expect3PhosPerChain.isEmpty() ? expect3Phos : expect3PhosPerChain[ci];
        if (c.has5PrimePhosphate != exp5) return false;
        if (c.has3PrimePhosphate != exp3) return false;
    }
    return total == expectedTotalResidues;
}

} // namespace

class BiopolymerExportTest : public QObject {
    Q_OBJECT

private slots:
    void testSnapshotIsolationAndAsyncWorker() {
        DocumentState doc;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral("ACDEF"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));

        const quint64 capturedRev = doc.chemistryRevision();
        BiopolymerExportSnapshot snap = BiopolymerExportSnapshot::capture(
            doc.biopolymerState(), 7, capturedRev, QStringLiteral("SnapDoc"));

        // Mutate/wipe the live document after snapshot capture.
        for (int cid : doc.biopolymerChainIds()) doc.biopolymerState().removeChain(cid);
        QVERIFY(!doc.hasBiopolymerData());

        BiopolymerExportSession sess(snap);
        QVERIFY(!sess.hasWorkspace());
        QCOMPARE(sess.workspacePtr(), nullptr);
        QCOMPARE(sess.documentId(), 7);
        QCOMPARE(sess.documentRevision(), capturedRev);
        const ExportResult fastaRes = sess.generateFastaExport();
        QVERIFY2(fastaRes.isSuccess(), qPrintable(fastaRes.errorMessage));
        QVERIFY(fastaRes.outputText.contains(QStringLiteral("ACDEF")));
        QCOMPARE(fastaRes.documentRevision, capturedRev);

        // Async ExportTask runs strictly from snapshot even after live workspace doc is wiped.
        DocumentState doc2;
        QVERIFY2(doc2.importBiopolymerReplace(QStringLiteral("GHIKL"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));
        BiopolymerWorkspace ws(doc2);
        BiopolymerExportSnapshot snap2 = BiopolymerExportSnapshot::capture(
            doc2.biopolymerState(), 2, doc2.chemistryRevision(), QStringLiteral("AsyncDoc"));
        BiopolymerAsyncOperations asyncOps(ws);
        QSignalSpy finishedSpy(&asyncOps, &BiopolymerAsyncOperations::operationFinished);
        const OperationId opId = asyncOps.startExport(QStringLiteral("helm"), snap2);
        for (int cid : doc2.biopolymerChainIds()) doc2.biopolymerState().removeChain(cid);
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QCOMPARE(asyncOps.getOperationStatus(opId), OperationStatus::Completed);
        QCOMPARE(finishedSpy.at(0).at(1).toString(), QStringLiteral("PEPTIDE1{G.H.I.K.L}$$$$V2.0"));
        asyncOps.cleanupFinishedOperations();
    }

    void testCooperativeCancelSuppressesPublish() {
        DocumentState doc;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral("ACDEFGHIK"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));
        BiopolymerWorkspace ws(doc);
        BiopolymerExportSnapshot snap = BiopolymerExportSnapshot::capture(doc.biopolymerState(), 1, doc.chemistryRevision(), QStringLiteral("Cancel"));

        VectorExportTask task(OperationId(99), ws, QStringLiteral("svg"), snap, {});
        QSignalSpy finishedSpy(&task, &AsyncTask::finished);
        task.cancel();
        task.execute();
        QCOMPARE(finishedSpy.count(), 0);
        QCOMPARE(task.progress().status, OperationStatus::Cancelled);
    }

    void testFullR1CapabilityMatrix() {
        // 1. Empty document -> Unsupported across all 5 formats + SVG/PDF
        BiopolymerState emptyState;
        BiopolymerExportSession emptySess(BiopolymerExportSnapshot::capture(emptyState));
        for (ExportFormat fmt : allExportFormats()) {
            const ExportCapability cap = emptySess.assessCapability(fmt);
            QVERIFY(!cap.isSupported);
            QCOMPARE(cap.statusMessage, QStringLiteral("Unsupported"));
            QVERIFY(!cap.blockedReasons.isEmpty());
        }
        BiopolymerVectorExport emptyVec(emptyState);
        QVERIFY(!emptyVec.generateSvg().isSuccess());
        QVERIFY(!emptyVec.generatePdf().isSuccess());

        // 2. Invalidated residue -> Unsupported across all 5 formats + SVG/PDF
        DocumentState invalidDoc;
        QString err;
        QVERIFY2(invalidDoc.importBiopolymerReplace(QStringLiteral("ACD"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));
        const int firstCid = invalidDoc.biopolymerChainIds().first();
        const int firstRid = invalidDoc.biopolymerState().residueIdsInChain(firstCid).first();
        const AtomId aid = invalidDoc.biopolymerState().residue(firstRid)->ownedAtomIds.first();
        invalidDoc.changeAtomLabel(aid, QStringLiteral("S"));
        BiopolymerExportSession invSess(BiopolymerExportSnapshot::capture(invalidDoc.biopolymerState()));
        for (ExportFormat fmt : allExportFormats()) {
            const ExportCapability cap = invSess.assessCapability(fmt);
            QVERIFY(!cap.isSupported);
            QCOMPARE(cap.statusMessage, QStringLiteral("Unsupported"));
        }
        BiopolymerVectorExport invVec(invalidDoc.biopolymerState());
        QVERIFY(!invVec.generateSvg().isSuccess());
        QVERIFY(!invVec.generatePdf().isSuccess());

        // 3. Multi-chain (Peptide + DNA): Sequence/IDT/AxoLabs Unsupported; FASTA/HELM Success
        DocumentState multiDoc;
        ImportOptions multiOpts;
        multiOpts.defaultPolymerType = PolymerType::Unknown;
        QVERIFY2(multiDoc.importBiopolymerReplace(QStringLiteral(">Pep peptide\nACD\n>Oligo dna\nACGT"), QStringLiteral("FASTA"), multiOpts, &err),
                 qPrintable(err));
        BiopolymerExportSession multiSess(BiopolymerExportSnapshot::capture(multiDoc.biopolymerState()));
        QCOMPARE(multiSess.assessCapability(ExportFormat::Sequence).statusMessage, QStringLiteral("Unsupported"));
        QCOMPARE(multiSess.assessCapability(ExportFormat::Idt).statusMessage, QStringLiteral("Unsupported"));
        QCOMPARE(multiSess.assessCapability(ExportFormat::AxoLabs).statusMessage, QStringLiteral("Unsupported"));
        QCOMPARE(multiSess.assessCapability(ExportFormat::Fasta).statusMessage, QStringLiteral("Success"));
        QCOMPARE(multiSess.assessCapability(ExportFormat::Helm).statusMessage, QStringLiteral("Success"));

        // 4. Peptide on IDT / AxoLabs -> Unsupported
        DocumentState pepDoc;
        QVERIFY2(pepDoc.importBiopolymerReplace(QStringLiteral("ACDE"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                 qPrintable(err));
        BiopolymerExportSession pepSess(BiopolymerExportSnapshot::capture(pepDoc.biopolymerState()));
        QCOMPARE(pepSess.assessCapability(ExportFormat::Idt).statusMessage, QStringLiteral("Unsupported"));
        QCOMPARE(pepSess.assessCapability(ExportFormat::AxoLabs).statusMessage, QStringLiteral("Unsupported"));
        QCOMPARE(pepSess.assessCapability(ExportFormat::Sequence).statusMessage, QStringLiteral("Success"));
        QCOMPARE(pepSess.assessCapability(ExportFormat::Fasta).statusMessage, QStringLiteral("Success"));
        QCOMPARE(pepSess.assessCapability(ExportFormat::Helm).statusMessage, QStringLiteral("Success"));

        // 5. M6 features -> Unsupported across all 5 formats
        auto verifyAllBlocked = [](const BiopolymerState& s) {
            BiopolymerExportSession es(BiopolymerExportSnapshot::capture(s));
            for (ExportFormat fmt : allExportFormats()) {
                QCOMPARE(es.assessCapability(fmt).statusMessage, QStringLiteral("Unsupported"));
                QVERIFY(!es.assessCapability(fmt).isSupported);
            }
        };
        {
            BiopolymerState modState(pepDoc.biopolymerState());
            BiopolymerModification mod;
            mod.modificationId = modState.allocateModificationId();
            mod.residueId = modState.allResidueIds().first();
            mod.type = ModificationType::Phosphorylation;
            mod.name = QStringLiteral("Phosphorylation");
            QVERIFY(modState.addModification(mod));
            verifyAllBlocked(modState);
        }
        {
            BiopolymerState termState(pepDoc.biopolymerState());
            BiopolymerTerminal t(termState.allocateTerminalId(), termState.chainIds().first(),
                                 TerminalType::Acetyl, TerminalPosition::First, QStringLiteral("Acetyl"));
            QVERIFY(termState.addTerminal(t));
            verifyAllBlocked(termState);
        }
        {
            BiopolymerState ssState(pepDoc.biopolymerState());
            const QList<int> rids = ssState.allResidueIds();
            ssState.setResidueConnection(rids[0], rids[1], 999, QStringLiteral("disulfide"));
            verifyAllBlocked(ssState);
        }
        {
            DocumentState ccDoc;
            QVERIFY2(ccDoc.importBiopolymerReplace(QStringLiteral("CC"), QStringLiteral("Sequence"), ImportOptions{}, &err),
                     qPrintable(err));
            BiopolymerState extState(ccDoc.biopolymerState());
            ExtendedConnectionManager mgr(extState);
            const int cid = extState.chainIds().first();
            const QList<int> rids = extState.residueIdsInChain(cid);
            BiopolymerDisulfide ds;
            ds.chainId1 = cid;
            ds.chainId2 = cid;
            ds.residueId1 = rids[0];
            ds.residueId2 = rids[1];
            ds.bondId = 1;
            ds.isValid = true;
            const int extId = extState.allocateExtendedConnectionId();
            BiopolymerExtendedConnection ec = BiopolymerExtendedConnection::createDisulfide(extId, ds);
            QVERIFY(mgr.addExtendedConnection(ec) > 0);
            verifyAllBlocked(extState);
        }

        // 6. Lossy simplification: DNA with 5'-PO4 -> HELM/IDT/AxoLabs Success; Sequence/FASTA ConversionRequired
        DocumentState phosDoc;
        QVERIFY2(phosDoc.importBiopolymerReplace(QStringLiteral("/5Phos/ACGT"), QStringLiteral("IDT"), ImportOptions{}, &err),
                 qPrintable(err));
        BiopolymerExportSession phosSess(BiopolymerExportSnapshot::capture(phosDoc.biopolymerState()));
        QCOMPARE(phosSess.assessCapability(ExportFormat::Helm).statusMessage, QStringLiteral("Success"));
        QCOMPARE(phosSess.assessCapability(ExportFormat::Idt).statusMessage, QStringLiteral("Success"));
        QCOMPARE(phosSess.assessCapability(ExportFormat::AxoLabs).statusMessage, QStringLiteral("Success"));
        QCOMPARE(phosSess.assessCapability(ExportFormat::Sequence).statusMessage, QStringLiteral("ConversionRequired"));
        QCOMPARE(phosSess.assessCapability(ExportFormat::Fasta).statusMessage, QStringLiteral("ConversionRequired"));
        QVERIFY(phosSess.assessCapability(ExportFormat::Sequence).needsUserConfirmation());
        QVERIFY(phosSess.assessCapability(ExportFormat::Fasta).needsUserConfirmation());

        ExportOptions noConfirm;
        noConfirm.forceSimplification = false;
        QVERIFY(!phosSess.generateExport(ExportFormat::Sequence, noConfirm).isSuccess());
        QVERIFY(!phosSess.generateExport(ExportFormat::Fasta, noConfirm).isSuccess());

        ExportOptions confirmed;
        confirmed.forceSimplification = true;
        QVERIFY(phosSess.generateExport(ExportFormat::Sequence, confirmed).isSuccess());
        QVERIFY(phosSess.generateExport(ExportFormat::Fasta, confirmed).isSuccess());
    }

    void testFormatRoundTrips() {
        QString err;
        // Peptide
        DocumentState pep;
        QVERIFY2(pep.importBiopolymerReplace(QStringLiteral("ACDEF"), QStringLiteral("Sequence"), ImportOptions{}, &err), qPrintable(err));
        BiopolymerExportSession pepSess(BiopolymerExportSnapshot::capture(pep.biopolymerState()));
        QVERIFY(verifyRoundTrip(pepSess.generateSequenceExport().outputText, QStringLiteral("Sequence"), PolymerType::Peptide, 1, 5, false, false, {QStringLiteral("ACDEF")}));
        QVERIFY(verifyRoundTrip(pepSess.generateFastaExport().outputText, QStringLiteral("FASTA"), PolymerType::Peptide, 1, 5, false, false, {QStringLiteral("ACDEF")}));
        QVERIFY(verifyRoundTrip(pepSess.generateHelmExport().outputText, QStringLiteral("HELM"), PolymerType::Peptide, 1, 5, false, false, {QStringLiteral("ACDEF")}));

        // DNA with 5'-PO4 and 3'-PO4
        DocumentState dna;
        QVERIFY2(dna.importBiopolymerReplace(QStringLiteral("/5Phos/ACGT/3Phos/"), QStringLiteral("IDT"), ImportOptions{}, &err), qPrintable(err));
        BiopolymerExportSession dnaSess(BiopolymerExportSnapshot::capture(dna.biopolymerState()));
        const QString dnaHelm = dnaSess.generateHelmExport().outputText;
        const QString dnaIdt = dnaSess.generateIdtExport().outputText;
        const QString dnaAxo = dnaSess.generateAxoLabsExport().outputText;
        QVERIFY2(dnaHelm == QStringLiteral("RNA1{P.[dR](A)P.[dR](C)P.[dR](G)P.[dR](T)P}$$$$V2.0"), qPrintable(dnaHelm));
        QVERIFY2(dnaIdt == QStringLiteral("/5Phos/ACGT/3Phos/"), qPrintable(dnaIdt));
        QVERIFY2(dnaAxo == QStringLiteral("5'-pdAdCdGdTp-3'"), qPrintable(dnaAxo));
        QVERIFY(verifyRoundTrip(dnaHelm, QStringLiteral("HELM"), PolymerType::DNA, 1, 4, true, true, {QStringLiteral("ACGT")}));
        QVERIFY(verifyRoundTrip(dnaIdt, QStringLiteral("IDT"), PolymerType::DNA, 1, 4, true, true, {QStringLiteral("ACGT")}));
        QVERIFY(verifyRoundTrip(dnaAxo, QStringLiteral("AxoLabs"), PolymerType::DNA, 1, 4, true, true, {QStringLiteral("ACGT")}));

        // RNA unmodified
        DocumentState rna;
        QVERIFY2(rna.importBiopolymerReplace(QStringLiteral("5'-ACGU-3'"), QStringLiteral("AxoLabs"), ImportOptions{}, &err), qPrintable(err));
        BiopolymerExportSession rnaSess(BiopolymerExportSnapshot::capture(rna.biopolymerState()));
        const QString rnaHelm = rnaSess.generateHelmExport().outputText;
        const QString rnaIdt = rnaSess.generateIdtExport().outputText;
        const QString rnaAxo = rnaSess.generateAxoLabsExport().outputText;
        QVERIFY2(rnaHelm == QStringLiteral("RNA1{R(A)P.R(C)P.R(G)P.R(U)}$$$$V2.0"), qPrintable(rnaHelm));
        QVERIFY2(rnaIdt == QStringLiteral("rArCrGrU"), qPrintable(rnaIdt));
        QVERIFY2(rnaAxo == QStringLiteral("5'-ACGU-3'"), qPrintable(rnaAxo));
        QVERIFY(verifyRoundTrip(rnaHelm, QStringLiteral("HELM"), PolymerType::RNA, 1, 4, false, false, {QStringLiteral("ACGU")}));
        QVERIFY(verifyRoundTrip(rnaIdt, QStringLiteral("IDT"), PolymerType::RNA, 1, 4, false, false, {QStringLiteral("ACGU")}));
        QVERIFY(verifyRoundTrip(rnaAxo, QStringLiteral("AxoLabs"), PolymerType::RNA, 1, 4, false, false, {QStringLiteral("ACGU")}));

        // Multi-chain Peptide + DNA + RNA via HELM
        DocumentState multi;
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        QVERIFY2(multi.importBiopolymerReplace(
            QStringLiteral(">P peptide\nACD\n>D dna\nACGT\n>R rna\nACGU"),
            QStringLiteral("FASTA"), opts, &err), qPrintable(err));
        BiopolymerExportSession multiSess(BiopolymerExportSnapshot::capture(multi.biopolymerState()));
        const QString multiHelm = multiSess.generateHelmExport().outputText;
        QVERIFY2(verifyRoundTrip(multiHelm, QStringLiteral("HELM"), PolymerType::Unknown, 3, 11, false, false,
                                 {QStringLiteral("ACD"), QStringLiteral("ACGT"), QStringLiteral("ACGU")},
                                 {PolymerType::Peptide, PolymerType::DNA, PolymerType::RNA},
                                 {false, false, false}, {false, false, false}), qPrintable(multiHelm));
    }

    void testOutdatedRevisionContract() {
        DocumentState doc;
        QString err;
        QVERIFY2(doc.importBiopolymerReplace(QStringLiteral("ACDE"), QStringLiteral("Sequence"), ImportOptions{}, &err), qPrintable(err));
        BiopolymerWorkspace ws(doc);

        const QVariantMap exp = ws.runExport(QStringLiteral("FASTA"));
        QVERIFY(exp.value("ok").toBool());
        const quint64 expRev = exp.value("documentRevision").toULongLong();
        QCOMPARE(expRev, doc.chemistryRevision());

        // Pure selection change must NOT mark export outdated
        ws.selectPosition(2, false, false);
        QCOMPARE(doc.chemistryRevision(), expRev);

        // Chemical edit MUST advance chemistryRevision (outdated export detected)
        const QVariantMap ins = ws.insertResidueAt(2, QStringLiteral("G"));
        QVERIFY(ins.value("ok").toBool());
        QVERIFY(doc.chemistryRevision() != expRev);
    }

    void testVectorExportSvgMonochromeLegendAndPdf() {
        DocumentState doc;
        QString err;
        ImportOptions opts;
        opts.defaultPolymerType = PolymerType::Unknown;
        QVERIFY2(doc.importBiopolymerReplace(
            QStringLiteral(">Pep peptide\nACD\n>Oligo dna\nACGT"),
            QStringLiteral("FASTA"), opts, &err), qPrintable(err));

        BiopolymerVectorExport exporter(doc.biopolymerState());
        exporter.initialize(1, doc.chemistryRevision(), QStringLiteral("MultiTest"));

        VectorExportOptions svgOpts = BiopolymerVectorExport::defaultOptions(VectorExportFormat::Svg);
        svgOpts.includeNumbering = true;
        svgOpts.includeDirection = true;
        svgOpts.includeLegends = true;
        svgOpts.monochrome = false;

        const VectorExportResult svgRes = exporter.generateSvg(svgOpts);
        QVERIFY2(svgRes.isSuccess(), qPrintable(svgRes.errorMessage));
        QVERIFY(svgRes.outputData.contains(QString::fromUtf8("N\u2192C")));
        QVERIFY(svgRes.outputData.contains(QString::fromUtf8("5'\u21923'")));
        QVERIFY(svgRes.outputData.contains(QStringLiteral(">Chains<")));
        QVERIFY(svgRes.outputData.contains(QStringLiteral(">1<")));

        // Verify legend does NOT overlap residue boxes
        const auto residues = exporter.calculateResidueLayout(svgOpts);
        const auto conns = exporter.calculateConnectionLayout(residues, svgOpts);
        const auto legends = exporter.calculateLegends(residues, conns, svgOpts);
        QVERIFY(!legends.isEmpty());
        for (const auto& res : residues) {
            QVERIFY(!legends.first().bounds.intersects(res.bounds));
        }

        // Strict monochrome check: every #RRGGBB in SVG must be #000000 or #FFFFFF
        VectorExportOptions monoOpts = svgOpts;
        monoOpts.monochrome = true;
        const VectorExportResult monoRes = exporter.generateSvg(monoOpts);
        QVERIFY2(monoRes.isSuccess(), qPrintable(monoRes.errorMessage));
        QVERIFY(monoRes.outputData.contains(QStringLiteral("fill=\"#FFFFFF\"")));
        QVERIFY(monoRes.outputData.contains(QStringLiteral("stroke=\"#000000\"")));
        static const QRegularExpression kHex(QStringLiteral("#([0-9A-Fa-f]{6})"));
        auto it = kHex.globalMatch(monoRes.outputData);
        while (it.hasNext()) {
            const QString hex = it.next().captured(1).toUpper();
            QVERIFY2(hex == QLatin1String("000000") || hex == QLatin1String("FFFFFF"),
                     qPrintable(QStringLiteral("Non-monochrome color #%1 found in monochrome SVG").arg(hex)));
        }

        // Real PDF bytes
        const VectorExportResult pdfRes = exporter.generatePdf(svgOpts);
        QVERIFY2(pdfRes.isSuccess(), qPrintable(pdfRes.errorMessage));
        QVERIFY(pdfRes.toByteArray().startsWith("%PDF-"));
        QVERIFY(pdfRes.toByteArray().size() > 200);
    }

    void testSchematicAndAtomisticBenchmarks() {
        for (int n : {100, 1000, 10000}) {
            DocumentState doc;
            BiopolymerState& bio = doc.biopolymerState();
            const int cid = bio.addChain(QStringLiteral("Bench"), PolymerType::Peptide);
            static const char kAA[] = "ACDEFGHIKLMNPQRSTVWY";
            for (int i = 0; i < n; ++i) {
                MonomerIdentity id;
                id.symbol = QString(QLatin1Char(kAA[i % 20]));
                id.alias = id.symbol;
                id.monomerClass = QStringLiteral("AminoAcid");
                bio.addResidue(cid, id, i + 1);
            }
            BiopolymerWorkspace ws(doc);
            ws.onDocumentChanged();
            BiopolymerResidueListModel* model = ws.residueModel();
            QVERIFY(model != nullptr);
            QCOMPARE(model->rowCount(), n);

            QElapsedTimer viewTimer;
            viewTimer.start();
            int readSum = 0;
            const int visible = std::min(60, n);
            for (int row = 0; row < visible; ++row) {
                readSum += model->data(model->index(row, 0), BiopolymerResidueListModel::SymbolRole).toString().size();
            }
            const qint64 viewMs = viewTimer.elapsed();
            QVERIFY(readSum == visible);
            QVERIFY2(viewMs < 33, qPrintable(QStringLiteral("Schematic window read %1 took %2 ms").arg(n).arg(viewMs)));

            QElapsedTimer selTimer;
            selTimer.start();
            ws.selectPosition(n / 2, false, false);
            const qint64 selMs = selTimer.elapsed();
            QVERIFY2(selMs < 100, qPrintable(QStringLiteral("Schematic selection %1 took %2 ms").arg(n).arg(selMs)));
            qInfo("BENCH schematic n=%d: windowRead=%lldms selection=%lldms", n, viewMs, selMs);

            if (n == 10000) {
                BiopolymerPerformanceBenchmark bench(ws);
                const auto expBench = bench.benchmarkExportGeneration(n);
                qInfo("BENCH schematic export n=%d: %lldms", n, expBench.elapsedMilliseconds);
            }
        }

        // Atomistic 100-residue expand + selection sync
        DocumentState atomDoc;
        QString seq100;
        static const char kAA[] = "ACDEFGHIKLMNPQRSTVWY";
        for (int i = 0; i < 100; ++i) seq100.append(QLatin1Char(kAA[i % 20]));
        QString err;
        QElapsedTimer expTimer;
        expTimer.start();
        QVERIFY2(atomDoc.importBiopolymerReplace(seq100, QStringLiteral("Sequence"), ImportOptions{}, &err), qPrintable(err));
        const qint64 expand100Ms = expTimer.elapsed();
        BiopolymerWorkspace atomWs(atomDoc);
        QElapsedTimer syncTimer;
        syncTimer.start();
        atomWs.selectPosition(50, false, false);
        const qint64 sync100Ms = syncTimer.elapsed();
        QVERIFY2(sync100Ms < 100, qPrintable(QStringLiteral("Atomistic 100 sync took %1 ms").arg(sync100Ms)));
        qInfo("BENCH atomistic n=100: expand=%lldms selectionSync=%lldms atoms=%d",
              expand100Ms, sync100Ms, atomDoc.molecule().atomCount());
    }

    void testFormatRequiresConversionTerminalPhosphates() {
        DocumentState phosDoc;
        QString err;
        QVERIFY2(phosDoc.importBiopolymerReplace(QStringLiteral("/5Phos/ACGT"), QStringLiteral("IDT"), ImportOptions{}, &err),
                 qPrintable(err));
        const DocumentState& cPhos = phosDoc;
        QVERIFY(ExportCapability::formatRequiresConversion(ExportFormat::Sequence, cPhos.biopolymerState()));
        QVERIFY(ExportCapability::formatRequiresConversion(ExportFormat::Fasta, cPhos.biopolymerState()));
        QVERIFY(!ExportCapability::formatRequiresConversion(ExportFormat::Idt, cPhos.biopolymerState()));

        DocumentState plainDoc;
        ImportOptions dnaOpts;
        dnaOpts.defaultPolymerType = PolymerType::DNA;
        QVERIFY2(plainDoc.importBiopolymerReplace(QStringLiteral("ACGT"), QStringLiteral("Sequence"),
                                                  dnaOpts, &err),
                 qPrintable(err));
        const DocumentState& cPlain = plainDoc;
        QVERIFY(!ExportCapability::formatRequiresConversion(ExportFormat::Sequence, cPlain.biopolymerState()));
        QVERIFY(!ExportCapability::formatRequiresConversion(ExportFormat::Fasta, cPlain.biopolymerState()));
    }
};

QTEST_MAIN(BiopolymerExportTest)
#include "biopolymer_export_test.moc"
