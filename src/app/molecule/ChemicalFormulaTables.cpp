// src/app/molecule/ChemicalFormulaTables.cpp
#include "ChemicalFormulaTables.h"

#include <QHash>

namespace ChemicalFormulaParser::detail {

namespace {

constexpr GroupAliasEntry kMonovalentRaw[] = {
    // Carboxylic acids, carboxylates, esters, acyl, amides
    {"COOH", "CO2H", nullptr, 0, -1, 1, "COOH", "Carboxylic acid"},
    {"CO2H", "CO2H", nullptr, 0, -1, 1, "CO2H", "Carboxylic acid"},
    {"HOOC", "CO2H", nullptr, 0, -1, 1, "HOOC", "Carboxylic acid"},
    {"HO2C", "CO2H", nullptr, 0, -1, 1, "HO2C", "Carboxylic acid"},
    {"COO-", nullptr, "C(=O)[O-]", 0, -1, 1, "COO-", "Carboxylate"},
    {"CO2-", nullptr, "C(=O)[O-]", 0, -1, 1, "CO2-", "Carboxylate"},
    {"-OOC", nullptr, "C(=O)[O-]", 0, -1, 1, "-OOC", "Carboxylate"},
    {"COOMe", "CO2Me", nullptr, 0, -1, 1, "COOMe", "Methyl ester"},
    {"CO2Me", "CO2Me", nullptr, 0, -1, 1, "CO2Me", "Methyl ester"},
    {"MeOOC", "CO2Me", nullptr, 0, -1, 1, "MeOOC", "Methyl ester"},
    {"MeO2C", "CO2Me", nullptr, 0, -1, 1, "MeO2C", "Methyl ester"},
    {"COOCH3", "CO2Me", nullptr, 0, -1, 1, "COOCH3", "Methyl ester"},
    {"CO2CH3", "CO2Me", nullptr, 0, -1, 1, "CO2CH3", "Methyl ester"},
    {"COOEt", "CO2Et", nullptr, 0, -1, 1, "COOEt", "Ethyl ester"},
    {"CO2Et", "CO2Et", nullptr, 0, -1, 1, "CO2Et", "Ethyl ester"},
    {"EtOOC", "CO2Et", nullptr, 0, -1, 1, "EtOOC", "Ethyl ester"},
    {"EtO2C", "CO2Et", nullptr, 0, -1, 1, "EtO2C", "Ethyl ester"},
    {"COOC2H5", "CO2Et", nullptr, 0, -1, 1, "COOC2H5", "Ethyl ester"},
    {"CO2C2H5", "CO2Et", nullptr, 0, -1, 1, "CO2C2H5", "Ethyl ester"},
    {"COOCH2CH3", "CO2Et", nullptr, 0, -1, 1, "COOCH2CH3", "Ethyl ester"},
    {"CO2Pr", "CO2Pr", nullptr, 0, -1, 1, "CO2Pr", "Propyl ester"},
    {"COOPr", "CO2Pr", nullptr, 0, -1, 1, "COOPr", "Propyl ester"},
    {"COOiPr", nullptr, "C(=O)OC(C)C", 0, -1, 1, "COOiPr", "Isopropyl ester"},
    {"CO2iPr", nullptr, "C(=O)OC(C)C", 0, -1, 1, "CO2iPr", "Isopropyl ester"},
    {"COOtBu", "CO2tBu", nullptr, 0, -1, 1, "COOtBu", "tert-Butyl ester"},
    {"CO2tBu", "CO2tBu", nullptr, 0, -1, 1, "CO2tBu", "tert-Butyl ester"},
    {"tBuOOC", "CO2tBu", nullptr, 0, -1, 1, "tBuOOC", "tert-Butyl ester"},
    {"COOBn", nullptr, "C(=O)OCc1ccccc1", 0, -1, 1, "COOBn", "Benzyl ester"},
    {"CO2Bn", nullptr, "C(=O)OCc1ccccc1", 0, -1, 1, "CO2Bn", "Benzyl ester"},
    {"CHO", nullptr, "C=O", 0, -1, 1, "CHO", "Formyl (aldehyde)"},
    {"OHC", nullptr, "C=O", 0, -1, 1, "OHC", "Formyl (aldehyde)"},
    {"CH=O", nullptr, "C=O", 0, -1, 1, "CHO", "Formyl (aldehyde)"},
    {"Ac", "Ac", nullptr, 0, -1, 1, "Ac", "Acetyl"},
    {"COMe", "Ac", nullptr, 0, -1, 1, "COMe", "Acetyl"},
    {"COCH3", "Ac", nullptr, 0, -1, 1, "COCH3", "Acetyl"},
    {"C(=O)Me", "Ac", nullptr, 0, -1, 1, "COMe", "Acetyl"},
    {"C(=O)CH3", "Ac", nullptr, 0, -1, 1, "COCH3", "Acetyl"},
    {"COEt", nullptr, "C(=O)CC", 0, -1, 1, "COEt", "Propionyl"},
    {"COCH2CH3", nullptr, "C(=O)CC", 0, -1, 1, "COCH2CH3", "Propionyl"},
    {"Bz", "Bz", nullptr, 0, -1, 1, "Bz", "Benzoyl"},
    {"COPh", "Bz", nullptr, 0, -1, 1, "COPh", "Benzoyl"},
    {"COC6H5", "Bz", nullptr, 0, -1, 1, "COC6H5", "Benzoyl"},
    {"COCl", nullptr, "C(=O)Cl", 0, -1, 1, "COCl", "Acyl chloride"},
    {"C(=O)Cl", nullptr, "C(=O)Cl", 0, -1, 1, "COCl", "Acyl chloride"},
    {"CONH2", "CONH2", nullptr, 0, -1, 1, "CONH2", "Carboxamide"},
    {"H2NCO", "CONH2", nullptr, 0, -1, 1, "H2NCO", "Carboxamide"},
    {"CONHMe", nullptr, "C(=O)NC", 0, -1, 1, "CONHMe", "N-Methylamide"},
    {"CONMe2", nullptr, "C(=O)N(C)C", 0, -1, 1, "CONMe2", "N,N-Dimethylamide"},
    {"Piv", "Piv", nullptr, 0, -1, 1, "Piv", "Pivaloyl"},

    // Nitrogen, nitrile, nitro, azide, amides, carbamates
    {"CN", "CN", nullptr, 0, -1, 1, "CN", "Cyano (nitrile)"},
    {"NC", nullptr, "[N+]#[C-]", 0, -1, 1, "NC", "Isocyano"},
    {"N3", nullptr, "N=[N+]=[N-]", 0, -1, 1, "N3", "Azido"},
    {"NO2", "NO2", nullptr, 0, -1, 1, "NO2", "Nitro"},
    {"O2N", "NO2", nullptr, 0, -1, 1, "O2N", "Nitro"},
    {"NO", nullptr, "N=O", 0, -1, 1, "NO", "Nitroso"},
    {"ON", nullptr, "N=O", 0, -1, 1, "ON", "Nitroso"},
    {"NCO", "NCO", nullptr, 0, -1, 1, "NCO", "Isocyanate"},
    {"NCS", "NCS", nullptr, 0, -1, 1, "NCS", "Isothiocyanate"},
    {"OCN", "OCN", nullptr, 0, -1, 1, "OCN", "Cyanate"},
    {"SCN", "SCN", nullptr, 0, -1, 1, "SCN", "Thiocyanate"},
    {"NHAc", nullptr, "NC(C)=O", 0, -1, 1, "NHAc", "Acetamido"},
    {"AcNH", nullptr, "NC(C)=O", 0, -1, 1, "AcNH", "Acetamido"},
    {"NHBoc", nullptr, "NC(=O)OC(C)(C)C", 0, -1, 1, "NHBoc", "Boc-amino"},
    {"BocNH", nullptr, "NC(=O)OC(C)(C)C", 0, -1, 1, "BocNH", "Boc-amino"},
    {"NHFmoc", nullptr, "NC(=O)OCC1c2ccccc2-c2ccccc21", 0, -1, 1, "NHFmoc", "Fmoc-amino"},
    {"FmocNH", nullptr, "NC(=O)OCC1c2ccccc2-c2ccccc21", 0, -1, 1, "FmocNH", "Fmoc-amino"},
    {"NHCbz", nullptr, "NC(=O)OCc1ccccc1", 0, -1, 1, "NHCbz", "Cbz-amino"},
    {"CbzNH", nullptr, "NC(=O)OCc1ccccc1", 0, -1, 1, "CbzNH", "Cbz-amino"},
    {"NHTs", nullptr, "NS(=O)(=O)c1ccc(C)cc1", 0, -1, 1, "NHTs", "Tosylamino"},
    {"TsNH", nullptr, "NS(=O)(=O)c1ccc(C)cc1", 0, -1, 1, "TsNH", "Tosylamino"},
    {"NHMs", nullptr, "NS(C)(=O)=O", 0, -1, 1, "NHMs", "Mesylamino"},
    {"MsNH", nullptr, "NS(C)(=O)=O", 0, -1, 1, "MsNH", "Mesylamino"},
    {"NHMe", nullptr, "NC", 0, -1, 1, "NHMe", "Methylamino"},
    {"MeNH", nullptr, "NC", 0, -1, 1, "MeNH", "Methylamino"},
    {"NHCH3", nullptr, "NC", 0, -1, 1, "NHCH3", "Methylamino"},
    {"NMe2", nullptr, "N(C)C", 0, -1, 1, "NMe2", "Dimethylamino"},
    {"Me2N", nullptr, "N(C)C", 0, -1, 1, "Me2N", "Dimethylamino"},
    {"N(CH3)2", nullptr, "N(C)C", 0, -1, 1, "N(CH3)2", "Dimethylamino"},
    {"NHEt", nullptr, "NCC", 0, -1, 1, "NHEt", "Ethylamino"},
    {"NEt2", nullptr, "N(CC)CC", 0, -1, 1, "NEt2", "Diethylamino"},
    {"N(C2H5)2", nullptr, "N(CC)CC", 0, -1, 1, "N(C2H5)2", "Diethylamino"},
    {"NHPh", "NHPh", nullptr, 0, -1, 1, "NHPh", "Phenylamino"},
    {"PhNH", "NHPh", nullptr, 0, -1, 1, "PhNH", "Phenylamino"},
    {"Boc", "Boc", nullptr, 0, -1, 1, "Boc", "tert-Butoxycarbonyl"},
    {"Fmoc", "FMOC", nullptr, 0, -1, 1, "Fmoc", "Fluorenylmethoxycarbonyl"},
    {"FMOC", "FMOC", nullptr, 0, -1, 1, "FMOC", "Fluorenylmethoxycarbonyl"},
    {"Cbz", "Cbz", nullptr, 0, -1, 1, "Cbz", "Benzyloxycarbonyl"},

    // Alkoxy, aryloxy, sulfonates, silyl ethers
    {"OMe", "OMe", nullptr, 0, -1, 1, "OMe", "Methoxy"},
    {"MeO", "OMe", nullptr, 0, -1, 1, "MeO", "Methoxy"},
    {"OCH3", "OMe", nullptr, 0, -1, 1, "OCH3", "Methoxy"},
    {"H3CO", "OMe", nullptr, 0, -1, 1, "H3CO", "Methoxy"},
    {"OEt", "OEt", nullptr, 0, -1, 1, "OEt", "Ethoxy"},
    {"EtO", "OEt", nullptr, 0, -1, 1, "EtO", "Ethoxy"},
    {"OC2H5", "OEt", nullptr, 0, -1, 1, "OC2H5", "Ethoxy"},
    {"OCH2CH3", "OEt", nullptr, 0, -1, 1, "OCH2CH3", "Ethoxy"},
    {"OiPr", nullptr, "OC(C)C", 0, -1, 1, "OiPr", "Isopropoxy"},
    {"iPrO", nullptr, "OC(C)C", 0, -1, 1, "iPrO", "Isopropoxy"},
    {"OtBu", nullptr, "OC(C)(C)C", 0, -1, 1, "OtBu", "tert-Butoxy"},
    {"tBuO", nullptr, "OC(C)(C)C", 0, -1, 1, "tBuO", "tert-Butoxy"},
    {"OPh", nullptr, "Oc1ccccc1", 0, -1, 1, "OPh", "Phenoxy"},
    {"PhO", nullptr, "Oc1ccccc1", 0, -1, 1, "PhO", "Phenoxy"},
    {"OBn", nullptr, "OCc1ccccc1", 0, -1, 1, "OBn", "Benzyloxy"},
    {"BnO", nullptr, "OCc1ccccc1", 0, -1, 1, "BnO", "Benzyloxy"},
    {"OAc", "OAc", nullptr, 0, -1, 1, "OAc", "Acetoxy"},
    {"AcO", "OAc", nullptr, 0, -1, 1, "AcO", "Acetoxy"},
    {"OCF3", "OCF3", nullptr, 0, -1, 1, "OCF3", "Trifluoromethoxy"},
    {"F3CO", "OCF3", nullptr, 0, -1, 1, "F3CO", "Trifluoromethoxy"},
    {"OTs", nullptr, "OS(=O)(=O)c1ccc(C)cc1", 0, -1, 1, "OTs", "Tosylate"},
    {"TsO", nullptr, "OS(=O)(=O)c1ccc(C)cc1", 0, -1, 1, "TsO", "Tosylate"},
    {"OMs", nullptr, "OS(C)(=O)=O", 0, -1, 1, "OMs", "Mesylate"},
    {"MsO", nullptr, "OS(C)(=O)=O", 0, -1, 1, "MsO", "Mesylate"},
    {"OTf", nullptr, "OS(=O)(=O)C(F)(F)F", 0, -1, 1, "OTf", "Triflate"},
    {"TfO", nullptr, "OS(=O)(=O)C(F)(F)F", 0, -1, 1, "TfO", "Triflate"},
    {"OTMS", nullptr, "O[Si](C)(C)C", 0, -1, 1, "OTMS", "Trimethylsilyloxy"},
    {"TMSO", nullptr, "O[Si](C)(C)C", 0, -1, 1, "TMSO", "Trimethylsilyloxy"},
    {"OTBS", nullptr, "O[Si](C)(C)C(C)(C)C", 0, -1, 1, "OTBS", "tert-Butyldimethylsilyloxy"},
    {"OTBDMS", nullptr, "O[Si](C)(C)C(C)(C)C", 0, -1, 1, "OTBDMS", "tert-Butyldimethylsilyloxy"},

    // Sulfur, phosphorus, boron, silicon, haloalkyl
    {"SMe", nullptr, "SC", 0, -1, 1, "SMe", "Methylthio"},
    {"MeS", nullptr, "SC", 0, -1, 1, "MeS", "Methylthio"},
    {"SCH3", nullptr, "SC", 0, -1, 1, "SCH3", "Methylthio"},
    {"SEt", nullptr, "SCC", 0, -1, 1, "SEt", "Ethylthio"},
    {"SPh", nullptr, "Sc1ccccc1", 0, -1, 1, "SPh", "Phenylthio"},
    {"SO2Me", nullptr, "S(C)(=O)=O", 0, -1, 1, "SO2Me", "Methylsulfonyl"},
    {"SO2CH3", nullptr, "S(C)(=O)=O", 0, -1, 1, "SO2CH3", "Methylsulfonyl"},
    {"SO2NH2", nullptr, "S(N)(=O)=O", 0, -1, 1, "SO2NH2", "Sulfamoyl"},
    {"SO3H", "SO3H", nullptr, 0, -1, 1, "SO3H", "Sulfonic acid"},
    {"HO3S", "SO3H", nullptr, 0, -1, 1, "HO3S", "Sulfonic acid"},
    {"SO3-", nullptr, "S(=O)(=O)[O-]", 0, -1, 1, "SO3-", "Sulfonate"},
    {"SO2Cl", "SO2Cl", nullptr, 0, -1, 1, "SO2Cl", "Sulfonyl chloride"},
    {"SO2H", "SO2H", nullptr, 0, -1, 1, "SO2H", "Sulfinic acid"},
    {"SO4H", "SO4H", nullptr, 0, -1, 1, "SO4H", "Hydrogen sulfate"},
    {"Ts", "Ts", nullptr, 0, -1, 1, "Ts", "Tosyl"},
    {"Tos", "Tos", nullptr, 0, -1, 1, "Tos", "Tosyl"},
    {"Ms", "Ms", nullptr, 0, -1, 1, "Ms", "Mesyl"},
    {"Tf", "Tf", nullptr, 0, -1, 1, "Tf", "Triflyl"},
    {"PO3H2", "PO3H2", nullptr, 0, -1, 1, "PO3H2", "Phosphonic acid"},
    {"PO(OH)2", "PO3H2", nullptr, 0, -1, 1, "PO(OH)2", "Phosphonic acid"},
    {"PO4H2", "PO4H2", nullptr, 0, -1, 1, "PO4H2", "Dihydrogen phosphate"},
    {"PO(OEt)2", nullptr, "P(=O)(OCC)OCC", 0, -1, 1, "PO(OEt)2", "Diethyl phosphonate"},
    {"B(OH)2", nullptr, "B(O)O", 0, -1, 1, "B(OH)2", "Boronic acid"},
    {"Bpin", nullptr, "B1OC(C)(C)C(C)(C)O1", 0, -1, 1, "Bpin", "Pinacolatoboryl"},
    {"CF3", "CF3", nullptr, 0, -1, 1, "CF3", "Trifluoromethyl"},
    {"F3C", "CF3", nullptr, 0, -1, 1, "F3C", "Trifluoromethyl"},
    {"CCl3", "CCl3", nullptr, 0, -1, 1, "CCl3", "Trichloromethyl"},
    {"Cl3C", "CCl3", nullptr, 0, -1, 1, "Cl3C", "Trichloromethyl"},
    {"CBr3", nullptr, "C(Br)(Br)Br", 0, -1, 1, "CBr3", "Tribromomethyl"},
    {"TMS", "TMS", nullptr, 0, -1, 1, "TMS", "Trimethylsilyl"},
    {"SiMe3", "TMS", nullptr, 0, -1, 1, "SiMe3", "Trimethylsilyl"},
    {"Si(CH3)3", "TMS", nullptr, 0, -1, 1, "Si(CH3)3", "Trimethylsilyl"},
    {"TES", nullptr, "[Si](CC)(CC)CC", 0, -1, 1, "TES", "Triethylsilyl"},
    {"SiEt3", nullptr, "[Si](CC)(CC)CC", 0, -1, 1, "SiEt3", "Triethylsilyl"},
    {"TBS", "TBDMS", nullptr, 0, -1, 1, "TBS", "tert-Butyldimethylsilyl"},
    {"TBDMS", "TBDMS", nullptr, 0, -1, 1, "TBDMS", "tert-Butyldimethylsilyl"},
    {"TIPS", nullptr, "[Si](C(C)C)(C(C)C)C(C)C", 0, -1, 1, "TIPS", "Triisopropylsilyl"},
    {"Si(iPr)3", nullptr, "[Si](C(C)C)(C(C)C)C(C)C", 0, -1, 1, "Si(iPr)3", "Triisopropylsilyl"},
    {"TBDPS", "TBDPS", nullptr, 0, -1, 1, "TBDPS", "tert-Butyldiphenylsilyl"},

    // Alkyl, aryl, cyclic groups
    {"Me", "Me", nullptr, 0, -1, 1, "Me", "Methyl"},
    {"Et", "Et", nullptr, 0, -1, 1, "Et", "Ethyl"},
    {"C2H5", "C2H5", nullptr, 0, -1, 1, "C2H5", "Ethyl"},
    {"Pr", "Pr", nullptr, 0, -1, 1, "Pr", "Propyl"},
    {"nPr", "Pr", nullptr, 0, -1, 1, "nPr", "Propyl"},
    {"iPr", "iPr", nullptr, 0, -1, 1, "iPr", "Isopropyl"},
    {"Bu", "Bu", nullptr, 0, -1, 1, "Bu", "Butyl"},
    {"nBu", "Bu", nullptr, 0, -1, 1, "nBu", "Butyl"},
    {"iBu", "iBu", nullptr, 0, -1, 1, "iBu", "Isobutyl"},
    {"sBu", "sBu", nullptr, 0, -1, 1, "sBu", "sec-Butyl"},
    {"tBu", "tBu", nullptr, 0, -1, 1, "tBu", "tert-Butyl"},
    {"Ph", "Ph", nullptr, 0, -1, 1, "Ph", "Phenyl"},
    {"C6H5", "Ph", nullptr, 0, -1, 1, "C6H5", "Phenyl"},
    {"Bn", "Bn", nullptr, 0, -1, 1, "Bn", "Benzyl"},
    {"CH2Ph", "Bn", nullptr, 0, -1, 1, "CH2Ph", "Benzyl"},
    {"Cy", "Cy", nullptr, 0, -1, 1, "Cy", "Cyclohexyl"},
    {"Cp", "Cp", nullptr, 0, -1, 1, "Cp", "Cyclopentadienyl"},
    {"Mes", "Mes", nullptr, 0, -1, 1, "Mes", "Mesityl"},
    {"CPh3", "CPh3", nullptr, 0, -1, 1, "CPh3", "Trityl"},
    {"Tr", "CPh3", nullptr, 0, -1, 1, "Tr", "Trityl"},
    {"PhCOOH", "PhCOOH", nullptr, 0, -1, 1, "PhCOOH", "Carboxyphenyl"},
};

constexpr GroupAliasEntry kDivalentRaw[] = {
    {"CO", nullptr, "C=O", 0, 0, 2, "CO", "Carbonyl (-C(=O)-)"},
    {"C=O", nullptr, "C=O", 0, 0, 2, "C=O", "Carbonyl (-C(=O)-)"},
    {"SO", nullptr, "S=O", 0, 0, 2, "SO", "Sulfinyl (-S(=O)-)"},
    {"S=O", nullptr, "S=O", 0, 0, 2, "S=O", "Sulfinyl (-S(=O)-)"},
    {"SO2", nullptr, "S(=O)=O", 0, 0, 2, "SO2", "Sulfonyl (-SO2-)"},
    {"CF2", nullptr, "C(F)F", 0, 0, 2, "CF2", "Difluoromethylene (-CF2-)"},
    {"CCl2", nullptr, "C(Cl)Cl", 0, 0, 2, "CCl2", "Dichloromethylene (-CCl2-)"},
    {"CMe2", nullptr, "C(C)C", 0, 0, 2, "CMe2", "Dimethylmethylene (-C(CH3)2-)"},
    {"C(CH3)2", nullptr, "C(C)C", 0, 0, 2, "C(CH3)2", "Dimethylmethylene (-C(CH3)2-)"},
    {"NMe", nullptr, "NC", 0, 0, 2, "NMe", "N-Methylimino (-N(CH3)-)"},
    {"NCH3", nullptr, "NC", 0, 0, 2, "NCH3", "N-Methylimino (-N(CH3)-)"},
    {"NEt", nullptr, "NCC", 0, 0, 2, "NEt", "N-Ethylimino (-N(Et)-)"},
    {"NAc", nullptr, "NC(C)=O", 0, 0, 2, "NAc", "N-Acetylimino (-N(Ac)-)"},
    {"NBoc", nullptr, "NC(=O)OC(C)(C)C", 0, 0, 2, "NBoc", "N-Boc-imino (-N(Boc)-)"},
    {"NPh", nullptr, "Nc1ccccc1", 0, 0, 2, "NPh", "N-Phenylimino (-N(Ph)-)"},
    {"C6H4", nullptr, "c1ccccc1", 0, 3, 2, "C6H4", "1,4-Phenylene (-C6H4-)"},
};

constexpr StandaloneFormulaEntry kInorganicRaw[] = {
    {"H2O", "O", "Water"},
    {"D2O", "[2H]O[2H]", "Heavy water"},
    {"H2O2", "OO", "Hydrogen peroxide"},
    {"NH3", "N", "Ammonia"},
    {"N2H4", "NN", "Hydrazine"},
    {"NH2OH", "NO", "Hydroxylamine"},
    {"CO2", "O=C=O", "Carbon dioxide"},
    {"CO", "[C-]#[O+]", "Carbon monoxide"},
    {"CS2", "S=C=S", "Carbon disulfide"},
    {"SO2", "O=S=O", "Sulfur dioxide"},
    {"SO3", "O=S(=O)=O", "Sulfur trioxide"},
    {"H2S", "S", "Hydrogen sulfide"},
    {"HCN", "C#N", "Hydrogen cyanide"},
    {"HF", "F", "Hydrogen fluoride"},
    {"HCl", "Cl", "Hydrogen chloride"},
    {"HBr", "Br", "Hydrogen bromide"},
    {"HI", "I", "Hydrogen iodide"},
    {"H2SO4", "OS(=O)(=O)O", "Sulfuric acid"},
    {"HNO3", "O=[N+]([O-])O", "Nitric acid"},
    {"HNO2", "O=NO", "Nitrous acid"},
    {"H3PO4", "OP(=O)(O)O", "Phosphoric acid"},
    {"HClO4", "OCl(=O)(=O)=O", "Perchloric acid"},
    {"H3BO3", "OB(O)O", "Boric acid"},
    {"NaOH", "[Na+].[OH-]", "Sodium hydroxide"},
    {"KOH", "[K+].[OH-]", "Potassium hydroxide"},
    {"LiOH", "[Li+].[OH-]", "Lithium hydroxide"},
    {"Ca(OH)2", "[Ca+2].[OH-].[OH-]", "Calcium hydroxide"},
    {"NaCl", "[Na+].[Cl-]", "Sodium chloride"},
    {"KCl", "[K+].[Cl-]", "Potassium chloride"},
    {"KBr", "[K+].[Br-]", "Potassium bromide"},
    {"KI", "[K+].[I-]", "Potassium iodide"},
    {"NaF", "[Na+].[F-]", "Sodium fluoride"},
    {"CsF", "[Cs+].[F-]", "Cesium fluoride"},
    {"CaCO3", "[Ca+2].[O-]C([O-])=O", "Calcium carbonate"},
    {"NaHCO3", "[Na+].OC([O-])=O", "Sodium bicarbonate"},
    {"KHCO3", "[K+].OC([O-])=O", "Potassium bicarbonate"},
    {"Na2CO3", "[Na+].[Na+].[O-]C([O-])=O", "Sodium carbonate"},
    {"K2CO3", "[K+].[K+].[O-]C([O-])=O", "Potassium carbonate"},
    {"Cs2CO3", "[Cs+].[Cs+].[O-]C([O-])=O", "Cesium carbonate"},
    {"Na2SO4", "[Na+].[Na+].[O-]S([O-])(=O)=O", "Sodium sulfate"},
    {"MgSO4", "[Mg+2].[O-]S([O-])(=O)=O", "Magnesium sulfate"},
    {"CuSO4", "[Cu+2].[O-]S([O-])(=O)=O", "Copper(II) sulfate"},
    {"NaHSO4", "[Na+].OS([O-])(=O)=O", "Sodium bisulfate"},
    {"Na2S2O3", "[Na+].[Na+].[O-]S([O-])(=O)=S", "Sodium thiosulfate"},
    {"Na2SO3", "[Na+].[Na+].[O-]S([O-])=O", "Sodium sulfite"},
    {"NaNO2", "[Na+].[O-]N=O", "Sodium nitrite"},
    {"NaNO3", "[Na+].[O-][N+](=O)[O-]", "Sodium nitrate"},
    {"AgNO3", "[Ag+].[O-][N+](=O)[O-]", "Silver nitrate"},
    {"NH4Cl", "[NH4+].[Cl-]", "Ammonium chloride"},
    {"NaN3", "[Na+].[N-]=[N+]=[N-]", "Sodium azide"},
    {"NaCN", "[Na+].[C-]#N", "Sodium cyanide"},
    {"KCN", "[K+].[C-]#N", "Potassium cyanide"},
    {"NaOAc", "[Na+].CC([O-])=O", "Sodium acetate"},
    {"CH3COONa", "[Na+].CC([O-])=O", "Sodium acetate"},
    {"KOAc", "[K+].CC([O-])=O", "Potassium acetate"},
    {"CH3COOK", "[K+].CC([O-])=O", "Potassium acetate"},
    {"KOtBu", "[K+].CC(C)(C)[O-]", "Potassium tert-butoxide"},
    {"tBuOK", "[K+].CC(C)(C)[O-]", "Potassium tert-butoxide"},
    {"NaOMe", "[Na+].C[O-]", "Sodium methoxide"},
    {"CH3ONa", "[Na+].C[O-]", "Sodium methoxide"},
    {"NaOEt", "[Na+].CC[O-]", "Sodium ethoxide"},
    {"NaH", "[Na+].[H-]", "Sodium hydride"},
    {"CaH2", "[Ca+2].[H-].[H-]", "Calcium hydride"},
    {"NaBH4", "[Na+].[BH4-]", "Sodium borohydride"},
    {"LiAlH4", "[Li+].[AlH4-]", "Lithium aluminum hydride"},
    {"FeCl3", "Cl[Fe](Cl)Cl", "Iron(III) chloride"},
    {"FeCl2", "Cl[Fe]Cl", "Iron(II) chloride"},
    {"AlCl3", "Cl[Al](Cl)Cl", "Aluminum chloride"},
    {"ZnCl2", "Cl[Zn]Cl", "Zinc chloride"},
    {"SnCl2", "Cl[Sn]Cl", "Tin(II) chloride"},
    {"TiCl4", "Cl[Ti](Cl)(Cl)Cl", "Titanium tetrachloride"},
    {"BF3", "FB(F)F", "Boron trifluoride"},
    {"BBr3", "BrB(Br)Br", "Boron tribromide"},
    {"PCl3", "ClP(Cl)Cl", "Phosphorus trichloride"},
    {"PCl5", "ClP(Cl)(Cl)(Cl)Cl", "Phosphorus pentachloride"},
    {"POCl3", "ClP(Cl)(Cl)=O", "Phosphoryl chloride"},
    {"SOCl2", "ClS(Cl)=O", "Thionyl chloride"},
    {"(COCl)2", "O=C(Cl)C(Cl)=O", "Oxalyl chloride"},
    {"KMnO4", "[K+].[O-][Mn](=O)(=O)=O", "Potassium permanganate"},
    {"K2Cr2O7", "[K+].[K+].[O-][Cr](=O)(=O)O[Cr]([O-])(=O)=O", "Potassium dichromate"},
    {"MnO2", "O=[Mn]=O", "Manganese dioxide"},
    {"OsO4", "O=[Os](=O)(=O)=O", "Osmium tetroxide"},
};

} // namespace

const QList<GroupAliasEntry>& allMonovalentAliases() {
    static const QList<GroupAliasEntry> list = []() {
        QList<GroupAliasEntry> out;
        for (const auto& e : kMonovalentRaw) out.append(e);
        return out;
    }();
    return list;
}

const QList<GroupAliasEntry>& allDivalentAliases() {
    static const QList<GroupAliasEntry> list = []() {
        QList<GroupAliasEntry> out;
        for (const auto& e : kDivalentRaw) out.append(e);
        return out;
    }();
    return list;
}

const QList<StandaloneFormulaEntry>& allStandaloneInorganics() {
    static const QList<StandaloneFormulaEntry> list = []() {
        QList<StandaloneFormulaEntry> out;
        for (const auto& e : kInorganicRaw) out.append(e);
        return out;
    }();
    return list;
}

const GroupAliasEntry* findMonovalentAlias(const QString& key) {
    static const QHash<QString, int> byExact = []() {
        QHash<QString, int> m;
        const auto& all = allMonovalentAliases();
        for (int i = 0; i < all.size(); ++i) m.insert(QString::fromLatin1(all[i].key), i);
        return m;
    }();
    const auto it = byExact.constFind(key);
    return (it == byExact.constEnd()) ? nullptr : &allMonovalentAliases()[it.value()];
}

const GroupAliasEntry* findDivalentAlias(const QString& key) {
    static const QHash<QString, int> byExact = []() {
        QHash<QString, int> m;
        const auto& all = allDivalentAliases();
        for (int i = 0; i < all.size(); ++i) m.insert(QString::fromLatin1(all[i].key), i);
        return m;
    }();
    const auto it = byExact.constFind(key);
    return (it == byExact.constEnd()) ? nullptr : &allDivalentAliases()[it.value()];
}

const StandaloneFormulaEntry* findStandaloneInorganic(const QString& key) {
    static const QHash<QString, int> byExact = []() {
        QHash<QString, int> m;
        const auto& all = allStandaloneInorganics();
        for (int i = 0; i < all.size(); ++i) m.insert(QString::fromLatin1(all[i].key), i);
        return m;
    }();
    const auto it = byExact.constFind(key);
    return (it == byExact.constEnd()) ? nullptr : &allStandaloneInorganics()[it.value()];
}

int maxAllowedValenceForElement(int z, int charge) {
    switch (z) {
    case 1: return (charge == 0) ? 1 : 0;           // H
    case 2: case 10: case 18: return 0;             // He, Ne, Ar
    case 5: return (charge == -1) ? 4 : 3;          // B
    case 6: return (charge == 0) ? 4 : 3;           // C
    case 7: return (charge == 1) ? 4 : (charge == 0 ? 3 : 2); // N (pentavalent only via N+O-)
    case 8: return (charge == 1) ? 3 : (charge == 0 ? 2 : 1); // O
    case 9: return (charge == 0) ? 1 : 0;           // F
    case 14: return (charge == -1) ? 5 : 4;         // Si
    case 15: return 5;                              // P
    case 16: return 6;                              // S
    case 17: case 35: case 53: return (charge == 0) ? 7 : 0; // Cl, Br, I
    default: return 8;
    }
}

int defaultNeutralValenceForElement(const QString& symbol) {
    if (symbol == QLatin1String("C") || symbol == QLatin1String("Si")) return 4;
    if (symbol == QLatin1String("N") || symbol == QLatin1String("P") || symbol == QLatin1String("B")) return 3;
    if (symbol == QLatin1String("O") || symbol == QLatin1String("S") || symbol == QLatin1String("Se")) return 2;
    if (symbol == QLatin1String("H") || symbol == QLatin1String("F") || symbol == QLatin1String("Cl") ||
        symbol == QLatin1String("Br") || symbol == QLatin1String("I")) return 1;
    return 0;
}

} // namespace ChemicalFormulaParser::detail
