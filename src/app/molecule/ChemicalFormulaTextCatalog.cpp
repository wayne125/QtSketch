// src/app/molecule/ChemicalFormulaTextCatalog.cpp
#include "ChemicalFormulaTextInternal.h"
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"

#include <iterator>

namespace ChemicalFormulaParser {
namespace text_detail {

// Ordered longest-first so prefix matching always chooses the most specific ligand/group macro.
constexpr MacroSpec kLigandMacros[] = {
    {"p-cymene", "C10H14", false},
    {"Xantphos", "C39H32OP2", false},
    {"BrettPhos", "C35H53O2P", false},
    {"DavePhos", "C26H36NP", false},
    {"JohnPhos", "C20H27P", false},
    {"DPEphos", "C36H28OP2", false},
    {"dioxane", "C4H8O2", false},
    {"cymene", "C10H14", false},
    {"dtbbpy", "C18H24N2", false},
    {"RuPhos", "C30H43O2P", false},
    {"OTBDMS", "C6H15OSi", false},
    {"TBDMS", "C6H15Si", false},
    {"TBDPS", "C16H19Si", false},
    {"NHBoc", "C5H10NO2", false},
    {"TMEDA", "C6H16N2", false},
    {"tmeda", "C6H16N2", false},
    {"BINAP", "C44H32P2", false},
    {"XPhos", "C33H49P", false},
    {"SPhos", "C26H35O2P", false},
    {"allyl", "C3H5", false},
    {"PtBu3", "C12H27P", false},
    {"PPh3", "C18H15P", false},
    {"PCy3", "C18H33P", false},
    {"PEt3", "C6H15P", false},
    {"PMe3", "C3H9P", false},
    {"dppf", "C34H28FeP2", false},
    {"dppe", "C26H24P2", false},
    {"dppp", "C27H26P2", false},
    {"dppb", "C28H28P2", false},
    {"dppm", "C25H22P2", false},
    {"dmpe", "C6H16P2", false},
    {"dcpe", "C26H48P2", false},
    {"acac", "C5H7O2", false},
    {"hfac", "C5HF6O2", false},
    {"tmhd", "C11H19O2", false},
    {"bipy", "C10H8N2", false},
    {"phen", "C12H8N2", false},
    {"DMAP", "C7H10N2", false},
    {"DMAc", "C4H9NO", false},
    {"DMSO", "C2H6OS", false},
    {"MeCN", "C2H3N", false},
    {"MTBE", "C5H12O", false},
    {"Et2O", "C4H10O", false},
    {"OEt2", "C4H10O", false},
    {"SMe2", "C2H6S", false},
    {"PhMe", "C7H8", false},
    {"TIPS", "C9H21Si", false},
    {"Fmoc", "C15H11O2", false},
    {"FMOC", "C15H11O2", false},
    {"Bpin", "C6H12BO2", false},
    {"OPiv", "C5H9O2", false},
    {"OtBu", "C4H9O", false},
    {"tBuO", "C4H9O", false},
    {"OiPr", "C3H7O", false},
    {"iPrO", "C3H7O", false},
    {"HMDS", "C6H18NSi2", false},
    {"CPh3", "C19H15", false},
    {"Cp*", "C10H15", false},
    {"cod", "C8H12", false},
    {"nbd", "C7H8", false},
    {"cot", "C8H8", false},
    {"dba", "C17H14O", false},
    {"bpy", "C10H8N2", false},
    {"THF", "C4H8O", false},
    {"DMF", "C3H7NO", false},
    {"DMA", "C4H9NO", false},
    {"NMP", "C5H9NO", false},
    {"ACN", "C2H3N", false},
    {"DCM", "CH2Cl2", false},
    {"DCE", "C2H4Cl2", false},
    {"DME", "C4H10O2", false},
    {"TMS", "C3H9Si", false},
    {"TES", "C6H15Si", false},
    {"TBS", "C6H15Si", false},
    {"Boc", "C5H9O2", false},
    {"Cbz", "C8H7O2", false},
    {"OAc", "C2H3O2", false},
    {"AcO", "C2H3O2", false},
    {"Piv", "C5H9O", false},
    {"OTf", "CF3O3S", false},
    {"TfO", "CF3O3S", false},
    {"OTs", "C7H7O3S", false},
    {"TsO", "C7H7O3S", false},
    {"OMs", "CH3O3S", false},
    {"MsO", "CH3O3S", false},
    {"OEt", "C2H5O", false},
    {"EtO", "C2H5O", false},
    {"OMe", "CH3O", false},
    {"MeO", "CH3O", false},
    {"OPh", "C6H5O", false},
    {"PhO", "C6H5O", false},
    {"OBn", "C7H7O", false},
    {"BnO", "C7H7O", false},
    {"Mes", "C9H11", false},
    {"tBu", "C4H9", false},
    {"sBu", "C4H9", false},
    {"iBu", "C4H9", false},
    {"nBu", "C4H9", false},
    {"iPr", "C3H7", false},
    {"nPr", "C3H7", false},
    {"pin", "C6H12O2", false},
    {"Cp", "C5H5", false},
    {"Cy", "C6H11", false},
    {"Ad", "C10H15", false},
    {"Bn", "C7H7", false},
    {"Bz", "C7H5O", false},
    {"Ph", "C6H5", false},
    {"Bu", "C4H9", false},
    {"Et", "C2H5", false},
    {"Me", "CH3", false},
    {"Tf", "CF3O2S", false},
    {"Ts", "C7H7O2S", false},
    {"Ms", "CH3O2S", false},
    {"py", "C5H5N", false},
    {"en", "C2H8N2", true},
};

constexpr CuratedReagentEntry kCuratedReagents[] = {
    // Organometallic catalysts & metal precursors
    {"Pd(PPh3)4", nullptr, nullptr, "Tetrakis(triphenylphosphine)palladium(0)", "Catalyst", nullptr, true},
    {"PdCl2(PPh3)2", nullptr, nullptr, "Bis(triphenylphosphine)palladium(II) dichloride", "Catalyst", nullptr, true},
    {"Pd(PPh3)2Cl2", nullptr, nullptr, "Bis(triphenylphosphine)palladium(II) dichloride", "Catalyst", nullptr, true},
    {"Pd(OAc)2", nullptr, nullptr, "Palladium(II) acetate", "Catalyst", nullptr, true},
    {"Pd2(dba)3", nullptr, nullptr, "Tris(dibenzylideneacetone)dipalladium(0)", "Catalyst", nullptr, true},
    {"Pd2(dba)3.CHCl3", nullptr, nullptr, "Tris(dibenzylideneacetone)dipalladium(0) chloroform adduct", "Catalyst", nullptr, true},
    {"Pd(dba)2", nullptr, nullptr, "Bis(dibenzylideneacetone)palladium(0)", "Catalyst", nullptr, true},
    {"PdCl2(dppf)", nullptr, nullptr, "[1,1'-Bis(diphenylphosphino)ferrocene]dichloropalladium(II)", "Catalyst", nullptr, true},
    {"Pd(dppf)Cl2", nullptr, nullptr, "[1,1'-Bis(diphenylphosphino)ferrocene]dichloropalladium(II)", "Catalyst", nullptr, true},
    {"PdCl2(dppf).CH2Cl2", nullptr, nullptr, "PdCl2(dppf) dichloromethane adduct", "Catalyst", nullptr, true},
    {"Pd(dppf)Cl2.CH2Cl2", nullptr, nullptr, "PdCl2(dppf) dichloromethane adduct", "Catalyst", nullptr, true},
    {"PdCl2(MeCN)2", nullptr, nullptr, "Bis(acetonitrile)dichloropalladium(II)", "Catalyst", nullptr, true},
    {"[Pd(allyl)Cl]2", nullptr, nullptr, "Allylpalladium(II) chloride dimer", "Catalyst", nullptr, true},
    {"Pd(acac)2", nullptr, nullptr, "Palladium(II) acetylacetonate", "Catalyst", nullptr, true},
    {"Pd/C", "Pd/C", "Pd", "Palladium on carbon", "Catalyst", nullptr, true},
    {"Pt/C", "Pt/C", "Pt", "Platinum on carbon", "Catalyst", nullptr, true},
    {"RhCl(PPh3)3", nullptr, nullptr, "Wilkinson's catalyst", "Catalyst", nullptr, true},
    {"[Rh(cod)Cl]2", nullptr, nullptr, "Chloro(1,5-cyclooctadiene)rhodium(I) dimer", "Catalyst", nullptr, true},
    {"[Ir(cod)Cl]2", nullptr, nullptr, "Bis(1,5-cyclooctadiene)diiridium(I) dichloride", "Catalyst", nullptr, true},
    {"[IrCp*Cl2]2", nullptr, nullptr, "Pentamethylcyclopentadienyliridium(III) dichloride dimer", "Catalyst", nullptr, true},
    {"[RuCl2(p-cymene)]2", nullptr, nullptr, "Dichloro(p-cymene)ruthenium(II) dimer", "Catalyst", nullptr, true},
    {"Ni(cod)2", nullptr, nullptr, "Bis(1,5-cyclooctadiene)nickel(0)", "Catalyst", nullptr, true},
    {"NiCl2(dppe)", nullptr, nullptr, "Dichloro[1,2-bis(diphenylphosphino)ethane]nickel(II)", "Catalyst", nullptr, true},
    {"NiCl2(dppp)", nullptr, nullptr, "Dichloro[1,3-bis(diphenylphosphino)propane]nickel(II)", "Catalyst", nullptr, true},
    {"Ni(acac)2", nullptr, nullptr, "Nickel(II) acetylacetonate", "Catalyst", nullptr, true},
    {"Cp2Fe", nullptr, nullptr, "Ferrocene", "Organometallic", nullptr, true},
    {"Cp2TiCl2", nullptr, nullptr, "Titanocene dichloride", "Organometallic", nullptr, true},
    {"Cp2ZrCl2", nullptr, nullptr, "Zirconocene dichloride", "Organometallic", nullptr, true},
    {"Cp2Zr(H)Cl", nullptr, nullptr, "Schwartz's reagent", "Organometallic", nullptr, true},
    {"Ti(OiPr)4", nullptr, nullptr, "Titanium(IV) isopropoxide", "Reagent", nullptr, true},
    {"Fe(acac)3", nullptr, nullptr, "Iron(III) acetylacetonate", "Catalyst", nullptr, true},
    {"Grubbs I", "Grubbs I", "C43H72Cl2P2Ru", "Grubbs 1st generation catalyst", "Catalyst", nullptr, true},
    {"Grubbs II", "Grubbs II", "C46H65Cl2N2PRu", "Grubbs 2nd generation catalyst", "Catalyst", nullptr, true},
    {"Hoveyda-Grubbs II", "Hoveyda-Grubbs II", "C31H38Cl2N2ORu", "Hoveyda-Grubbs 2nd generation catalyst", "Catalyst", nullptr, true},
    // Common inorganic salts, Lewis acids, and hydrates
    {"CuI", nullptr, nullptr, "Copper(I) iodide", "Salt", nullptr, true},
    {"CuBr", nullptr, nullptr, "Copper(I) bromide", "Salt", nullptr, true},
    {"CuCl", nullptr, nullptr, "Copper(I) chloride", "Salt", nullptr, true},
    {"CuCl2", nullptr, nullptr, "Copper(II) chloride", "Salt", nullptr, true},
    {"CuBr2", nullptr, nullptr, "Copper(II) bromide", "Salt", nullptr, true},
    {"Cu(OAc)2", nullptr, nullptr, "Copper(II) acetate", "Salt", nullptr, true},
    {"Cu(OTf)2", nullptr, nullptr, "Copper(II) triflate", "Salt", nullptr, true},
    {"CuSO4.5H2O", nullptr, nullptr, "Copper(II) sulfate pentahydrate", "Salt", nullptr, true},
    {"MgSO4.7H2O", nullptr, nullptr, "Magnesium sulfate heptahydrate", "Salt", nullptr, true},
    {"FeCl3.6H2O", nullptr, nullptr, "Iron(III) chloride hexahydrate", "Salt", nullptr, true},
    {"AgOTf", nullptr, nullptr, "Silver triflate", "Salt", nullptr, true},
    {"AgBF4", nullptr, nullptr, "Silver tetrafluoroborate", "Salt", nullptr, true},
    {"AgPF6", nullptr, nullptr, "Silver hexafluorophosphate", "Salt", nullptr, true},
    {"Ag2O", nullptr, nullptr, "Silver(I) oxide", "Salt", nullptr, true},
    {"Ag2CO3", nullptr, nullptr, "Silver carbonate", "Salt", nullptr, true},
    {"Zn(OAc)2", nullptr, nullptr, "Zinc acetate", "Salt", nullptr, true},
    {"ZnBr2", nullptr, nullptr, "Zinc bromide", "Salt", nullptr, true},
    {"Sc(OTf)3", nullptr, nullptr, "Scandium(III) triflate", "Catalyst", nullptr, true},
    {"Yb(OTf)3", nullptr, nullptr, "Ytterbium(III) triflate", "Catalyst", nullptr, true},
    {"LaCl3", nullptr, nullptr, "Lanthanum(III) chloride", "Salt", nullptr, true},
    {"CeCl3", nullptr, nullptr, "Cerium(III) chloride", "Salt", nullptr, true},
    {"SmI2", nullptr, nullptr, "Samarium(II) iodide", "Reagent", nullptr, true},
    {"RuCl3", nullptr, nullptr, "Ruthenium(III) chloride", "Catalyst", nullptr, true},
    {"K3PO4", nullptr, nullptr, "Tripotassium phosphate", "Salt", nullptr, true},
    {"K2HPO4", nullptr, nullptr, "Dipotassium hydrogen phosphate", "Salt", nullptr, true},
    {"KH2PO4", nullptr, nullptr, "Potassium dihydrogen phosphate", "Salt", nullptr, true},
    {"Na3PO4", nullptr, nullptr, "Trisodium phosphate", "Salt", nullptr, true},
    {"Na2HPO4", nullptr, nullptr, "Disodium hydrogen phosphate", "Salt", nullptr, true},
    {"NaH2PO4", nullptr, nullptr, "Sodium dihydrogen phosphate", "Salt", nullptr, true},
    {"NH4OAc", nullptr, nullptr, "Ammonium acetate", "Salt", "[NH4+].CC([O-])=O", true},
    {"(NH4)2SO4", nullptr, nullptr, "Ammonium sulfate", "Salt", nullptr, true},
    {"LiCl", nullptr, nullptr, "Lithium chloride", "Salt", "[Li+].[Cl-]", true},
    {"LiBr", nullptr, nullptr, "Lithium bromide", "Salt", "[Li+].[Br-]", true},
    {"LiI", nullptr, nullptr, "Lithium iodide", "Salt", "[Li+].[I-]", true},
    {"Li2CO3", nullptr, nullptr, "Lithium carbonate", "Salt", nullptr, true},
    {"CsOH", nullptr, nullptr, "Cesium hydroxide", "Salt", "[Cs+].[OH-]", true},
    {"Ba(OH)2", nullptr, nullptr, "Barium hydroxide", "Salt", nullptr, true},
    {"CaCl2", nullptr, nullptr, "Calcium chloride", "Salt", nullptr, true},
    {"MgCl2", nullptr, nullptr, "Magnesium chloride", "Salt", nullptr, true},
    {"MgBr2", nullptr, nullptr, "Magnesium bromide", "Salt", nullptr, true},
    {"BCl3", nullptr, nullptr, "Boron trichloride", "Reagent", "ClB(Cl)Cl", true},
    {"BF3.OEt2", nullptr, nullptr, "Boron trifluoride diethyl etherate", "Reagent", nullptr, true},
    {"BF3.Et2O", nullptr, nullptr, "Boron trifluoride diethyl etherate", "Reagent", nullptr, true},
    {"BH3.THF", nullptr, nullptr, "Borane tetrahydrofuran complex", "Reagent", nullptr, true},
    {"BH3.SMe2", nullptr, nullptr, "Borane dimethyl sulfide complex", "Reagent", nullptr, true},
    // Organolithium, Grignard, amide bases, hydrides, boron reagents
    {"nBuLi", "n-BuLi", "C4H9Li", "n-Butyllithium", "Reagent", "CCCC[Li]", true},
    {"sBuLi", "s-BuLi", "C4H9Li", "sec-Butyllithium", "Reagent", "CCC(C)[Li]", true},
    {"tBuLi", "t-BuLi", "C4H9Li", "tert-Butyllithium", "Reagent", "CC(C)(C)[Li]", true},
    {"MeLi", "MeLi", "CH3Li", "Methyllithium", "Reagent", "C[Li]", true},
    {"PhLi", "PhLi", "C6H5Li", "Phenyllithium", "Reagent", "[Li]c1ccccc1", true},
    {"MeMgBr", "MeMgBr", "CH3BrMg", "Methylmagnesium bromide", "Reagent", "C[Mg]Br", true},
    {"MeMgCl", "MeMgCl", "CH3ClMg", "Methylmagnesium chloride", "Reagent", "C[Mg]Cl", true},
    {"EtMgBr", "EtMgBr", "C2H5BrMg", "Ethylmagnesium bromide", "Reagent", "CC[Mg]Br", true},
    {"PhMgBr", "PhMgBr", "C6H5BrMg", "Phenylmagnesium bromide", "Reagent", "Br[Mg]c1ccccc1", true},
    {"iPrMgCl", "iPrMgCl", "C3H7ClMg", "Isopropylmagnesium chloride", "Reagent", "CC(C)[Mg]Cl", true},
    {"iPrMgBr", "iPrMgBr", "C3H7BrMg", "Isopropylmagnesium bromide", "Reagent", "CC(C)[Mg]Br", true},
    {"LiHMDS", "LiHMDS", "C6H18LiNSi2", "Lithium bis(trimethylsilyl)amide", "Reagent", nullptr, true},
    {"NaHMDS", "NaHMDS", "C6H18NNaSi2", "Sodium bis(trimethylsilyl)amide", "Reagent", nullptr, true},
    {"KHMDS", "KHMDS", "C6H18KNSi2", "Potassium bis(trimethylsilyl)amide", "Reagent", nullptr, true},
    {"HMDS", "HMDS", "C6H19NSi2", "Hexamethyldisilazane", "Reagent", "C[Si](C)(C)N[Si](C)(C)C", true},
    {"LDA", "LDA", "C6H14LiN", "Lithium diisopropylamide", "Reagent", "[Li]N(C(C)C)C(C)C", true},
    {"LTMP", "LTMP", "C9H18LiN", "Lithium 2,2,6,6-tetramethylpiperidide", "Reagent", nullptr, true},
    {"NaBH3CN", nullptr, nullptr, "Sodium cyanoborohydride", "Reagent", nullptr, true},
    {"NaBH(OAc)3", nullptr, nullptr, "Sodium triacetoxyborohydride", "Reagent", nullptr, true},
    {"DIBAL", "DIBAL-H", "C8H19Al", "Diisobutylaluminum hydride", "Reagent", "CC(C)C[AlH]CC(C)C", true},
    {"DIBAL-H", "DIBAL-H", "C8H19Al", "Diisobutylaluminum hydride", "Reagent", "CC(C)C[AlH]CC(C)C", true},
    {"LAH", "LAH", "AlH4Li", "Lithium aluminum hydride", "Reagent", "[Li+].[AlH4-]", true},
    {"9-BBN", "9-BBN", "C8H15B", "9-Borabicyclo[3.3.1]nonane", "Reagent", "B1C2CCCC1CCC2", true},
    {"B2pin2", nullptr, nullptr, "Bis(pinacolato)diboron", "Reagent", nullptr, true},
    // Common synthetic reagents, coupling agents, oxidants, acids, bases
    {"TBAF", "TBAF", "C16H36FN", "Tetrabutylammonium fluoride", "Reagent", nullptr, true},
    {"TBAB", "TBAB", "C16H36BrN", "Tetrabutylammonium bromide", "Salt", nullptr, true},
    {"TBAI", "TBAI", "C16H36IN", "Tetrabutylammonium iodide", "Salt", nullptr, true},
    {"TBACl", "TBACl", "C16H36ClN", "Tetrabutylammonium chloride", "Salt", nullptr, true},
    {"TBHP", "TBHP", "C4H10O2", "tert-Butyl hydroperoxide", "Reagent", "CC(C)(C)OO", true},
    {"AIBN", "AIBN", "C8H12N4", "Azobisisobutyronitrile", "Reagent", "CC(C)(C#N)N=NC(C)(C)C#N", true},
    {"BPO", "BPO", "C14H10O4", "Benzoyl peroxide", "Reagent", "O=C(OOC(=O)c1ccccc1)c1ccccc1", true},
    {"DIPEA", "DIPEA", "C8H19N", "N,N-Diisopropylethylamine", "Reagent", "CCN(C(C)C)C(C)C", true},
    {"iPr2NEt", nullptr, nullptr, "N,N-Diisopropylethylamine", "Reagent", "CCN(C(C)C)C(C)C", true},
    {"TEA", "TEA", "C6H15N", "Triethylamine", "Reagent", "CCN(CC)CC", true},
    {"Et3N", nullptr, nullptr, "Triethylamine", "Reagent", "CCN(CC)CC", true},
    {"DBU", "DBU", "C9H16N2", "1,8-Diazabicyclo[5.4.0]undec-7-ene", "Reagent", "C1CCN2CCCN=C2CC1", true},
    {"DBN", "DBN", "C7H12N2", "1,5-Diazabicyclo[4.3.0]non-5-ene", "Reagent", "C1CN2CCCN=C2C1", true},
    {"DABCO", "DABCO", "C6H12N2", "1,4-Diazabicyclo[2.2.2]octane", "Reagent", "C1CN2CCN1CC2", true},
    {"DMAP", "DMAP", "C7H10N2", "4-Dimethylaminopyridine", "Reagent", "CN(C)c1ccncc1", true},
    {"NBS", "NBS", "C4H4BrNO2", "N-Bromosuccinimide", "Reagent", "O=C1CCC(=O)N1Br", true},
    {"NCS", "NCS", "C4H4ClNO2", "N-Chlorosuccinimide", "Reagent", "O=C1CCC(=O)N1Cl", true},
    {"NIS", "NIS", "C4H4INO2", "N-Iodosuccinimide", "Reagent", "O=C1CCC(=O)N1I", true},
    {"Selectfluor", "Selectfluor", "C7H14B2ClF9N2", "Selectfluor", "Reagent", nullptr, true},
    {"NFSI", "NFSI", "C12H10FNO4S2", "N-Fluorobenzenesulfonimide", "Reagent", nullptr, true},
    {"DAST", "DAST", "C4H10F3NS", "Diethylaminosulfur trifluoride", "Reagent", "CCN(CC)S(F)(F)F", true},
    {"mCPBA", "m-CPBA", "C7H5ClO3", "meta-Chloroperoxybenzoic acid", "Reagent", "O=C(OO)c1cccc(Cl)c1", true},
    {"DMP", "DMP", "C13H13IO8", "Dess-Martin periodinane", "Reagent", nullptr, true},
    {"IBX", "IBX", "C7H5IO4", "2-Iodoxybenzoic acid", "Reagent", nullptr, true},
    {"PCC", "PCC", "C5H6ClCrNO3", "Pyridinium chlorochromate", "Reagent", nullptr, true},
    {"PDC", "PDC", "C10H12Cr2N2O7", "Pyridinium dichromate", "Reagent", nullptr, true},
    {"TEMPO", "TEMPO", "C9H18NO", "2,2,6,6-Tetramethylpiperidin-1-yl)oxyl", "Reagent", nullptr, true},
    {"NMO", "NMO", "C5H11NO2", "N-Methylmorpholine N-oxide", "Reagent", "C[N+]1([O-])CCOCC1", true},
    {"DDQ", "DDQ", "C8Cl2N2O2", "2,3-Dichloro-5,6-dicyano-1,4-benzoquinone", "Reagent", "N#CC1=C(C#N)C(=O)C(Cl)=C(Cl)C1=O", true},
    {"CAN", "CAN", "CeH8N8O18", "Cerium(IV) ammonium nitrate", "Salt", nullptr, true},
    {"DCC", "DCC", "C13H22N2", "N,N'-Dicyclohexylcarbodiimide", "Reagent", "C1CCCCC1N=C=NC2CCCCC2", true},
    {"DIC", "DIC", "C7H14N2", "N,N'-Diisopropylcarbodiimide", "Reagent", "CC(C)N=C=NC(C)C", true},
    {"EDC", "EDC", "C8H17N3", "1-Ethyl-3-(3-dimethylaminopropyl)carbodiimide", "Reagent", "CCN=C=NCCCN(C)C", true},
    {"EDCI", "EDCI", "C8H17N3", "1-Ethyl-3-(3-dimethylaminopropyl)carbodiimide", "Reagent", "CCN=C=NCCCN(C)C", true},
    {"EDC.HCl", "EDC\u00B7HCl", "C8H18ClN3", "EDC hydrochloride", "Salt", nullptr, true},
    {"EDCI.HCl", "EDCI\u00B7HCl", "C8H18ClN3", "EDCI hydrochloride", "Salt", nullptr, true},
    {"CDI", "CDI", "C7H6N4O", "1,1'-Carbonyldiimidazole", "Reagent", "O=C(n1ccnc1)n1ccnc1", true},
    {"HOBt", "HOBt", "C6H5N3O", "1-Hydroxybenzotriazole", "Reagent", "On1nnc2ccccc12", true},
    {"HOAt", "HOAt", "C5H4N4O", "1-Hydroxy-7-azabenzotriazole", "Reagent", "On1nnc2cccnc12", true},
    {"HATU", "HATU", "C10H15F6N6OP", "HATU coupling reagent", "Reagent", nullptr, true},
    {"HBTU", "HBTU", "C11H16F6N5OP", "HBTU coupling reagent", "Reagent", nullptr, true},
    {"PyBOP", "PyBOP", "C18H28F6N6OP2", "PyBOP coupling reagent", "Reagent", nullptr, true},
    {"T3P", "T3P", "C9H21O6P3", "Propylphosphonic anhydride", "Reagent", nullptr, true},
    {"DEAD", "DEAD", "C6H10N2O4", "Diethyl azodicarboxylate", "Reagent", "CCOC(=O)N=NC(=O)OCC", true},
    {"DIAD", "DIAD", "C8H14N2O4", "Diisopropyl azodicarboxylate", "Reagent", "CC(C)OC(=O)N=NC(=O)OC(C)C", true},
    {"DPPA", "DPPA", "C12H10N3O3P", "Diphenylphosphoryl azide", "Reagent", "[N-]=[N+]=NP(=O)(Oc1ccccc1)Oc1ccccc1", true},
    {"TFA", "TFA", "C2HF3O2", "Trifluoroacetic acid", "Reagent", "OC(=O)C(F)(F)F", true},
    {"TFAA", "TFAA", "C4F6O3", "Trifluoroacetic anhydride", "Reagent", "O=C(OC(=O)C(F)(F)F)C(F)(F)F", true},
    {"Tf2O", nullptr, nullptr, "Triflic anhydride", "Reagent", "O=S(=O)(OS(=O)(=O)C(F)(F)F)C(F)(F)F", true},
    {"TfOH", "TfOH", "CHF3O3S", "Triflic acid", "Reagent", "OS(=O)(=O)C(F)(F)F", true},
    {"TMSOTf", "TMSOTf", "C4H9F3O3SSi", "Trimethylsilyl triflate", "Reagent", "C[Si](C)(C)OS(=O)(=O)C(F)(F)F", true},
    {"TBSOTf", "TBSOTf", "C7H15F3O3SSi", "tert-Butyldimethylsilyl triflate", "Reagent", nullptr, true},
    {"TMSCl", "TMSCl", "C3H9ClSi", "Trimethylsilyl chloride", "Reagent", "C[Si](C)(C)Cl", true},
    {"TBSCl", "TBSCl", "C6H15ClSi", "tert-Butyldimethylsilyl chloride", "Reagent", "CC(C)(C)[Si](C)(C)Cl", true},
    {"TBDMSCl", "TBDMSCl", "C6H15ClSi", "tert-Butyldimethylsilyl chloride", "Reagent", "CC(C)(C)[Si](C)(C)Cl", true},
    {"TIPSCl", "TIPSCl", "C9H21ClSi", "Triisopropylsilyl chloride", "Reagent", nullptr, true},
    {"TBDPSCl", "TBDPSCl", "C16H19ClSi", "tert-Butyldiphenylsilyl chloride", "Reagent", nullptr, true},
    {"PTSA", "PTSA", "C7H8O3S", "p-Toluenesulfonic acid", "Reagent", "Cc1ccc(S(=O)(=O)O)cc1", true},
    {"TsOH", "TsOH", "C7H8O3S", "p-Toluenesulfonic acid", "Reagent", "Cc1ccc(S(=O)(=O)O)cc1", true},
    {"TsOH.H2O", nullptr, nullptr, "p-Toluenesulfonic acid monohydrate", "Reagent", nullptr, true},
    {"TsCl", "TsCl", "C7H7ClO2S", "p-Toluenesulfonyl chloride", "Reagent", "Cc1ccc(S(=O)(=O)Cl)cc1", true},
    {"MsCl", "MsCl", "CH3ClO2S", "Methanesulfonyl chloride", "Reagent", "CS(=O)(=O)Cl", true},
    {"PPTS", "PPTS", "C12H13NO3S", "Pyridinium p-toluenesulfonate", "Salt", nullptr, true},
    {"CSA", "CSA", "C10H16O4S", "Camphorsulfonic acid", "Reagent", nullptr, true},
    {"AcOH", "AcOH", "C2H4O2", "Acetic acid", "Solvent", "CC(=O)O", true},
    {"HOAc", "HOAc", "C2H4O2", "Acetic acid", "Solvent", "CC(=O)O", true},
    {"Ac2O", nullptr, nullptr, "Acetic anhydride", "Reagent", "CC(=O)OC(C)=O", true},
    {"AcCl", "AcCl", "C2H3ClO", "Acetyl chloride", "Reagent", "CC(=O)Cl", true},
    {"EtOAc", "EtOAc", "C4H8O2", "Ethyl acetate", "Solvent", "CCOC(C)=O", true},
    {"Boc2O", nullptr, nullptr, "Di-tert-butyl dicarbonate", "Reagent", "CC(C)(C)OC(=O)OC(=O)OC(C)(C)C", true},
    {"PivOH", "PivOH", "C5H10O2", "Pivalic acid", "Reagent", "CC(C)(C)C(=O)O", true},
    {"PivCl", "PivCl", "C5H9ClO", "Pivaloyl chloride", "Reagent", "CC(C)(C)C(=O)Cl", true},
    // Solvents & standalone ligands
    {"THF", "THF", "C4H8O", "Tetrahydrofuran", "Solvent", "C1CCOC1", true},
    {"DMF", "DMF", "C3H7NO", "N,N-Dimethylformamide", "Solvent", "CN(C)C=O", true},
    {"DMA", "DMA", "C4H9NO", "N,N-Dimethylacetamide", "Solvent", "CC(=O)N(C)C", true},
    {"DMAc", "DMAc", "C4H9NO", "N,N-Dimethylacetamide", "Solvent", "CC(=O)N(C)C", true},
    {"DMSO", "DMSO", "C2H6OS", "Dimethyl sulfoxide", "Solvent", "CS(=O)C", true},
    {"NMP", "NMP", "C5H9NO", "N-Methyl-2-pyrrolidone", "Solvent", "CN1CCCC1=O", true},
    {"MeCN", "MeCN", "C2H3N", "Acetonitrile", "Solvent", "CC#N", true},
    {"ACN", "ACN", "C2H3N", "Acetonitrile", "Solvent", "CC#N", true},
    {"DCM", "DCM", "CH2Cl2", "Dichloromethane", "Solvent", "ClCCl", true},
    {"DCE", "DCE", "C2H4Cl2", "1,2-Dichloroethane", "Solvent", "ClCCCl", true},
    {"Et2O", nullptr, nullptr, "Diethyl ether", "Solvent", "CCOCC", true},
    {"MTBE", "MTBE", "C5H12O", "Methyl tert-butyl ether", "Solvent", "COC(C)(C)C", true},
    {"dioxane", "dioxane", "C4H8O2", "1,4-Dioxane", "Solvent", "C1COCCO1", true},
    {"DME", "DME", "C4H10O2", "1,2-Dimethoxyethane", "Solvent", "COCCOC", true},
    {"PhMe", "PhMe", "C7H8", "Toluene", "Solvent", "Cc1ccccc1", true},
    {"PPh3", nullptr, nullptr, "Triphenylphosphine", "Ligand", "c1ccc(P(c2ccccc2)c2ccccc2)cc1", true},
    {"PCy3", nullptr, nullptr, "Tricyclohexylphosphine", "Ligand", nullptr, true},
    {"PtBu3", nullptr, nullptr, "Tri-tert-butylphosphine", "Ligand", "CC(C)(C)P(C(C)(C)C)C(C)(C)C", true},
    {"BINAP", "BINAP", "C44H32P2", "2,2'-Bis(diphenylphosphino)-1,1'-binaphthyl", "Ligand", nullptr, true},
    {"Xantphos", "Xantphos", "C39H32OP2", "Xantphos ligand", "Ligand", nullptr, true},
    {"DPEphos", "DPEphos", "C36H28OP2", "DPEphos ligand", "Ligand", nullptr, true},
    {"XPhos", "XPhos", "C33H49P", "XPhos ligand", "Ligand", nullptr, true},
    {"SPhos", "SPhos", "C26H35O2P", "SPhos ligand", "Ligand", nullptr, true},
    {"RuPhos", "RuPhos", "C30H43O2P", "RuPhos ligand", "Ligand", nullptr, true},
    {"BrettPhos", "BrettPhos", "C35H53O2P", "BrettPhos ligand", "Ligand", nullptr, true},
    {"JohnPhos", "JohnPhos", "C20H27P", "JohnPhos ligand", "Ligand", nullptr, true},
    {"DavePhos", "DavePhos", "C26H36NP", "DavePhos ligand", "Ligand", nullptr, true},
    {"dppf", "dppf", "C34H28FeP2", "1,1'-Bis(diphenylphosphino)ferrocene", "Ligand", nullptr, true},
    {"dppe", "dppe", "C26H24P2", "1,2-Bis(diphenylphosphino)ethane", "Ligand", nullptr, true},
    {"dppp", "dppp", "C27H26P2", "1,3-Bis(diphenylphosphino)propane", "Ligand", nullptr, true},
    {"dppb", "dppb", "C28H28P2", "1,4-Bis(diphenylphosphino)butane", "Ligand", nullptr, true},
    {"dppm", "dppm", "C25H22P2", "Bis(diphenylphosphino)methane", "Ligand", nullptr, true},
    {"cod", "cod", "C8H12", "1,5-Cyclooctadiene", "Ligand", "C1CC=CCCC=C1", true},
    {"dba", "dba", "C17H14O", "Dibenzylideneacetone", "Ligand", nullptr, true},
};

const MacroSpec* ligandMacros(int& outCount) {
    outCount = static_cast<int>(std::size(kLigandMacros));
    return kLigandMacros;
}

const CuratedReagentEntry* curatedReagents(int& outCount) {
    outCount = static_cast<int>(std::size(kCuratedReagents));
    return kCuratedReagents;
}

const QHash<QString, const CuratedReagentEntry*>& curatedReagentMap() {
    static const QHash<QString, const CuratedReagentEntry*> map = []() {
        QHash<QString, const CuratedReagentEntry*> m;
        for (const auto& e : kCuratedReagents) {
            m.insert(QString::fromLatin1(e.key), &e);
        }
        return m;
    }();
    return map;
}

} // namespace text_detail

bool tryResolveCuratedStandalone2D(const QString& rawText, FormulaResolution& out) {
    const QString norm = text_detail::normalizeTextFormulaInput(rawText);
    if (norm.isEmpty()) return false;
    const QString key = text_detail::normalizeHyphenatedLookup(norm);
    const auto* curated = text_detail::curatedReagentMap().value(key, nullptr);
    if (!curated || !curated->smiles2D || !*curated->smiles2D) return false;

    const QString smi = QString::fromLatin1(curated->smiles2D);
    const QString disp = (curated->display && *curated->display)
        ? QString::fromUtf8(curated->display)
        : norm;
    detail::SynthesizedGroup syn;
    if (!detail::synthesizeGroupMolfile(smi, {}, disp, false, FormulaContext{}, syn)) {
        return false;
    }
    out = FormulaResolution{};
    out.kind = FormulaKind::StandaloneMolecule;
    out.group.molfile = syn.molfile;
    out.group.smiles = smi;
    out.group.displayLabel = disp;
    out.molecularFormula = syn.molecularFormula;
    out.molecularWeight = syn.molecularWeight;
    out.summaryLabel = QStringLiteral("%1 (%2)").arg(QString::fromUtf8(curated->title), disp);
    return true;
}

QList<StandaloneReagentSuggestion> suggestCuratedReagents(const QString& prefix, int limit) {
    QList<StandaloneReagentSuggestion> out;
    const QString norm = text_detail::normalizeTextFormulaInput(prefix);
    if (norm.isEmpty() || limit <= 0) return out;
    const QString low = norm.toLower();
    int count = 0;
    const auto* entries = text_detail::curatedReagents(count);
    for (int i = 0; i < count; ++i) {
        const auto& e = entries[i];
        const QString key = QString::fromLatin1(e.key);
        const QString disp = (e.display && *e.display) ? QString::fromUtf8(e.display) : key;
        if (key.toLower().startsWith(low) || disp.toLower().startsWith(low)) {
            out.append({disp, QString::fromUtf8(e.title), QString::fromLatin1(e.category)});
            if (out.size() >= limit) break;
        }
    }
    return out;
}

} // namespace ChemicalFormulaParser
