// tests/chemical_formula_test.cpp
#include <cstdio>
#include <cmath>
#include <QString>
#include "app/molecule/ChemicalFormulaParser.h"
#include "app/molecule/ChemicalFormulaTables.h"
#include "app/molecule/DocumentState.h"
#include "app/molecule/EditableMolecule.h"
#include "app/molecule/TemplateLibrary.h"
#include "indigo.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

static QString docGrossFormula(const DocumentState& doc) {
    const QString mf = doc.molecule().toMolfile().value;
    if (mf.isEmpty()) return QString();
    ChemicalFormulaParser::detail::ScratchIndigoSession sess;
    const int m = indigoLoadMoleculeFromString(mf.toUtf8().constData());
    if (m < 0) return QString();
    const QString g = ChemicalFormulaParser::detail::indigoGrossFormulaString(m);
    indigoFree(m);
    return ChemicalFormulaParser::canonicalFormulaKeyFromIndigoGross(g);
}

static QString docCanonSmiles(const DocumentState& doc) {
    const QString mf = doc.molecule().toMolfile().value;
    if (mf.isEmpty()) return QString();
    ChemicalFormulaParser::detail::ScratchIndigoSession sess;
    const int m = indigoLoadMoleculeFromString(mf.toUtf8().constData());
    if (m < 0) return QString();
    const char* s = indigoCanonicalSmiles(m);
    const QString out = s ? QString::fromUtf8(s) : QString();
    indigoFree(m);
    return out;
}

