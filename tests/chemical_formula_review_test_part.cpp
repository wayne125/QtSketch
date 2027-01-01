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
}
