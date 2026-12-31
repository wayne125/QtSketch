// Sequence, FASTA, HELM and IDT import, and batch files, through IndigoService.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <cmath>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QTemporaryDir>
#include <QUrl>
#include <QGuiApplication>
#include <QTimer>
#include "app/IndigoService.h"
#include "app/AppPreferencesService.h"
#include "app/NameToStructure.h"
#include "molecule/EditableMolecule.h"
#include "indigo.h"

#include "indigo_service_test_common.h"

int g_pass = 0, g_fail = 0;

// One service for the whole run, as in the app: its destructor closes the session of this thread.
IndigoService* g_service = nullptr;
unsigned long long g_testSession = 0;

// Gross formula of the imported structure, or the error text.
static QString import(const std::function<void(IndigoService&)>& start, bool* spread = nullptr,
                      QString* smiles = nullptr) {
    IndigoService& service = *g_service;
    QString molfile, error = QStringLiteral("no answer");
    QEventLoop loop;
    QObject::connect(&service, &IndigoService::biopolymerLoaded, &loop, [&](const QString& m) { molfile = m; loop.quit(); });
    QObject::connect(&service, &IndigoService::biopolymerLoadError, &loop, [&](const QString& e) { error = e; loop.quit(); });
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    QTimer::singleShot(0, &loop, [&]() { start(service); });
    loop.exec();
    if (molfile.isEmpty()) return error;
    const int mol = indigoLoadMoleculeFromString(molfile.toUtf8().constData());
    if (mol < 0) return QString::fromUtf8(indigoGetLastError());
    if (spread) {
        double lo = 1e9, hi = -1e9;
        const int atoms = indigoIterateAtoms(mol);
        int atom;
        while ((atom = indigoNext(atoms)) > 0) {
            if (const float* xyz = indigoXYZ(atom)) { lo = std::min<double>(lo, xyz[0]); hi = std::max<double>(hi, xyz[0]); }
            indigoFree(atom);
        }
        indigoFree(atoms);
        *spread = hi - lo > 5.0;
    }
    if (smiles) *smiles = QString::fromUtf8(indigoCanonicalSmiles(mol));
    const int formula = indigoGrossFormula(mol);
    const QString text = QString::fromUtf8(indigoToString(formula));
    indigoFree(formula);
    indigoFree(mol);
    return text;
}

// Records and note from a batch file, as the main window receives them.
static QJsonArray batch(const std::function<void(IndigoService&)>& start, QString* note) {
    IndigoService& service = *g_service;
    QJsonArray records;
    *note = QStringLiteral("no answer");
    QEventLoop loop;
    QObject::connect(&service, &IndigoService::batchParsed, &loop, [&](int count, const QString& e) {
        *note = e;
        for (const SdfBatch::BatchRecord& r : service.takeParsedBatch()) {
            QJsonObject fields;
            for (const auto& f : r.props) fields[f.first] = f.second;
            records.append(QJsonObject{{"molfile", r.molfileText}, {"label", r.label}, {"fields", fields}});
        }
        CHECK(count == records.size(), "the count is the number of records handed over");
        loop.quit();
    });
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    QTimer::singleShot(0, &loop, [&]() { start(service); });
    loop.exec();
    return records;
}

static QString writeFile(const QTemporaryDir& dir, const char* name, const QByteArray& bytes) {
    const QString path = dir.filePath(QString::fromLatin1(name));
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(bytes);
    return path;
}

