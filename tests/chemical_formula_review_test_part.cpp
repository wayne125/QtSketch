// tests/chemical_formula_review_test_part.cpp
#include "chemical_formula_test_common.h"

void test_pr37ReviewChemistryRegressions(const TemplateLibrary& lib) {
    std::printf("--- Test: PR #37 Review Chemistry & Sibling Regressions ---\n");
    using ChemicalFormulaParser::identifyTextFormula;
    using ChemicalFormulaParser::extractConditionFormulas;
    using ChemicalFormulaParser::resolveForTarget;
    using ChemicalFormulaParser::resolveStandalone;

    // 1. NCS curated 2D precedence vs substituent NCS (-N=C=S) & substituent text guard (OAc/Boc)
    {
        DocumentState doc;
        QString err;
        const TextId ncsTid = doc.applyTypedFormulaAsText(lib, QStringLiteral("NCS"), 0.0, 0.0, true, &err);
        CHECK(ncsTid >= 0 && doc.expandFormulaTextTo2D(lib, ncsTid, &err) &&
                  docGrossFormula(doc) == QLatin1String("C4H4ClNO2") &&
                  docCanonSmiles(doc) == canonOfSmiles("O=C1CCC(=O)N1Cl"),
              "expandFormulaTextTo2D('NCS') expands to N-chlorosuccinimide, not HNCS");

        DocumentState blankDoc;
        CHECK(blankDoc.applyTypedFormula(lib, -1, QStringLiteral("NCS"), 0.0, 0.0, true, &err) &&
                  docGrossFormula(blankDoc) == QLatin1String("C4H4ClNO2"),
              "blank-canvas applyTypedFormula('NCS') places N-chlorosuccinimide");

        DocumentState subDoc;
        subDoc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const AtomId c1 = subDoc.molecule().atomIds()[1];
        CHECK(subDoc.applyTypedFormula(lib, c1, QStringLiteral("NCS"), 1.5, 0.0, true, &err) &&
                  docGrossFormula(subDoc) == QLatin1String("C2H3NS"),
              "atom-target applyTypedFormula('NCS') keeps isothiocyanate substituent (-N=C=S)");

        const auto oacId = identifyTextFormula(QStringLiteral("OAc"), &lib, false);
        const auto bocId = identifyTextFormula(QStringLiteral("Boc"), &lib, false);
        CHECK(oacId.valid && !oacId.canExpand2D && bocId.valid && !bocId.canExpand2D,
              "substituent macros OAc and Boc do not advertise 2D expansion in text mode");

        DocumentState oacDoc;
        const TextId oacTid = oacDoc.applyTypedFormulaAsText(lib, QStringLiteral("OAc"), 0.0, 0.0, true, &err);
        CHECK(oacTid >= 0 && !oacDoc.expandFormulaTextTo2D(lib, oacTid, &err) && oacDoc.molecule().atomCount() == 0,
              "expandFormulaTextTo2D refuses substituent macro OAc instead of protonating to AcOH");
    }

    // 2. Case-aware condition/quantity stripping preserves ligand parentheses
    {
        const auto cond = extractConditionFormulas(
            QStringLiteral("NiCl2(en), PdCl2(cod), Cu(acac)2, RuCl2(py)4, HCl (2 M), NaHCO3 (sat. aq.), NaOH (10 wt%), Pd(PPh3)4 (cat.)"),
            &lib);
        CHECK(cond.size() == 8 &&
                  cond[0].hillFormula == QLatin1String("C2H8Cl2N2Ni") &&
                  cond[1].hillFormula == QLatin1String("C8H12Cl2Pd") &&
                  cond[2].hillFormula == QLatin1String("C10H14CuO4") &&
                  cond[3].hillFormula == QLatin1String("C20H20Cl2N4Ru") &&
                  cond[4].hillFormula == QLatin1String("ClH") &&
                  cond[5].hillFormula == QLatin1String("CHNaO3") &&
                  cond[6].hillFormula == QLatin1String("HNaO") &&
                  cond[7].hillFormula == QLatin1String("C72H60P4Pd"),
              "extractConditionFormulas preserves (en)/(cod)/(acac)/(py) while stripping (2 M)/(sat. aq.)/(10 wt%)/(cat.)");
    }

    // 3. Caret & bracketed charges, bracketed element overrides [Ac]/[Pr]/[Ts], in-bracket charges, invalid nuclides
    {
        const ChemicalFormulaParser::FormulaContext deg0{0, 0, {}};
        const ChemicalFormulaParser::FormulaContext deg1{1, 1, {1}};

        const auto c13p = resolveForTarget(QStringLiteral("[13C]+"), deg0, &lib);
        const auto c13caret = resolveForTarget(QStringLiteral("[13C]^2+"), deg0, &lib);
        const auto ac3 = resolveForTarget(QStringLiteral("[Ac3+]"), deg0, &lib);
        const auto tsElem = resolveForTarget(QStringLiteral("[Ts]"), deg0, &lib);
        const auto tsGroup = resolveForTarget(QStringLiteral("Ts"), deg1, &lib);
        CHECK(c13p.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
                  c13p.singleAtom.symbol == QLatin1String("C") && c13p.singleAtom.isotope == 13 &&
                  c13p.singleAtom.charge == 1 &&
                  std::abs(c13p.molecularWeight - (13.0033548351 + 3.0 * 1.00794)) < 0.001,
              "[13C]+ resolves as 13C(+1) single atom with exact nuclide mass");
        CHECK(c13caret.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
                  c13caret.singleAtom.isotope == 13 && c13caret.singleAtom.charge == 2,
              "[13C]^2+ parses caret outer charge");
        CHECK(ac3.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
                  ac3.singleAtom.symbol == QLatin1String("Ac") && ac3.singleAtom.charge == 3,
              "[Ac3+] parses as Actinium(3+) single atom");
        CHECK(tsElem.kind == ChemicalFormulaParser::FormulaKind::SingleAtom &&
                  tsElem.singleAtom.symbol == QLatin1String("Ts") &&
                  tsGroup.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup,
              "[Ts] resolves as Tennessine element while bare Ts resolves as Tosyl substituent");
        CHECK(!resolveForTarget(QStringLiteral("[99H]"), deg0, &lib).isValid(),
              "single-atom parser rejects impossible nuclide [99H]");

        const auto txtAc = identifyTextFormula(QStringLiteral("[Ac]"), &lib, true);
        const auto txtPr = identifyTextFormula(QStringLiteral("[Pr]"), &lib, true);
        const auto txtTs = identifyTextFormula(QStringLiteral("[Ts]"), &lib, true);
        const auto txtAcAq = identifyTextFormula(QStringLiteral("[Ac(H2O)6]3+"), &lib, true);
        const auto txtPrCl6 = identifyTextFormula(QStringLiteral("[PrCl6]3-"), &lib, true);
        const auto txtAc3In = identifyTextFormula(QStringLiteral("[Ac3+]"), &lib, true);
        const auto txtNH4In = identifyTextFormula(QStringLiteral("[NH4+]"), &lib, true);
        const auto txtC13 = identifyTextFormula(QStringLiteral("[13C]2+"), &lib, true);
        const auto txtC13Uni = identifyTextFormula(QString::fromUtf8("[\xC2\xB9\xC2\xB3""C]\xC2\xB2\xE2\x81\xBA"), &lib, true);
        const auto txt13CH4 = identifyTextFormula(QStringLiteral("[13C]H4"), &lib, true);
        CHECK(txtAc.valid && txtAc.hillFormula == QLatin1String("Ac"), "[Ac] text identifies as Actinium");
        CHECK(txtPr.valid && txtPr.hillFormula == QLatin1String("Pr"), "[Pr] text identifies as Praseodymium");
        CHECK(txtTs.valid && txtTs.hillFormula == QLatin1String("Ts"), "[Ts] text identifies as Tennessine");
        CHECK(txtAcAq.valid && txtAcAq.hillFormula == QLatin1String("AcH12O6") && txtAcAq.netCharge == 3,
              "[Ac(H2O)6]3+ identifies as hexaaquaactinium(3+)");
        CHECK(txtPrCl6.valid && txtPrCl6.hillFormula == QLatin1String("Cl6Pr") && txtPrCl6.netCharge == -3,
              "[PrCl6]3- identifies as hexachloropraseodymate(3-)");
        CHECK(txtAc3In.valid && txtAc3In.hillFormula == QLatin1String("Ac") && txtAc3In.netCharge == 3 &&
                  txtAc3In.formattedDisplay == QString::fromUtf8("[Ac\xC2\xB3\xE2\x81\xBA]"),
              "[Ac3+] identifies as Ac(+3) and formats as [Ac³⁺]");
        CHECK(txtNH4In.valid && txtNH4In.hillFormula == QLatin1String("H4N") && txtNH4In.netCharge == 1 &&
                  txtNH4In.formattedDisplay == QString::fromUtf8("[NH\xE2\x82\x84\xE2\x81\xBA]"),
              "[NH4+] identifies as H4N(+1) and formats as [NH₄⁺]");
        CHECK(txtC13.valid && txtC13.netCharge == 2 && std::abs(txtC13.monoisotopicMass - 13.003355) < 0.001,
              "[13C]2+ uses exact AME2020 mass 13.003355 Da");
        CHECK(txtC13Uni.valid && txtC13Uni.netCharge == 2 && std::abs(txtC13Uni.monoisotopicMass - 13.003355) < 0.001,
              "Unicode [¹³C]²⁺ normalizes and parses with exact 13C mass");
        CHECK(txt13CH4.valid && std::abs(txt13CH4.monoisotopicMass - (13.0033548351 + 4 * 1.0078250322)) < 0.001,
              "[13C]H4 uses exact 13C nuclide mass (17.03465 Da, not 17.03130 Da)");
        CHECK(!identifyTextFormula(QStringLiteral("[99H]"), &lib, true).valid,
              "text parser rejects impossible nuclide [99H]");
        CHECK(!identifyTextFormula(QStringLiteral("[Ph]"), &lib, true).valid &&
                  !identifyTextFormula(QStringLiteral("[Boc]"), &lib, true).valid,
              "text parser rejects bare neutral organic macros [Ph] and [Boc]");
        CHECK(!identifyTextFormula(QStringLiteral("[NH4+]+"), &lib, true).valid,
              "text parser rejects conflicting inner+outer charge [NH4+]+");
    }

    // 4. Condensed alkyl shorthand continuation, token boundaries, deferred bond promotion & divalent chain
    {
        auto checkSmiles = [&](const QString& formula, const char* expectedSmi, const char* label) {
            DocumentState doc;
            QString err;
            const bool ok = doc.applyTypedFormula(lib, -1, formula, 0.0, 0.0, true, &err) &&
                            docCanonSmiles(doc) == canonOfSmiles(expectedSmi);
            CHECK(ok, label);
        };
        checkSmiles(QStringLiteral("EtOH"), "CCO", "EtOH parses to ethanol CCO");
        checkSmiles(QStringLiteral("C2H5OH"), "CCO", "C2H5OH parses to ethanol CCO");
        checkSmiles(QStringLiteral("PrOH"), "CCCO", "PrOH parses to 1-propanol CCCO");
        checkSmiles(QStringLiteral("BuOH"), "CCCCO", "BuOH parses to 1-butanol CCCCO");
        checkSmiles(QStringLiteral("BnOH"), "OCc1ccccc1", "BnOH parses to benzyl alcohol");
        checkSmiles(QStringLiteral("iBuOH"), "CC(C)CO", "iBuOH parses to isobutanol");
        checkSmiles(QStringLiteral("sBuOH"), "CCC(C)O", "sBuOH parses to sec-butanol");
        checkSmiles(QStringLiteral("CH3(CH2CH2)2CH3"), "CCCCCC", "CH3(CH2CH2)2CH3 parses to hexane (deferred promotion)");
        checkSmiles(QStringLiteral("CH2CH2"), "C=C", "CH2CH2 still promotes to ethene");
        checkSmiles(QStringLiteral("CHCH"), "C#C", "CHCH still promotes to ethyne");
        checkSmiles(QStringLiteral("CH3CHCHCH3"), "CC=CC", "CH3CHCHCH3 still promotes to 2-butene");
        checkSmiles(QStringLiteral("CH3C(O)OH"), "CC(=O)O", "CH3C(O)OH attaches pendant =O to form acetic acid");

        CHECK(!resolveStandalone(QStringLiteral("C2H52"), &lib).isValid(),
              "C2H52 is rejected by numeric boundary guard on C2H5");

        DocumentState subBuf;
        subBuf.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        QString err;
        CHECK(subBuf.applyTypedFormula(lib, subBuf.molecule().atomIds()[1], QStringLiteral("CH2(CH2)2CH3"), 1.5, 0.0, true, &err) &&
                  docCanonSmiles(subBuf) == canonOfSmiles("CCCCC"),
              "substituent CH2(CH2)2CH3 on methyl yields linear pentane (divalentChain fix)");
    }

    // 5. Target atom radical reset & live-transform commit hygiene
    {
        DocumentState doc;
        doc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const AtomId c1 = doc.molecule().atomIds()[1];
        doc.changeAtomRadical(c1, INDIGO_DOUBLET);
        CHECK(doc.molecule().atomRadical(c1) == INDIGO_DOUBLET, "setup: radical set on target atom");
        doc.selectAtom(c1);
        doc.moveSelectionLive(0.5, 0.0);
        CHECK(doc.hasActiveLiveDrag(), "setup: live drag active before applyTypedFormula");
        QString err;
        CHECK(doc.applyTypedFormula(lib, c1, QStringLiteral("OH"), 2.0, 0.0, true, &err),
              "applyTypedFormula commits pending live drag and replaces radical atom with OH");
        CHECK(!doc.hasActiveLiveDrag() && doc.molecule().atomRadical(c1) == 0 &&
                  doc.molecule().atomSymbol(c1) == QLatin1String("O"),
              "target atom radical is cleared to 0 and live drag committed");
    }

    // 6. Group molecularFormula excludes attachment hydrogens (synthesized + template-backed + divalent)
    {
        const ChemicalFormulaParser::FormulaContext deg1{1, 1, {1}};
        const ChemicalFormulaParser::FormulaContext deg2{2, 2, {1, 1}};
        const auto etRes = resolveForTarget(QStringLiteral("Et"), deg1, &lib);
        const auto cf3Res = resolveForTarget(QStringLiteral("CF3"), deg1, &lib);
        const auto acRes = resolveForTarget(QStringLiteral("Ac"), deg1, &lib);
        const auto buRes = resolveForTarget(QStringLiteral("Bu"), deg1, &lib);
        const auto divRes = resolveForTarget(QStringLiteral("CMe2"), deg2, &lib);
        const auto divCf2 = resolveForTarget(QStringLiteral("CF2"), deg2, &lib);
        const auto standEthane = resolveStandalone(QStringLiteral("CH3CH3"), &lib);
        CHECK(etRes.isValid() && etRes.molecularFormula == QLatin1String("C2 H5") &&
                  std::abs(etRes.molecularWeight - 29.06) < 0.05,
              "attached -Et reports group formula C2 H5 consistent with 29.06 Da mass");
        CHECK(cf3Res.isValid() && cf3Res.molecularFormula == QLatin1String("C F3"),
              "attached -CF3 removes capped H completely to report C F3");
        CHECK(acRes.isValid() && acRes.molecularFormula == QLatin1String("C2 H3 O") &&
                  buRes.isValid() && buRes.molecularFormula == QLatin1String("C4 H9"),
              "template-backed -Ac and -Bu exclude attachment H from molecularFormula");
        CHECK(divRes.isValid() && divRes.molecularFormula == QLatin1String("C3 H6") &&
                  divCf2.isValid() && divCf2.molecularFormula == QLatin1String("C F2"),
              "divalent -CMe2- and -CF2- exclude 2 attachment hydrogens to report C3 H6 and C F2");
        CHECK(standEthane.isValid() && standEthane.molecularFormula == QLatin1String("C2 H6"),
              "standalone CH3CH3 keeps full formula C2 H6");

        DocumentState prevDoc;
        prevDoc.addBondBetweenCoords(0.0, 0.0, 1.5, 0.0, 1, 0);
        const AtomId targetAtom = prevDoc.molecule().atomIds()[1];
        const QVariantMap prevEt = prevDoc.previewTypedFormula(lib, targetAtom, QStringLiteral("Et"));
        CHECK(prevEt.value(QStringLiteral("valid")).toBool() &&
                  prevEt.value(QStringLiteral("formula")).toString() == QLatin1String("C2 H5") &&
                  std::abs(prevEt.value(QStringLiteral("mw")).toDouble() - 29.06) < 0.05,
              "previewTypedFormula exposes corrected group formula C2 H5 and mass consistently");
    }

    // 7. Catalyst slash splitting, sign-first superscripts, charged element ions (Pr3+/Ac3+/Ts+)
    {
        const auto pdH2 = extractConditionFormulas(QStringLiteral("Pd/C/H2"), &lib);
        CHECK(pdH2.size() == 2 && pdH2[0].hillFormula == QLatin1String("Pd") &&
                  pdH2[1].hillFormula == QLatin1String("H2"),
              "Pd/C/H2 splits into Pd/C and H2 rather than swallowing the second slash");
        const auto ptMix = extractConditionFormulas(QStringLiteral("Pt/C/EtOH/H2"), &lib);
        CHECK(ptMix.size() == 3 && ptMix[0].hillFormula == QLatin1String("Pt") &&
                  ptMix[1].hillFormula == QLatin1String("C2H6O") && ptMix[2].hillFormula == QLatin1String("H2"),
              "Pt/C/EtOH/H2 extracts Pt/C, EtOH, and H2 separately");
        const auto pdDcm = extractConditionFormulas(QStringLiteral("Pd/CH2Cl2"), &lib);
        CHECK(pdDcm.size() == 2 && pdDcm[0].hillFormula == QLatin1String("Pd") &&
                  pdDcm[1].hillFormula == QLatin1String("CH2Cl2"),
              "Pd/CH2Cl2 does not misread CH2Cl2 as carbon support /C");

        const auto feSignFirst = identifyTextFormula(QString::fromUtf8("Fe\xE2\x81\xBA\xC2\xB2"), &lib, true);
        const auto feDigitFirst = identifyTextFormula(QString::fromUtf8("Fe\xC2\xB2\xE2\x81\xBA"), &lib, true);
        const auto so4SignFirst = identifyTextFormula(QString::fromUtf8("SO\xE2\x82\x84\xE2\x81\xBB\xC2\xB2"), &lib, true);
        CHECK(feSignFirst.valid && feSignFirst.hillFormula == QLatin1String("Fe") &&
                  feSignFirst.netCharge == 2 &&
                  feSignFirst.formattedDisplay == QString::fromUtf8("Fe\xC2\xB2\xE2\x81\xBA"),
              "sign-first Unicode Fe+2 normalizes and identifies as Fe(2+)");
        CHECK(feDigitFirst.valid && feDigitFirst.netCharge == 2,
              "digit-first Unicode Fe2+ remains valid");
        CHECK(so4SignFirst.valid && so4SignFirst.hillFormula == QLatin1String("O4S") &&
                  so4SignFirst.netCharge == -2,
              "sign-first Unicode SO4-2 identifies as sulfate(2-)");

        const auto pr3 = identifyTextFormula(QStringLiteral("Pr3+"), &lib, true);
        const auto prSignFirst = identifyTextFormula(QString::fromUtf8("Pr\xE2\x81\xBA\xC2\xB3"), &lib, true);
        const auto ac3 = identifyTextFormula(QStringLiteral("Ac3+"), &lib, true);
        const auto ts1 = identifyTextFormula(QStringLiteral("Ts+"), &lib, true);
        const auto prNeutral = identifyTextFormula(QStringLiteral("Pr"), &lib, false);
        const auto acoMinus = identifyTextFormula(QStringLiteral("AcO-"), &lib, true);
        CHECK(pr3.valid && pr3.hillFormula == QLatin1String("Pr") && pr3.netCharge == 3 &&
                  std::abs(pr3.monoisotopicMass - 140.90766) < 0.01,
              "Pr3+ parses as Praseodymium(3+) element ion, not propyl C3H7");
        CHECK(prSignFirst.valid && prSignFirst.hillFormula == QLatin1String("Pr") && prSignFirst.netCharge == 3,
              "sign-first Pr+3 parses as Praseodymium(3+)");
        CHECK(ac3.valid && ac3.hillFormula == QLatin1String("Ac") && ac3.netCharge == 3 &&
                  ts1.valid && ts1.hillFormula == QLatin1String("Ts") && ts1.netCharge == 1,
              "Ac3+ and Ts+ parse as single-element ions");
        CHECK(prNeutral.valid && prNeutral.hillFormula == QLatin1String("C3H7") &&
                  acoMinus.valid && acoMinus.hillFormula == QLatin1String("C2H3O2") && acoMinus.netCharge == -1,
              "uncharged Pr stays propyl C3H7 and AcO- stays acetate C2H3O2-");
    }

    // 8. Annotation link remapping across applyTypedFormula replacement + undo/redo
    {
        DocumentState doc;
        const AtomId isoC = doc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        const QList<TextId> placed = doc.placeStructureAnnotations(
            DocumentState::AnnotationKind::Name, {{{isoC}, QStringLiteral("Methane"), 2.0, 0.4}});
        CHECK(placed.size() == 1 && doc.annotationLinks().size() == 1, "setup: isolated atom caption linked");
        QString err;
        CHECK(doc.applyTypedFormula(lib, isoC, QStringLiteral("THF"), 0.0, 0.0, true, &err),
              "isolated atom replaced by THF");
        const QList<AtomId> thfAtoms = doc.molecule().atomIds();
        const int textsBefore = doc.molecule().textAnnotationIds().size();
        const QList<TextId> regen = doc.placeStructureAnnotations(
            DocumentState::AnnotationKind::Name, {{thfAtoms, QStringLiteral("Tetrahydrofuran"), 3.0, 0.4}});
        TextAnnotation ann;
        CHECK(regen.size() == 1 && regen.first() == placed.first() &&
                  doc.molecule().textAnnotationIds().size() == textsBefore &&
                  doc.molecule().textAnnotation(regen.first(), ann) &&
                  ann.content == QLatin1String("Tetrahydrofuran"),
              "regenerating caption after isolated atom -> THF updates existing caption in place");
        doc.undo(); // undo caption update
        doc.undo(); // undo THF replacement
        CHECK(doc.annotationLinks().size() == 1 &&
                  doc.annotationLinks().first().lastAtomIds == QList<AtomId>({isoC}),
              "undo of THF replacement restores prior annotation link to original atom");

        // Substituent replacement on toluene keeps remaining ring atom IDs plus new COOH atom IDs
        DocumentState tolDoc;
        const QList<AtomId> ring = tolDoc.molecule().addBenzeneRing(0.0, 0.0);
        const AtomId meC = tolDoc.molecule().addAtom(QStringLiteral("C"), 3.0, 0.0);
        tolDoc.molecule().addBond(ring.first(), meC, 1);
        const QList<AtomId> beforeTolAtoms = tolDoc.molecule().atomIds();
        const QList<TextId> tolCap = tolDoc.placeStructureAnnotations(
            DocumentState::AnnotationKind::Name, {{beforeTolAtoms, QStringLiteral("Toluene"), 2.0, 0.4}});
        CHECK(tolDoc.applyTypedFormula(lib, meC, QStringLiteral("COOH"), 3.0, 0.0, true, &err),
              "substituent methyl replaced by COOH on toluene");
        const QList<AtomId> benzAtoms = tolDoc.molecule().atomIds();
        const int tolTextsBefore = tolDoc.molecule().textAnnotationIds().size();
        const QList<TextId> benzRegen = tolDoc.placeStructureAnnotations(
            DocumentState::AnnotationKind::Name, {{benzAtoms, QStringLiteral("Benzoic acid"), 3.0, 0.4}});
        CHECK(benzRegen.size() == 1 && benzRegen.first() == tolCap.first() &&
                  tolDoc.molecule().textAnnotationIds().size() == tolTextsBefore,
              "substituent replacement preserves full molecule annotation link without duplicating caption");
    }

    // 9. Exact hydrogen-count preservation on expandFormulaTextTo2D ([13C]+ keeps 0 H, Na+/Cl-/NH4+/CH4 preserved)
    {
        const auto c13PlusId = identifyTextFormula(QStringLiteral("[13C]+"), &lib, false);
        CHECK(c13PlusId.valid && c13PlusId.canExpand2D,
              "[13C]+ (0 H) is 2D-expandable with explicitValence=0 preserving zero hydrogens");
        DocumentState doc;
        QString err;
        const TextId tid = doc.applyTypedFormulaAsText(lib, QStringLiteral("[13C]+"), 0.0, 0.0, false, &err);
        CHECK(tid >= 0 && doc.expandFormulaTextTo2D(lib, tid, &err) && doc.molecule().atomCount() == 1,
              "expandFormulaTextTo2D expands [13C]+ to one atom");
        const AtomId expandedC = doc.molecule().atomIds().first();
        CHECK(doc.molecule().atomSymbol(expandedC) == QLatin1String("C") &&
                  doc.molecule().atomIsotope(expandedC) == 13 &&
                  doc.molecule().atomCharge(expandedC) == 1 &&
                  doc.molecule().atomExplicitValence(expandedC) == 0 &&
                  doc.molecule().implicitHydrogenCount(expandedC) == 0,
              "expanded [13C]+ preserves isotope=13, charge=+1, explicitValence=0, and 0 implicit hydrogens");

        const auto naId = identifyTextFormula(QStringLiteral("Na+"), &lib, false);
        const auto clId = identifyTextFormula(QStringLiteral("Cl-"), &lib, false);
        const auto nh4Id = identifyTextFormula(QStringLiteral("NH4+"), &lib, false);
        const auto ch4Id = identifyTextFormula(QStringLiteral("CH4"), &lib, false);
        CHECK(naId.valid && naId.canExpand2D && clId.valid && clId.canExpand2D &&
                  nh4Id.valid && nh4Id.canExpand2D && ch4Id.valid && ch4Id.canExpand2D,
              "Na+, Cl-, NH4+, and CH4 remain 2D-expandable with exact H counts");
        DocumentState nh4Doc;
        const TextId nh4Tid = nh4Doc.applyTypedFormulaAsText(lib, QStringLiteral("NH4+"), 0.0, 0.0, false, &err);
        CHECK(nh4Tid >= 0 && nh4Doc.expandFormulaTextTo2D(lib, nh4Tid, &err) &&
                  nh4Doc.molecule().atomCount() == 1 &&
                  nh4Doc.molecule().implicitHydrogenCount(nh4Doc.molecule().atomIds().first()) == 4,
              "expandFormulaTextTo2D('NH4+') preserves exact 4 hydrogens");
    }

    // 10. Single-atom conflicting charges / zero isotopes & condensed bond-order validation
    {
        const ChemicalFormulaParser::FormulaContext deg0{0, 0, {}};
        const ChemicalFormulaParser::FormulaContext deg1{1, 1, {1}};
        CHECK(!resolveForTarget(QStringLiteral("+HO-"), deg1, &lib).isValid(),
              "single-atom parser rejects simultaneous leading and trailing charges (+HO-)");
        CHECK(resolveForTarget(QStringLiteral("HO-"), deg0, &lib).isValid() &&
                  resolveForTarget(QStringLiteral("+H3N"), deg1, &lib).isValid(),
              "single-atom parser keeps trailing-only HO- and leading-only +H3N valid");
        CHECK(!resolveForTarget(QStringLiteral("0C"), deg0, &lib).isValid() &&
                  !resolveForTarget(QStringLiteral("[0C]"), deg0, &lib).isValid() &&
                  !resolveForTarget(QStringLiteral("H0C"), deg1, &lib).isValid() &&
                  !resolveForTarget(QStringLiteral("H120C"), deg1, &lib).isValid(),
              "single-atom parser rejects explicit zero isotopes 0C, [0C], H0C, H120C");
        CHECK(!identifyTextFormula(QStringLiteral("[0C]"), &lib, true).valid,
              "text parser rejects bracketed explicit zero isotope [0C]");
        CHECK(resolveForTarget(QStringLiteral("CH0"), deg0, &lib).isValid() ||
                  resolveForTarget(QStringLiteral("C"), deg0, &lib).isValid(),
              "forward carbon notation remains valid");

        CHECK(!resolveStandalone(QStringLiteral("CH3CH3="), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("CH2=Me2"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("CH2=Cl2"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("CH2==CH2"), &lib).isValid(),
              "condensed parser rejects trailing bond CH3CH3=, multi-bond repeated CH2=Me2 / CH2=Cl2, and CH2==CH2");
        CHECK(resolveStandalone(QStringLiteral("CH2Me2"), &lib).isValid() &&
                  resolveStandalone(QStringLiteral("CH2-Me2"), &lib).isValid() &&
                  resolveStandalone(QStringLiteral("CH2Cl2"), &lib).isValid() &&
                  resolveStandalone(QStringLiteral("CH2-Cl2"), &lib).isValid() &&
                  resolveForTarget(QStringLiteral("CH3CH2-"), deg1, &lib).isValid(),
              "condensed parser keeps CH2Me2, CH2-Me2, CH2Cl2, CH2-Cl2, and terminal attachment CH3CH2- valid");
    }

    // 11. Explicit bond-order preservation, standalone H/D/T mass, and duplicate-endpoint S-group guard
    {
        const ChemicalFormulaParser::FormulaContext deg0{0, 0, {}};
        CHECK(!resolveStandalone(QStringLiteral("CH2-CH2"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("CH=CH"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("CH3CH(-O)OH"), &lib).isValid(),
              "condensed parser preserves explicit bond orders and rejects CH2-CH2, CH=CH, and CH3CH(-O)OH");
        CHECK(resolveStandalone(QStringLiteral("CH2=CH2"), &lib).isValid() &&
                  resolveStandalone(QStringLiteral("CH#CH"), &lib).isValid() &&
                  resolveStandalone(QStringLiteral("CH3-CH3"), &lib).isValid(),
              "condensed parser accepts compatible explicit bonds CH2=CH2, CH#CH, and CH3-CH3");
        const ChemicalFormulaParser::FormulaContext deg1{1, 1, {1}};
        const ChemicalFormulaParser::FormulaContext deg1Dbl{1, 2, {2}};
        CHECK(!resolveStandalone(QStringLiteral("=CH3CH3"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("#CH3CH3"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("-CH3CH3"), &lib).isValid() &&
                  !resolveStandalone(QStringLiteral("CH3CH3-"), &lib).isValid() &&
                  !resolveForTarget(QStringLiteral("--CH2CH3"), deg1, &lib).isValid() &&
                  !resolveForTarget(QStringLiteral("=CH2CH3"), deg1, &lib).isValid() &&
                  resolveForTarget(QStringLiteral("=CHCH3"), deg1Dbl, &lib).isValid(),
              "condensed parser rejects standalone/mismatched leading or trailing bond markers while accepting =CHCH3 on double bond");

        const auto hRes = resolveForTarget(QStringLiteral("H"), deg0, &lib);
        const auto dRes = resolveForTarget(QStringLiteral("D"), deg0, &lib);
        const auto tRes = resolveForTarget(QStringLiteral("T"), deg0, &lib);
        const auto hPlusRes = resolveForTarget(QStringLiteral("H+"), deg0, &lib);
        const auto h2Txt = identifyTextFormula(QStringLiteral("H2"), &lib, true);
        const auto hhRes = resolveStandalone(QStringLiteral("HH"), &lib);
        CHECK(hRes.isValid() && hRes.molecularFormula == QLatin1String("H") &&
                  std::abs(hRes.molecularWeight - 1.008) < 0.01 &&
                  dRes.isValid() && dRes.molecularFormula == QLatin1String("H") &&
                  std::abs(dRes.molecularWeight - 2.0141) < 0.01 &&
                  tRes.isValid() && tRes.molecularFormula == QLatin1String("H") &&
                  std::abs(tRes.molecularWeight - 3.0160) < 0.01,
              "standalone H, D, and T single atoms report monoatomic mass without double-counting implicit H");
        CHECK(hPlusRes.isValid() && hPlusRes.molecularFormula == QLatin1String("H") &&
                  std::abs(hPlusRes.molecularWeight - 1.008) < 0.01 &&
                  h2Txt.valid && std::abs(h2Txt.molecularWeight - 2.016) < 0.02 && !hhRes.isValid(),
              "H+ keeps monoatomic 1.008 Da mass, text H2 reports ~2.016 Da, and malformed HH is rejected");
        const QString hIsos[] = {QStringLiteral("H"), QStringLiteral("D"), QStringLiteral("T")};
        for (const QString& iso : hIsos) {
            DocumentState hDoc;
            QString hErr;
            const bool ok = hDoc.applyTypedFormula(lib, -1, iso, 0.0, 0.0, true, &hErr);
            const QList<AtomId> ids = hDoc.molecule().atomIds();
            CHECK(ok && ids.size() == 1 && hDoc.molecule().atomExplicitValence(ids.first()) == 0 &&
                      hDoc.molecule().implicitHydrogenCount(ids.first()) == 0 &&
                      docGrossFormula(hDoc) == QLatin1String("H"),
                  "standalone H/D/T places monoatomic atom with explicitValence=0 and 0 implicit H");
        }
        DocumentState ethDoc;
        const AtomId eA = ethDoc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        const AtomId eB = ethDoc.molecule().addAtom(QStringLiteral("C"), 1.5, 0.0);
        ethDoc.molecule().addBond(eA, eB, 1);
        QString dErr;
        CHECK(ethDoc.applyTypedFormula(lib, eB, QStringLiteral("D"), 0.0, 0.0, true, &dErr) &&
                  ethDoc.molecule().atomExplicitValence(eB) == -1 &&
                  ethDoc.molecule().implicitHydrogenCount(eB) == 0 &&
                  docGrossFormula(ethDoc) == QLatin1String("CH4"),
              "bonded D replacement leaves explicitValence=-1 with 0 implicit H");

        // Cyclopropane A-B-C-A with SUP group {B, C} has two external bonds to the same atom A.
        DocumentState cycDoc;
        const AtomId aA = cycDoc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        const AtomId aB = cycDoc.molecule().addAtom(QStringLiteral("C"), 1.5, 0.0);
        const AtomId aC = cycDoc.molecule().addAtom(QStringLiteral("C"), 0.75, 1.3);
        cycDoc.molecule().addBond(aA, aB, 1);
        cycDoc.molecule().addBond(aB, aC, 1);
        cycDoc.molecule().addBond(aC, aA, 1);
        const SGroupId sgCyc = cycDoc.molecule().createSuperatomFromAtoms({aB, aC});
        const int histBefore = cycDoc.historyCount();
        const QVariantMap prevO = cycDoc.previewTypedFormula(lib, sgCyc, QStringLiteral("O"));
        const QVariantMap prevCf2 = cycDoc.previewTypedFormula(lib, sgCyc, QStringLiteral("CF2"));
        QString err;
        CHECK(sgCyc >= 0 && !prevO.value(QStringLiteral("valid")).toBool() &&
                  !prevCf2.value(QStringLiteral("valid")).toBool() &&
                  !cycDoc.applyTypedFormula(lib, sgCyc, QStringLiteral("O"), 0.0, 0.0, true, &err) &&
                  !cycDoc.applyTypedFormula(lib, sgCyc, QStringLiteral("CF2"), 0.0, 0.0, true, &err) &&
                  cycDoc.molecule().atomCount() == 3 && cycDoc.molecule().bondIds().size() == 3 &&
                  cycDoc.historyCount() == histBefore &&
                  cycDoc.molecule().takePendingSnapshotBytes() == 0,
              "cyclopropane S-group replacement collapsing two bonds to atom A is rejected cleanly");

        // Open-chain A-B-C-D with SUP group {B, C} connects to distinct neighbors A and D -> valid.
        DocumentState openDoc;
        const AtomId oA = openDoc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        const AtomId oB = openDoc.molecule().addAtom(QStringLiteral("C"), 1.5, 0.0);
        const AtomId oC = openDoc.molecule().addAtom(QStringLiteral("C"), 3.0, 0.0);
        const AtomId oD = openDoc.molecule().addAtom(QStringLiteral("C"), 4.5, 0.0);
        openDoc.molecule().addBond(oA, oB, 1);
        openDoc.molecule().addBond(oB, oC, 1);
        openDoc.molecule().addBond(oC, oD, 1);
        const SGroupId sgOpen = openDoc.molecule().createSuperatomFromAtoms({oB, oC});
        CHECK(sgOpen >= 0 && openDoc.applyTypedFormula(lib, sgOpen, QStringLiteral("O"), 0.0, 0.0, true, &err) &&
                  openDoc.molecule().atomCount() == 3 && openDoc.molecule().bondIds().size() == 2 &&
                  docGrossFormula(openDoc) == QLatin1String("C2H6O"),
              "open-chain S-group {B, C} connecting distinct neighbors replaces cleanly with O (dimethyl ether)");
    }
}
