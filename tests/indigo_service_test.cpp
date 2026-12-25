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
#include "app/NameToStructure.h"
#include "molecule/EditableMolecule.h"
#include "indigo.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

// One service for the whole run, as in the app: its destructor closes the session of this thread.
static IndigoService* g_service = nullptr;
static unsigned long long g_testSession = 0;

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
static QPair<double, double> bondLengthAndAngle(const QString& molfile) {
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

static void test_nameToStructure() {
    IndigoService& service = *g_service;

    // 1. Verify every bundled dictionary SMILES loads cleanly in Indigo
    const auto entries = NameToStructure::allDictionaryEntries();
    CHECK(entries.size() >= 150, "offline dictionary has >= 150 entries");
    int badCount = 0;
    for (const auto& entry : entries) {
        const int m = indigoLoadMoleculeFromString(entry.second.toUtf8().constData());
        if (m < 0 || indigoCountAtoms(m) <= 0) {
            std::printf("  [BAD DICT] %s -> %s (%s)\n",
                        entry.first.toUtf8().constData(),
                        entry.second.toUtf8().constData(),
                        indigoGetLastError());
            ++badCount;
        }
        if (m >= 0) indigoFree(m);
    }
    CHECK(badCount == 0, "every bundled dictionary SMILES parses in Indigo");

    auto resolveSync = [&](const QString& name, bool allowOnline) {
        QString mol, src, err = QStringLiteral("timeout");
        QEventLoop loop;
        const auto c = QObject::connect(&service, &IndigoService::nameToStructureFinished, &loop,
            [&](const QString& m, const QString& s, const QString& e) {
                mol = m; src = s; err = e; loop.quit();
            });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        QTimer::singleShot(0, &loop, [&]() { service.resolveNameToStructure(name, allowOnline); });
        loop.exec();
        QObject::disconnect(c);
        return std::make_tuple(mol, src, err);
    };

    auto canonSmilesOf = [](const QString& molfile) {
        const int m = indigoLoadMoleculeFromString(molfile.toUtf8().constData());
        if (m < 0) return QString();
        indigoAromatize(m);
        const QString s = QString::fromUtf8(indigoCanonicalSmiles(m));
        indigoFree(m);
        return s;
    };

    auto grossFormulaOf = [](const QString& molfile) {
        const int m = indigoLoadMoleculeFromString(molfile.toUtf8().constData());
        if (m < 0) return QString();
        const int f = indigoGrossFormula(m);
        const QString s = (f >= 0) ? QString::fromUtf8(indigoToString(f)) : QString();
        if (f >= 0) indigoFree(f);
        indigoFree(m);
        return s;
    };

    const QString aspirinRef = canonSmilesOf(QStringLiteral("CC(=O)Oc1ccccc1C(=O)O"));

    // 2. Tier 1 drug name and IUPAC alias
    {
        auto [mol, src, err] = resolveSync(QStringLiteral("Aspirin"), false);
        CHECK(!mol.isEmpty() && src == QLatin1String("dictionary") && err.isEmpty()
              && canonSmilesOf(mol) == aspirinRef,
              "Tier 1 resolves Aspirin offline via dictionary");
    }
    {
        auto [mol, src, err] = resolveSync(QStringLiteral("2-(acetyloxy)benzoic acid"), false);
        CHECK(!mol.isEmpty() && src == QLatin1String("dictionary") && err.isEmpty()
              && canonSmilesOf(mol) == aspirinRef,
              "Tier 1 resolves 2-(acetyloxy)benzoic acid offline via dictionary");
    }

    // 3. Tier 1 solvent abbreviation and chiral amino acid
    {
        auto [mol, src, err] = resolveSync(QStringLiteral("THF"), false);
        int heavy = 0;
        if (!mol.isEmpty()) {
            const int m = indigoLoadMoleculeFromString(mol.toUtf8().constData());
            if (m >= 0) { heavy = indigoCountHeavyAtoms(m); indigoFree(m); }
        }
        CHECK(!mol.isEmpty() && src == QLatin1String("dictionary") && err.isEmpty() && heavy == 5,
              "Tier 1 resolves THF with 5 heavy atoms");
    }
    {
        auto [mol, src, err] = resolveSync(QStringLiteral("L-alanine"), false);
        int sc = 0;
        if (!mol.isEmpty()) {
            const int m = indigoLoadMoleculeFromString(mol.toUtf8().constData());
            if (m >= 0) { sc = indigoCountStereocenters(m); indigoFree(m); }
        }
        CHECK(!mol.isEmpty() && src == QLatin1String("dictionary") && err.isEmpty() && sc == 1,
              "Tier 1 resolves L-alanine preserving 1 stereocenter");
    }

    // 4. Tier 2 bundled indigoNameToStructure (heptane omitted from dictionary)
    {
        auto [mol, src, err] = resolveSync(QStringLiteral("heptane"), false);
        std::printf("  heptane: src=%s formula=%s err=%s\n",
                    src.toUtf8().constData(),
                    grossFormulaOf(mol).toUtf8().constData(),
                    err.toUtf8().constData());
        CHECK(!mol.isEmpty() && src == QLatin1String("indigo") && err.isEmpty()
              && grossFormulaOf(mol) == QLatin1String("C7 H16"),
              "Tier 2 resolves heptane via indigoNameToStructure");
    }

    // 5. PubChem URL & JSON extraction helpers
    {
        const QUrl url = NameToStructure::buildPubChemUrl(QStringLiteral("2-(acetyloxy)benzoic acid"));
        const QString encodedUrl = url.toString(QUrl::FullyEncoded);
        CHECK(encodedUrl.startsWith(QLatin1String("https://pubchem.ncbi.nlm.nih.gov/rest/pug/compound/name/"))
              && encodedUrl.contains(QLatin1String("2-%28acetyloxy%29benzoic%20acid")),
              "PubChem URL percent-encodes chemical names properly");
        CHECK(NameToStructure::extractSmilesFromPubChemJson(
                  R"({"PropertyTable":{"Properties":[{"CID":2244,"IsomericSMILES":"CC(=O)Oc1ccccc1C(=O)O"}]}})")
              == QLatin1String("CC(=O)Oc1ccccc1C(=O)O"),
              "PubChem JSON extracts IsomericSMILES");
        CHECK(NameToStructure::extractSmilesFromPubChemJson(
                  R"({"PropertyTable":{"Properties":[{"CID":2244,"SMILES":"CC(=O)Oc1ccccc1C(=O)O"}]}})")
              == QLatin1String("CC(=O)Oc1ccccc1C(=O)O"),
              "PubChem JSON extracts SMILES key");
        CHECK(NameToStructure::extractSmilesFromPubChemJson(
                  R"({"PropertyTable":{"Properties":[{"CID":2244,"ConnectivitySMILES":"CC(=O)Oc1ccccc1C(=O)O"}]}})")
              == QLatin1String("CC(=O)Oc1ccccc1C(=O)O"),
              "PubChem JSON extracts ConnectivitySMILES fallback");
        CHECK(NameToStructure::extractSmilesFromPubChemJson(R"({"Fault":{"Code":"PUGREST.NotFound"}})").isEmpty()
              && NameToStructure::extractSmilesFromPubChemJson("not json").isEmpty(),
              "PubChem JSON returns empty string on fault or invalid JSON");
    }

    // 6. Graceful offline refusal when allowOnlinePubChem == false
    {
        auto [mol, src, err] = resolveSync(QStringLiteral("xyzunknownchemical987"), false);
        CHECK(mol.isEmpty() && src.isEmpty() && err.contains(QLatin1String("Allow online PubChem lookup")),
              "unknown name fails gracefully offline with actionable message");
    }

    // 7. Unicode dash normalization and slash-name PubChem query-param fallback
    {
        auto [mol, src, err] = resolveSync(QString::fromUtf8("L\u2212alanine"), false);
        CHECK(!mol.isEmpty() && src == QLatin1String("dictionary") && err.isEmpty(),
              "Tier 1 normalizes Unicode minus sign in L-alanine");

        const QUrl slashUrl = NameToStructure::buildPubChemUrl(QStringLiteral("cis/trans-but-2-ene"));
        const QString encodedSlash = slashUrl.toString(QUrl::FullyEncoded);
        CHECK(encodedSlash.contains(QLatin1String("/compound/name/property/"))
              && encodedSlash.contains(QLatin1String("?name=cis%2Ftrans-but-2-ene")),
              "PubChem URL uses ?name= query parameter when name contains slash");
    }
}

static void test_stereoisomers() {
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

    auto enumSync = [&](const QString& molfile, QString* outNote = nullptr, QString* outErr = nullptr) {
        int gotCount = -1;
        QString gotNote, gotErr = QStringLiteral("timeout");
        QEventLoop loop;
        const auto c = QObject::connect(&service, &IndigoService::stereoisomersReady, &loop,
            [&](int count, const QString& note, const QString& err) {
                gotCount = count; gotNote = note; gotErr = err; loop.quit();
            });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        QTimer::singleShot(0, &loop, [&]() { service.enumerateStereoisomers(molfile); });
        loop.exec();
        QObject::disconnect(c);
        if (outNote) *outNote = gotNote;
        if (outErr) *outErr = gotErr;
        if (!gotErr.isEmpty()) {
            std::printf("  [stereoisomers err] count=%d note=%s err=%s\n",
                        gotCount, gotNote.toUtf8().constData(), gotErr.toUtf8().constData());
        }
        SdfBatch::Records recs = service.takeParsedBatch();
        CHECK(gotCount == recs.size(), "stereoisomers count matches handed-over records");
        return recs;
    };

    // 1. 2-butanol: 2 enantiomers, preserving stereocenter and bond length
    {
        QString note, err;
        const SdfBatch::Records recs = enumSync(makeMolAtBL("CC(O)CC", 1.5), &note, &err);
        CHECK(recs.size() == 2 && err.isEmpty(), "2-butanol enumerates 2 enantiomers");
        bool scOk = (recs.size() == 2);
        bool blOk = (recs.size() == 2);
        const unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        for (const auto& r : recs) {
            const int m = indigoLoadMoleculeFromString(r.molfileText.toUtf8().constData());
            if (m < 0 || indigoCountStereocenters(m) != 1) scOk = false;
            if (m >= 0) indigoFree(m);
            const double bl = bondLengthAndAngle(r.molfileText).first;
            if (std::abs(bl - 1.5) > 0.08) blOk = false;
        }
        indigoReleaseSessionId(sid);
        CHECK(scOk, "both 2-butanol isomers carry 1 stereocenter");
        CHECK(blOk, "both 2-butanol isomers preserve document bond length");
    }

    // 2. Tartaric acid: 3 stereoisomers (2 enantiomers + 1 deduplicated meso)
    {
        QString err;
        const SdfBatch::Records recs = enumSync(makeMolAtBL("OC(C(O)C(=O)O)C(=O)O", 1.5), nullptr, &err);
        std::printf("  tartaric acid stereoisomers: %d\n", int(recs.size()));
        CHECK(recs.size() == 3 && err.isEmpty(), "tartaric acid enumerates 3 stereoisomers (meso deduplicated)");
    }

    // 3. 1,4-dimethylcyclohexane: 2 stereoisomers (cis and trans)
    {
        QString err;
        const SdfBatch::Records recs = enumSync(makeMolAtBL("CC1CCC(C)CC1", 1.5), nullptr, &err);
        std::printf("  1,4-dimethylcyclohexane stereoisomers: %d\n", int(recs.size()));
        CHECK(recs.size() == 2 && err.isEmpty(), "1,4-dimethylcyclohexane enumerates 2 stereoisomers");
    }

    // 4. but-2-ene via EditableMolecule::molfileForNaming() (unspecified E/Z intent)
    {
        EditableMolecule em(QStringLiteral("CC=CC"));
        const QString mf = em.molfileForNaming();
        QString err;
        const SdfBatch::Records recs = enumSync(mf, nullptr, &err);
        std::printf("  but-2-ene stereoisomers: %d\n", int(recs.size()));
        CHECK(recs.size() == 2 && err.isEmpty(), "unspecified but-2-ene enumerates 2 E/Z isomers");
    }

    // 5. Ring-size filter: cyclohexene -> 1, unspecified cyclooctene -> 2 distinct (exactMatch == 0)
    {
        EditableMolecule c6em(QStringLiteral("C1=CCCCC1"));
        QString err;
        const SdfBatch::Records c6 = enumSync(c6em.molfileForNaming(), nullptr, &err);
        CHECK(c6.size() == 1 && err.isEmpty(), "cyclohexene (6-ring) stays 1 isomer (no trans-cyclohexene)");

        EditableMolecule c8em(QStringLiteral("C1=CCCCCCC1"));
        const SdfBatch::Records c8 = enumSync(c8em.molfileForNaming(), nullptr, &err);
        std::printf("  cyclooctene stereoisomers: %d\n", int(c8.size()));
        bool distinct = false;
        if (c8.size() == 2) {
            const unsigned long long sid = indigoAllocSessionId();
            indigoSetSessionId(sid);
            const int m0 = indigoLoadMoleculeFromString(c8[0].molfileText.toUtf8().constData());
            const int m1 = indigoLoadMoleculeFromString(c8[1].molfileText.toUtf8().constData());
            distinct = (m0 >= 0 && m1 >= 0 && indigoExactMatch(m0, m1, "ALL") == 0);
            if (m0 >= 0) indigoFree(m0);
            if (m1 >= 0) indigoFree(m1);
            indigoReleaseSessionId(sid);
        }
        if (g_testSession != 0) indigoSetSessionId(g_testSession);
        CHECK(c8.size() == 2 && distinct && err.isEmpty(), "cyclooctene (8-ring) enumerates distinct cis and trans isomers");
    }

    // 6. Pre-specified stereo preserved: C/C=C/C(C)O -> 2 isomers, not 4
    {
        QString err;
        const SdfBatch::Records recs = enumSync(makeMolAtBL("C/C=C/C(C)O", 1.5), nullptr, &err);
        std::printf("  fixed-E + chiral center stereoisomers: %d\n", int(recs.size()));
        CHECK(recs.size() == 2 && err.isEmpty(), "pre-specified E double bond stays fixed (2 isomers, not 4)");
    }

    // 7. Cap at k <= 6 sites (max 64 combinations)
    {
        QString note, err;
        const SdfBatch::Records recs = enumSync(makeMolAtBL("CC(O)C(O)C(O)C(O)C(O)C(O)C(O)CC", 1.5), &note, &err);
        std::printf("  7-center cap: count=%d note=%s\n", int(recs.size()), note.toUtf8().constData());
        CHECK(recs.size() > 0 && recs.size() <= 64 && note.contains(QStringLiteral("6 of 7")) && err.isEmpty(),
              "7 unassigned sites capped at 6 (max 64 combinations) with note");
    }

    // 8. Preassigned macrocyclic trans double bond + unassigned chiral center stays trans
    {
        const unsigned long long sid0 = indigoAllocSessionId();
        indigoSetSessionId(sid0);
        QString mfTransC8;
        int m = indigoLoadMoleculeFromString("OC1CCCCC/C=C/1");
        if (m >= 0) {
            indigoLayout(m);
            // indigoLayout draws cyclooctenol as a convex polygon whose 2D coords reload as CIS.
            // Reflect one ring neighbor across the C=C axis so the input molfile itself genuinely reloads as TRANS.
            const int nb = indigoCountBonds(m);
            for (int bi = 0; bi < nb; ++bi) {
                int b = indigoGetBond(m, bi);
                if (b >= 0 && indigoBondOrder(b) == 2) {
                    int u = indigoSource(b);
                    int v = indigoDestination(b);
                    const int vIdx = indigoIndex(v);
                    float* pu = indigoXYZ(u);
                    const double ux = pu[0], uy = pu[1];
                    float* pv = indigoXYZ(v);
                    const double vx = pv[0], vy = pv[1];
                    const double dx = vx - ux, dy = vy - uy;
                    const double lenSq = dx * dx + dy * dy;
                    int it = indigoIterateNeighbors(u);
                    int nei;
                    while (it >= 0 && (nei = indigoNext(it)) > 0) {
                        if (indigoIndex(nei) != vIdx && lenSq > 1e-8) {
                            float* pn = indigoXYZ(nei);
                            const double nx = pn[0] - ux, ny = pn[1] - uy;
                            const double proj = (nx * dx + ny * dy) / lenSq;
                            indigoSetXYZ(nei, static_cast<float>(ux + 2.0 * proj * dx - nx),
                                         static_cast<float>(uy + 2.0 * proj * dy - ny), pn[2]);
                        }
                        indigoFree(nei);
                    }
                    if (it >= 0) indigoFree(it);
                    indigoFree(v);
                    indigoFree(u);
                }
                if (b >= 0) indigoFree(b);
            }
            indigoMarkStereobonds(m);
            const char* raw = indigoMolfile(m);
            if (raw) mfTransC8 = QString::fromUtf8(raw);
            indigoFree(m);
        }
        bool inputIsTrans = false;
        if (!mfTransC8.isEmpty()) {
            const int chk = indigoLoadMoleculeFromString(mfTransC8.toUtf8().constData());
            if (chk >= 0) {
                for (int bi = 0; bi < indigoCountBonds(chk); ++bi) {
                    int b = indigoGetBond(chk, bi);
                    if (b >= 0 && indigoBondOrder(b) == 2 && indigoBondStereo(b) == INDIGO_TRANS) inputIsTrans = true;
                    if (b >= 0) indigoFree(b);
                }
                indigoFree(chk);
            }
        }
        indigoReleaseSessionId(sid0);
        if (g_testSession != 0) indigoSetSessionId(g_testSession);
        CHECK(inputIsTrans, "setup: trans-cyclooctenol input molfile genuinely reloads as INDIGO_TRANS");

        QString err;
        const SdfBatch::Records recs = enumSync(mfTransC8, nullptr, &err);
        bool allTrans = (recs.size() == 2);
        const unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        for (const auto& r : recs) {
            const int rm = indigoLoadMoleculeFromString(r.molfileText.toUtf8().constData());
            bool foundTrans = false;
            if (rm >= 0) {
                const int nb = indigoCountBonds(rm);
                for (int bi = 0; bi < nb; ++bi) {
                    int b = indigoGetBond(rm, bi);
                    if (b >= 0) {
                        if (indigoBondOrder(b) == 2 && indigoBondStereo(b) == INDIGO_TRANS) foundTrans = true;
                        indigoFree(b);
                    }
                }
                indigoFree(rm);
            }
            if (!foundTrans) allTrans = false;
        }
        indigoReleaseSessionId(sid);
        if (g_testSession != 0) indigoSetSessionId(g_testSession);
        std::printf("  trans-cyclooctenol stereoisomers: %d allTrans=%d\n", int(recs.size()), int(allTrans));
        CHECK(recs.size() == 2 && allTrans && err.isEmpty(),
              "preassigned macrocyclic trans C=C preserved across stereoisomer enumeration");
    }

    // 9. Wavy-bond (INDIGO_EITHER) stereocenter enumerates 2 distinct R/S enantiomers
    {
        EditableMolecule em(makeMolAtBL("CC(O)CC", 1.5));
        BondId wedge = -1;
        for (BondId bid : em.bondIds()) {
            AtomId a = -1, b = -1;
            if (em.bondOrder(bid) == 1 && em.bondEndpoints(bid, a, b)) {
                if (em.atomSymbol(a) == QStringLiteral("O") || em.atomSymbol(b) == QStringLiteral("O")) {
                    wedge = bid;
                    break;
                }
            }
        }
        if (wedge >= 0) em.setBondStereo(wedge, EditableMolecule::Direction::Either);
        const QString wavyMf = em.molfileForNaming();
        QString err;
        const SdfBatch::Records recs = enumSync(wavyMf, nullptr, &err);
        std::printf("  wavy 2-butanol stereoisomers: %d\n", int(recs.size()));
        CHECK(recs.size() == 2 && err.isEmpty(),
              "wavy-bond (INDIGO_EITHER) stereocenter enumerates 2 enantiomers");
    }

    // 10. Enhanced stereo group (INDIGO_AND / INDIGO_OR) preserved via molfileForNaming()
    {
        EditableMolecule em(makeMolAtBL("C[C@H](O)[C@H](N)C(=O)O", 1.5));
        AtomId firstCenter = -1;
        for (AtomId aid : em.atomIds()) {
            if (em.stereocenterType(aid) > 0) { firstCenter = aid; break; }
        }
        if (firstCenter >= 0) em.setStereocenterGroup(firstCenter, INDIGO_AND, 1);
        const QString mfGroup = em.molfileForNaming();
        QString err;
        const SdfBatch::Records recs = enumSync(mfGroup, nullptr, &err);
        bool keptAnd = false;
        const unsigned long long sid = indigoAllocSessionId();
        indigoSetSessionId(sid);
        if (!recs.isEmpty()) {
            const int rm = indigoLoadMoleculeFromString(recs[0].molfileText.toUtf8().constData());
            if (rm >= 0) {
                const int it = indigoIterateAtoms(rm);
                int a;
                while (it >= 0 && (a = indigoNext(it)) > 0) {
                    if (indigoStereocenterType(a) == INDIGO_AND && indigoStereocenterGroup(a) == 1) keptAnd = true;
                    indigoFree(a);
                }
                if (it >= 0) indigoFree(it);
                indigoFree(rm);
            }
        }
        indigoReleaseSessionId(sid);
        if (g_testSession != 0) indigoSetSessionId(g_testSession);
        CHECK(recs.size() == 1 && keptAnd && err.isEmpty(),
              "enhanced stereo (&1) center stays fixed and preserved in output molfile");
    }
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
    test_nameToStructure();
    test_stereoisomers();

    // checkStructure distinguishes failed check from clean check with no issues
    {
        auto runCheck = [&](const QString& mf) {
            QString got;
            QEventLoop loop;
            const auto c = QObject::connect(&service, &IndigoService::checkIssuesReady, &loop,
                [&](int, const QString& json) { got = json; loop.quit(); });
            QTimer::singleShot(10000, &loop, &QEventLoop::quit);
            QTimer::singleShot(0, &loop, [&]() { service.checkStructure(mf, 999); });
            loop.exec();
            QObject::disconnect(c);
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
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