// Mean bond length, and the angle of the first bond in degrees, of a molfile record.
QPair<double, double> bondLengthAndAngle(const QString& molfile) {
    const int mol = indigoLoadMoleculeFromString(molfile.toUtf8().constData());
    if (mol < 0) return {-1, 0};
    double sum = 0, angle = 0;
    int count = 0;
    const int bonds = indigoIterateBonds(mol);
    int bond;
    while ((bond = indigoNext(bonds)) > 0) {
        const int a = indigoSource(bond), b = indigoDestination(bond);
        const QPointF pa(indigoXYZ(a)[0], indigoXYZ(a)[1]), pb(indigoXYZ(b)[0], indigoXYZ(b)[1]);
        if (count == 0) angle = std::atan2(pb.y() - pa.y(), pb.x() - pa.x()) * 180.0 / M_PI;
        sum += std::hypot(pb.x() - pa.x(), pb.y() - pa.y());
        ++count;
        indigoFree(a); indigoFree(b); indigoFree(bond);
    }
    indigoFree(bonds);
    indigoFree(mol);
    return {count ? sum / count : 0, angle};
}

// Position of the first atom in a molfile record.
static QPointF firstAtom(const QString& molfile) {
    const int mol = indigoLoadMoleculeFromString(molfile.toUtf8().constData());
    if (mol < 0) return QPointF(1e9, 1e9);
    const int atom = indigoGetAtom(mol, 0);
    const float* xyz = indigoXYZ(atom);
    const QPointF p(xyz[0], xyz[1]);
    indigoFree(atom);
    indigoFree(mol);
    return p;
}

