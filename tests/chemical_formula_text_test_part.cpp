// tests/chemical_formula_text_test_part.cpp
#include "chemical_formula_test_common.h"

void test_textFormulaIdentificationAndExpansion(const TemplateLibrary& lib) {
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

    {
        const auto k2co3 = checkId(QStringLiteral("K2CO3"), QStringLiteral("CK2O3"), 138.205, 0.1,
                                   "K2CO3 identifies as CK2O3 (MW 138.205)");
        CHECK(k2co3.formattedDisplay == QString::fromUtf8("K\xE2\x82\x82""CO\xE2\x82\x83"),
              "K2CO3 formats as K₂CO₃");
        CHECK(k2co3.canExpand2D && k2co3.preferTextMode,
              "K2CO3 supports optional 2D expansion while preferring Text mode");

        checkId(QStringLiteral("Cs2CO3"), QStringLiteral("CCs2O3"), 325.82, 0.2, "Cs2CO3 identifies as CCs2O3");
        checkId(QStringLiteral("Fe2(SO4)3"), QStringLiteral("Fe2O12S3"), 399.88, 0.2, "Fe2(SO4)3 identifies as Fe2O12S3");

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

        checkId(QStringLiteral("PrCl3"), QStringLiteral("Cl3Pr"), 247.27, 0.2,
                "PrCl3 resolves as Praseodymium(III) chloride (Cl3Pr), not propyl");
        checkId(QStringLiteral("iPrMgCl"), QStringLiteral("C3H7ClMg"), 102.85, 0.2,
                "iPrMgCl resolves as isopropylmagnesium chloride (C3H7ClMg)");
        checkId(QStringLiteral("AcOH"), QStringLiteral("C2H4O2"), 60.05, 0.1,
                "AcOH resolves as acetic acid (C2H4O2), not Actinium");
        checkId(QStringLiteral("AcCl3"), QStringLiteral("AcCl3"), 333.36, 0.5,
                "AcCl3 resolves as Actinium(III) chloride (AcCl3)");
    }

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

        // Mixed-case chemical symbols (PbS, Ir) must not collide with blocked uppercase acronyms (PBS, IR).
        checkId(QStringLiteral("PbS"), QStringLiteral("PbS"), 239.27, 0.2,
                "PbS identifies as Lead(II) sulfide instead of being blocked as PBS");
        checkId(QStringLiteral("Ir"), QStringLiteral("Ir"), 192.22, 0.2,
                "Ir identifies as Iridium metal instead of being blocked as IR");
        CHECK(!identifyTextFormula(QStringLiteral("PBS"), &lib, true).valid &&
                  !identifyTextFormula(QStringLiteral("IR"), &lib, true).valid &&
                  !identifyTextFormula(QStringLiteral("MS"), &lib, true).valid &&
                  !identifyTextFormula(QStringLiteral("PH"), &lib, true).valid &&
                  !identifyTextFormula(QStringLiteral("pH"), &lib, true).valid,
              "uppercase non-chemical acronyms PBS, IR, MS, PH and pH remain blocked");
        const auto condCasing = extractConditionFormulas(QStringLiteral("PbS, Ir, THF"), &lib);
        CHECK(condCasing.size() == 3 &&
                  condCasing[0].hillFormula == QLatin1String("PbS") &&
                  condCasing[1].hillFormula == QLatin1String("Ir") &&
                  condCasing[2].hillFormula == QLatin1String("C4H8O"),
              "extractConditionFormulas extracts PbS, Ir, and THF cleanly");
        const auto condTemp = extractConditionFormulas(
            QString::fromUtf8("H2 (-20 \xC2\xB0""C), n-BuLi (\xE2\x88\x92""78 \xC2\xB0""C), "
                              "THF (-78 to 0 \xC2\xB0""C), PdCl2(cod)"),
            &lib);
        CHECK(condTemp.size() == 4 &&
                  condTemp[0].hillFormula == QLatin1String("H2") &&
                  condTemp[1].hillFormula == QLatin1String("C4H9Li") &&
                  condTemp[2].hillFormula == QLatin1String("C4H8O") &&
                  condTemp[3].hillFormula == QLatin1String("C8H12Cl2Pd"),
              "extractConditionFormulas strips signed and ranged parenthesized temperatures without corrupting ligand groups");

        // Standalone dual-mode preview exposes distinct hydrogen-free Text metrics alongside 2D metrics.
        const QVariantMap prevC13 = doc.previewTypedFormula(lib, -1, QStringLiteral("[13C]+"));
        CHECK(prevC13.value(QStringLiteral("valid")).toBool() &&
                  prevC13.value(QStringLiteral("canPlace2D")).toBool() &&
                  prevC13.value(QStringLiteral("canPlaceText")).toBool() &&
                  prevC13.value(QStringLiteral("preferText")).toBool() &&
                  prevC13.value(QStringLiteral("formula")).toString() == QLatin1String("C H3") &&
                  std::abs(prevC13.value(QStringLiteral("mw")).toDouble() - 16.027) < 0.02 &&
                  prevC13.value(QStringLiteral("textFormula")).toString() == QLatin1String("C") &&
                  std::abs(prevC13.value(QStringLiteral("textMw")).toDouble() - 13.0034) < 0.01 &&
                  !prevC13.value(QStringLiteral("textSummary")).toString().isEmpty(),
              "previewTypedFormula(-1, '[13C]+') exposes hydrogen-free Text metrics (~13.00 Da) separate from 2D metrics (~16.03 Da)");
    }
}
