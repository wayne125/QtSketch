// Tier-1 IndigoService tests split from indigo_service_test.cpp.
#include "indigo_service_test_common.h"
#include <algorithm>
#include <cmath>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>
#include "app/IndigoService.h"
#include "app/AppPreferencesService.h"
#include "app/NameToStructure.h"
#include "molecule/EditableMolecule.h"
#include "indigo.h"

void test_nameToStructure() {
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

    // 8. Strict Offline Mode C++ enforcement blocks outbound HTTP even when allowOnlinePubChem == true
    {
        AppPreferencesService::setStrictOfflineModeForTesting(true);
        auto [aspMol, aspSrc, aspErr] = resolveSync(QStringLiteral("aspirin"), true);
        CHECK(!aspMol.isEmpty() && aspSrc == QLatin1String("dictionary") && aspErr.isEmpty(),
              "Strict Offline Mode still resolves bundled offline dictionary names");
        auto [blkMol, blkSrc, blkErr] = resolveSync(QStringLiteral("totally_nonexistent_xyz_compound_9999"), true);
        CHECK(blkMol.isEmpty() && blkSrc.isEmpty() && blkErr.contains(QLatin1String("Strict Offline Mode")),
              "Strict Offline Mode blocks online PubChem lookup even when caller passes allowOnline=true");
        AppPreferencesService::setStrictOfflineModeForTesting(false);
    }
}

void test_stereoisomers() {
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

    // 2b. Pseudoasymmetric middle centres (stereogenic only when the flanking centres are unlike):
    // 2,3,4-trihydroxyglutaric acid, pentane-2,3,4-triol, 3,5-dimethylheptan-4-ol. Each has 4
    // stereoisomers: two meso (r, s) plus a d/l pair. Each in two atom orders, so the flanking
    // centres are both adjacent and non-adjacent in candidate order.
    {
        const char* orders[] = {"OC(=O)C(O)C(O)C(O)C(=O)O", "C(O)(C(O)C(=O)O)C(O)C(=O)O",
                                "CC(O)C(O)C(O)C", "C(O)(C(C)O)C(C)O", "CCC(C)C(O)C(C)CC", "C(O)(C(C)CC)C(C)CC"};
        for (const char* smi : orders) {
            QString err;
            const SdfBatch::Records recs = enumSync(makeMolAtBL(smi, 1.5), nullptr, &err);
            std::printf("  pseudoasymmetric case (%s) stereoisomers: %d\n", smi, int(recs.size()));
            CHECK(recs.size() == 4 && err.isEmpty(),
                  "pseudoasymmetric middle centre: 4 stereoisomers (2 meso r/s + d/l pair)");
        }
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
        const bool wavyOk = (wedge >= 0) && em.setBondStereo(wedge, EditableMolecule::Direction::Either);
        CHECK(wavyOk, "setup: wavy bond (Direction::Either) applied to 2-butanol");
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


static void test_malformedCustomMonomerFallback() {
    QTemporaryDir tmp;
    if (!tmp.isValid()) { CHECK(false, "temp dir for malformed monomer test"); return; }
    const QString badKet = tmp.filePath(QStringLiteral("bad_monomers.ket"));
    QFile f(badKet);
    if (!f.open(QIODevice::WriteOnly) || f.write("{") != 1) {
        CHECK(false, "write malformed monomer .ket fixture");
        return;
    }
    f.close();
    AppPreferencesService prefs(tmp.filePath(QStringLiteral("prefs.json")), false);
    prefs.setCustomMonomerKetPath(badKet);
    QString gotMol, gotErr;
    QEventLoop loop;
    const auto cOk = QObject::connect(g_service, &IndigoService::biopolymerLoaded, &loop,
        [&](const QString& mf) { gotMol = mf; loop.quit(); });
    const auto cErr = QObject::connect(g_service, &IndigoService::biopolymerLoadError, &loop,
        [&](const QString& err) { gotErr = err; loop.quit(); });
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    QTimer::singleShot(0, &loop, [&]() { g_service->loadBioSequence(QStringLiteral("ACDE"), QStringLiteral("PEPTIDE")); });
    loop.exec();
    QObject::disconnect(cOk);
    QObject::disconnect(cErr);
    prefs.setCustomMonomerKetPath(QString());
    CHECK(!gotMol.isEmpty() && gotErr.isEmpty(),
          "malformed custom monomer .ket falls back to bundled library for biopolymer import");
}

static void test_strictOfflineAbortMidFlight() {
    AppPreferencesService::setStrictOfflineModeForTesting(false);
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) { CHECK(false, "strict offline QTcpServer listens"); return; }
    QNetworkAccessManager nam;
    QNetworkRequest req(QUrl(QStringLiteral("http://127.0.0.1:%1/slow").arg(server.serverPort())));
    QNetworkReply* reply = nam.get(req);
    int notifyCount = 0;
    QObject owner;
    AppPreferencesService::registerStrictOfflineListener(&owner, [&]() { ++notifyCount; reply->abort(); });
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(30, &loop, []() {
        AppPreferencesService::setStrictOfflineModeForTesting(true);
        AppPreferencesService::setStrictOfflineModeForTesting(true); // duplicate must not re-fire
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    const bool canceled = (reply->error() == QNetworkReply::OperationCanceledError);
    reply->deleteLater();
    AppPreferencesService::setStrictOfflineModeForTesting(false);
    CHECK(canceled && notifyCount == 1, "strict offline transition fires once and aborts in-flight HTTP reply");
}

void runTier1IndigoServiceTests() {
    test_nameToStructure();
    test_stereoisomers();
    test_malformedCustomMonomerFallback();
    test_strictOfflineAbortMidFlight();
}