static void testBatchFiles() {
    QTemporaryDir dir;
    QString note;

    // A SMILES file with two lines Indigo cannot read.
    const QString smi = writeFile(dir, "b.smi", "CCO ethanol\nC1CC bad\nc1ccccc1 benzene\nXx(=O nonsense\nCCN\n");
    QJsonArray records = batch([&](IndigoService& s) { s.parseIndigoBatchFile(QUrl::fromLocalFile(smi), "smiles"); }, &note);
    std::printf("  smiles note: %s\n", note.toUtf8().constData());
    CHECK(records.size() == 3, "the three readable SMILES lines are loaded");
    CHECK(note.contains("2 of 5 records could not be read"), "the two unreadable lines are counted in a note");
    const QPointF e0 = firstAtom(records.at(0).toObject().value("molfile").toString());
    const QPointF e1 = firstAtom(records.at(2).toObject().value("molfile").toString());
    CHECK(e0 != QPointF(0, 0) || e1 != QPointF(0, 0), "SMILES records are still laid out");
    const QString good = writeFile(dir, "g.smi", "CCO\nCCN\n");
    records = batch([&](IndigoService& s) { s.parseIndigoBatchFile(QUrl::fromLocalFile(good), "smiles"); }, &note);
    CHECK(records.size() == 2 && note.isEmpty(), "a clean SMILES file loads with no note");

    // Windows Notepad puts a byte-order mark in front of the first line.
    const QString bom = writeFile(dir, "bom.smi", "\xEF\xBB\xBF" "CCO\nCCN\n");
    records = batch([&](IndigoService& s) { s.parseIndigoBatchFile(QUrl::fromLocalFile(bom), "smiles"); }, &note);
    CHECK(records.size() == 2 && note.isEmpty(), "a SMILES file with a byte-order mark keeps its first line");

    // More records than the picker lists are still loaded, as from an SDF file.
    QByteArray many;
    for (int i = 0; i < 620; ++i) many += "CCO\n";
    const QString big = writeFile(dir, "big.smi", many);
    records = batch([&](IndigoService& s) { s.parseIndigoBatchFile(QUrl::fromLocalFile(big), "smiles"); }, &note);
    CHECK(records.size() == 620 && note.isEmpty(), "620 SMILES lines give 620 records");
    QByteArray tooMany;
    for (int i = 0; i < IndigoService::kBatchRecordLimit + 1; ++i) tooMany += "C\n";
    const QString huge = writeFile(dir, "huge.smi", tooMany);
    QElapsedTimer timer;
    timer.start();
    records = batch([&](IndigoService& s) { s.parseIndigoBatchFile(QUrl::fromLocalFile(huge), "smiles"); }, &note);
    std::printf("  %d records in %lld ms\n", int(records.size()), timer.elapsed());
    CHECK(records.size() == IndigoService::kBatchRecordLimit && note.contains("Only the first"),
          "a file beyond the limit is cut with a note");

    // SDF text is read on a worker thread; data fields come along and broken records are counted.
    const QByteArray atomBlock = "\n\n\n  1  0  0  0  0  0  0  0  0  0999 V2000\n"
                                 "    0.0000    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0  0\nM  END\n";
    const QByteArray sdf = atomBlock + ">  <ID>\n42\n\n$$$$\nbroken\n\n\nnot a molecule\nM  END\n$$$$\n" + atomBlock + "$$$$\n";
    bool answeredInCall = false;
    records = batch([&](IndigoService& s) {
        const auto c = QObject::connect(&s, &IndigoService::batchParsed, [&]() { answeredInCall = true; });
        s.parseSdfBatch(QString::fromUtf8(sdf));
        QObject::disconnect(c);
    }, &note);
    CHECK(!answeredInCall, "the call returns before the file is read");
    CHECK(records.size() == 2 && records.at(0).toObject()["fields"].toObject()["ID"].toString() == QLatin1String("42"),
          "SDF records arrive with their data fields");
    CHECK(note.contains("1 of 3 records could not be read"), "the broken SDF record is counted in a note");
    records = batch([&](IndigoService& s) { s.parseSdfBatch("   "); }, &note);
    CHECK(records.isEmpty() && !note.isEmpty(), "an empty SDF text is answered with a message");

    // A CML record that was drawn keeps its shape and turn, at the standard bond length.
    // The test drawing is a layout turned by 90 degrees and doubled in size.
    int mol = indigoLoadMoleculeFromString("C[C@H](N)C(=O)O");
    indigoLayout(mol);
    const QPair<double, double> laidOut = bondLengthAndAngle(QString::fromUtf8(indigoMolfile(mol)));
    int atoms = indigoIterateAtoms(mol), atom;
    while ((atom = indigoNext(atoms)) > 0) {
        const float* p = indigoXYZ(atom);
        indigoSetXYZ(atom, -p[1] * 2 + 7, p[0] * 2 - 3, 0);
        indigoFree(atom);
    }
    indigoFree(atoms);
    const QPair<double, double> drawn = bondLengthAndAngle(QString::fromUtf8(indigoMolfile(mol)));
    const QString cml = writeFile(dir, "c.cml", indigoCml(mol));
    const QString cdx = dir.filePath("c.cdx");
    indigoSaveCdxToFile(mol, cdx.toUtf8().constData());
    indigoFree(mol);
    auto turn = [](double a, double b) { double d = std::fmod(std::abs(a - b), 360.0); return d > 180 ? 360 - d : d; };
    for (const char* format : {"cml", "cdx"}) {
        const QString path = QLatin1String(format) == QLatin1String("cml") ? cml : cdx;
        records = batch([&](IndigoService& s) { s.parseIndigoBatchFile(QUrl::fromLocalFile(path), format); }, &note);
        const QPair<double, double> got = records.isEmpty() ? qMakePair(-1.0, 0.0)
            : bondLengthAndAngle(records.at(0).toObject().value("molfile").toString());
        std::printf("  %s: drawn bond %.2f at %.0f deg, layout would give %.0f deg, loaded bond %.2f at %.0f deg\n",
                    format, drawn.first, drawn.second, laidOut.second, got.first, got.second);
        CHECK(records.size() == 1 && turn(got.second, drawn.second) < 1.0 && turn(got.second, laidOut.second) > 45.0,
              QLatin1String(format) == QLatin1String("cml") ? "a drawn CML record keeps its orientation"
                                                             : "a drawn CDX record keeps its orientation");
        CHECK(std::abs(got.first - 1.0) < 0.02, QLatin1String(format) == QLatin1String("cml")
              ? "a drawn CML record opens at the standard bond length" : "a drawn CDX record opens at the standard bond length");
    }

    // An RDF file of reactions gives reaction records.
    const int rxn = indigoLoadReactionFromString("CC(=O)O.OCC>>CC(=O)OCC.O");
    indigoLayout(rxn);
    const QByteArray rxnfile = indigoRxnfile(rxn);
    indigoFree(rxn);
    const QString rdf = writeFile(dir, "a.rdf", "$RDFILE 1\n$DATM 12/14/26\n$RFMT\n" + rxnfile + "$RFMT\n" + rxnfile);
    records = batch([&](IndigoService& s) { s.parseRdfBatch(QUrl::fromLocalFile(rdf)); }, &note);
    CHECK(records.size() == 2 && records.at(0).toObject().value("molfile").toString().startsWith("$RXN") && note.isEmpty(),
          "an RDF file of reactions gives reaction records");
}

