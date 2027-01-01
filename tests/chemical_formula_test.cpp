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

static void test_textFormulaIdentificationAndExpansion(const TemplateLibrary& lib) {
    std::printf("--- Test: Text Formula Identification, Organometallics, Hydrates & 2D Expansion ---\n");
    using ChemicalFormulaParser::identifyTextFormula;
    using ChemicalFormulaParser::extractConditionFormulas;

    auto checkId = [&](const QString& input,
                       const QString& expectedHill,
                       double expectedMw,
                       double mwTol,
                       const char* label) {
        const auto id = identifyTextFormula(input, &lib, true);
        const bool ok = id.valid &&
                        id.hillFormula == expectedHill &&
                        std::abs(id.molecularWeight - expectedMw) <= mwTol;
        if (!ok) {
            std::printf("    [detail] input='%s' valid=%d hill='%s' (want '%s') mw=%.3f (want %.3f) fmt='%s'\n",
                        input.toUtf8().constData(),
                        id.valid ? 1 : 0,
                        id.hillFormula.toUtf8().constData(),
                        expectedHill.toUtf8().constData(),
                        id.molecularWeight,
                        expectedMw,
                        id.formattedDisplay.toUtf8().constData());
        }
        CHECK(ok, label);
        return id;
    };

    // 1. Salts & hydrates
    {
        const auto k2co3 = checkId(QStringLiteral("K2CO3"), QStringLiteral("CK2O3"), 138.205, 0.1,
                                   "K2CO3 identifies as CK2O3 (MW 138.205)");
        CHECK(k2co3.formattedDisplay == QString::fromUtf8("K\xE2\x82\x82""CO\xE2\x82\x83"),
              "K2CO3 formats as K₂CO₃");
        CHECK(k2co3.canExpand2D && k2co3.preferTextMode,
              "K2CO3 supports optional 2D expansion while preferring Text mode");

        checkId(QStringLiteral("Cs2CO3"), QStringLiteral("CCs2O3"), 325.82, 0.2,
                "Cs2CO3 identifies as CCs2O3");
        checkId(QStringLiteral("Fe2(SO4)3"), QStringLiteral("Fe2O12S3"), 399.88, 0.2,
                "Fe2(SO4)3 identifies as Fe2O12S3");

        const auto cuso4Dot = checkId(QStringLiteral("CuSO4.5H2O"), QStringLiteral("CuH10O9S"), 249.68, 0.2,
                                      "CuSO4.5H2O identifies as CuH10O9S");
        const auto cuso4Mid = checkId(QString::fromUtf8("CuSO4\xC2\xB7""5H2O"), QStringLiteral("CuH10O9S"), 249.68, 0.2,
                                      "CuSO4·5H2O identifies as CuH10O9S");
        CHECK(cuso4Dot.formattedDisplay == QString::fromUtf8("CuSO\xE2\x82\x84\xC2\xB7""5H\xE2\x82\x82O") &&
                  cuso4Mid.formattedDisplay == cuso4Dot.formattedDisplay,
              "CuSO4 hydrate formats with middle dot and subscripts");

        const auto mgso4 = checkId(QStringLiteral("MgSO4*7H2O"), QStringLiteral("H14MgO11S"), 246.47, 0.2,
                                   "MgSO4*7H2O identifies as H14MgO11S");
        CHECK(mgso4.formattedDisplay == QString::fromUtf8("MgSO\xE2\x82\x84\xC2\xB7""7H\xE2\x82\x82O"),
              "MgSO4*7H2O formats as MgSO₄·7H₂O");
    }

    // 2. Organometallic catalysts, ligands & disambiguation
    {
        const auto pd = checkId(QStringLiteral("Pd(PPh3)4"), QStringLiteral("C72H60P4Pd"), 1155.56, 0.3,
                                "Pd(PPh3)4 identifies as C72H60P4Pd (MW 1155.56)");
        CHECK(pd.formattedDisplay == QString::fromUtf8("Pd(PPh\xE2\x82\x83)\xE2\x82\x84"),
              "Pd(PPh3)4 formats as Pd(PPh₃)₄");
        CHECK(!pd.canExpand2D && pd.preferTextMode,
              "Pd(PPh3)4 stays Text-only (canExpand2D=false, preferTextMode=true)");

        checkId(QString::fromUtf8("PdCl2(dppf)\xC2\xB7""CH2Cl2"), QStringLiteral("C35H30Cl4FeP2Pd"), 816.64, 0.3,
                "PdCl2(dppf)·CH2Cl2 identifies as C35H30Cl4FeP2Pd");
        checkId(QStringLiteral("[Ir(cod)Cl]2"), QStringLiteral("C16H24Cl2Ir2"), 671.70, 0.3,
                "[Ir(cod)Cl]2 identifies as C16H24Cl2Ir2");
        checkId(QStringLiteral("Cp2ZrCl2"), QStringLiteral("C10H10Cl2Zr"), 292.32, 0.2,
                "Cp2ZrCl2 identifies as C10H10Cl2Zr");
        checkId(QStringLiteral("Pd(OAc)2"), QStringLiteral("C4H6O4Pd"), 224.51, 0.2,
                "Pd(OAc)2 identifies as C4H6O4Pd");
        checkId(QStringLiteral("Pd2(dba)3"), QStringLiteral("C51H42O3Pd2"), 915.72, 0.3,
                "Pd2(dba)3 identifies as C51H42O3Pd2");
        checkId(QStringLiteral("Ni(cod)2"), QStringLiteral("C16H24Ni"), 275.06, 0.2,
                "Ni(cod)2 identifies as C16H24Ni");
        checkId(QStringLiteral("[RuCl2(p-cymene)]2"), QStringLiteral("C20H28Cl4Ru2"), 612.39, 0.3,
                "[RuCl2(p-cymene)]2 identifies as C20H28Cl4Ru2");
        checkId(QStringLiteral("NaBH(OAc)3"), QStringLiteral("C6H10BNaO6"), 211.94, 0.2,
                "NaBH(OAc)3 identifies as C6H10BNaO6");
        checkId(QString::fromUtf8("BF3\xC2\xB7OEt2"), QStringLiteral("C4H10BF3O"), 141.93, 0.2,
                "BF3·OEt2 identifies as C4H10BF3O");

        // Element vs organic group disambiguation (Pr vs iPr, Ac vs AcOH)
        checkId(QStringLiteral("PrCl3"), QStringLiteral("Cl3Pr"), 247.27, 0.2,
                "PrCl3 resolves as Praseodymium(III) chloride (Cl3Pr), not propyl");
        checkId(QStringLiteral("iPrMgCl"), QStringLiteral("C3H7ClMg"), 102.85, 0.2,
                "iPrMgCl resolves as isopropylmagnesium chloride (C3H7ClMg)");
        checkId(QStringLiteral("AcOH"), QStringLiteral("C2H4O2"), 60.05, 0.1,
                "AcOH resolves as acetic acid (C2H4O2), not Actinium");
        checkId(QStringLiteral("AcCl3"), QStringLiteral("AcCl3"), 333.36, 0.5,
                "AcCl3 resolves as Actinium(III) chloride (AcCl3)");
    }

    // 3. Curated synthetic reagents & acronym priority over element pairs
    {
        checkId(QStringLiteral("n-BuLi"), QStringLiteral("C4H9Li"), 64.06, 0.1, "n-BuLi identifies as C4H9Li");
        checkId(QStringLiteral("MeMgBr"), QStringLiteral("CH3BrMg"), 119.24, 0.1, "MeMgBr identifies as CH3BrMg");
        checkId(QStringLiteral("LiHMDS"), QStringLiteral("C6H18LiNSi2"), 167.33, 0.2, "LiHMDS identifies as C6H18LiNSi2");
        checkId(QStringLiteral("TBAF"), QStringLiteral("C16H36FN"), 261.46, 0.2, "TBAF identifies as C16H36FN");
        checkId(QStringLiteral("DIPEA"), QStringLiteral("C8H19N"), 129.24, 0.1, "DIPEA identifies as C8H19N");
        checkId(QStringLiteral("THF"), QStringLiteral("C4H8O"), 72.11, 0.1, "THF resolves to C4H8O (not Th-F)");
        checkId(QStringLiteral("NBS"), QStringLiteral("C4H4BrNO2"), 177.98, 0.1, "NBS resolves to C4H4BrNO2 (not Nb-S)");
        checkId(QStringLiteral("NIS"), QStringLiteral("C4H4INO2"), 224.98, 0.1, "NIS resolves to C4H4INO2");
        checkId(QStringLiteral("NiS"), QStringLiteral("NiS"), 90.76, 0.1, "NiS stays Nickel(II) sulfide, distinct from NIS");
        checkId(QStringLiteral("CDI"), QStringLiteral("C7H6N4O"), 162.15, 0.1, "CDI resolves to C7H6N4O");
        checkId(QStringLiteral("BINAP"), QStringLiteral("C44H32P2"), 622.67, 0.2, "BINAP resolves to C44H32P2");
        checkId(QStringLiteral("Grubbs II"), QStringLiteral("C46H65Cl2N2PRu"), 848.97, 0.3, "Grubbs II resolves to C46H65Cl2N2PRu");
        checkId(QStringLiteral("Pd/C"), QStringLiteral("Pd"), 106.42, 0.1, "Pd/C resolves cleanly as Palladium on carbon");
    }

    // 4. Ions and Unicode subscript/superscript round-trip
    {
        const auto ferro = identifyTextFormula(QStringLiteral("[Fe(CN)6]4-"), &lib, true);
        CHECK(ferro.valid && ferro.hillFormula == QLatin1String("C6FeN6") && ferro.netCharge == -4,
              "[Fe(CN)6]4- identifies as C6FeN6 with charge -4");
        CHECK(ferro.formattedDisplay == QString::fromUtf8("[Fe(CN)\xE2\x82\x86]\xE2\x81\xB4\xE2\x81\xBB"),
              "[Fe(CN)6]4- formats as [Fe(CN)₆]⁴⁻");
        const auto ferroRT = identifyTextFormula(ferro.formattedDisplay, &lib, true);
        CHECK(ferroRT.valid && ferroRT.hillFormula == ferro.hillFormula && ferroRT.netCharge == -4,
              "Unicode [Fe(CN)₆]⁴⁻ round-trips back to C6FeN6, charge -4");

        const auto so4 = identifyTextFormula(QStringLiteral("SO4^2-"), &lib, true);
        CHECK(so4.valid && so4.hillFormula == QLatin1String("O4S") && so4.netCharge == -2,
              "SO4^2- identifies as O4S with charge -2");
        CHECK(so4.formattedDisplay == QString::fromUtf8("SO\xE2\x82\x84\xC2\xB2\xE2\x81\xBB"),
              "SO4^2- formats as SO₄²⁻");
        const auto so4RT = identifyTextFormula(so4.formattedDisplay, &lib, true);
        CHECK(so4RT.valid && so4RT.hillFormula == QLatin1String("O4S") && so4RT.netCharge == -2,
              "Unicode SO₄²⁻ round-trips back to O4S, charge -2");

        const auto fe3 = identifyTextFormula(QStringLiteral("Fe3+"), &lib, true);
        CHECK(fe3.valid && fe3.hillFormula == QLatin1String("Fe") && fe3.netCharge == 3 &&
                  fe3.formattedDisplay == QString::fromUtf8("Fe\xC2\xB3\xE2\x81\xBA"),
              "Fe3+ identifies with charge +3 and formats as Fe³⁺");
        const auto fe3RT = identifyTextFormula(fe3.formattedDisplay, &lib, true);
        CHECK(fe3RT.valid && fe3RT.hillFormula == QLatin1String("Fe") && fe3RT.netCharge == 3,
              "Unicode Fe³⁺ round-trips cleanly");
    }

    // 5. Strict text-annotation false-positive rejection
    {
        const QStringList rejected = {
            QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("I"), QStringLiteral("N"),
            QStringLiteral("In"), QStringLiteral("As"), QStringLiteral("No"),
            QStringLiteral("298K"), QStringLiteral("77K"),
            QStringLiteral("TLC"), QStringLiteral("UV"), QStringLiteral("PBS"),
            QStringLiteral("Room temp"), QStringLiteral("Yield 85%"), QStringLiteral("Step 1")
        };
        for (const QString& s : rejected) {
            CHECK(!identifyTextFormula(s, &lib, true).valid,
                  ("strict text mode rejects false positive: " + s.toStdString()).c_str());
        }
    }

    // 6. Reaction condition token extraction
    {
        const auto cond1 = extractConditionFormulas(
            QStringLiteral("1. Pd(PPh3)4 (5 mol%), K2CO3 (2 equiv)\n2. THF/H2O, 80 C"), &lib);
        CHECK(cond1.size() == 4 &&
                  cond1[0].hillFormula == QLatin1String("C72H60P4Pd") &&
                  cond1[1].hillFormula == QLatin1String("CK2O3") &&
                  cond1[2].hillFormula == QLatin1String("C4H8O") &&
                  cond1[3].hillFormula == QLatin1String("H2O"),
              "extractConditionFormulas extracts Pd(PPh3)4, K2CO3, THF, H2O from multi-step conditions");

        const auto cond2 = extractConditionFormulas(QStringLiteral("Pd/C (10 wt%), H2, MeOH"), &lib);
        CHECK(cond2.size() == 3 &&
                  cond2[0].hillFormula == QLatin1String("Pd") &&
                  cond2[1].hillFormula == QLatin1String("H2") &&
                  cond2[2].hillFormula == QLatin1String("CH4O"),
              "extractConditionFormulas keeps Pd/C intact and extracts H2 and MeOH");
    }

    // 7. DocumentState preview, applyTypedFormulaAsText, expandFormulaTextTo2D & undo/redo
    {
        DocumentState doc;
        const QVariantMap prevPd = doc.previewTypedFormula(lib, -1, QStringLiteral("Pd(PPh3)4"));
        CHECK(prevPd.value(QStringLiteral("valid")).toBool() &&
                  prevPd.value(QStringLiteral("canPlaceText")).toBool() &&
                  !prevPd.value(QStringLiteral("canPlace2D")).toBool() &&
                  prevPd.value(QStringLiteral("preferText")).toBool() &&
                  prevPd.value(QStringLiteral("kind")).toString() == QLatin1String("formula_text"),
              "previewTypedFormula(-1, 'Pd(PPh3)4') returns valid text-only formula_text preview");

        const QVariantMap prevK = doc.previewTypedFormula(lib, -1, QStringLiteral("K2CO3"));
        CHECK(prevK.value(QStringLiteral("valid")).toBool() &&
                  prevK.value(QStringLiteral("canPlaceText")).toBool() &&
                  prevK.value(QStringLiteral("canPlace2D")).toBool() &&
                  prevK.value(QStringLiteral("preferText")).toBool(),
              "previewTypedFormula(-1, 'K2CO3') supports both Text and 2D with preferText=true");

        QString err;
        const TextId pdTid = doc.applyTypedFormulaAsText(lib, QStringLiteral("Pd(PPh3)4"), 2.0, 3.0, true, &err);
        TextAnnotation ann;
        CHECK(pdTid >= 0 && doc.molecule().textAnnotation(pdTid, ann) &&
                  ann.content == QString::fromUtf8("Pd(PPh\xE2\x82\x83)\xE2\x82\x84"),
              "applyTypedFormulaAsText places auto-formatted Pd(PPh₃)₄ text annotation");

        const TextId thfTid = doc.applyTypedFormulaAsText(lib, QStringLiteral("THF"), 6.0, 1.0, true, &err);
        CHECK(thfTid >= 0 && doc.molecule().atomCount() == 0,
              "applyTypedFormulaAsText('THF') places text without adding 2D atoms");

        CHECK(doc.expandFormulaTextTo2D(lib, thfTid, &err),
              "expandFormulaTextTo2D expands THF text annotation to 2D");
        TextAnnotation checkGone;
        CHECK(!doc.molecule().textAnnotation(thfTid, checkGone) &&
                  doc.molecule().atomCount() == 5 &&
                  docGrossFormula(doc) == QLatin1String("C4H8O"),
              "expandFormulaTextTo2D replaces THF text with 5-atom C4H8O ring");

        CHECK(doc.canUndo(), "expandFormulaTextTo2D is undoable");
        doc.undo();
        TextAnnotation restored;
        CHECK(doc.molecule().atomCount() == 0 &&
                  doc.molecule().textAnnotation(thfTid, restored) &&
                  restored.content == QLatin1String("THF"),
              "single undo() restores original THF text annotation and removes 2D atoms");

        doc.redo();
        CHECK(doc.molecule().atomCount() == 5 && !doc.molecule().textAnnotation(thfTid, checkGone),
              "redo() re-expands THF to 2D structure");

        const TextId kTid = doc.applyTypedFormulaAsText(lib, QStringLiteral("K2CO3"), -4.0, 0.0, true, &err);
        CHECK(kTid >= 0 && doc.expandFormulaTextTo2D(lib, kTid, &err),
              "expandFormulaTextTo2D expands formatted K₂CO₃ text annotation to 2D");
        doc.undo();
        TextAnnotation kRestored;
        CHECK(doc.molecule().textAnnotation(kTid, kRestored) &&
                  kRestored.content == QString::fromUtf8("K\xE2\x82\x82""CO\xE2\x82\x83"),
              "single undo() restores formatted K₂CO₃ text annotation");

        const QVariantList standaloneSugg = doc.suggestTypedFormulas(lib, -1, QStringLiteral("Pd"));
        CHECK(!standaloneSugg.isEmpty(), "suggestTypedFormulas(-1, 'Pd') returns curated Pd catalysts");
    }
}

int main() {
    const TemplateLibrary lib = makeTestLibrary();
    test_normalizationAndMolecularFormulaDetection();
    test_singleAtomAndValenceValidation(lib);
    test_inPlaceAtomReplacementAndUndo(lib);
    test_divalentInternalReplacement(lib);
    test_condensedFormulasStandaloneAndSubstituent(lib);
    test_textFormulaIdentificationAndExpansion(lib);
    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