static TemplateLibrary makeTestLibrary() {
    return TemplateLibrary(
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/fg.sdf"),
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/library.sdf"),
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/salts-and-solvents.sdf"));
}

static void test_normalizationAndMolecularFormulaDetection() {
    std::printf("--- Test 1: Unicode normalization & formula classification ---\n");
    CHECK(ChemicalFormulaParser::normalizeInput(QStringLiteral(" CO₂Et ")) == QLatin1String("CO2Et"),
          "normalizes Unicode subscript digits");
    CHECK(ChemicalFormulaParser::normalizeInput(QStringLiteral("NH₃⁺")) == QLatin1String("NH3+"),
          "normalizes Unicode subscript and superscript plus");
    CHECK(ChemicalFormulaParser::normalizeInput(QStringLiteral("Fe²⁺")) == QLatin1String("Fe2+"),
          "normalizes Fe2+ superscripts");
    CHECK(ChemicalFormulaParser::normalizeInput(QStringLiteral("COO⁻")) == QLatin1String("COO-"),
          "normalizes COO- superscript minus");

    QMap<QString, int> counts;
    CHECK(ChemicalFormulaParser::isMolecularFormulaQuery(QStringLiteral("C9H8O4"), &counts) &&
              ChemicalFormulaParser::canonicalFormulaKey(counts) == QLatin1String("C9H8O4"),
          "detects C9H8O4 as molecular formula with canonical Hill key");
    CHECK(ChemicalFormulaParser::isEmpiricalSumFormula(QStringLiteral("C9H8O4")) &&
              ChemicalFormulaParser::isEmpiricalSumFormula(QStringLiteral("C2H6O")),
          "identifies Hill sum formulas C9H8O4 and C2H6O");
    CHECK(!ChemicalFormulaParser::isEmpiricalSumFormula(QStringLiteral("CH3CH2OH")) &&
              ChemicalFormulaParser::isMolecularFormulaQuery(QStringLiteral("CH3CH2OH")),
          "distinguishes condensed CH3CH2OH from empirical sum formula");
    CHECK(!ChemicalFormulaParser::isMolecularFormulaQuery(QStringLiteral("aspirin")) &&
              !ChemicalFormulaParser::isMolecularFormulaQuery(QStringLiteral("heptane")),
          "rejects chemical names as molecular formulas");
    CHECK(ChemicalFormulaParser::isMolecularFormulaQuery(QStringLiteral("Ca(OH)2"), &counts) &&
              counts.value(QStringLiteral("Ca")) == 1 && counts.value(QStringLiteral("O")) == 2 &&
              counts.value(QStringLiteral("H")) == 2,
          "parses parenthesized Ca(OH)2 composition");
    CHECK(!ChemicalFormulaParser::isMolecularFormulaQuery(QStringLiteral("(((C999)999)999)999"), &counts),
          "rejects nested formula multiplier overflow cleanly");
}

static void test_singleAtomAndValenceValidation(const TemplateLibrary& lib) {
    std::printf("--- Test 2: Single-atom elements, charges, isotopes, reversed hydrides, valence ---\n");
    ChemicalFormulaParser::FormulaContext deg1{1, 1, {1}};
    ChemicalFormulaParser::FormulaContext deg2{2, 2, {1, 1}};
    ChemicalFormulaParser::FormulaContext deg0{0, 0, {}};

    auto rFe = ChemicalFormulaParser::resolveForTarget(QStringLiteral("Fe2+"), deg0, &lib);
    CHECK(rFe.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rFe.singleAtom.symbol == QLatin1String("Fe") && rFe.singleAtom.charge == 2,
          "Fe2+ parses as iron(2+) single atom");

    auto rD = ChemicalFormulaParser::resolveForTarget(QStringLiteral("D"), deg1, &lib);
    CHECK(rD.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rD.singleAtom.symbol == QLatin1String("H") && rD.singleAtom.isotope == 2,
          "D parses as deuterium [2H]");

    auto rT = ChemicalFormulaParser::resolveForTarget(QStringLiteral("T"), deg1, &lib);
    CHECK(rT.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rT.singleAtom.symbol == QLatin1String("H") && rT.singleAtom.isotope == 3,
          "T parses as tritium [3H]");

    auto r13C = ChemicalFormulaParser::resolveForTarget(QStringLiteral("13CH3"), deg1, &lib);
    CHECK(r13C.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              r13C.singleAtom.symbol == QLatin1String("C") && r13C.singleAtom.isotope == 13 &&
              r13C.singleAtom.explicitTypedH == 3,
          "13CH3 parses as carbon-13 methyl on degree-1 atom");

    auto rRev = ChemicalFormulaParser::resolveForTarget(QStringLiteral("H2N"), deg1, &lib);
    CHECK(rRev.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rRev.singleAtom.symbol == QLatin1String("N") && rRev.singleAtom.explicitTypedH == 2,
          "reversed H2N parses as amino on degree-1 atom");

    auto rHO = ChemicalFormulaParser::resolveForTarget(QStringLiteral("HO"), deg1, &lib);
    CHECK(rHO.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rHO.singleAtom.symbol == QLatin1String("O") && rHO.singleAtom.explicitTypedH == 1,
          "reversed HO parses as hydroxyl on degree-1 atom");

    auto rNH3p = ChemicalFormulaParser::resolveForTarget(QStringLiteral("NH3+"), deg1, &lib);
    CHECK(rNH3p.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rNH3p.singleAtom.symbol == QLatin1String("N") && rNH3p.singleAtom.charge == 1,
          "NH3+ parses as protonated amino on degree-1 atom");

    auto rActinium = ChemicalFormulaParser::resolveForTarget(QStringLiteral("[Ac]"), deg0, &lib);
    CHECK(rActinium.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
              rActinium.singleAtom.symbol == QLatin1String("Ac"),
          "[Ac] in brackets resolves to element Actinium");

    auto rAcetyl = ChemicalFormulaParser::resolveForTarget(QStringLiteral("Ac"), deg1, &lib);
    CHECK(rAcetyl.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup &&
              rAcetyl.group.displayLabel == QLatin1String("Ac"),
          "bare Ac resolves to Acetyl functional group");

    // Valence rejections
    auto badCH4 = ChemicalFormulaParser::resolveForTarget(QStringLiteral("CH4"), deg1, &lib);
    CHECK(!badCH4.isValid() && !badCH4.error.isEmpty(),
          "CH4 on degree-1 atom is rejected for exceeding carbon valence");

    auto badOH2 = ChemicalFormulaParser::resolveForTarget(QStringLiteral("OH"), deg2, &lib);
    CHECK(!badOH2.isValid() && !badOH2.error.isEmpty(),
          "neutral OH on degree-2 atom is rejected for exceeding oxygen valence");

    auto badCF3 = ChemicalFormulaParser::resolveForTarget(QStringLiteral("CF3"), deg2, &lib);
    CHECK(!badCF3.isValid() && !badCF3.error.isEmpty(),
          "monovalent CF3 on degree-2 atom is rejected");
}

static void test_inPlaceAtomReplacementAndUndo(const TemplateLibrary& lib) {
    std::printf("--- Test 3: In-place atom replacement (expanded, contracted, reversed, stereo, undo) ---\n");
    // Ethane C0—C1 -> replace C1 with COOH => Acetic acid (C2H4O2, 4 heavy atoms, NOT propionic acid!)
    {
        DocumentState doc;
        doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const QList<AtomId> ids = doc.molecule().atomIds();
        CHECK(ids.size() == 2, "setup: ethane has 2 carbons");
        const AtomId c1 = ids[1];

        QString err;
        CHECK(doc.applyTypedFormula(lib, c1, QStringLiteral("COOH"), 1.5, 0.0, true, &err),
              "applyTypedFormula COOH expanded succeeds");
        CHECK(doc.molecule().atomCount() == 4 && docGrossFormula(doc) == QLatin1String("C2H4O2"),
              "replacing terminal ethane C with COOH yields acetic acid (C2H4O2, 4 heavy atoms)");
        CHECK(doc.molecule().sgroupIds().size() == 1 &&
                  doc.molecule().sgroupExpanded(doc.molecule().sgroupIds().first()),
              "expanded COOH creates expanded SUP S-group");

        doc.undo();
        CHECK(doc.molecule().atomCount() == 2 && docGrossFormula(doc) == QLatin1String("C2H6"),
              "undo restores original ethane cleanly");
        doc.redo();
        CHECK(doc.molecule().atomCount() == 4 && docGrossFormula(doc) == QLatin1String("C2H4O2"),
              "redo reapplies COOH replacement cleanly");
    }

    // Contracted mode + replacing contracted S-group with another group (Boc -> Fmoc -> OH)
    {
        DocumentState doc;
        doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const AtomId c1 = doc.molecule().atomIds()[1];
        QString err;
        CHECK(doc.applyTypedFormula(lib, c1, QStringLiteral("Boc"), 1.5, 0.0, false, &err),
              "applyTypedFormula Boc contracted succeeds");
        const QList<SGroupId> sgs = doc.molecule().sgroupIds();
        CHECK(sgs.size() == 1 && !doc.molecule().sgroupExpanded(sgs.first()) &&
                  doc.molecule().sgroupLabel(sgs.first()) == QLatin1String("Boc"),
              "contracted Boc S-group has label 'Boc' and expanded=false");

        const SGroupId bocSg = sgs.first();
        CHECK(doc.applyTypedFormula(lib, bocSg, QStringLiteral("CO2Et"), 1.5, 0.0, false, &err),
              "replacing contracted Boc S-group with CO2Et succeeds");
        CHECK(docGrossFormula(doc) == QLatin1String("C4H8O2"),
              "methyl + CO2Et yields ethyl acetate (C4H8O2)");

        const SGroupId estSg = doc.molecule().sgroupIds().first();
        CHECK(doc.applyTypedFormula(lib, estSg, QStringLiteral("OH"), 1.5, 0.0, false, &err),
              "replacing contracted CO2Et S-group with single-atom OH succeeds");
        CHECK(doc.molecule().atomCount() == 2 && docGrossFormula(doc) == QLatin1String("CH4O"),
              "methyl + OH yields methanol (CH4O)");

        doc.undo();
        CHECK(docGrossFormula(doc) == QLatin1String("C4H8O2"),
              "undo from OH restores CO2Et S-group cleanly");
    }

    // Reversed aliases: HOOC, O2N, MeO, EtOOC
    {
        auto checkTerminalFormula = [&](const QString& token, const QString& expectedHill) {
            DocumentState doc;
            doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
            const AtomId c1 = doc.molecule().atomIds()[1];
            QString err;
            const bool ok = doc.applyTypedFormula(lib, c1, token, 1.5, 0.0, true, &err);
            return ok && docGrossFormula(doc) == expectedHill;
        };
        CHECK(checkTerminalFormula(QStringLiteral("HOOC"), QStringLiteral("C2H4O2")),
              "reversed HOOC on methyl gives acetic acid C2H4O2");
        CHECK(checkTerminalFormula(QStringLiteral("O2N"), QStringLiteral("CH3NO2")),
              "reversed O2N on methyl gives nitromethane CH3NO2");
        CHECK(checkTerminalFormula(QStringLiteral("MeO"), QStringLiteral("C2H6O")),
              "reversed MeO on methyl gives dimethyl ether C2H6O");
        CHECK(checkTerminalFormula(QStringLiteral("NHBoc"), QStringLiteral("C6H13NO2")),
              "NHBoc on methyl gives C6H13NO2");
        CHECK(checkTerminalFormula(QStringLiteral("B(OH)2"), QStringLiteral("CH5BO2")),
              "B(OH)2 on methyl gives methylboronic acid CH5BO2");
        CHECK(checkTerminalFormula(QStringLiteral("SiMe3"), QStringLiteral("C4H12Si")),
              "SiMe3 on methyl gives tetramethylsilane C4H12Si");
    }

    // Wedge stereocenter preservation when replacing wedged substituent
    {
        DocumentState doc;
        const AtomId cCenter = doc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        const AtomId aF = doc.molecule().addAtom(QStringLiteral("F"), 1.5, 0.0);
        const AtomId aCl = doc.molecule().addAtom(QStringLiteral("Cl"), -0.75, 1.3);
        const AtomId aMe = doc.molecule().addAtom(QStringLiteral("C"), -0.75, -1.3);
        doc.molecule().addBond(cCenter, aF, 1);
        doc.molecule().addBond(cCenter, aCl, 1);
        const BondId wedgeBid = doc.molecule().addBond(cCenter, aMe, 1);
        doc.molecule().setBondStereo(wedgeBid, EditableMolecule::Direction::Up);

        QString err;
        CHECK(doc.applyTypedFormula(lib, aMe, QStringLiteral("COOH"), -0.75, -1.3, true, &err),
              "replacing wedged methyl with COOH succeeds");
        bool foundPreservedWedge = false;
        for (BondId bid : doc.molecule().bondIds()) {
            AtomId u = -1, v = -1;
            if (!doc.molecule().bondEndpoints(bid, u, v)) continue;
            if (u == cCenter && doc.molecule().bondStereoDirectionEnum(bid) == EditableMolecule::Direction::Up) {
                foundPreservedWedge = true;
                break;
            }
        }
        CHECK(foundPreservedWedge, "replacing wedged substituent preserves Up wedge bond stereo direction");
    }

    // Refused edit leaves document and undo stack untouched (zero snapshot leak)
    {
        DocumentState doc;
        doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const int prevHist = doc.historyCount();
        const AtomId c1 = doc.molecule().atomIds()[1];
        QString err;
        CHECK(!doc.applyTypedFormula(lib, c1, QStringLiteral("CH4"), 1.5, 0.0, true, &err) && !err.isEmpty(),
              "applyTypedFormula refuses pentavalent CH4 on degree-1 atom");
        CHECK(doc.historyCount() == prevHist && doc.molecule().takePendingSnapshotBytes() == 0,
              "refused formula edit records no undo step and leaks zero pending snapshot bytes");
    }
}

static void test_divalentInternalReplacement(const TemplateLibrary& lib) {
    std::printf("--- Test 4: Divalent internal atom replacement (O, CO, SO2, CF2, NAc) ---\n");
    auto replaceMiddleOfPropane = [&](const QString& token, const QString& expectedFormula) {
        DocumentState doc;
        const AtomId a0 = doc.molecule().addAtom(QStringLiteral("C"), -1.5, 0.0);
        const AtomId a1 = doc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        const AtomId a2 = doc.molecule().addAtom(QStringLiteral("C"), 1.5, 0.0);
        doc.molecule().addBond(a0, a1, 1);
        doc.molecule().addBond(a1, a2, 1);
        QString err;
        const bool ok = doc.applyTypedFormula(lib, a1, token, 0.0, 0.0, true, &err);
        return ok && docGrossFormula(doc) == expectedFormula;
    };
    CHECK(replaceMiddleOfPropane(QStringLiteral("O"), QStringLiteral("C2H6O")),
          "replacing middle CH2 of propane with O yields dimethyl ether C2H6O");
    CHECK(replaceMiddleOfPropane(QStringLiteral("CO"), QStringLiteral("C3H6O")),
          "replacing middle CH2 of propane with CO yields acetone C3H6O");
    CHECK(replaceMiddleOfPropane(QStringLiteral("SO2"), QStringLiteral("C2H6O2S")),
          "replacing middle CH2 of propane with SO2 yields dimethyl sulfone C2H6O2S");
    CHECK(replaceMiddleOfPropane(QStringLiteral("CF2"), QStringLiteral("C3H6F2")),
          "replacing middle CH2 of propane with CF2 yields 2,2-difluoropropane C3H6F2");
    CHECK(replaceMiddleOfPropane(QStringLiteral("NAc"), QStringLiteral("C4H9NO")),
          "replacing middle CH2 of propane with NAc yields N,N-dimethylacetamide C4H9NO");
}

static void test_condensedFormulasStandaloneAndSubstituent(const TemplateLibrary& lib) {
    std::printf("--- Test 5: Condensed structural formulas (standalone & substituent) ---\n");
    auto checkStandalone = [&](const QString& formula, const QString& expectedHill) {
        DocumentState doc;
        QString err;
        const bool ok = doc.applyTypedFormula(lib, -1, formula, 0.0, 0.0, true, &err);
        return ok && docGrossFormula(doc) == expectedHill;
    };
    CHECK(checkStandalone(QStringLiteral("CH3CH2OH"), QStringLiteral("C2H6O")),
          "standalone CH3CH2OH parses to ethanol (C2H6O)");
    CHECK(checkStandalone(QStringLiteral("(CH3)3CCOOH"), QStringLiteral("C5H10O2")),
          "standalone (CH3)3CCOOH parses to pivalic acid (C5H10O2)");
    CHECK(checkStandalone(QStringLiteral("CH3(CH2)4COOH"), QStringLiteral("C6H12O2")),
          "standalone CH3(CH2)4COOH parses to hexanoic acid (C6H12O2)");
    CHECK(checkStandalone(QStringLiteral("CF3CH2OH"), QStringLiteral("C2H3F3O")),
          "standalone CF3CH2OH parses to trifluoroethanol (C2H3F3O)");
    CHECK(checkStandalone(QStringLiteral("CH2=CHCN"), QStringLiteral("C3H3N")),
          "standalone CH2=CHCN parses to acrylonitrile (C3H3N)");
    CHECK(checkStandalone(QStringLiteral("HC#CCH2OH"), QStringLiteral("C3H4O")),
          "standalone HC#CCH2OH parses to propargyl alcohol (C3H4O)");
    CHECK(checkStandalone(QStringLiteral("CH3COCH3"), QStringLiteral("C3H6O")),
          "standalone CH3COCH3 parses to acetone (C3H6O)");
    CHECK(checkStandalone(QStringLiteral("(C2H5)3N"), QStringLiteral("C6H15N")),
          "standalone (C2H5)3N parses to triethylamine (C6H15N)");
    CHECK(checkStandalone(QStringLiteral("CaCO3"), QStringLiteral("CCaO3")),
          "standalone CaCO3 parses to calcium carbonate (CCaO3)");
    CHECK(checkStandalone(QStringLiteral("H2SO4"), QStringLiteral("H2O4S")),
          "standalone H2SO4 parses to sulfuric acid (H2O4S)");

    auto checkSub = [&](const QString& formula, const QString& expectedHill) {
        DocumentState doc;
        doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const AtomId c1 = doc.molecule().atomIds()[1];
        QString err;
        const bool ok = doc.applyTypedFormula(lib, c1, formula, 1.5, 0.0, true, &err);
        return ok && docGrossFormula(doc) == expectedHill;
    };
    CHECK(checkSub(QStringLiteral("CH2OH"), QStringLiteral("C2H6O")),
          "substituent CH2OH on methyl gives ethanol (C2H6O)");
    CHECK(checkSub(QStringLiteral("CH2CH2NH2"), QStringLiteral("C3H9N")),
          "substituent CH2CH2NH2 on methyl gives propylamine (C3H9N)");
    CHECK(checkSub(QStringLiteral("CH2COOH"), QStringLiteral("C3H6O2")),
          "substituent CH2COOH on methyl gives propanoic acid (C3H6O2)");
    CHECK(checkSub(QStringLiteral("CH(CH3)2"), QStringLiteral("C4H10")),
          "substituent CH(CH3)2 on methyl gives isobutane (C4H10)");
    CHECK(checkSub(QStringLiteral("C(CH3)3"), QStringLiteral("C5H12")),
          "substituent C(CH3)3 on methyl gives neopentane (C5H12)");
    CHECK(checkSub(QStringLiteral("CF2CF3"), QStringLiteral("C3H3F5")),
          "substituent CF2CF3 on methyl gives C3H3F5");

    // Branched connectivity verification via canonical SMILES (not just elemental composition)
    {
        auto canonOfSmiles = [](const char* smi) {
            ChemicalFormulaParser::detail::ScratchIndigoSession sess;
            const int m = indigoLoadMoleculeFromString(smi);
            const char* c = (m >= 0) ? indigoCanonicalSmiles(m) : nullptr;
            const QString out = c ? QString::fromUtf8(c) : QString();
            if (m >= 0) indigoFree(m);
            return out;
        };
        DocumentState pivDoc;
        QString err;
        CHECK(pivDoc.applyTypedFormula(lib, -1, QStringLiteral("(CH3)3CCOOH"), 0.0, 0.0, true, &err) &&
                  docCanonSmiles(pivDoc) == canonOfSmiles("CC(C)(C)C(=O)O"),
              "standalone (CH3)3CCOOH builds branched pivalic acid connectivity");

        DocumentState teaDoc;
        CHECK(teaDoc.applyTypedFormula(lib, -1, QStringLiteral("(C2H5)3N"), 0.0, 0.0, true, &err) &&
                  docCanonSmiles(teaDoc) == canonOfSmiles("CCN(CC)CC"),
              "standalone (C2H5)3N builds triethylamine connectivity");

        DocumentState isoDoc;
        isoDoc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        CHECK(isoDoc.applyTypedFormula(lib, isoDoc.molecule().atomIds()[1], QStringLiteral("CH(CH3)2"), 1.5, 0.0, true, &err) &&
                  docCanonSmiles(isoDoc) == canonOfSmiles("CC(C)C"),
              "substituent CH(CH3)2 on methyl builds branched isobutane connectivity");

        DocumentState neoDoc;
        neoDoc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        CHECK(neoDoc.applyTypedFormula(lib, neoDoc.molecule().atomIds()[1], QStringLiteral("C(CH3)3"), 1.5, 0.0, true, &err) &&
                  docCanonSmiles(neoDoc) == canonOfSmiles("CC(C)(C)C"),
              "substituent C(CH3)3 on methyl builds branched neopentane connectivity");

        // Parenthesized divalent chain with repeat 1 and explicit bond orders before '('
        DocumentState propDoc;
        CHECK(propDoc.applyTypedFormula(lib, -1, QStringLiteral("CH3(CH2)1CH3"), 0.0, 0.0, true, &err) &&
                  docCanonSmiles(propDoc) == canonOfSmiles("CCC"),
              "standalone CH3(CH2)1CH3 parses as propane");
        DocumentState ethDoc;
        CHECK(ethDoc.applyTypedFormula(lib, -1, QStringLiteral("CH2=(CH2)"), 0.0, 0.0, true, &err) &&
                  docCanonSmiles(ethDoc) == canonOfSmiles("C=C"),
              "standalone CH2=(CH2) parses as ethene");
        DocumentState ethaneDoc;
        CHECK(ethaneDoc.applyTypedFormula(lib, -1, QStringLiteral("CH3(CH3)"), 0.0, 0.0, true, &err) &&
                  docCanonSmiles(ethaneDoc) == canonOfSmiles("CC"),
              "standalone CH3(CH3) parses as ethane");
        CHECK(!ChemicalFormulaParser::resolveStandalone(QStringLiteral("CH3=(CH3)"), &lib).isValid(),
              "invalid over-valent CH3=(CH3) is rejected");
        CHECK(!ChemicalFormulaParser::resolveStandalone(QStringLiteral("C=(=O)O"), &lib).isValid(),
              "conflicting double-bond syntax C=(=O)O is rejected");
    }

    // Aromatic bond (order 4) replacement, document placement limits (+-5000), stale target rejection, DoS guard
    {
        DocumentState aromDoc;
        aromDoc.molecule().loadFrom(QStringLiteral("c1ccccc1"));
        const AtomId aromC = aromDoc.molecule().atomIds().first();
        QString err;
        CHECK(!aromDoc.applyTypedFormula(lib, aromC, QStringLiteral("O"), 0.0, 0.0, true, &err),
              "neutral O is rejected on aromatic benzene carbon");
        CHECK(aromDoc.applyTypedFormula(lib, aromC, QStringLiteral("N"), 0.0, 0.0, true, &err) &&
                  docGrossFormula(aromDoc) == QLatin1String("C5H5N"),
              "N replacement succeeds on aromatic benzene carbon with order-4 bonds");

        DocumentState farDoc;
        CHECK(farDoc.applyTypedFormula(lib, -1, QStringLiteral("Fe2+"), 600.0, -750.0, true, &err) &&
                  farDoc.molecule().atomCount() == 1,
              "standalone placement succeeds at (600, -750) within document +-5000 limits");
        double fx = 0.0, fy = 0.0;
        farDoc.molecule().atomPos(farDoc.molecule().atomIds().first(), fx, fy);
        CHECK(std::abs(fx - 600.0) < 1e-4 && std::abs(fy - (-750.0)) < 1e-4,
              "standalone placement retains (600, -750) coordinates instead of clamping to +-500");

        DocumentState staleDoc;
        CHECK(!staleDoc.applyTypedFormula(lib, 9999, QStringLiteral("COOH"), 10.0, 10.0, true, &err) &&
                  staleDoc.molecule().atomCount() == 0 && !err.isEmpty(),
              "stale nonnegative targetId is rejected without falling back to standalone placement");

        const auto bomb = ChemicalFormulaParser::resolveStandalone(QStringLiteral("(((((CH2)40)40)40)40)40"), &lib);
        CHECK(!bomb.isValid(), "nested repeat bomb (((((CH2)40)40)40)40)40 is rejected cleanly");
    }

    // Suggestions sanity check
    DocumentState doc;
    doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
    const QVariantList sugg = doc.suggestTypedFormulas(lib, doc.molecule().atomIds()[1], QStringLiteral("CO"));
    CHECK(sugg.size() >= 3, "suggestTypedFormulas('CO') returns multiple ester/acid completions");
}

int main() {
    const TemplateLibrary lib = makeTestLibrary();
    test_normalizationAndMolecularFormulaDetection();
    test_singleAtomAndValenceValidation(lib);
    test_inPlaceAtomReplacementAndUndo(lib);
    test_divalentInternalReplacement(lib);
    test_condensedFormulasStandaloneAndSubstituent(lib);
    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