// A reply carries the number of its request, so two requests that overlap cannot be mixed up.
static void testRequestNumbers() {
    IndigoService& service = *g_service;
    QHash<int, QString> names, searches;
    QEventLoop loop;
    auto done = [&]() { if (names.size() == 3 && searches.size() == 3) loop.quit(); };
    QObject::connect(&service, &IndigoService::iupacNameReady, &loop,
                     [&](const QString& name, const QString& error, int id) { names[id] = name + error; done(); });
    QObject::connect(&service, &IndigoService::substructureSearchFinished, &loop,
                     [&](const QString& result, int id) {
                         const QJsonObject o = QJsonDocument::fromJson(result.toUtf8()).object();
                         searches[id] = o.contains("error") ? QStringLiteral("error") : QString::number(o["matchCount"].toInt());
                         done();
                     });
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    QTimer::singleShot(0, &loop, [&]() {
        service.generateIupacName("CCO", 11);
        service.generateIupacName("CC", 12);
        service.generateIupacName("", 13);
        service.substructureSearch("CCO", "[#6]", 21);
        service.substructureSearch("CCCCC", "[#6]", 22);
        service.substructureSearch("CCO", "", 23);
    });
    loop.exec();
    CHECK(names.value(11) == QLatin1String("ethanol") && names.value(12) == QLatin1String("ethane"),
          "each name comes back with the number of its request");
    CHECK(!names.value(13).isEmpty(), "a refused name request is answered with its number too");
    CHECK(searches.value(21) == QLatin1String("2") && searches.value(22) == QLatin1String("5"),
          "each search result comes back with the number of its request");
    CHECK(searches.value(23) == QLatin1String("error"), "a refused search is answered with its number too");
}

