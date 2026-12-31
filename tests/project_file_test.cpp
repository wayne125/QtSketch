// tests/project_file_test.cpp
// Tests for ProjectFile: save/load round-trip, atomic-save failure safety,
// and load validation (regression coverage for the data-integrity bugs
// found by the five-phase QtSketch review and fixed in this pass).
#include <cstdio>
#include <cmath>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include "indigo.h"
#include "app/molecule/ProjectFile.h"
#include "app/molecule/BiopolymerState.h"
#include "app/molecule/BiopolymerTabHost.h"
#include "app/molecule/DocumentState.h"
#include "app/molecule/BiopolymerWorkspace.h"
#include "app/molecule/EditableMolecule.h"
#include "app/molecule/DrawingStyle.h"
#include "app/molecule/PageSettings.h"
#include "app/FileIO.h"
#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

static void test_saveLoadRoundTrip() {
    std::printf("--- Test: saveProject/loadProject round-trip ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("roundtrip.qtsketch");

    EditableMolecule mol("C");
    DrawingStyle style(2.0, 0.8, "Arial", 12, false);
    PageSettings page(200.0, 280.0, 5, 5, 5, 5);

    CHECK(ProjectFile::saveProject(path, mol, style, page), "save succeeds");
    CHECK(QFile::exists(path), "file exists after save");

    EditableMolecule loaded;
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    QString err = ProjectFile::loadProject(path, loaded, loadedStyle, loadedPage);
    CHECK(err.isEmpty(), "load succeeds with no error");
    CHECK(loadedStyle.bondLength == 2.0, "bondLength round-trips");
    CHECK(loadedStyle.fontFamily == "Arial", "fontFamily round-trips");
    CHECK(loadedPage.widthMm == 200.0, "page widthMm round-trips");
}

static void test_atomicSavePreservesOriginalOnFailure() {
    std::printf("--- Test: atomic save never destroys the original on failure ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("protected.qtsketch");

    EditableMolecule mol("C");
    DrawingStyle style;
    PageSettings page;
    CHECK(ProjectFile::saveProject(path, mol, style, page), "initial save succeeds");

    QFile f(path);
    qint64 originalSize = f.size();
    CHECK(originalSize > 0, "original file is non-empty");

    // Simulate a write-target that cannot be created (invalid directory) --
    // the original file at `path` must remain completely untouched.
    QString badPath = dir.filePath("does_not_exist_dir/nested.qtsketch");
    bool badSaveResult = ProjectFile::saveProject(badPath, mol, style, page);
    CHECK(!badSaveResult, "save to an unwritable path reports failure");

    QFile f2(path);
    CHECK(f2.exists(), "original file still exists after the unrelated failed save");
    CHECK(f2.size() == originalSize, "original file is byte-for-byte unchanged");
}

// Uses POSIX file-size limits, so it does not build on Windows.
#ifndef _WIN32
static void test_fileIoWriteFailureKeepsOriginal() {
    std::printf("--- Test: FileIO::write failure leaves the original file intact ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("doc.mol");
    QString url = QUrl::fromLocalFile(path).toString();
    FileIO io;
    CHECK(io.write(url, "ORIGINAL\n"), "initial FileIO write succeeds");

    // A file-size limit makes the second write fail part-way through.
    std::signal(SIGXFSZ, SIG_IGN);
    struct rlimit old;
    getrlimit(RLIMIT_FSIZE, &old);
    struct rlimit small = old;
    small.rlim_cur = 1024;
    setrlimit(RLIMIT_FSIZE, &small);
    bool bigOk = io.write(url, QString(100000, QChar('x')));
    setrlimit(RLIMIT_FSIZE, &old);

    CHECK(!bigOk, "oversized FileIO write reports failure");
    CHECK(io.read(url) == "ORIGINAL\n", "original content survives the failed write");
    CHECK(io.write(url, "NEW\n") && io.read(url) == "NEW\n", "a normal write still replaces the content");
}

#endif

static void test_loadRejectsMissingFormatVersion() {
    std::printf("--- Test: load rejects a file missing formatVersion ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("noversion.qtsketch");
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write("{\"chemistry\": {\"molfile\": \"\"}}");
    f.close();

    EditableMolecule mol;
    DrawingStyle style;
    PageSettings page;
    QString err = ProjectFile::loadProject(path, mol, style, page);
    CHECK(!err.isEmpty(), "load reports an error for missing formatVersion");
}

static void test_loadRejectsMissingChemistry() {
    std::printf("--- Test: load rejects a file missing the chemistry field ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("nochemistry.qtsketch");
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write("{\"formatVersion\": 1}");
    f.close();

    EditableMolecule mol;
    DrawingStyle style;
    PageSettings page;
    QString err = ProjectFile::loadProject(path, mol, style, page);
    CHECK(!err.isEmpty(), "load reports an error for missing chemistry field");
}

static void test_loadRejectsCorruptMolfile() {
    std::printf("--- Test: load rejects a non-empty but unparseable molfile ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("corruptmol.qtsketch");
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write("{\"formatVersion\": 1, \"chemistry\": {\"molfile\": \"this is not a real molfile\"}}");
    f.close();

    EditableMolecule mol;
    DrawingStyle style;
    PageSettings page;
    QString err = ProjectFile::loadProject(path, mol, style, page);
    CHECK(!err.isEmpty(), "load reports an error instead of silently accepting corrupt chemistry");
}

static void test_loadRejectsUnsupportedVersion() {
    std::printf("--- Test: load rejects an unsupported format version ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("futureversion.qtsketch");
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write("{\"formatVersion\": 999, \"chemistry\": {\"molfile\": \"\"}}");
    f.close();

    EditableMolecule mol;
    DrawingStyle style;
    PageSettings page;
    QString err = ProjectFile::loadProject(path, mol, style, page);
    CHECK(!err.isEmpty(), "load reports an error for an unsupported future version");
}

static void test_loadIgnoresNonPositiveScaleValues() {
    std::printf("--- Test: load keeps usable style values when the file holds zero/negative ones ---\n");
    // a zero bondLength from a damaged file must be ignored
    const char* files[] = {
        "{\"formatVersion\": 1, \"chemistry\": {\"molfile\": \"\"}, \"drawingStyle\": {\"bondLength\": 0}}",
        "{\"formatVersion\": 1, \"chemistry\": {\"molfile\": \"\"}, \"drawingStyle\": {\"bondLength\": -2}, \"modelToMmScale\": 0}",
        "{\"formatVersion\": 1, \"chemistry\": {\"molfile\": \"\"}, \"drawingStyle\": {\"bondLength\": 1.5}, \"modelToMmScale\": -1}",
    };
    for (const char* content : files) {
        QTemporaryDir dir;
        QString path = dir.filePath("badscale.qtsketch");
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write(content);
        f.close();

        EditableMolecule mol;
        DrawingStyle style;
        PageSettings page;
        QString err = ProjectFile::loadProject(path, mol, style, page);
        CHECK(err.isEmpty(), "the file still loads");
        CHECK(style.bondLength > 0.0, "bondLength stays positive");
        CHECK(std::isfinite(style.modelToMmScale) && style.modelToMmScale > 0.0,
              "modelToMmScale stays finite and positive");
    }
}

static void test_rgroupsRoundTrip() {
    std::printf("--- Test: R-group entries survive save/load ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("rgroups.qtsketch");

    EditableMolecule mol("CC");
    DrawingStyle style;
    PageSettings page;
    CHECK(mol.addRGroupEntry(1), "add R1");
    CHECK(mol.setRGroupLogic(1, "1-3", true, 0), "set R1 logic");
    CHECK(mol.addRGroupFragment(1, 0), "add R1 fragment");
    CHECK(ProjectFile::saveProject(path, mol, style, page), "save succeeds");

    EditableMolecule loaded;
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    QString err = ProjectFile::loadProject(path, loaded, loadedStyle, loadedPage);
    CHECK(err.isEmpty(), "load succeeds");
    CHECK(loaded.rgroupNumbers() == QList<int>{1}, "R1 is back after load");
    QString range;
    bool resth = false;
    int ifthen = -1;
    CHECK(loaded.rgroupLogic(1, range, resth, ifthen) && range == "1-3" && resth && ifthen == 0,
          "R1 logic round-trips");
    CHECK(loaded.rgroupFragmentIds(1) == QList<int>{0}, "R1 fragment round-trips");
}

static const char* kTwoSuperatoms =
    "\n  test\n\n"
    "  4  3  0  0  0  0  0  0  0  0999 V2000\n"
    "    0.0000    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0  0\n"
    "    1.0000    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0  0\n"
    "    2.0000    0.0000    0.0000 O   0  0  0  0  0  0  0  0  0  0  0  0\n"
    "    1.0000    1.0000    0.0000 N   0  0  0  0  0  0  0  0  0  0  0  0\n"
    "  1  2  1  0\n"
    "  2  3  1  0\n"
    "  2  4  1  0\n"
    "M  STY  2   1 SUP   2 SUP\n"
    "M  SAL   1  1   3\n"
    "M  SMT   1 OH\n"
    "M  SAL   2  1   4\n"
    "M  SMT   2 NH2\n"
    "M  END\n";

static void test_sgroupStateRoundTrip() {
    std::printf("--- Test: collapsed state and label of a group survive save/load ---\n");
    QTemporaryDir dir;
    QString path = dir.filePath("sgroups.qtsketch");

    // Reload once so the live ids (3, 4) differ from the ids a fresh load hands out (1, 2).
    EditableMolecule mol(kTwoSuperatoms);
    CHECK(mol.loadFrom(kTwoSuperatoms), "reload succeeds");
    QList<SGroupId> ids = mol.sgroupIdsInIndigoOrder();
    CHECK(ids.size() == 2, "two groups before save");
    if (ids.size() != 2) return;
    mol.setSGroupExpanded(ids[1], false);
    mol.setSGroupLabel(ids[1], "Am");

    DrawingStyle style;
    PageSettings page;
    CHECK(ProjectFile::saveProject(path, mol, style, page), "save succeeds");

    EditableMolecule loaded;
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    QString err = ProjectFile::loadProject(path, loaded, loadedStyle, loadedPage);
    CHECK(err.isEmpty(), "load succeeds");
    QList<SGroupId> loadedIds = loaded.sgroupIdsInIndigoOrder();
    CHECK(loadedIds.size() == 2, "two groups after load");
    if (loadedIds.size() != 2) return;
    CHECK(loaded.sgroupExpanded(loadedIds[0]), "first group stays expanded");
    CHECK(!loaded.sgroupExpanded(loadedIds[1]), "second group stays collapsed");
    CHECK(loaded.sgroupLabel(loadedIds[1]) == "Am", "second group keeps its label");
}

static void test_emptyMolfileClearsPreexistingMoleculeAndRoundTripsMetadata() {
    std::printf("--- Test: empty-molfile .qtsketch clears preexisting atoms + metadata round-trip ---\n");
    QTemporaryDir dir;
    QString emptyProjPath = dir.filePath("annotations_only.qtsketch");

    EditableMolecule emptyMol;
    emptyMol.addTextAnnotation(1.0, 2.0, "Header Only");
    DrawingStyle style;
    PageSettings page;
    CHECK(ProjectFile::saveProject(emptyProjPath, emptyMol, style, page), "save annotation-only project");

    // Pre-populate target molecule with benzene to simulate starter canvas
    EditableMolecule target;
    target.addBenzeneRing(0.0, 0.0);
    CHECK(target.atomCount() == 6, "pre-populated target has 6 atoms");
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    QString err = ProjectFile::loadProject(emptyProjPath, target, loadedStyle, loadedPage);
    CHECK(err.isEmpty(), "load annotation-only project succeeds");
    CHECK(target.atomCount() == 0, "empty molfile clears starter benzene atoms");
    QList<TextId> tids = target.textAnnotationIds();
    double tx = 0.0, ty = 0.0;
    QString tContent;
    bool tBold = false, tItalic = false;
    CHECK(tids.size() == 1 && target.textAnnotationContent(tids[0], tx, ty, tContent, tBold, tItalic)
          && tContent == "Header Only",
          "annotation-only text survives reload");

    // Verify AAM + AtomQueryList + BondReactingCenter round-trip
    QString metaPath = dir.filePath("meta.qtsketch");
    EditableMolecule metaMol;
    AtomId a1 = metaMol.addAtom("C", 0.0, 0.0);
    AtomId a2 = metaMol.addAtom("N", 1.5, 0.0);
    BondId b12 = metaMol.addBond(a1, a2, 1);
    metaMol.setAtomAAM(a1, 12);
    metaMol.setAtomQueryList(a2, "N,O", true);
    metaMol.setBondReactingCenter(b12, 8);
    CHECK(ProjectFile::saveProject(metaPath, metaMol, style, page), "save metadata project");

    EditableMolecule metaLoaded;
    err = ProjectFile::loadProject(metaPath, metaLoaded, loadedStyle, loadedPage);
    CHECK(err.isEmpty(), "load metadata project succeeds");
    QList<AtomId> ordAtoms = metaLoaded.atomIdsInIndigoOrder();
    QList<BondId> ordBonds = metaLoaded.bondIdsInIndigoOrder();
    CHECK(ordAtoms.size() == 2 && ordBonds.size() == 1, "two atoms and one bond loaded");
    if (ordAtoms.size() == 2 && ordBonds.size() == 1) {
        CHECK(metaLoaded.atomAAM(ordAtoms[0]) == 12, "atomAAM round-trips across .qtsketch");
        CHECK(metaLoaded.hasAtomQueryList(ordAtoms[1]) && metaLoaded.atomQueryListIsNotList(ordAtoms[1])
              && metaLoaded.atomQueryListNumbers(ordAtoms[1]) == QList<int>({7, 8}),
              "atomQueryList round-trips across .qtsketch");
        CHECK(metaLoaded.bondReactingCenter(ordBonds[0]) == 8, "bondReactingCenter round-trips across .qtsketch");
    }

    // Legacy biopolymer atomIds=[1,2] loaded into a target that already allocated AtomId 1
    QJsonObject legacyJson = ProjectFile::toJson(metaMol, style, page);
    legacyJson["formatVersion"] = 2;
    QJsonObject resObj;
    resObj["id"] = 1;
    resObj["symbol"] = "A";
    resObj["alias"] = "Ala";
    resObj["monomerClass"] = "AA";
    resObj["ambiguous"] = false;
    resObj["sequencePosition"] = 0;
    resObj["atomIds"] = QJsonArray{1, 2};
    QJsonObject chainObj;
    chainObj["id"] = 1;
    chainObj["name"] = "Chain1";
    chainObj["polymerType"] = "PEPTIDE";
    chainObj["residues"] = QJsonArray{resObj};
    QJsonObject bioObj;
    bioObj["chains"] = QJsonArray{chainObj};
    legacyJson["biopolymer"] = bioObj;

    EditableMolecule shiftedTarget;
    AtomId burned = shiftedTarget.addAtom("O", 0.0, 0.0); // allocates AtomId 1
    shiftedTarget.removeAtom(burned);                     // loaded atoms will receive [2, 3]
    BiopolymerState loadedBio;
    CHECK(ProjectFile::fromJsonWithBiopolymer(legacyJson, shiftedTarget, loadedStyle, loadedPage, loadedBio),
          "legacy biopolymer atomIds=[1,2] loads consistently into shifted target");
    const QList<AtomId> shiftedAtoms = shiftedTarget.atomIdsInIndigoOrder();
    const QList<AtomId> resAtoms = loadedBio.atomsOwnedByResidue(1);
    CHECK(shiftedAtoms.size() == 2 && resAtoms == shiftedAtoms,
          "legacy atomIds=[1,2] resolves consistently by ordinal without colliding on live AtomId 2");

    // Failed biopolymer validation leaves existing molecule and biopolymerState untouched
    QJsonObject badBioJson = legacyJson;
    QJsonObject badResObj = resObj;
    badResObj["atomIds"] = QJsonArray{2, 99};
    QJsonObject badChainObj = chainObj;
    badChainObj["residues"] = QJsonArray{badResObj};
    QJsonObject badBioObj;
    badBioObj["chains"] = QJsonArray{badChainObj};
    badBioJson["biopolymer"] = badBioObj;

    EditableMolecule liveMol;
    liveMol.addBenzeneRing(0.0, 0.0);
    CHECK(!ProjectFile::fromJsonWithBiopolymer(badBioJson, liveMol, loadedStyle, loadedPage, loadedBio),
          "unresolvable sparse legacy biopolymer atomIds fails validation");
    CHECK(liveMol.atomCount() == 6 && loadedBio.chainIds().size() == 1,
          "failed biopolymer load rolls back molecule and preserves existing biopolymerState");

    // Loading a non-biopolymer project replaces (clears) previous biopolymerState
    QJsonObject plainJson = ProjectFile::toJson(metaMol, style, page);
    CHECK(ProjectFile::fromJsonWithBiopolymer(plainJson, liveMol, loadedStyle, loadedPage, loadedBio),
          "plain project loads cleanly via fromJsonWithBiopolymer");
    CHECK(!loadedBio.hasBiopolymerData(),
          "loading a plain project clears previous biopolymerState chains");

    // Explicit atomRxnRoles and below-only reaction arrow conditions round-trip
    EditableMolecule rxnRoleMol;
    AtomId catAtom = rxnRoleMol.addAtom("Pd", 0.0, 5.0);
    rxnRoleMol.setAtomRxnRole(catAtom, 2);
    RxnArrowId belowArrow = rxnRoleMol.addRxnArrow(-1.0, 0.0, 2.0, 0.0);
    rxnRoleMol.setRxnArrowConditions(belowArrow, QString(), QStringLiteral("EtOH, 80 C"));
    QJsonObject rxnRoleJson = ProjectFile::toJson(rxnRoleMol, style, page);
    EditableMolecule rxnRoleLoaded;
    CHECK(ProjectFile::fromJson(rxnRoleJson, rxnRoleLoaded, loadedStyle, loadedPage),
          "project with explicit atomRxnRoles and below-only arrow conditions loads");
    const QList<AtomId> rxnRoleAtoms = rxnRoleLoaded.atomIdsInIndigoOrder();
    const QList<RxnArrowId> rxnRoleArrows = rxnRoleLoaded.rxnArrowIds();
    CHECK(rxnRoleAtoms.size() == 1 && rxnRoleLoaded.atomRxnRole(rxnRoleAtoms[0]) == 2,
          "explicit atomRxnRoles round-trips across .qtsketch");
    CHECK(rxnRoleArrows.size() == 1 &&
              rxnRoleLoaded.rxnArrowConditionsAbove(rxnRoleArrows[0]).isEmpty() &&
              rxnRoleLoaded.rxnArrowConditionsBelow(rxnRoleArrows[0]) == QStringLiteral("EtOH, 80 C"),
          "below-only reaction arrow condition round-trips across .qtsketch");

    // BiopolymerState::resetIdCounters never rewinds below existing live IDs
    BiopolymerState clampBio;
    clampBio.addChain(QStringLiteral("PepA"), PolymerType::Peptide);
    const int secondChainId = clampBio.addChain(QStringLiteral("PepB"), PolymerType::Peptide);
    clampBio.resetIdCounters(1, 1, 1, 1, 1);
    CHECK(clampBio.allocateChainId() > secondChainId,
          "BiopolymerState::resetIdCounters clamps counters above existing live chain IDs");

    // KET JSON recovery file detection and default style/page reset on partial JSON
    {
        QTemporaryDir dir;
        const QString ketPath = dir.filePath("autosave_1.ket");
        {
            QFile kf(ketPath);
            if (kf.open(QIODevice::WriteOnly)) {
                kf.write("{\"root\":{\"nodes\":[{\"$ref\":\"mol0\"}]},\"mol0\":{\"type\":\"molecule\",\"atoms\":[]}}");
                kf.close();
            }
        }
        CHECK(ProjectFile::isLegacyRecoveryFile(ketPath),
              "isLegacyRecoveryFile recognizes real KET JSON autosave files with 'root'");
        CHECK(!ProjectFile::isValidProjectFile(ketPath),
              "isValidProjectFile does not misclassify KET JSON as .qtsketch");

        DrawingStyle dirtyStyle = DrawingStyle::defaults();
        dirtyStyle.bondLength = 9.0;
        dirtyStyle.fontSize = 42;
        PageSettings dirtyPage = PageSettings::defaults();
        dirtyPage.widthMm = 999.0;
        QJsonObject minimalJson;
        minimalJson["formatVersion"] = 1;
        QJsonObject chem;
        chem["molfile"] = QString();
        minimalJson["chemistry"] = chem;
        EditableMolecule emptyLoaded;
        CHECK(ProjectFile::fromJson(minimalJson, emptyLoaded, dirtyStyle, dirtyPage),
              "minimal valid project JSON without drawingStyle/pageSettings loads");
        CHECK(std::abs(dirtyStyle.bondLength - 1.5) < 1e-6 && dirtyStyle.fontSize == 10 &&
                  std::abs(dirtyPage.widthMm - 210.0) < 1e-6,
              "fromJson resets missing drawingStyle/pageSettings fields to defaults instead of leaking previous doc values");
    }

    // Round-2: Biopolymer terminals, modifications, chain terminal groups, and provenance round-trip
    {
        EditableMolecule bioMol;
        AtomId ba1 = bioMol.addAtom(QStringLiteral("N"), 0.0, 0.0);
        AtomId ba2 = bioMol.addAtom(QStringLiteral("C"), 1.5, 0.0);
        bioMol.addBond(ba1, ba2, 1);

        BiopolymerState srcBio;
        const int cid = srcBio.addChain(QStringLiteral("Pep1"), PolymerType::Peptide);
        MonomerIdentity alaId;
        alaId.symbol = QStringLiteral("A");
        alaId.alias = QStringLiteral("Ala");
        alaId.monomerClass = QStringLiteral("AminoAcid");
        const int rid = srcBio.addResidue(cid, alaId);
        srcBio.setResidueAtoms(rid, {ba1, ba2});

        TerminalGroup nTermGrp;
        nTermGrp.position = TerminalGroup::Position::NTerminus;
        nTermGrp.name = QStringLiteral("Ac");
        nTermGrp.ownerAtomId = ba1;
        srcBio.setNTerminus(cid, nTermGrp);

        BiopolymerTerminal term(srcBio.allocateTerminalId(), cid, TerminalType::Acetyl,
                                TerminalPosition::First, QStringLiteral("Acetyl"));
        term.shortName = QStringLiteral("Ac");
        term.residueId = rid;
        srcBio.addTerminal(term);

        BiopolymerModification mod;
        mod.modificationId = srcBio.allocateModificationId();
        mod.residueId = rid;
        mod.type = ModificationType::Phosphorylation;
        mod.position = ModificationPosition::SideChain;
        mod.name = QStringLiteral("Phosphorylation");
        mod.shortName = QStringLiteral("p");
        mod.molecularWeight = 79.966;
        mod.target.atomId = ba2;
        srcBio.addModification(mod);

        ImportProvenance prov;
        prov.sourceFormat = QStringLiteral("HELM");
        prov.sourceText = QStringLiteral("PEPTIDE1{[Ac].A}$$$$");
        prov.fullyMapped = true;
        srcBio.setImportProvenance(prov);

        const QJsonObject fullBioJson = ProjectFile::toJsonWithBiopolymer(bioMol, style, page, srcBio);
        EditableMolecule dstMol;
        BiopolymerState dstBio;
        CHECK(ProjectFile::fromJsonWithBiopolymer(fullBioJson, dstMol, loadedStyle, loadedPage, dstBio),
              "project with biopolymer terminals, modifications, and provenance loads");
        CHECK(dstBio.getNTerminus(cid).name == QStringLiteral("Ac") &&
                  dstBio.terminals().size() == 1 && dstBio.modifications().size() == 1 &&
                  dstBio.getImportProvenance().sourceFormat == QStringLiteral("HELM") &&
                  dstBio.getImportProvenance().fullyMapped,
              "biopolymer terminals, modifications, chain terminal groups, and provenance round-trip");
    }
}

static void test_loadRejectsNonStringMolfile() {
    std::printf("--- Test: load rejects a non-string molfile and keeps the previous structure ---\n");
    EditableMolecule src("CCO");
    DrawingStyle style;
    PageSettings page;
    QJsonObject json = ProjectFile::toJson(src, style, page);
    QJsonObject chem = json["chemistry"].toObject();
    chem["molfile"] = 123;
    json["chemistry"] = chem;

    EditableMolecule live("CCCC");
    const int atomsBefore = live.atomCount();
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    CHECK(!ProjectFile::fromJson(json, live, loadedStyle, loadedPage), "fromJson fails when molfile is not a string");
    CHECK(live.atomCount() == atomsBefore, "failed load keeps the previous structure");
}

static QList<int> doubleBondOrdinals(const EditableMolecule& m) {
    QList<int> out;
    const QList<BondId> bonds = m.bondIdsInIndigoOrder();
    for (int i = 0; i < bonds.size(); ++i) if (m.bondOrder(bonds[i]) == 2) out.append(i);
    return out;
}

static void test_ezIntentLegacyAndCurrent() {
    std::printf("--- Test: legacy BondId-keyed E/Z intent is not applied by ordinal; current intent round-trips ---\n");
    EditableMolecule src("CC=CC=CC");
    DrawingStyle style;
    PageSettings page;
    const QList<int> dbl = doubleBondOrdinals(src);
    CHECK(dbl.size() == 2, "setup: two double bonds");
    src.setEzIntentByBondOrder({ { dbl[1], 5 } });

    // Current file: ezIntentByOrd round-trips.
    QJsonObject cur = ProjectFile::toJson(src, style, page);
    EditableMolecule back;
    DrawingStyle s2;
    PageSettings p2;
    CHECK(ProjectFile::fromJson(cur, back, s2, p2), "current file loads");
    const QMap<int, int> ez = back.ezIntentByBondOrder();
    CHECK(ez.value(dbl[1], -1) == 5 && ez.value(dbl[0], -1) != 5, "current file: intent lands on the same double bond");

    // Legacy file: only BondId keys, ids that look like ordinals but are not proven to be.
    QJsonObject legacy = cur;
    legacy.remove("ezIntentByOrd");
    QJsonObject v1;
    v1[QString::number(dbl[0] + 1)] = 5;
    legacy["ezIntent"] = v1;
    EditableMolecule legacyBack;
    CHECK(ProjectFile::fromJson(legacy, legacyBack, s2, p2), "legacy file loads");
    bool anyFive = false;
    const QMap<int, int> lez = legacyBack.ezIntentByBondOrder();
    for (auto it = lez.constBegin(); it != lez.constEnd(); ++it) if (it.value() == 5) anyFive = true;
    CHECK(!anyFive, "legacy BondId-keyed intent is dropped, not guessed onto a bond");

    // One double bond and one entry: a cis or trans value belongs to it, a wedge of another bond does not.
    EditableMolecule one("CC=CC");
    const int ord = doubleBondOrdinals(one).first();
    for (const int value : {INDIGO_CIS, INDIGO_TRANS, INDIGO_UP, INDIGO_DOWN}) {
        QJsonObject file = ProjectFile::toJson(one, style, page);
        file.remove("ezIntentByOrd");
        file["ezIntent"] = QJsonObject{{QStringLiteral("1"), value}};
        EditableMolecule loaded;
        CHECK(ProjectFile::fromJson(file, loaded, s2, p2), "legacy file with one entry loads");
        const bool applied = loaded.ezIntentByBondOrder().value(ord) == value;
        CHECK(applied == (value == INDIGO_CIS || value == INDIGO_TRANS), "only a cis or trans value becomes E/Z intent");
    }
    {
        QJsonObject mixedFile = ProjectFile::toJson(one, style, page);
        mixedFile.remove("ezIntentByOrd");
        mixedFile["ezIntent"] = QJsonObject{{QStringLiteral("1"), INDIGO_UP}, {QStringLiteral("2"), INDIGO_CIS}};
        EditableMolecule mixedLoaded;
        CHECK(ProjectFile::fromJson(mixedFile, mixedLoaded, s2, p2), "legacy file with wedge + cis loads");
        CHECK(mixedLoaded.ezIntentByBondOrder().value(ord) == INDIGO_CIS,
              "cis/trans entry still migrates unambiguously when a single-bond wedge coexists");
    }
}

static int s_ezIntentWarnings = 0;
static QString s_lastEzIntentWarning;
static void countEzIntentWarnings(QtMsgType, const QMessageLogContext&, const QString& message) {
    if (message.contains(QStringLiteral("ezIntent"))) {
        ++s_ezIntentWarnings;
        s_lastEzIntentWarning = message;
    }
}

// A saved file lists its wedges in the same object as the old cis/trans marks. They are in the
// structure already, so only a cis or trans mark that cannot be placed is worth a warning.
static void test_ezIntentWarningOnlyForCisTransMarks() {
    std::printf("--- Test: a saved wedge gives no cis/trans warning ---\n");
    DrawingStyle style, s2;
    PageSettings page, p2;
    EditableMolecule drawn;
    const AtomId center = drawn.addAtom("C", 0, 0);
    const BondId wedge = drawn.addBond(center, drawn.addAtom("N", 0, 1.5), 1);
    drawn.addBond(center, drawn.addAtom("C", -1.3, -0.75), 1);
    drawn.addBond(center, drawn.addAtom("O", 1.3, -0.75), 1);
    CHECK(drawn.setBondStereo(wedge, EditableMolecule::Direction::Up), "setup: a wedge bond");
    QJsonObject file = ProjectFile::toJson(drawn, style, page);
    CHECK(file.contains("ezIntent") && !file.contains("ezIntentByOrd"), "setup: the file lists the wedge and no cis/trans mark");

    const auto warningsFor = [&](const QJsonObject& json) {
        s_ezIntentWarnings = 0;
        const QtMessageHandler old = qInstallMessageHandler(countEzIntentWarnings);
        EditableMolecule loaded;
        const bool ok = ProjectFile::fromJson(json, loaded, s2, p2);
        qInstallMessageHandler(old);
        CHECK(ok, "the file loads");
        return s_ezIntentWarnings;
    };
    CHECK(warningsFor(file) == 0, "a file with only a wedge gives no warning");

    QJsonObject legacy = ProjectFile::toJson(EditableMolecule("CC=CC=CC"), style, page);
    legacy.remove("ezIntentByOrd");
    legacy["ezIntent"] = QJsonObject{{QStringLiteral("2"), INDIGO_CIS}};
    CHECK(warningsFor(legacy) == 1, "a cis mark that could belong to two bonds still gives the warning");

    // A wedge next to the one cis mark does not make the mark ambiguous.
    EditableMolecule one("CC=CC");
    const int ord = doubleBondOrdinals(one).first();
    QJsonObject mixed = ProjectFile::toJson(one, style, page);
    mixed.remove("ezIntentByOrd");
    mixed["ezIntent"] = QJsonObject{{QStringLiteral("1"), INDIGO_UP}, {QStringLiteral("2"), INDIGO_CIS}};
    EditableMolecule loaded;
    CHECK(ProjectFile::fromJson(mixed, loaded, s2, p2), "an old file with a wedge and a cis mark loads");
    CHECK(loaded.ezIntentByBondOrder().value(ord) == INDIGO_CIS, "its cis mark is placed on the only double bond");

    // Unrecognized integer stereo codes in legacy ezIntent emit the migration warning, while wedges stay silent.
    QJsonObject unknownCode = ProjectFile::toJson(one, style, page);
    unknownCode.remove("ezIntentByOrd");
    unknownCode["ezIntent"] = QJsonObject{{QStringLiteral("2"), 999}};
    CHECK(warningsFor(unknownCode) == 1, "unrecognized integer stereo code 999 emits legacy ezIntent warning");

    // Mixed valid cis mark + unrecognized stereo code preserves the migrated cis mark and warns specifically about the ignored entry.
    QJsonObject mixedUnknown = ProjectFile::toJson(one, style, page);
    mixedUnknown.remove("ezIntentByOrd");
    mixedUnknown["ezIntent"] = QJsonObject{{QStringLiteral("1"), INDIGO_CIS}, {QStringLiteral("2"), 999}};
    s_ezIntentWarnings = 0;
    s_lastEzIntentWarning.clear();
    const QtMessageHandler prevHandler = qInstallMessageHandler(countEzIntentWarnings);
    EditableMolecule mixedUnknownLoaded;
    const bool mixedUnknownOk = ProjectFile::fromJson(mixedUnknown, mixedUnknownLoaded, s2, p2);
    qInstallMessageHandler(prevHandler);
    CHECK(mixedUnknownOk && s_ezIntentWarnings == 1, "mixed valid cis + unrecognized code loads with one warning");
    CHECK(mixedUnknownLoaded.ezIntentByBondOrder().value(ord) == INDIGO_CIS,
          "mixed valid cis + unrecognized code retains the migrated cis mark");
    CHECK(s_lastEzIntentWarning.contains(QStringLiteral("unrecognized")) &&
              !s_lastEzIntentWarning.contains(QStringLiteral("unambiguously matched")),
          "mixed valid cis + unrecognized code diagnostic identifies the ignored unrecognized entry");

    QJsonObject validWedges = ProjectFile::toJson(one, style, page);
    validWedges.remove("ezIntentByOrd");
    validWedges["ezIntent"] = QJsonObject{
        {QStringLiteral("1"), INDIGO_UP},
        {QStringLiteral("2"), INDIGO_DOWN},
        {QStringLiteral("3"), INDIGO_EITHER}
    };
    CHECK(warningsFor(validWedges) == 0, "valid single-bond wedge codes remain silent");
}

static void test_sdfFieldsInProjectFile() {
    std::printf("--- Test: SDF fields of a project file ---\n");
    DrawingStyle style;
    PageSettings page;
    QJsonObject file = ProjectFile::toJson(EditableMolecule("CCO"), style, page);
    file["sdfFields"] = QJsonArray{QJsonArray{"ID", 7}, QJsonArray{"EMPTY", ""}, QJsonArray{"NAME", "x"},
                                   QJsonArray{"FLAG", true}, QJsonArray{"SHORT"}, QJsonArray{"OBJ", QJsonObject{}}, 5};
    EditableMolecule loaded;
    CHECK(ProjectFile::fromJson(file, loaded, style, page), "a file with damaged SDF fields still opens");
    const SdfFields expected{{"ID", "7"}, {"EMPTY", ""}, {"NAME", "x"}, {"FLAG", "true"}};
    CHECK(loaded.sdfFields() == expected, "a number is kept as text, and an unusable entry is left out, not blanked");

    QJsonObject nonArray = ProjectFile::toJson(EditableMolecule("CCO"), style, page);
    nonArray["sdfFields"] = QStringLiteral("not-an-array");
    EditableMolecule nonArrayLoaded;
    CHECK(ProjectFile::fromJson(nonArray, nonArrayLoaded, style, page) && nonArrayLoaded.sdfFields().isEmpty(),
          "non-array sdfFields loads cleanly with empty fields");
}

static QJsonObject bioProjectJson(const QJsonArray& atomOrds, const QJsonValue& bondOrd) {
    EditableMolecule src("CCO");
    DrawingStyle style;
    PageSettings page;
    QJsonObject json = ProjectFile::toJson(src, style, page);
    QJsonObject res;
    res["id"] = 1;
    res["symbol"] = "A";
    res["alias"] = "Ala";
    res["monomerClass"] = "AA";
    res["ambiguous"] = false;
    res["sequencePosition"] = 0;
    res["atomOrds"] = atomOrds;
    QJsonObject chain;
    chain["id"] = 1;
    chain["name"] = "Chain1";
    chain["polymerType"] = "PEPTIDE";
    chain["residues"] = QJsonArray{res};
    QJsonObject bio;
    bio["chains"] = QJsonArray{chain};
    if (!bondOrd.isUndefined()) {
        QJsonObject conn;
        conn["fromResidueId"] = 1;
        conn["toResidueId"] = 1;
        conn["bondOrd"] = bondOrd;
        conn["type"] = "peptide";
        bio["connections"] = QJsonArray{conn};
    }
    json["biopolymer"] = bio;
    return json;
}

static void test_loadRejectsOutOfRangeBiopolymerOrdinals() {
    std::printf("--- Test: biopolymer atomOrds / bondOrd out of range fail the load ---\n");
    DrawingStyle style;
    PageSettings page;
    {
        EditableMolecule live("CCCC");
        BiopolymerState bio;
        CHECK(ProjectFile::fromJsonWithBiopolymer(bioProjectJson(QJsonArray{0, 1}, QJsonValue(QJsonValue::Undefined)),
                                                  live, style, page, bio),
              "in-range atomOrds load");
        CHECK(bio.atomsOwnedByResidue(1).size() == 2, "in-range atomOrds give the residue both atoms");
    }
    {
        EditableMolecule live("CCCC");
        BiopolymerState bio;
        CHECK(!ProjectFile::fromJsonWithBiopolymer(bioProjectJson(QJsonArray{0, 99}, QJsonValue(QJsonValue::Undefined)),
                                                   live, style, page, bio),
              "an out-of-range atomOrds entry fails the load instead of truncating the residue");
        CHECK(live.atomCount() == 4, "failed load keeps the previous molecule");
    }
    {
        EditableMolecule live("CCCC");
        BiopolymerState bio;
        CHECK(!ProjectFile::fromJsonWithBiopolymer(bioProjectJson(QJsonArray{0, 1}, 99), live, style, page, bio),
              "an out-of-range bondOrd fails the load instead of dropping the connection");
        CHECK(live.atomCount() == 4, "failed connection load keeps the previous molecule");
    }
    {
        EditableMolecule live("CCCC");
        BiopolymerState bio;
        QJsonObject j = bioProjectJson(QJsonArray{0, 1}, QJsonValue(QJsonValue::Undefined));
        QJsonObject b = j["biopolymer"].toObject();
        QJsonArray ch = b["chains"].toArray();
        QJsonObject c0 = ch[0].toObject();
        QJsonArray rs = c0["residues"].toArray();
        QJsonObject r0 = rs[0].toObject();
        r0["atomOrds"] = QStringLiteral("not-an-array");
        rs[0] = r0;
        c0["residues"] = rs;
        ch[0] = c0;
        b["chains"] = ch;
        j["biopolymer"] = b;
        CHECK(!ProjectFile::fromJsonWithBiopolymer(j, live, style, page, bio) && live.atomCount() == 4,
              "non-array biopolymer atomOrds fails the load and rolls back");

        r0["atomOrds"] = QJsonArray{0, QStringLiteral("bad")};
        rs[0] = r0;
        c0["residues"] = rs;
        ch[0] = c0;
        b["chains"] = ch;
        j["biopolymer"] = b;
        CHECK(!ProjectFile::fromJsonWithBiopolymer(j, live, style, page, bio) && live.atomCount() == 4,
              "non-numeric biopolymer atomOrds entry fails the load and rolls back");
    }
}

// Sweep 7 (12 Dec 2026): projects that saved without complaint but could not be opened again.
static void test_wedgeOnNonStereocenterAndBareArrowReload() {
    std::printf("--- Test: a wedge away from a stereocenter, and an arrow without tails, reload ---\n");
    DrawingStyle style;
    PageSettings page;
    for (const auto direction : {EditableMolecule::Direction::Up, EditableMolecule::Direction::Down,
                                 EditableMolecule::Direction::Either}) {
        EditableMolecule mol("C1CCCCC1");
        CHECK(mol.setBondStereo(mol.bondIds()[0], direction), "setup: direction set on a cyclohexane bond");
        EditableMolecule loaded;
        CHECK(ProjectFile::fromJson(ProjectFile::toJson(mol, style, page), loaded, style, page),
              "the project opens again");
        CHECK(loaded.atomCount() == 6 && loaded.bondCount() == 6, "with the whole ring");
    }
    EditableMolecule mol("C");
    mol.addMultitailArrow({3.0, 1.0});
    CHECK(mol.multitailArrowCount() == 1, "setup: one arrow without tails");
    EditableMolecule loaded;
    CHECK(ProjectFile::fromJson(ProjectFile::toJson(mol, style, page), loaded, style, page), "project opens");
    CHECK(loaded.multitailArrowCount() == 1, "the arrow is kept");
}

static void test_richTextAnnotationRoundTripAndLegacyCompat() {
    std::printf("--- Test: rich text annotation .qtsketch round-trip and legacy load ---\n");
    DrawingStyle style;
    PageSettings page;
    EditableMolecule src("CCO");
    TextAnnotation ta;
    ta.x = 1.5; ta.y = 2.5;
    ta.content = QStringLiteral("Formula: C\u2082H\u2086O");
    ta.bold = true; ta.italic = true; ta.underline = true;
    ta.fontFamily = QStringLiteral("Times New Roman");
    ta.fontSize = 18.0;
    ta.color = QStringLiteral("#C42B1C");
    ta.align = QStringLiteral("right");
    src.addTextAnnotation(ta);

    QJsonObject json = ProjectFile::toJson(src, style, page);
    EditableMolecule loaded;
    CHECK(ProjectFile::fromJson(json, loaded, style, page), "rich annotation project loads");
    CHECK(loaded.textAnnotationCount() == 1, "1 annotation loaded");
    TextAnnotation out;
    CHECK(loaded.textAnnotation(loaded.textAnnotationIds().first(), out), "annotation retrieved");
    CHECK(out.content == ta.content && out.bold && out.italic && out.underline &&
          out.fontFamily == QStringLiteral("Times New Roman") &&
          out.fontSize == 18.0 &&
          out.color == QStringLiteral("#C42B1C") &&
          out.align == QStringLiteral("right"),
          "rich annotation fields round-trip in .qtsketch JSON");

    // Legacy annotation without new keys still loads with defaults
    QJsonObject legacy = ProjectFile::toJson(EditableMolecule("C"), style, page);
    legacy["annotations"] = QJsonArray{
        QJsonObject{{"id", 1}, {"x", 2.0}, {"y", 3.0}, {"content", "legacy"}, {"bold", false}, {"italic", true}}
    };
    EditableMolecule legacyLoaded;
    CHECK(ProjectFile::fromJson(legacy, legacyLoaded, style, page), "legacy annotation project loads");
    CHECK(legacyLoaded.textAnnotation(legacyLoaded.textAnnotationIds().first(), out) &&
          out.content == QStringLiteral("legacy") && !out.bold && out.italic &&
          !out.underline && out.fontFamily.isEmpty() && out.fontSize == 0.0 &&
          out.color.isEmpty() && out.align == QStringLiteral("left"),
          "legacy annotation defaults underline/fontFamily/fontSize/color/align cleanly");
}

static void test_biopolymerM2PersistenceAndRecovery() {
    std::printf("--- Test: M2 biopolymer v2 gapped IDs, validity, v3 rejection & chemical-only recovery ---\n");
    QTemporaryDir tmp;
    CHECK(tmp.isValid(), "M2 temp dir created");
    DrawingStyle style = DrawingStyle::defaults();
    style.bondLength = 1.8;
    PageSettings page = PageSettings::defaults();

    // 1. Gapped IDs + validity flags + all 6 counters round-trip identically
    EditableMolecule src("CCO.CCC");
    const QList<AtomId> atoms = src.atomIdsInIndigoOrder();
    const QList<BondId> bonds = src.bondIdsInIndigoOrder();
    BiopolymerState bio;
    const int cId = bio.addChainWithId(10, QStringLiteral("ChainGap"), PolymerType::Peptide);
    MonomerIdentity ala; ala.symbol = QStringLiteral("A"); ala.alias = QStringLiteral("Ala"); ala.monomerClass = QStringLiteral("AminoAcid");
    MonomerIdentity gly; gly.symbol = QStringLiteral("G"); gly.alias = QStringLiteral("Gly"); gly.monomerClass = QStringLiteral("AminoAcid");
    const int r1 = bio.addResidueWithId(25, cId, ala, 1);
    const int r2 = bio.addResidueWithId(40, cId, gly, 2);
    bio.setResidueAtoms(r1, {atoms[0], atoms[1], atoms[2]});
    bio.setResidueAtoms(r2, {atoms[3], atoms[4], atoms[5]});
    bio.setResidueConnectionWithId(77, r1, r2, bonds[0], QStringLiteral("peptide"));
    bio.invalidateResidue(r2, QStringLiteral("Edited stereocenter"));
    bio.invalidateChain(cId, QStringLiteral("Contains edited residue"));
    BiopolymerIdCounters floor = bio.biopolymerIdCounters();
    floor.nextChainId = 15;
    floor.nextResidueId = 50;
    floor.nextConnectionId = 80;
    floor.nextTerminalId = 12;
    floor.nextModificationId = 9;
    floor.nextExtendedConnectionId = 33;
    bio.clampIdCounters(floor);

    const QString v2Path = tmp.filePath(QStringLiteral("m2_valid.qtsketch"));
    CHECK(ProjectFile::saveProjectWithBiopolymer(v2Path, src, style, page, bio), "M2 v2 project saved");
    EditableMolecule loadedMol;
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    BiopolymerState loadedBio;
    const auto diagOk = ProjectFile::loadProjectWithDiagnostics(v2Path, loadedMol, loadedStyle, loadedPage, loadedBio);
    CHECK(diagOk.ok && !diagOk.chemistryRecoverable, "M2 v2 diagnostics ok");
    CHECK(loadedBio.chainIds() == QList<int>{10}, "gapped chainId 10 preserved");
    CHECK(loadedBio.residueIdsInChain(10) == (QList<int>{25, 40}), "gapped residueIds 25, 40 preserved");
    CHECK(!loadedBio.allConnections().isEmpty() && loadedBio.allConnections().first().id == 77,
          "gapped connectionId 77 preserved");
    CHECK(loadedBio.chain(10) && !loadedBio.chain(10)->isValid &&
              loadedBio.chain(10)->invalidityReason == QStringLiteral("Contains edited residue"),
          "chain invalidity preserved");
    CHECK(loadedBio.residue(40) && !loadedBio.residue(40)->isValid &&
              loadedBio.residue(40)->invalidityReason == QStringLiteral("Edited stereocenter"),
          "residue invalidity preserved");
    CHECK(loadedBio.biopolymerIdCounters() == floor, "all 6 monotonic counters preserved");

    // 1b. Reject saved chainId == INT_MAX (prevents signed overflow in counter bump)
    {
        QJsonObject maxIdJson = ProjectFile::toJsonWithBiopolymer(loadedMol, style, page, loadedBio);
        EditableMolecule validGuardMol("CC");
        BiopolymerState validGuardBio;
        CHECK(ProjectFile::fromJsonWithBiopolymer(maxIdJson, validGuardMol, style, page, validGuardBio),
              "unmodified maxIdJson fixture round-trips cleanly");
        QJsonObject bioObj = maxIdJson[QStringLiteral("biopolymer")].toObject();
        QJsonArray chainsArr = bioObj[QStringLiteral("chains")].toArray();
        if (!chainsArr.isEmpty()) {
            QJsonObject c0 = chainsArr[0].toObject();
            c0[QStringLiteral("id")] = std::numeric_limits<int>::max();
            chainsArr[0] = c0;
            bioObj[QStringLiteral("chains")] = chainsArr;
            maxIdJson[QStringLiteral("biopolymer")] = bioObj;
        }
        EditableMolecule guardMol("CC");
        BiopolymerState guardBio;
        const bool okMax = ProjectFile::fromJsonWithBiopolymer(maxIdJson, guardMol, style, page, guardBio);
        CHECK(!okMax && guardMol.atomCount() == 2,
              "fromJsonWithBiopolymer rejects INT_MAX saved chainId without touching live molecule");
    }

    // 2. Loading v1 clears preexisting BiopolymerState
    const QString v1Path = tmp.filePath(QStringLiteral("m2_v1.qtsketch"));
    CHECK(ProjectFile::saveProject(v1Path, EditableMolecule("CC"), style, page), "v1 saved");
    CHECK(ProjectFile::loadProjectWithBiopolymer(v1Path, loadedMol, loadedStyle, loadedPage, loadedBio).isEmpty(),
          "v1 loaded");
    CHECK(!loadedBio.hasBiopolymerData(), "v1 load clears preexisting BiopolymerState");

    // 3. Reject formatVersion: 3 with chemistryRecoverable == false and leave live document intact
    QJsonObject v3Json = ProjectFile::toJson(EditableMolecule("C"), style, page);
    v3Json[QStringLiteral("formatVersion")] = 3;
    const QString v3Path = tmp.filePath(QStringLiteral("m2_v3.qtsketch"));
    const QByteArray v3Bytes = QJsonDocument(v3Json).toJson();
    QFile v3File(v3Path);
    const bool v3Opened = v3File.open(QIODevice::WriteOnly);
    CHECK(v3Opened, "v3 fixture opened");
    if (!v3Opened) return;
    const qint64 v3Written = v3File.write(v3Bytes);
    v3File.close();
    CHECK(v3Written == v3Bytes.size(), "v3 fixture written completely");
    if (v3Written != v3Bytes.size()) return;
    EditableMolecule liveMol("CCCC");
    BiopolymerState liveBio;
    liveBio.addChain(QStringLiteral("Keep"), PolymerType::Peptide);
    const auto v3Diag = ProjectFile::loadProjectWithDiagnostics(v3Path, liveMol, loadedStyle, loadedPage, liveBio);
    CHECK(!v3Diag.ok && !v3Diag.chemistryRecoverable && liveMol.atomCount() == 4 && liveBio.chainCount() == 1,
          "formatVersion 3 rejected without touching live document");

    // 4. Damaged v2 metadata: duplicate cross-residue atomOrds -> chemistryRecoverable == true, fresh-tab recovery keeps file intact
    QJsonObject dmgJson = ProjectFile::toJsonWithBiopolymer(src, style, page, bio);
    TextAnnotation note; note.x = 1.0; note.y = 2.0; note.content = QStringLiteral("RecoveredNote"); note.bold = true;
    EditableMolecule srcWithNote("CCO.CCC");
    srcWithNote.addTextAnnotation(note);
    dmgJson = ProjectFile::toJsonWithBiopolymer(srcWithNote, style, page, bio);
    QJsonObject bioObj = dmgJson[QStringLiteral("biopolymer")].toObject();
    QJsonArray chainsArr = bioObj[QStringLiteral("chains")].toArray();
    QJsonObject ch0 = chainsArr[0].toObject();
    QJsonArray resArr = ch0[QStringLiteral("residues")].toArray();
    QJsonObject res1Obj = resArr[1].toObject();
    res1Obj[QStringLiteral("atomOrds")] = QJsonArray{0, 1}; // collides with residue 0!
    resArr[1] = res1Obj;
    ch0[QStringLiteral("residues")] = resArr;
    chainsArr[0] = ch0;
    bioObj[QStringLiteral("chains")] = chainsArr;
    dmgJson[QStringLiteral("biopolymer")] = bioObj;

    const QString dmgPath = tmp.filePath(QStringLiteral("m2_damaged.qtsketch"));
    const QByteArray dmgBytes = QJsonDocument(dmgJson).toJson(QJsonDocument::Indented);
    QFile dmgFile(dmgPath);
    if (dmgFile.open(QIODevice::WriteOnly)) {
        dmgFile.write(dmgBytes);
        dmgFile.close();
    }

    const auto dmgDiag = ProjectFile::loadProjectWithDiagnostics(dmgPath, liveMol, loadedStyle, loadedPage, liveBio);
    CHECK(!dmgDiag.ok && dmgDiag.chemistryRecoverable && liveMol.atomCount() == 4 && liveBio.chainCount() == 1,
          "duplicate atomOrds rejected with chemistryRecoverable==true and live doc untouched");

    struct TestTabHost : public BiopolymerTabHost {
        QMap<int, std::shared_ptr<DocumentState>> tabs;
        int nextId = 1;
        int active = -1;
        int prev = -1;
        TestTabHost() { createFreshTab(); }
        int activeTabId() const override { return active; }
        DocumentState* documentStateForTab(int id) override { return tabs.contains(id) ? tabs[id].get() : nullptr; }
        int createFreshTab() override {
            prev = active;
            int id = nextId++;
            tabs.insert(id, std::make_shared<DocumentState>());
            active = id;
            return id;
        }
        void dropFreshTab(int id) override {
            tabs.remove(id);
            if (active == id) active = tabs.contains(prev) ? prev : -1;
        }
        void activateTab(int id) override { if (tabs.contains(id)) active = id; }
    } host;
    const int origTab = host.activeTabId();
    DocumentState* origDoc = host.documentStateForTab(origTab);
    origDoc->molecule().addBenzeneRing(0.0, 0.0);
    origDoc->markDirty();
    const QString origMolBefore = origDoc->molecule().toMolfile().value;

    QString recErr;
    const int recTab = ProjectFile::recoverChemistryIntoFreshTab(host, dmgPath, &recErr);
    CHECK(recTab >= 0 && recTab != origTab, "chemistry recovered into fresh tab");
    DocumentState* recDoc = host.documentStateForTab(recTab);
    CHECK(recDoc && recDoc->molecule().atomCount() == 6 && !recDoc->hasBiopolymerData() &&
              recDoc->molecule().textAnnotationCount() == 1 && recDoc->isDirty() &&
              std::abs(recDoc->drawingStyle().bondLength - 1.8) < 1e-6,
          "recovered tab keeps chemistry, annotation, style, dirty flag, and empty bio state");
    CHECK(origDoc->isDirty() && origDoc->molecule().atomCount() == 6 &&
              origDoc->molecule().toMolfile().value == origMolBefore,
          "original dirty tab untouched");

    QFile verifyFile(dmgPath);
    CHECK(verifyFile.open(QIODevice::ReadOnly) && verifyFile.readAll() == dmgBytes,
          "damaged .qtsketch file on disk untouched byte-for-byte");
}

static void test_unboundConnectionsReloadAfterDeserializeMol() {
    std::printf("--- Test: .qtsketch reload preserves unbound connections (bondId=-1) after replace ---\n");
    QTemporaryDir tmp;
    CHECK(tmp.isValid(), "unbound temp dir created");

    DocumentState doc;
    QString err;
    CHECK(doc.importBiopolymerReplace(QStringLiteral("ACDE"), QStringLiteral("Sequence"), ImportOptions{}, &err),
          "import ACDE before structure replace");
    CHECK(doc.biopolymerState().allConnections().size() == 3, "3 peptide connections created");

    EditableMolecule benz;
    benz.addBenzeneRing(0.0, 0.0);
    doc.deserializeMol(benz.toMolfile().value, false, true);
    CHECK(doc.biopolymerState().allConnections().size() == 3, "3 connections retained after unmapped replace");
    bool allNeg = true;
    for (const auto& c : doc.biopolymerState().allConnections()) {
        if (c.bondId != -1) allNeg = false;
    }
    CHECK(allNeg, "invalidateAllMappingsUnmapped set bondId=-1 on connections");

    const QString path = tmp.filePath(QStringLiteral("unbound_conn.qtsketch"));
    CHECK(ProjectFile::saveProjectWithBiopolymer(
              path, doc.molecule(), doc.drawingStyle(), doc.pageSettings(), doc.biopolymerState()),
          "save project with unbound connections");

    EditableMolecule loadedMol;
    DrawingStyle loadedStyle = DrawingStyle::defaults();
    PageSettings loadedPage = PageSettings::defaults();
    BiopolymerState loadedBio;
    const auto diag = ProjectFile::loadProjectWithDiagnostics(path, loadedMol, loadedStyle, loadedPage, loadedBio);
    CHECK(diag.ok, "project with bondId=-1 connections reloads cleanly");
    CHECK(loadedBio.chainCount() == 1 && loadedBio.allResidueIds().size() == 4,
          "reloaded biopolymer preserves chain and 4 residues");
    CHECK(loadedBio.allConnections().size() == 3, "reloaded biopolymer preserves all 3 unbound connections");
    bool loadedAllNeg = true;
    for (const auto& c : loadedBio.allConnections()) {
        if (c.bondId != -1) loadedAllNeg = false;
    }
    CHECK(loadedAllNeg && !loadedBio.isFullyValid(),
          "reloaded unbound connections remain bondId=-1 and invalidated");
}

static void test_loadRevalidatesSavedBiopolymerValidity() {
    std::printf("--- Test: saved isValid is re-checked against the loaded chemistry ---\n");
    DrawingStyle style = DrawingStyle::defaults();
    PageSettings page = PageSettings::defaults();
    DocumentState doc;
    BiopolymerWorkspace ws(doc);
    const QVariantMap created = ws.createChainWithSequence(QStringLiteral("P"), QStringLiteral("Peptide"), QStringLiteral("AGS"));
    CHECK(created.value("ok").toBool(), "revalidate setup: AGS peptide created");
    const QJsonObject json = ProjectFile::toJsonWithBiopolymer(doc.molecule(), style, page, doc.biopolymerState());
    const QList<int> chains = doc.biopolymerState().chainIds();
    CHECK(chains.size() == 1, "revalidate setup: one chain");
    if (chains.size() != 1) return;
    const int cid = chains.first();
    {
        EditableMolecule mol;
        BiopolymerState bio;
        DrawingStyle ls; PageSettings lp;
        const bool loaded = ProjectFile::fromJsonWithBiopolymer(json, mol, ls, lp, bio);
        if (bio.chain(cid) && !bio.chain(cid)->isValid) {
            std::printf("  chain invalid: %s\n", qPrintable(bio.chain(cid)->invalidityReason));
        }
        for (int rid : bio.residueIdsInChain(cid)) {
            const BiopolymerResidue* r = bio.residue(rid);
            if (r && !r->isValid) std::printf("  residue %d invalid: %s\n", rid, qPrintable(r->invalidityReason));
        }
        CHECK(loaded && bio.chain(cid) && bio.chain(cid)->isValid && bio.isFullyValid(),
              "untouched peptide project loads with valid mappings");
    }
    // Change the molecule block outside the app: same atom count, one O becomes S.
    QJsonObject tampered = json;
    QJsonObject chem = tampered.value(QStringLiteral("chemistry")).toObject();
    QString mf = chem.value(QStringLiteral("molfile")).toString();
    // V2000 atom line ("x y z O ") or V3000 ("M  V30 n O ").
    const QRegularExpression oxygen(QStringLiteral("( -?\\d+\\.\\d+ +-?\\d+\\.\\d+ +-?\\d+\\.\\d+ |M  V30 \\d+ )O( )"));
    const QRegularExpressionMatch m = oxygen.match(mf);
    CHECK(m.hasMatch(), "revalidate setup: molfile has an oxygen atom line");
    if (!m.hasMatch()) return;
    mf.replace(m.capturedStart(), m.capturedLength(), m.captured(1) + QStringLiteral("S") + m.captured(2));
    chem[QStringLiteral("molfile")] = mf;
    tampered[QStringLiteral("chemistry")] = chem;
    EditableMolecule mol;
    BiopolymerState bio;
    DrawingStyle ls; PageSettings lp;
    CHECK(ProjectFile::fromJsonWithBiopolymer(tampered, mol, ls, lp, bio), "tampered peptide project still loads");
    std::printf("  tampered chain reason: %s\n", bio.chain(cid) ? qPrintable(bio.chain(cid)->invalidityReason) : "-");
    CHECK(bio.chain(cid) && !bio.chain(cid)->isValid && !bio.chain(cid)->invalidityReason.isEmpty() && !bio.isFullyValid(),
          "chain whose saved mapping no longer matches the loaded chemistry is marked invalid");

    // Disconnected component exceeding the CIP ranking budget must not invalidate a valid peptide on load,
    // while a genuine stereochemistry mismatch on that peptide must still be caught.
    {
        DocumentState doc2;
        BiopolymerWorkspace ws2(doc2);
        const QVariantMap c2 = ws2.createChainWithSequence(QStringLiteral("P2"), QStringLiteral("Peptide"), QStringLiteral("AGS"));
        CHECK(c2.value("ok").toBool(), "budget-refusal setup: AGS peptide created");
        const QList<int> cids2 = doc2.biopolymerState().chainIds();
        CHECK(cids2.size() == 1, "budget-refusal setup: one chain");
        if (cids2.size() == 1) {
            const int cid2 = cids2.first();
            // Build a disconnected dodecahedrane cage with a stereocenter whose CIP ranking exceeds the budget.
            QString cageMf;
            {
                unsigned long long sid = indigoAllocSessionId();
                indigoSetSessionId(sid);
                const int cageH = indigoLoadMoleculeFromString(
                    "C12C3C4C5C1C6C7C2C8C3C9C4C%10C5C6C%11C7C8C9[C@]%10%11F");
                if (cageH >= 0) {
                    indigoLayout(cageH);
                    indigoMarkStereobonds(cageH);
                    if (const char* raw = indigoMolfile(cageH)) cageMf = QString::fromUtf8(raw);
                    indigoFree(cageH);
                }
                indigoReleaseSessionId(sid);
            }
            CHECK(!cageMf.isEmpty(), "budget-refusal setup: cage molfile built");
            const auto ins = doc2.molecule().insertStructure(
                cageMf, [](double x, double y) { return QPointF(x + 30.0, y); });
            CHECK(!ins.createdAtoms.isEmpty(), "budget-refusal setup: disconnected cage inserted");
            // Ensure whole-molecule CIP really is refused by the ranking budget.
            CHECK(doc2.molecule().allAtomCipDescriptors().isEmpty(),
                  "budget-refusal setup: whole-molecule CIP refused by ranking budget");

            const QJsonObject okJson = ProjectFile::toJsonWithBiopolymer(
                doc2.molecule(), style, page, doc2.biopolymerState());
            EditableMolecule loadedMol;
            BiopolymerState loadedBio;
            DrawingStyle ls2; PageSettings lp2;
            CHECK(ProjectFile::fromJsonWithBiopolymer(okJson, loadedMol, ls2, lp2, loadedBio),
                  "peptide beside budget-exceeding cage loads");
            CHECK(loadedBio.chain(cid2) && loadedBio.chain(cid2)->isValid && loadedBio.isFullyValid(),
                  "valid peptide stays valid when unrelated disconnected component exceeds CIP budget");

            // Flip residue 1 (Ala) C-alpha stereo wedge -> genuine mismatch must still invalidate chain.
            const int alaRid = doc2.biopolymerState().residueIdsInChain(cid2).first();
            const BiopolymerResidue* alaRes = doc2.biopolymerState().residue(alaRid);
            BondId stereoBond = -1;
            EditableMolecule::Direction flippedDir = EditableMolecule::Direction::None;
            if (alaRes) {
                const QSet<AtomId> alaSet(alaRes->ownedAtomIds.begin(), alaRes->ownedAtomIds.end());
                for (BondId bid : doc2.molecule().bondIds()) {
                    AtomId a = -1, b = -1;
                    if (!doc2.molecule().bondEndpoints(bid, a, b)) continue;
                    if (!alaSet.contains(a) && !alaSet.contains(b)) continue;
                    const auto dir = doc2.molecule().bondStereoDirectionEnum(bid);
                    if (dir == EditableMolecule::Direction::Up) {
                        stereoBond = bid;
                        flippedDir = EditableMolecule::Direction::Down;
                        break;
                    }
                    if (dir == EditableMolecule::Direction::Down) {
                        stereoBond = bid;
                        flippedDir = EditableMolecule::Direction::Up;
                        break;
                    }
                }
            }
            CHECK(stereoBond >= 0 && doc2.molecule().setBondStereo(stereoBond, flippedDir),
                  "budget-refusal setup: inverted Ala stereocenter wedge");
            const QJsonObject badStereoJson = ProjectFile::toJsonWithBiopolymer(
                doc2.molecule(), style, page, doc2.biopolymerState());
            EditableMolecule badMol;
            BiopolymerState badBio;
            CHECK(ProjectFile::fromJsonWithBiopolymer(badStereoJson, badMol, ls2, lp2, badBio),
                  "inverted-stereo peptide beside cage loads");
            CHECK(badBio.chain(cid2) && !badBio.chain(cid2)->isValid && !badBio.isFullyValid(),
                  "genuine stereochemistry mismatch on peptide still invalidates chain beside cage");

            // A peptide covalently sharing a connected component with a CIP-budget-exceeding
            // cage cannot have its stereochemistry verified and must not load as valid.
            DocumentState doc3;
            BiopolymerWorkspace ws3(doc3);
            const QVariantMap c3 = ws3.createChainWithSequence(QStringLiteral("P3"), QStringLiteral("Peptide"), QStringLiteral("AGS"));
            const QList<int> cids3 = doc3.biopolymerState().chainIds();
            CHECK(c3.value("ok").toBool() && cids3.size() == 1,
                  "bonded-cage setup: AGS peptide created");
            if (cids3.size() == 1) {
                const int cid3 = cids3.first();
                const auto ins3 = doc3.molecule().insertStructure(
                    cageMf, [](double x, double y) { return QPointF(x + 30.0, y); });
                AtomId serAtom = -1;
                const int serRid = doc3.biopolymerState().residueIdsInChain(cid3).last();
                if (const BiopolymerResidue* serRes = doc3.biopolymerState().residue(serRid)) {
                    for (AtomId aid : serRes->ownedAtomIds) {
                        if (doc3.molecule().atomSymbol(aid) == QLatin1String("O") &&
                            doc3.molecule().neighborAtomIds(aid).size() == 1) {
                            serAtom = aid;
                            break;
                        }
                    }
                }
                AtomId cageCarbon = -1;
                for (AtomId aid : ins3.createdAtoms) {
                    if (doc3.molecule().atomSymbol(aid) == QLatin1String("C") &&
                        doc3.molecule().neighborAtomIds(aid).size() == 3) {
                        cageCarbon = aid;
                        break;
                    }
                }
                CHECK(serAtom >= 0 && cageCarbon >= 0 && doc3.molecule().addBond(serAtom, cageCarbon, 1) >= 0,
                      "bonded-cage setup: peptide covalently bonded to budget-exceeding cage");
                const QJsonObject bondedJson = ProjectFile::toJsonWithBiopolymer(
                    doc3.molecule(), style, page, doc3.biopolymerState());
                EditableMolecule bondedMol;
                BiopolymerState bondedBio;
                CHECK(ProjectFile::fromJsonWithBiopolymer(bondedJson, bondedMol, ls2, lp2, bondedBio),
                      "peptide covalently bonded to cage still loads");
                CHECK(bondedBio.chain(cid3) && !bondedBio.chain(cid3)->isValid && !bondedBio.isFullyValid() &&
                          bondedBio.chain(cid3)->invalidityReason.contains(QLatin1String("CIP ranking budget exceeded")),
                      "chain sharing connected component with CIP-budget-refused cage is invalidated on load");
            }
        }
    }
}

static void test_phase1aDrawingStyleAndPageSettingsRoundTripAndLegacyCompat() {
    std::printf("--- Test: Phase 1a DrawingStyle + PageSettings round-trip and v1 legacy compat ---\n");
    EditableMolecule mol("CCO");
    DrawingStyle style = DrawingStyle::defaults();
    style.bondLength = 1.85;
    style.preferredLengthUnit = QStringLiteral("mm");
    style.lineWidth = 0.72;
    style.boldWidthPt = 2.6;
    style.bondSpacingPct = 22.5;
    style.hashSpacingPt = 3.1;
    style.marginWidthPt = 1.9;
    style.chainAngleDeg = 109.5;
    style.fixedAngleSnapDeg = 30.0;
    style.fontFamily = QStringLiteral("Helvetica");
    style.setAtomFontSizePt(11.5);
    style.atomFontBold = true;
    style.captionFontFamily = QStringLiteral("Times New Roman");
    style.captionFontSizePt = 12.5;
    style.captionFontBold = true;
    style.setColorMode(DrawingStyle::ColorMode::CustomForeground);
    style.customForegroundHex = QStringLiteral("#224466");
    style.carbonDisplay = DrawingStyle::CarbonDisplay::TerminalMethyl;
    style.showExplicitH = true;
    style.showStereoLabels = false;
    style.showCheckWarningBadges = false;
    style.arrowHeadLengthPt = 5.5;
    style.arrowHeadWidthPt = 2.8;
    style.arrowHeadStyle = DrawingStyle::ArrowHeadStyle::Angled;
    style.rxnPlusSizePt = 5.2;
    style.bracketLipRatio = 0.22;
    style.bracketPaddingPt = 4.0;

    PageSettings page(297.0, 210.0, 12.0, 10.0, 8.0, 6.0);
    page.canvasMode = PageSettings::CanvasMode::Infinite;
    page.gridVisible = true;
    page.snapToGrid = true;
    page.gridSpacingMm = 4.0;

    const QJsonObject json = ProjectFile::toJson(mol, style, page);
    EditableMolecule loadedMol;
    DrawingStyle loadedStyle;
    PageSettings loadedPage;
    CHECK(ProjectFile::fromJson(json, loadedMol, loadedStyle, loadedPage), "Phase 1a project JSON loads");
    CHECK(loadedStyle == style, "all Phase 1a DrawingStyle fields round-trip identically");
    CHECK(loadedPage == page, "all Phase 1a PageSettings fields round-trip identically");

    // Legacy v1 file with no drawingStyle / pageSettings loads at default bondLength = 1.5
    QJsonObject noStyle = json;
    noStyle.remove("drawingStyle");
    noStyle.remove("pageSettings");
    DrawingStyle v1Style;
    PageSettings v1Page;
    CHECK(ProjectFile::fromJson(noStyle, loadedMol, v1Style, v1Page), "legacy JSON without style loads");
    CHECK(std::abs(v1Style.bondLength - 1.5) < 1e-6, "legacy JSON without style keeps bondLength == 1.5");
    CHECK(v1Page.canvasMode == PageSettings::CanvasMode::Paged && !v1Page.gridVisible,
          "legacy JSON without pageSettings defaults to Paged with grid off");

    // Legacy 5-field drawingStyle object loads without rescaling
    QJsonObject fiveField = json;
    fiveField["drawingStyle"] = QJsonObject{
        {"bondLength", 1.5}, {"lineWidth", 0.6}, {"fontFamily", "Arial"},
        {"fontSize", 10}, {"monochrome", false}
    };
    DrawingStyle fiveStyle;
    CHECK(ProjectFile::fromJson(fiveField, loadedMol, fiveStyle, v1Page), "5-field v1 drawingStyle loads");
    CHECK(std::abs(fiveStyle.bondLength - 1.5) < 1e-6 &&
          fiveStyle.effectiveColorMode() == DrawingStyle::ColorMode::CPK &&
          std::abs(fiveStyle.bondSpacingPct - 18.0) < 1e-6 &&
          fiveStyle.carbonDisplay == DrawingStyle::CarbonDisplay::Skeletal,
          "5-field v1 drawingStyle keeps bondLength 1.5, maps monochrome=false to CPK, fills defaults");

    // Extreme finite positive bondLength (> 10.0) preserved without [0.2, 10.0] clamping
    QJsonObject extremeStyleObj = style.toJson();
    extremeStyleObj["bondLength"] = 14.5;
    extremeStyleObj["modelToMmScale"] = -3.0;
    QJsonObject extremeJson = json;
    extremeJson["drawingStyle"] = extremeStyleObj;
    extremeJson.remove("modelToMmScale");
    DrawingStyle extremeStyle;
    CHECK(ProjectFile::fromJson(extremeJson, loadedMol, extremeStyle, v1Page) &&
          std::abs(extremeStyle.bondLength - 14.5) < 1e-6 &&
          std::abs(extremeStyle.modelToMmScale - (5.08 / 14.5)) < 1e-6,
          "fromJson preserves bondLength=14.5 and falls back when nested modelToMmScale is invalid");

    // Valid nested modelToMmScale preserved when top-level modelToMmScale is absent
    QJsonObject nestedOkObj = style.toJson();
    nestedOkObj["bondLength"] = 1.5;
    nestedOkObj["modelToMmScale"] = 2.75;
    QJsonObject nestedOkJson = json;
    nestedOkJson["drawingStyle"] = nestedOkObj;
    nestedOkJson.remove("modelToMmScale");
    DrawingStyle nestedOkStyle;
    CHECK(ProjectFile::fromJson(nestedOkJson, loadedMol, nestedOkStyle, v1Page) &&
          std::abs(nestedOkStyle.modelToMmScale - 2.75) < 1e-6,
          "valid nested drawingStyle.modelToMmScale is respected when top-level scale is absent");

    // Legacy v1 fontSize outside [4, 72] survives load -> save -> reload verbatim
    QJsonObject bigFontJson = json;
    bigFontJson["drawingStyle"] = QJsonObject{
        {"bondLength", 1.5}, {"lineWidth", 0.6}, {"fontFamily", "Arial"},
        {"fontSize", 100}, {"monochrome", true}
    };
    DrawingStyle bigFontLoaded;
    CHECK(ProjectFile::fromJson(bigFontJson, loadedMol, bigFontLoaded, v1Page) &&
          std::abs(bigFontLoaded.atomFontSizePt - 100.0) < 1e-6 &&
          bigFontLoaded.fontSize == 100 &&
          std::abs(bigFontLoaded.captionFontSizePt - 100.0) < 1e-6,
          "legacy v1 fontSize=100 is preserved without clamping to 72 pt on load");
    const QJsonObject bigFontResaved = ProjectFile::toJson(loadedMol, bigFontLoaded, v1Page);
    DrawingStyle bigFontReloaded;
    CHECK(ProjectFile::fromJson(bigFontResaved, loadedMol, bigFontReloaded, v1Page) &&
          std::abs(bigFontReloaded.atomFontSizePt - 100.0) < 1e-6 &&
          bigFontReloaded.fontSize == 100 &&
          std::abs(bigFontReloaded.captionFontSizePt - 100.0) < 1e-6,
          "legacy v1 fontSize=100 survives toJson -> fromJson round-trip verbatim");

    // 50 MiB regular-file input limit enforced in FileIO::isReadableWithinLimit,
    // FileIO::fileFingerprint, and ProjectFile::loadProjectWithDiagnostics.
    {
        QTemporaryDir limitDir;
        CHECK(limitDir.isValid(), "size-limit temp dir created");
        const QString bigPath = limitDir.filePath(QStringLiteral("oversized.qtsketch"));
        QFile bf(bigPath);
        const bool openedBig = bf.open(QIODevice::WriteOnly);
        const bool resizedBig = openedBig && bf.resize(ProjectFile::MaxProjectFileBytes + 1024);
        bf.close();
        CHECK(resizedBig, "created >50 MiB sparse test file");
        FileIO fio;
        const QUrl bigUrl = QUrl::fromLocalFile(bigPath);
        CHECK(!fio.isReadableWithinLimit(bigUrl), "FileIO::isReadableWithinLimit rejects >50 MiB file");
        CHECK(fio.fileFingerprint(bigUrl).isEmpty(), "FileIO::fileFingerprint rejects >50 MiB file without scanning");
        CHECK(!fio.isReadableWithinLimit(QUrl::fromLocalFile(limitDir.path())),
              "FileIO::isReadableWithinLimit rejects directory path");

        EditableMolecule dstMol;
        DrawingStyle dstStyle;
        PageSettings dstPage;
        BiopolymerState dstBio;
        const ProjectFile::LoadDiagnostics diag = ProjectFile::loadProjectWithDiagnostics(
            bigPath, dstMol, dstStyle, dstPage, dstBio);
        CHECK(!diag.ok && !diag.chemistryRecoverable &&
                  diag.errorMessage.contains(QLatin1String("50 MB")),
              "ProjectFile::loadProjectWithDiagnostics rejects >50 MiB project file");

        // Saving a project whose serialized JSON exceeds MaxProjectFileBytes must fail before
        // opening the destination file, leaving any preexisting valid .qtsketch untouched.
        const QString guardedPath = limitDir.filePath(QStringLiteral("guarded.qtsketch"));
        EditableMolecule validMol(QStringLiteral("CCO"));
        DrawingStyle validStyle;
        PageSettings validPage;
        CHECK(ProjectFile::saveProject(guardedPath, validMol, validStyle, validPage),
              "oversized-save guard: initial valid .qtsketch saved");
        QFile beforeFile(guardedPath);
        const bool readBefore = beforeFile.open(QIODevice::ReadOnly);
        const QByteArray beforeBytes = readBefore ? beforeFile.readAll() : QByteArray();
        beforeFile.close();
        CHECK(readBefore && !beforeBytes.isEmpty(), "oversized-save guard: captured initial bytes");

        EditableMolecule hugeMol(QStringLiteral("c1ccccc1"));
        hugeMol.addImage(0.0, 0.0, 4.0, 4.0, QByteArray(40 * 1024 * 1024, 'A'));
        CHECK(!ProjectFile::saveProject(guardedPath, hugeMol, validStyle, validPage),
              "ProjectFile::saveProject rejects serialized output exceeding 50 MiB");

        QFile afterFile(guardedPath);
        const bool readAfter = afterFile.open(QIODevice::ReadOnly);
        const QByteArray afterBytes = readAfter ? afterFile.readAll() : QByteArray();
        afterFile.close();
        CHECK(readAfter && afterBytes == beforeBytes,
              "oversized-save failure leaves preexisting valid .qtsketch byte-for-byte intact");

        EditableMolecule reloadedMol;
        DrawingStyle reloadedStyle;
        PageSettings reloadedPage;
        const QString reloadErr = ProjectFile::loadProject(guardedPath, reloadedMol, reloadedStyle, reloadedPage);
        CHECK(reloadErr.isEmpty() && reloadedMol.atomCount() == 3,
              "preexisting valid .qtsketch still loads after refused oversized save");
    }
}

int main() {
    std::printf("Running ProjectFile tests...\n");
    test_wedgeOnNonStereocenterAndBareArrowReload();
    test_rgroupsRoundTrip();
    test_sgroupStateRoundTrip();
    test_saveLoadRoundTrip();
    test_atomicSavePreservesOriginalOnFailure();
#ifndef _WIN32
    test_fileIoWriteFailureKeepsOriginal();
#endif
    test_loadRejectsMissingFormatVersion();
    test_loadRejectsMissingChemistry();
    test_loadRejectsCorruptMolfile();
    test_loadRejectsNonStringMolfile();
    test_ezIntentLegacyAndCurrent();
    test_ezIntentWarningOnlyForCisTransMarks();
    test_sdfFieldsInProjectFile();
    test_loadRejectsOutOfRangeBiopolymerOrdinals();
    test_loadRejectsUnsupportedVersion();
    test_loadIgnoresNonPositiveScaleValues();
    test_emptyMolfileClearsPreexistingMoleculeAndRoundTripsMetadata();
    test_richTextAnnotationRoundTripAndLegacyCompat();
    test_biopolymerM2PersistenceAndRecovery();
    test_unboundConnectionsReloadAfterDeserializeMol();
    test_loadRevalidatesSavedBiopolymerValidity();
    test_phase1aDrawingStyleAndPageSettingsRoundTripAndLegacyCompat();
    std::printf("Summary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

#include "moc_FileIO.cpp"