static void test_clean2dSubsetKeepsOtherAtoms() {
    IndigoService& service = *g_service;
    // Benzene (indices 0..5) + propane chain (6, 7, 8) with distorted bond lengths (2.8 and 0.6).
    const int mol = indigoCreateMolecule();
    int r[6];
    for (int i = 0; i < 6; ++i) {
        r[i] = indigoAddAtom(mol, "C");
        const double ang = i * (M_PI / 3.0);
        indigoSetXYZ(r[i], static_cast<float>(1.5 * std::cos(ang)), static_cast<float>(1.5 * std::sin(ang)), 0.0f);
    }
    for (int i = 0; i < 6; ++i) indigoAddBond(r[i], r[(i + 1) % 6], i % 2 == 0 ? 2 : 1);
    const int c6 = indigoAddAtom(mol, "C"); indigoSetXYZ(c6, 4.3f, 0.0f, 0.0f); // stretched 2.8
    const int c7 = indigoAddAtom(mol, "C"); indigoSetXYZ(c7, 4.9f, 0.0f, 0.0f); // compressed 0.6
    const int c8 = indigoAddAtom(mol, "C"); indigoSetXYZ(c8, 7.7f, 0.0f, 0.0f); // stretched 2.8
    indigoAddBond(r[0], c6, 1);
    indigoAddBond(c6, c7, 1);
    indigoAddBond(c7, c8, 1);
    const QString input = QString::fromUtf8(indigoMolfile(mol));
    indigoFree(mol);

    auto readCoords = [](const QString& mf) {
        QList<QPointF> pts;
        const int m = indigoLoadMoleculeFromString(mf.toUtf8().constData());
        const int it = indigoIterateAtoms(m);
        int a;
        while ((a = indigoNext(it)) > 0) {
            const float* xyz = indigoXYZ(a);
            pts.append(QPointF(xyz[0], xyz[1]));
            indigoFree(a);
        }
        indigoFree(it);
        indigoFree(m);
        return pts;
    };
    const QList<QPointF> before = readCoords(input);

    QString out;
    QEventLoop loop;
    QObject::connect(&service, &IndigoService::clean2dFinished, &loop, [&](const QString& m) { out = m; loop.quit(); });
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    QTimer::singleShot(0, &loop, [&]() { service.clean2d(input, QVariantList{6, 7, 8}); });
    loop.exec();

    CHECK(!out.isEmpty(), "clean2dSubsetKeepsOtherAtoms: output non-empty");
    const QList<QPointF> after = readCoords(out);
    CHECK(after.size() == before.size(), "clean2dSubsetKeepsOtherAtoms: atom count preserved");
    bool ringSame = true;
    for (int i = 0; i < 6; ++i) {
        if (std::abs(after[i].x() - before[i].x()) > 1e-4 || std::abs(after[i].y() - before[i].y()) > 1e-4)
            ringSame = false;
    }
    bool chainMoved = false;
    for (int i = 6; i < 9; ++i) {
        if (std::hypot(after[i].x() - before[i].x(), after[i].y() - before[i].y()) > 1e-2)
            chainMoved = true;
    }
    CHECK(ringSame, "clean2dSubsetKeepsOtherAtoms: benzene atoms unchanged");
    CHECK(chainMoved, "clean2dSubsetKeepsOtherAtoms: distorted chain atoms moved");
}

static void test_tautomers() {
    IndigoService& service = *g_service;
    auto makeMolAtBL = [](const char* smiles, double bl) {
        const unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        QString mf;
        const int m = indigoLoadMoleculeFromString(smiles);
        if (m >= 0) {
            indigoLayout(m);
            if (std::abs(bl - 1.0) > 1e-3) {
                int it = indigoIterateAtoms(m), a;
                while ((a = indigoNext(it)) > 0) {
                    float* p = indigoXYZ(a);
                    if (p) indigoSetXYZ(a, static_cast<float>(p[0] * bl), static_cast<float>(p[1] * bl), p[2]);
                    indigoFree(a);
                }
                indigoFree(it);
            }
            const char* raw = indigoMolfile(m);
            if (raw) mf = QString::fromUtf8(raw);
            indigoFree(m);
        }
        indigoReleaseSessionId(sid);
        if (g_testSession != 0) indigoSetSessionId(g_testSession);
        return mf;
    };

    // 1. 2-hydroxypyridine: exact 2 distinct tautomers (no Kekule duplicates)
    {
        const QString mf = makeMolAtBL("Oc1ccccn1", 1.5);
        int gotCount = -1;
        QString gotErr;
        QEventLoop loop;
        const auto c = QObject::connect(&service, &IndigoService::tautomersReady, &loop,
            [&](int count, const QString&, const QString& err) { gotCount = count; gotErr = err; loop.quit(); });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        QTimer::singleShot(0, &loop, [&]() { service.enumerateTautomers(mf); });
        loop.exec();
        QObject::disconnect(c);
        const SdfBatch::Records recs = service.takeParsedBatch();
        std::printf("  2-hydroxypyridine tautomers: %d (err: %s)\n", gotCount, gotErr.toUtf8().constData());
        CHECK(gotCount == 2 && recs.size() == 2 && gotErr.isEmpty(),
              "2-hydroxypyridine enumerates exactly 2 distinct tautomers");
    }

    // 2. Keto preference + tautomer invariance + bond-length preservation
    auto runCanon = [&](const QString& mf) {
        QString out, err;
        QEventLoop loop;
        const auto c = QObject::connect(&service, &IndigoService::canonicalTautomerFinished, &loop,
            [&](const QString& res, const QString& e) { out = res; err = e; loop.quit(); });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        QTimer::singleShot(0, &loop, [&]() { service.canonicalTautomer(mf); });
        loop.exec();
        QObject::disconnect(c);
        return qMakePair(out, err);
    };
    auto canonSmilesOf = [](const QString& mf) {
        const int m = indigoLoadMoleculeFromString(mf.toUtf8().constData());
        if (m < 0) return QString();
        indigoAromatize(m);
        const QString s = QString::fromUtf8(indigoCanonicalSmiles(m));
        indigoFree(m);
        return s;
    };

    const QPair<QString, QString> rEnol = runCanon(makeMolAtBL("CC(O)=C", 1.5));
    const QPair<QString, QString> rKeto = runCanon(makeMolAtBL("CC(=O)C", 1.5));
    const QString sEnol = canonSmilesOf(rEnol.first);
    const QString sKeto = canonSmilesOf(rKeto.first);
    const double blEnol = bondLengthAndAngle(rEnol.first).first;
    std::printf("  enol->%s (bl=%.2f), keto->%s\n", sEnol.toUtf8().constData(), blEnol, sKeto.toUtf8().constData());
    CHECK(!rEnol.first.isEmpty() && rEnol.second.isEmpty() && sEnol == sKeto,
          "canonical tautomer is invariant between enol and keto inputs");
    CHECK(sEnol.contains(QLatin1String("=O")), "canonical tautomer prefers keto form over enol");
    CHECK(std::abs(blEnol - 1.5) < 0.05, "canonical tautomer preserves document bond length");
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    IndigoService service;
    g_service = &service;
    g_testSession = indigoAllocSessionId();
    indigoSetSessionId(g_testSession);

    // Ala-Cys-Asp-Glu: residues C3H7NO2 + C3H7NO2S + C4H7NO4 + C5H9NO4 minus three waters.
    const QString acde = QStringLiteral("C15 H24 N4 O9 S");
    bool spread = false;
    QString got = import([](IndigoService& s) { s.loadBioSequence("ACDE", "PEPTIDE"); }, &spread);
    std::printf("  sequence: %s\n", got.toUtf8().constData());
    CHECK(got == acde, "peptide sequence is imported as atoms");
    CHECK(spread, "imported atoms are laid out");
    got = import([](IndigoService& s) { s.loadBioFasta(">sp|X|Y test\nACDE\n", "PEPTIDE"); });
    std::printf("  FASTA: %s\n", got.toUtf8().constData());
    CHECK(got == acde, "FASTA with a header line is imported as atoms");
    got = import([](IndigoService& s) { s.loadBioHelm("PEPTIDE1{A.C.D.E}$$$$V2.0"); });
    std::printf("  HELM: %s\n", got.toUtf8().constData());
    CHECK(got == acde, "HELM is imported as atoms");
    // The strict load inside import() already fails when a wedge contradicts its stereocenter.
    QString dnaSmiles, monomerSmiles;
    const QString dna = import([](IndigoService& s) { s.loadBioSequence("ACGT", "DNA"); }, nullptr, &dnaSmiles);
    got = import([](IndigoService& s) { s.loadBioIdt("ACGT"); });
    std::printf("  DNA: %s, IDT: %s\n", dna.toUtf8().constData(), got.toUtf8().constData());
    CHECK(dna.startsWith("C39 "), "DNA sequence is imported as atoms");
    CHECK(got == dna, "IDT gives the same DNA");
    // Each 2-deoxyribose of natural DNA is 2R,3S,5R.
    import([](IndigoService& s) { s.loadBioSequence("A", "DNA"); }, nullptr, &monomerSmiles);
    auto sugarCenters = [](const QString& smiles) {
        int r = 0, sCount = 0;
        const int mol = indigoLoadMoleculeFromString(smiles.toUtf8().constData());
        indigoAddCIPStereoDescriptors(mol);
        const int atoms = indigoIterateAtoms(mol);
        int atom;
        while ((atom = indigoNext(atoms)) > 0) {
            const int cip = indigoStereocenterCIPDescriptor(atom);   // 4 = S, 5 = R
            if (cip == 5) ++r;
            if (cip == 4) ++sCount;
            indigoFree(atom);
        }
        indigoFree(atoms);
        indigoFree(mol);
        std::printf("  %d R, %d S\n", r, sCount);
        return QPair<int, int>(r, sCount);
    };
    CHECK(sugarCenters(monomerSmiles) == qMakePair(2, 1), "deoxyadenosine has the natural sugar");
    CHECK(sugarCenters(dnaSmiles) == qMakePair(8, 4), "all four sugars of ACGT are natural");
    got = import([](IndigoService& s) { s.loadBioSequence("", "DNA"); });
    CHECK(got.contains("empty"), "an empty sequence is refused with a message");

    testBatchFiles();
    testRequestNumbers();
    test_clean2dSubsetKeepsOtherAtoms();
    test_tautomers();
    runTier1IndigoServiceTests();

    // checkStructure distinguishes failed check from clean check with no issues
    {
        auto runCheck = [&](const QString& mf, QString* outReport = nullptr) {
            QString got;
            QEventLoop loop;
            const auto c1 = QObject::connect(&service, &IndigoService::checkFinished, &loop,
                [&](int, const QString& rep) { if (outReport) *outReport = rep; });
            const auto c2 = QObject::connect(&service, &IndigoService::checkIssuesReady, &loop,
                [&](int, const QString& json) { got = json; loop.quit(); });
            QTimer::singleShot(10000, &loop, &QEventLoop::quit);
            QTimer::singleShot(0, &loop, [&]() { service.checkStructure(mf, 999); });
            loop.exec();
            QObject::disconnect(c1);
            QObject::disconnect(c2);
            return got;
        };
        const QString emptyJson = runCheck(QString());
        const QString badJson = runCheck(QStringLiteral("NOT A VALID MOLFILE"));
        QString laidBenzene;
        {
            const unsigned long long sid = indigoAllocSessionId();
            indigoSetSessionId(sid);
            const int bm = indigoLoadMoleculeFromString("c1ccccc1");
            if (bm >= 0) {
                indigoLayout(bm);
                if (const char* mf = indigoMolfile(bm)) laidBenzene = QString::fromUtf8(mf);
                indigoFree(bm);
            }
            indigoReleaseSessionId(sid);
            if (g_testSession != 0) indigoSetSessionId(g_testSession);
        }
        const QString okJson = runCheck(laidBenzene);
        CHECK(emptyJson.contains(QStringLiteral("\"failed\":true")),
              "checkStructure marks empty molfile as failed");
        CHECK(badJson.contains(QStringLiteral("\"failed\":true")),
              "checkStructure marks malformed molfile as failed");
        CHECK(!okJson.contains(QStringLiteral("\"failed\":true")) && okJson.contains(QStringLiteral("\"issues\":")),
              "checkStructure returns clean issues payload without failed flag for valid benzene");
        CHECK(okJson.contains(QStringLiteral("\"valid\":true")),
              "checkStructure sets valid:true for clean laid-out benzene");

        // Phase 3: granular validation rule filtering (valence/radicals/stereo/overlap/query)
        QTemporaryDir prefDir;
        AppPreferencesService prefs(prefDir.filePath(QStringLiteral("prefs.json")), false);
        prefs.setCheckValence(true);
        prefs.setCheckRadicals(true);
        QString pentavalentC;
        {
            EditableMolecule em;
            AtomId c0 = em.addAtom(QStringLiteral("C"), 0.0, 0.0);
            for (int i = 0; i < 5; ++i) {
                const double ang = i * (2.0 * 3.14159265358979323846 / 5.0);
                AtomId ci = em.addAtom(QStringLiteral("C"), 1.5 * std::cos(ang), 1.5 * std::sin(ang));
                em.addBond(c0, ci, 1);
            }
            pentavalentC = em.toMolfile().value;
        }
        QString valOnRep, valOffRep;
        const QString valOnJson = runCheck(pentavalentC, &valOnRep);
        CHECK(valOnRep.contains(QStringLiteral("valence")) &&
                  valOnJson.contains(QStringLiteral("\"type\":\"valence\"")) &&
                  valOnJson.contains(QStringLiteral("\"ids\":[0]")),
              "checkStructure reports valence issue with 0-based atom id when checkValence enabled");
        prefs.setCheckValence(false);
        const QString valOffJson = runCheck(pentavalentC, &valOffRep);
        CHECK(!valOffRep.contains(QStringLiteral("valence")) &&
                  !valOffJson.contains(QStringLiteral("valence")) &&
                  valOffJson.contains(QStringLiteral("\"valid\":true")),
              "checkStructure suppresses valence issue when checkValence disabled");
        prefs.setCheckValence(true);

        QString methylRadical;
        {
            EditableMolecule em;
            AtomId c0 = em.addAtom(QStringLiteral("C"), 0.0, 0.0);
            em.setAtomRadical(c0, INDIGO_DOUBLET);
            methylRadical = em.toMolfile().value;
        }
        QString radOnRep, radOffRep;
        const QString radOnJson = runCheck(methylRadical, &radOnRep);
        CHECK(radOnRep.contains(QStringLiteral("radicals")) &&
                  radOnJson.contains(QStringLiteral("\"type\":\"radicals\"")) &&
                  radOnJson.contains(QStringLiteral("\"ids\":[0]")),
              "checkStructure reports radicals issue with 0-based atom id when checkRadicals enabled");
        prefs.setCheckRadicals(false);
        const QString radOffJson = runCheck(methylRadical, &radOffRep);
        CHECK(!radOffRep.contains(QStringLiteral("radicals")) &&
                  !radOffJson.contains(QStringLiteral("radicals")) &&
                  radOffJson.contains(QStringLiteral("\"valid\":true")),
              "checkStructure suppresses radicals issue when checkRadicals disabled");
        prefs.setCheckRadicals(true);

        QString overlappingAtomsMol;
        {
            EditableMolecule em;
            AtomId c0 = em.addAtom(QStringLiteral("C"), 0.0, 0.0);
            AtomId c1 = em.addAtom(QStringLiteral("C"), 0.05, 0.0);
            AtomId c2 = em.addAtom(QStringLiteral("C"), 1.5, 0.0);
            em.addBond(c0, c2, 1);
            overlappingAtomsMol = em.toMolfile().value;
        }
        QString ovOnRep, ovOffRep;
        const QString ovOnJson = runCheck(overlappingAtomsMol, &ovOnRep);
        CHECK(ovOnRep.contains(QStringLiteral("overlapping_atoms")) &&
                  ovOnJson.contains(QStringLiteral("\"type\":\"overlapping_atoms\"")),
              "checkStructure reports overlapping_atoms when checkOverlapAtoms enabled");
        prefs.setCheckOverlapAtoms(false);
        const QString ovOffJson = runCheck(overlappingAtomsMol, &ovOffRep);
        CHECK(!ovOffRep.contains(QStringLiteral("overlapping_atoms")) &&
                  !ovOffJson.contains(QStringLiteral("overlapping_atoms")) &&
                  ovOffJson.contains(QStringLiteral("\"valid\":true")),
              "checkStructure suppresses overlapping_atoms when checkOverlapAtoms disabled");
        prefs.setCheckOverlapAtoms(true);
    }

    runFormulaIndigoServiceTests();

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
