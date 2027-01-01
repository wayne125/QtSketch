// src/app/molecule/ChemicalFormulaText.cpp
#include "ChemicalFormulaText.h"
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"
#include "ElementData.h"
#include "ReactionAnalysis.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace ChemicalFormulaParser {
namespace text_detail {

constexpr int kMaxFormulaLength = 128;
constexpr int kMaxBracketDepth = 8;
constexpr int kMaxAtomTotal = 100000;

// Principal-isotope (most abundant naturally occurring stable/longest-lived nuclide) exact masses (Da),
// indexed by atomic number 1..118 (AME2020 / IUPAC).
constexpr double kPrincipalIsotopeMass[119] = {
    0.0,
    1.0078250322,   // 1  H
    4.0026032541,   // 2  He
    7.016003437,    // 3  Li
    9.01218307,     // 4  Be
    11.009305167,   // 5  B
    12.0000000000,  // 6  C
    14.0030740044,  // 7  N
    15.9949146196,  // 8  O
    18.9984031627,  // 9  F
    19.9924401762,  // 10 Ne
    22.9897692820,  // 11 Na
    23.985041697,   // 12 Mg
    26.98153841,    // 13 Al
    27.9769265346,  // 14 Si
    30.9737619984,  // 15 P
    31.9720711744,  // 16 S
    34.968852682,   // 17 Cl
    39.9623831237,  // 18 Ar
    38.9637064864,  // 19 K
    39.962590863,   // 20 Ca
    44.9559071,     // 21 Sc
    47.9479407,     // 22 Ti
    50.9439570,     // 23 V
    51.9405062,     // 24 Cr
    54.9380439,     // 25 Mn
    55.9349363,     // 26 Fe
    58.9331943,     // 27 Co
    57.9353424,     // 28 Ni
    62.9295977,     // 29 Cu
    63.9291420,     // 30 Zn
    68.9255735,     // 31 Ga
    73.9211778,     // 32 Ge
    74.9215946,     // 33 As
    79.9165218,     // 34 Se
    78.9183376,     // 35 Br
    83.9114977,     // 36 Kr
    84.9117897,     // 37 Rb
    87.9056125,     // 38 Sr
    88.9058382,     // 39 Y
    89.9046977,     // 40 Zr
    92.9063730,     // 41 Nb
    97.9054048,     // 42 Mo
    97.9072124,     // 43 Tc
    101.9043441,    // 44 Ru
    102.9054980,    // 45 Rh
    105.9034804,    // 46 Pd
    106.9050916,    // 47 Ag
    113.9033650,    // 48 Cd
    114.9038788,    // 49 In
    119.9022016,    // 50 Sn
    120.9038120,    // 51 Sb
    129.9062227,    // 52 Te
    126.9044719,    // 53 I
    131.9041551,    // 54 Xe
    132.9054520,    // 55 Cs
    137.9052470,    // 56 Ba
    138.9063563,    // 57 La
    139.9054431,    // 58 Ce
    140.9076576,    // 59 Pr
    141.9077290,    // 60 Nd
    144.9127559,    // 61 Pm
    151.9197397,    // 62 Sm
    152.9212380,    // 63 Eu
    157.9241123,    // 64 Gd
    158.9253547,    // 65 Tb
    163.9291819,    // 66 Dy
    164.9303288,    // 67 Ho
    165.9302995,    // 68 Er
    168.9342179,    // 69 Tm
    173.9388664,    // 70 Yb
    174.9407752,    // 71 Lu
    179.9465570,    // 72 Hf
    180.9479958,    // 73 Ta
    183.9509309,    // 74 W
    186.9557501,    // 75 Re
    191.9614807,    // 76 Os
    192.9629216,    // 77 Ir
    194.9647917,    // 78 Pt
    196.9665687,    // 79 Au
    201.9706434,    // 80 Hg
    204.9744278,    // 81 Tl
    207.9766525,    // 82 Pb
    208.9803991,    // 83 Bi
    208.9824308,    // 84 Po
    209.9871479,    // 85 At
    222.0175777,    // 86 Rn
    223.0197359,    // 87 Fr
    226.0254098,    // 88 Ra
    227.0277523,    // 89 Ac
    232.0380558,    // 90 Th
    231.0358842,    // 91 Pa
    238.0507884,    // 92 U
    237.0481736,    // 93 Np
    244.0642053,    // 94 Pu
    243.0613813,    // 95 Am
    247.0703541,    // 96 Cm
    247.0703073,    // 97 Bk
    251.0795886,    // 98 Cf
    252.082980,     // 99 Es
    257.0951061,    // 100 Fm
    258.0984315,    // 101 Md
    259.10103,      // 102 No
    262.10961,      // 103 Lr
    267.12179,      // 104 Rf
    268.12567,      // 105 Db
    269.12863,      // 106 Sg
    270.13336,      // 107 Bh
    269.13375,      // 108 Hs
    278.15631,      // 109 Mt
    281.16451,      // 110 Ds
    282.16912,      // 111 Rg
    285.17712,      // 112 Cn
    286.18221,      // 113 Nh
    289.19042,      // 114 Fl
    290.19598,      // 115 Mc
    293.20449,      // 116 Lv
    294.21046,      // 117 Ts
    294.21392       // 118 Og
};

constexpr double kDeuteriumMass = 2.0141017781;
constexpr double kTritiumMass = 3.0160492813;

struct MacroSpec {
    const char* token;
    const char* formula; // plain elemental sum formula (no nested macros)
    bool bracketOnly;    // e.g. "en" only recognized inside (...) or [...]
};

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

struct CuratedReagentEntry {
    const char* key;         // Normalized ASCII lookup key
    const char* display;     // Preferred formatted display (nullptr -> auto-format from key)
    const char* formula;     // Elemental sum formula (empty -> parse from key)
    const char* title;       // Human-readable chemical name
    const char* category;    // Category for autocomplete ("Catalyst", "Reagent", "Salt", "Solvent", "Ligand")
    const char* smiles2D;    // Optional 2D SMILES for "Expand to 2D Structure"
    bool preferText;         // Default to Text mode in InlineFormulaEditor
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

struct ParsedComposition {
    QMap<QString, int> counts;
    int netCharge = 0;
    int totalAtoms = 0;
    int deuteriumCount = 0;
    int tritiumCount = 0;
    double extraIsoStandardMassDelta = 0.0;
    double extraIsoMonoMassDelta = 0.0;
    bool hadBrackets = false;
    bool hadAdduct = false;
};

QString unicodeSuperscriptDigit(QChar d) {
    switch (d.unicode()) {
    case '0': return QStringLiteral("\u2070");
    case '1': return QStringLiteral("\u00B9");
    case '2': return QStringLiteral("\u00B2");
    case '3': return QStringLiteral("\u00B3");
    case '4': return QStringLiteral("\u2074");
    case '5': return QStringLiteral("\u2075");
    case '6': return QStringLiteral("\u2076");
    case '7': return QStringLiteral("\u2077");
    case '8': return QStringLiteral("\u2078");
    case '9': return QStringLiteral("\u2079");
    case '+': return QStringLiteral("\u207A");
    case '-': return QStringLiteral("\u207B");
    default: return QString(d);
    }
}

QString unicodeSubscriptDigit(QChar d) {
    if (d >= QLatin1Char('0') && d <= QLatin1Char('9')) {
        return QString(QChar(0x2080 + (d.unicode() - '0')));
    }
    return QString(d);
}

QChar superCharToAscii(QChar ch) {
    const ushort u = ch.unicode();
    if (u == 0x2070) return QLatin1Char('0');
    if (u == 0x00B9) return QLatin1Char('1');
    if (u == 0x00B2) return QLatin1Char('2');
    if (u == 0x00B3) return QLatin1Char('3');
    if (u >= 0x2074 && u <= 0x2079) return QChar('0' + (u - 0x2070));
    if (u == 0x207A) return QLatin1Char('+');
    if (u == 0x207B) return QLatin1Char('-');
    return QChar();
}

bool isSuperDigit(QChar ch) {
    const QChar a = superCharToAscii(ch);
    return a.isDigit();
}

bool isSuperSign(QChar ch) {
    const QChar a = superCharToAscii(ch);
    return a == QLatin1Char('+') || a == QLatin1Char('-');
}

// Preserves subscript-vs-superscript charge boundaries: "SO₄²⁻" -> "SO4^2-", "[Fe(CN)₆]⁴⁻" -> "[Fe(CN)6]^4-",
// "CuSO₄ · 5H₂O" -> "CuSO4.5H2O", "Fe³⁺" -> "Fe^3+".
QString normalizeTextFormulaInput(const QString& raw) {
    QString s = raw.trimmed();
    if (s.isEmpty()) return s;

    // Preserve multi-word curated catalyst names before collapsing spaces around dots.
    if (s == QLatin1String("Grubbs I") || s == QLatin1String("Grubbs II") ||
        s == QLatin1String("Hoveyda-Grubbs II")) {
        return s;
    }

    QString out;
    out.reserve(s.size() + 4);
    for (int i = 0; i < s.size();) {
        const QChar ch = s[i];
        const ushort u = ch.unicode();

        // Superscript charge run: e.g. ²⁻, ³⁺, ⁴⁻, ⁺, ⁻
        if (isSuperDigit(ch) || isSuperSign(ch)) {
            int j = i;
            QString digits;
            QChar sign;
            while (j < s.size() && isSuperDigit(s[j])) {
                digits.append(superCharToAscii(s[j]));
                ++j;
            }
            if (j < s.size() && isSuperSign(s[j])) {
                sign = superCharToAscii(s[j]);
                ++j;
                if (!digits.isEmpty()) {
                    out.append(QLatin1Char('^'));
                    out.append(digits);
                    out.append(sign);
                } else {
                    out.append(sign);
                }
                i = j;
                continue;
            }
            if (isSuperSign(ch)) {
                sign = superCharToAscii(ch);
                ++i;
                while (i < s.size() && isSuperDigit(s[i])) {
                    digits.append(superCharToAscii(s[i]));
                    ++i;
                }
                if (!digits.isEmpty()) {
                    out.append(QLatin1Char('^'));
                    out.append(digits);
                    out.append(sign);
                } else {
                    out.append(sign);
                }
                continue;
            }
        }

        if (u >= 0x2080 && u <= 0x2089) {
            out.append(QChar('0' + (u - 0x2080)));
        } else if (u == 0x00B7 || u == 0x2022 || u == 0x2219) {
            out.append(QLatin1Char('.'));
        } else if (u == 0x2212 || u == 0x2013 || u == 0x2014 || u == 0x2010) {
            out.append(QLatin1Char('-'));
        } else {
            out.append(ch);
        }
        ++i;
    }

    // Collapse optional spaces around adduct separators '.' and '*' (e.g. "CuSO4 · 5H2O" -> "CuSO4.5H2O").
    static const QRegularExpression kDotSpaces(QStringLiteral("\\s*([.*])\\s*"));
    out.replace(kDotSpaces, QStringLiteral("\\1"));
    // Normalize '*' adduct separator to '.' when not part of "Cp*".
    QString clean;
    clean.reserve(out.size());
    for (int i = 0; i < out.size(); ++i) {
        if (out[i] == QLatin1Char('*')) {
            const bool isCpStar = (i >= 2 && out[i - 2] == QLatin1Char('C') && out[i - 1] == QLatin1Char('p'));
            clean.append(isCpStar ? QLatin1Char('*') : QLatin1Char('.'));
        } else {
            clean.append(out[i]);
        }
    }
    return clean.trimmed();
}

QString normalizeHyphenatedLookup(const QString& norm) {
    if (norm == QLatin1String("n-BuLi")) return QStringLiteral("nBuLi");
    if (norm == QLatin1String("s-BuLi")) return QStringLiteral("sBuLi");
    if (norm == QLatin1String("t-BuLi")) return QStringLiteral("tBuLi");
    if (norm == QLatin1String("m-CPBA")) return QStringLiteral("mCPBA");
    if (norm == QLatin1String("p-TsOH")) return QStringLiteral("TsOH");
    if (norm == QLatin1String("p-TsOH.H2O")) return QStringLiteral("TsOH.H2O");
    if (norm == QLatin1String("p-TsCl")) return QStringLiteral("TsCl");
    if (norm == QLatin1String("n-PrMgBr")) return QStringLiteral("nPrMgBr");
    if (norm == QLatin1String("i-PrMgCl")) return QStringLiteral("iPrMgCl");
    if (norm == QLatin1String("i-PrMgBr")) return QStringLiteral("iPrMgBr");
    return norm;
}

bool isBlockedNonChemicalAcronym(const QString& norm) {
    static const QSet<QString> kBlocked = {
        QStringLiteral("TLC"), QStringLiteral("UV"), QStringLiteral("VIS"),
        QStringLiteral("SEC"), QStringLiteral("SFC"), QStringLiteral("PBS"),
        QStringLiteral("VIP"), QStringLiteral("CONC"), QStringLiteral("SAT"),
        QStringLiteral("CAT"), QStringLiteral("REF"), QStringLiteral("FIG"),
        QStringLiteral("TAB"), QStringLiteral("EQ"), QStringLiteral("EQUIV"),
        QStringLiteral("MOL"), QStringLiteral("RT"), QStringLiteral("HV"),
        QStringLiteral("XS"), QStringLiteral("AQ"), QStringLiteral("NEAT"),
        QStringLiteral("REFLUX"), QStringLiteral("PH"), QStringLiteral("pH"),
        QStringLiteral("CPK"), QStringLiteral("ACS"), QStringLiteral("RSC"),
        QStringLiteral("NMR"), QStringLiteral("MS"), QStringLiteral("IR"),
        QStringLiteral("GC"), QStringLiteral("LC"), QStringLiteral("HPLC")
    };
    return kBlocked.contains(norm) || kBlocked.contains(norm.toUpper());
}

bool isAllowedStandaloneMetalInText(const QString& sym) {
    static const QSet<QString> kLabMetals = {
        QStringLiteral("Li"), QStringLiteral("Na"), QStringLiteral("Mg"), QStringLiteral("Al"),
        QStringLiteral("Si"), QStringLiteral("Ca"), QStringLiteral("Ti"), QStringLiteral("Cr"),
        QStringLiteral("Mn"), QStringLiteral("Fe"), QStringLiteral("Co"), QStringLiteral("Ni"),
        QStringLiteral("Cu"), QStringLiteral("Zn"), QStringLiteral("Zr"), QStringLiteral("Mo"),
        QStringLiteral("Ru"), QStringLiteral("Rh"), QStringLiteral("Pd"), QStringLiteral("Ag"),
        QStringLiteral("Cd"), QStringLiteral("Sn"), QStringLiteral("Sb"), QStringLiteral("Cs"),
        QStringLiteral("Ba"), QStringLiteral("Ce"), QStringLiteral("Sm"), QStringLiteral("Ir"),
        QStringLiteral("Pt"), QStringLiteral("Au"), QStringLiteral("Hg"), QStringLiteral("Pb"),
        QStringLiteral("Os")
    };
    return kLabMetals.contains(sym);
}

bool isMetalAtomicNumber(int z) {
    if (z == 3 || z == 4 || z == 11 || z == 12 || z == 13 || z == 19 || z == 20 ||
        z == 31 || z == 37 || z == 38 || z == 49 || z == 50 || z == 55 || z == 56 ||
        z == 81 || z == 82 || z == 83 || z == 87 || z == 88) {
        return true;
    }
    if ((z >= 21 && z <= 30) || (z >= 39 && z <= 48) || (z >= 57 && z <= 80) || (z >= 89 && z <= 112)) {
        return true;
    }
    return false;
}

bool addCountsChecked(QMap<QString, int>& dst, const QMap<QString, int>& src, int mult, int& totalAtoms) {
    if (mult < 1 || mult > 999) return false;
    for (auto it = src.constBegin(); it != src.constEnd(); ++it) {
        if (it.value() <= 0) continue;
        if (it.value() > kMaxAtomTotal / mult) return false;
        const int add = it.value() * mult;
        if (dst[it.key()] > kMaxAtomTotal - add) return false;
        if (totalAtoms > kMaxAtomTotal - add) return false;
        dst[it.key()] += add;
        totalAtoms += add;
    }
    return true;
}

bool parsePlainElementalSum(const QString& s, QMap<QString, int>& outCounts) {
    int pos = 0;
    int total = 0;
    while (pos < s.size()) {
        if (!s[pos].isUpper()) return false;
        QString sym;
        if (pos + 1 < s.size() && s[pos + 1].isLower()) {
            const QString two = s.mid(pos, 2);
            if (ElementData::infoFor(two)) { sym = two; pos += 2; }
        }
        if (sym.isEmpty()) {
            const QString one = s.mid(pos, 1);
            if (ElementData::infoFor(one)) { sym = one; pos += 1; }
            else return false;
        }
        int mult = 1;
        const int numStart = pos;
        while (pos < s.size() && s[pos].isDigit()) ++pos;
        if (pos > numStart) {
            bool ok = false;
            mult = s.mid(numStart, pos - numStart).toInt(&ok);
            if (!ok || mult < 1 || mult > 999) return false;
        }
        if (outCounts[sym] > kMaxAtomTotal - mult || total > kMaxAtomTotal - mult) return false;
        outCounts[sym] += mult;
        total += mult;
    }
    return !outCounts.isEmpty();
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

bool looksLikeTrivalentLanthanideOrActinidePrefix(const QString& s, int afterPos) {
    const QString rest = s.mid(afterPos);
    return rest == QLatin1String("Cl3") || rest == QLatin1String("Br3") ||
           rest == QLatin1String("F3") || rest == QLatin1String("I3") ||
           rest == QLatin1String("2O3") || rest == QLatin1String("(NO3)3") ||
           rest == QLatin1String("(OTf)3") || rest == QLatin1String("(OAc)3") ||
           rest == QLatin1String("2(SO4)3");
}

bool parseSegmentBodyRec(const QString& s, int& pos, int depth, QChar expectedClose, ParsedComposition& out) {
    if (depth > kMaxBracketDepth) return false;
    bool parsedAny = false;

    while (pos < s.size()) {
        const QChar ch = s[pos];
        if (expectedClose != QChar() && ch == expectedClose) {
            return parsedAny;
        }
        if (ch == QLatin1Char(')') || ch == QLatin1Char(']')) {
            return false;
        }

        // Bracketed isotope atom: [13C], [2H], [15N], [18O], optionally followed by digit count.
        if (ch == QLatin1Char('[')) {
            int j = pos + 1;
            int numStart = j;
            while (j < s.size() && s[j].isDigit()) ++j;
            if (j > numStart && j < s.size() && s[j].isUpper()) {
                bool isoOk = false;
                const int massNum = s.mid(numStart, j - numStart).toInt(&isoOk);
                QString sym;
                if (j + 1 < s.size() && s[j + 1].isLower() && ElementData::infoFor(s.mid(j, 2))) {
                    sym = s.mid(j, 2);
                    j += 2;
                } else if (ElementData::infoFor(s.mid(j, 1))) {
                    sym = s.mid(j, 1);
                    j += 1;
                }
                if (isoOk && massNum > 0 && massNum <= 300 && !sym.isEmpty() && j < s.size() && s[j] == QLatin1Char(']')) {
                    pos = j + 1;
                    int mult = 1;
                    const int mStart = pos;
                    while (pos < s.size() && s[pos].isDigit()) ++pos;
                    if (pos > mStart) {
                        bool ok = false;
                        mult = s.mid(mStart, pos - mStart).toInt(&ok);
                        if (!ok || mult < 1 || mult > 999) return false;
                    }
                    const auto* eInfo = ElementData::infoFor(sym);
                    if (!eInfo) return false;
                    QMap<QString, int> single;
                    single.insert(sym, 1);
                    if (!addCountsChecked(out.counts, single, mult, out.totalAtoms)) return false;
                    const double stdM = eInfo->mass;
                    const double monoM = (eInfo->number >= 1 && eInfo->number <= 118) ? kPrincipalIsotopeMass[eInfo->number] : stdM;
                    const double isoMass = (sym == QLatin1String("H") && massNum == 2) ? kDeuteriumMass
                                         : (sym == QLatin1String("H") && massNum == 3) ? kTritiumMass
                                         : static_cast<double>(massNum);
                    out.extraIsoStandardMassDelta += (isoMass - stdM) * mult;
                    out.extraIsoMonoMassDelta += (isoMass - monoM) * mult;
                    out.hadBrackets = true;
                    parsedAny = true;
                    continue;
                }
            }
        }

        // Group (...) or [...]
        if (ch == QLatin1Char('(') || ch == QLatin1Char('[')) {
            const QChar closeCh = (ch == QLatin1Char('(')) ? QLatin1Char(')') : QLatin1Char(']');
            ++pos;
            ParsedComposition inner;
            if (!parseSegmentBodyRec(s, pos, depth + 1, closeCh, inner) ||
                pos >= s.size() || s[pos] != closeCh) {
                return false;
            }
            ++pos;
            int mult = 1;
            const int numStart = pos;
            while (pos < s.size() && s[pos].isDigit()) ++pos;
            if (pos > numStart) {
                bool ok = false;
                mult = s.mid(numStart, pos - numStart).toInt(&ok);
                if (!ok || mult < 1 || mult > 999) return false;
            }
            if (!addCountsChecked(out.counts, inner.counts, mult, out.totalAtoms)) return false;
            out.deuteriumCount += inner.deuteriumCount * mult;
            out.tritiumCount += inner.tritiumCount * mult;
            out.extraIsoStandardMassDelta += inner.extraIsoStandardMassDelta * mult;
            out.extraIsoMonoMassDelta += inner.extraIsoMonoMassDelta * mult;
            out.hadBrackets = true;
            parsedAny = true;
            continue;
        }

        // Hyphenated alkyl prefixes like n-Bu, s-Bu, t-Bu, i-Pr, n-Pr inside formulas (e.g. "n-Bu3SnH").
        if ((ch == QLatin1Char('n') || ch == QLatin1Char('s') || ch == QLatin1Char('t') || ch == QLatin1Char('i')) &&
            pos + 1 < s.size() && s[pos + 1] == QLatin1Char('-')) {
            const QString cand = QString(ch) + s.mid(pos + 2, 2);
            const char* macroFormula = nullptr;
            if (cand == QLatin1String("nBu") || cand == QLatin1String("sBu") ||
                cand == QLatin1String("tBu") || cand == QLatin1String("iBu")) {
                macroFormula = "C4H9";
            } else if (cand == QLatin1String("nPr") || cand == QLatin1String("iPr")) {
                macroFormula = "C3H7";
            }
            if (macroFormula) {
                pos += 4;
                int mult = 1;
                const int numStart = pos;
                while (pos < s.size() && s[pos].isDigit()) ++pos;
                if (pos > numStart) {
                    bool ok = false;
                    mult = s.mid(numStart, pos - numStart).toInt(&ok);
                    if (!ok || mult < 1 || mult > 999) return false;
                }
                QMap<QString, int> mc;
                parsePlainElementalSum(QString::fromLatin1(macroFormula), mc);
                if (!addCountsChecked(out.counts, mc, mult, out.totalAtoms)) return false;
                parsedAny = true;
                continue;
            }
        }

        // Special disambiguation for "Ac" (Acetyl vs Actinium) and "Pr" (Propyl vs Praseodymium)
        if (s.mid(pos, 2) == QLatin1String("Ac") &&
            !(depth == 0 && pos == 0 && looksLikeTrivalentLanthanideOrActinidePrefix(s, pos + 2))) {
            pos += 2;
            int mult = 1;
            const int numStart = pos;
            while (pos < s.size() && s[pos].isDigit()) ++pos;
            if (pos > numStart) {
                bool ok = false;
                mult = s.mid(numStart, pos - numStart).toInt(&ok);
                if (!ok || mult < 1 || mult > 999) return false;
            }
            QMap<QString, int> mc;
            parsePlainElementalSum(QStringLiteral("C2H3O"), mc);
            if (!addCountsChecked(out.counts, mc, mult, out.totalAtoms)) return false;
            parsedAny = true;
            continue;
        }
        if (s.mid(pos, 2) == QLatin1String("Pr") &&
            !(depth == 0 && pos == 0 && looksLikeTrivalentLanthanideOrActinidePrefix(s, pos + 2))) {
            pos += 2;
            int mult = 1;
            const int numStart = pos;
            while (pos < s.size() && s[pos].isDigit()) ++pos;
            if (pos > numStart) {
                bool ok = false;
                mult = s.mid(numStart, pos - numStart).toInt(&ok);
                if (!ok || mult < 1 || mult > 999) return false;
            }
            QMap<QString, int> mc;
            parsePlainElementalSum(QStringLiteral("C3H7"), mc);
            if (!addCountsChecked(out.counts, mc, mult, out.totalAtoms)) return false;
            parsedAny = true;
            continue;
        }

        // Longest-prefix match against ligand / functional-group macros
        bool matchedMacro = false;
        for (const auto& m : kLigandMacros) {
            if (m.bracketOnly && depth == 0) continue;
            const QString tok = QString::fromLatin1(m.token);
            if (s.mid(pos, tok.size()) != tok) continue;
            // Guard against matching a lowercase macro prefix inside a longer lowercase word
            // (e.g. "py" inside "pyridine", or "en" inside "ethanol").
            const int endPos = pos + tok.size();
            if (endPos < s.size() && s[endPos].isLower()) {
                // Only allow a lowercase char right after a macro if another lowercase-starting macro starts there
                // (e.g. none in practice — next token after a ligand is uppercase, digit, bracket, or end).
                continue;
            }
            pos = endPos;
            int mult = 1;
            const int numStart = pos;
            while (pos < s.size() && s[pos].isDigit()) ++pos;
            if (pos > numStart) {
                bool ok = false;
                mult = s.mid(numStart, pos - numStart).toInt(&ok);
                if (!ok || mult < 1 || mult > 999) return false;
            }
            QMap<QString, int> mc;
            if (!parsePlainElementalSum(QString::fromLatin1(m.formula), mc)) return false;
            if (!addCountsChecked(out.counts, mc, mult, out.totalAtoms)) return false;
            parsedAny = true;
            matchedMacro = true;
            break;
        }
        if (matchedMacro) continue;

        // Element symbol (2-letter first, then 1-letter or D/T)
        if (!ch.isUpper()) return false;
        QString sym;
        bool isD = false;
        bool isT = false;
        if (pos + 1 < s.size() && s[pos + 1].isLower()) {
            const QString two = s.mid(pos, 2);
            if (ElementData::infoFor(two)) {
                sym = two;
                pos += 2;
            }
        }
        if (sym.isEmpty()) {
            const QString one = s.mid(pos, 1);
            if (one == QLatin1String("D")) {
                sym = QStringLiteral("H");
                isD = true;
                pos += 1;
            } else if (one == QLatin1String("T")) {
                sym = QStringLiteral("H");
                isT = true;
                pos += 1;
            } else if (ElementData::infoFor(one)) {
                sym = one;
                pos += 1;
            } else {
                return false;
            }
        }
        int mult = 1;
        const int numStart = pos;
        while (pos < s.size() && s[pos].isDigit()) ++pos;
        if (pos > numStart) {
            bool ok = false;
            mult = s.mid(numStart, pos - numStart).toInt(&ok);
            if (!ok || mult < 1 || mult > 999) return false;
        }
        QMap<QString, int> elem;
        elem.insert(sym, 1);
        if (!addCountsChecked(out.counts, elem, mult, out.totalAtoms)) return false;
        if (isD) out.deuteriumCount += mult;
        if (isT) out.tritiumCount += mult;
        parsedAny = true;
    }

    return (expectedClose == QChar()) && parsedAny;
}

// Extracts optional trailing formal charge from one adduct segment (e.g. "SO4^2-", "[Fe(CN)6]4-", "Fe3+", "NH4+").
// Returns body without charge suffix and populates outCharge.
bool splitTrailingCharge(const QString& seg, QString& bodyOut, int& chargeOut) {
    bodyOut = seg;
    chargeOut = 0;
    if (seg.isEmpty()) return false;

    // 1. Explicit caret charge: "^2-", "^3+", "^+", "^-", "^-2", "^+2"
    static const QRegularExpression kCaretCharge(QStringLiteral("^(.*)\\^(?:([0-9]{1,2})([+-])|([+-])([0-9]{0,2}))$"));
    const QRegularExpressionMatch cm = kCaretCharge.match(seg);
    if (cm.hasMatch()) {
        bodyOut = cm.captured(1);
        if (!cm.captured(3).isEmpty()) {
            const int mag = cm.captured(2).toInt();
            if (mag <= 0 || mag > 12) return false;
            chargeOut = (cm.captured(3) == QLatin1String("-")) ? -mag : mag;
        } else {
            const int mag = cm.captured(5).isEmpty() ? 1 : cm.captured(5).toInt();
            if (mag <= 0 || mag > 12) return false;
            chargeOut = (cm.captured(4) == QLatin1String("-")) ? -mag : mag;
        }
        return !bodyOut.isEmpty();
    }

    const QChar last = seg.back();
    if (last != QLatin1Char('+') && last != QLatin1Char('-')) {
        return true;
    }
    const int sign = (last == QLatin1Char('-')) ? -1 : 1;

    // 2. Bracketed complex ion: "[Fe(CN)6]4-", "[Cu(NH3)4]2+", "[NH4]+"
    static const QRegularExpression kBracketIon(QStringLiteral("^(\\[.*\\])([0-9]{1,2})?([+-])$"));
    const QRegularExpressionMatch bm = kBracketIon.match(seg);
    if (bm.hasMatch()) {
        bodyOut = bm.captured(1);
        const int mag = bm.captured(2).isEmpty() ? 1 : bm.captured(2).toInt();
        if (mag <= 0 || mag > 12) return false;
        chargeOut = sign * mag;
        return true;
    }

    // 3. Single-element multivalent ion: "Fe3+", "Cu2+", "Ca2+", "Al3+", "O2-"
    static const QRegularExpression kSingleAtomIon(QStringLiteral("^([A-Z][a-z]?)([1-9])([+-])$"));
    const QRegularExpressionMatch sm = kSingleAtomIon.match(seg);
    if (sm.hasMatch() && ElementData::infoFor(sm.captured(1))) {
        bodyOut = sm.captured(1);
        chargeOut = sign * sm.captured(2).toInt();
        return true;
    }

    // 4. General univalent trailing sign: "NH4+", "BF4-", "PF6-", "OH-", "OAc-", "OTf-"
    bodyOut = seg.left(seg.size() - 1);
    chargeOut = sign;
    return !bodyOut.isEmpty();
}

QStringList splitTopLevelAdducts(const QString& norm) {
    QStringList parts;
    int depth = 0;
    int start = 0;
    for (int i = 0; i < norm.size(); ++i) {
        const QChar c = norm[i];
        if (c == QLatin1Char('(') || c == QLatin1Char('[')) ++depth;
        else if (c == QLatin1Char(')') || c == QLatin1Char(']')) --depth;
        else if (c == QLatin1Char('.') && depth == 0) {
            parts.append(norm.mid(start, i - start));
            start = i + 1;
        }
    }
    parts.append(norm.mid(start));
    return parts;
}

QString formatSegmentDisplay(const QString& seg, bool isAdductTail) {
    // Check explicit curated display on segment first
    if (const auto* entry = curatedReagentMap().value(normalizeHyphenatedLookup(seg), nullptr)) {
        if (entry->display && *entry->display) {
            return QString::fromUtf8(entry->display);
        }
    }

    // Extract leading stoichiometric multiplier on adduct tail (e.g. "5H2O" -> prefix "5", rest "H2O")
    QString leadMult;
    QString work = seg;
    if (isAdductTail) {
        int i = 0;
        while (i < work.size() && work[i].isDigit()) ++i;
        if (i > 0 && i < work.size()) {
            leadMult = work.left(i);
            work = work.mid(i);
        }
    }

    // Extract trailing charge for superscript formatting
    QString body;
    int charge = 0;
    splitTrailingCharge(work, body, charge);

    // Format body digits: digits after letters, ')', ']', or '*' become Unicode subscripts,
    // while digits inside leading isotope brackets "[13C]" become superscripts.
    QString formattedBody;
    formattedBody.reserve(body.size() * 2);
    for (int i = 0; i < body.size(); ++i) {
        const QChar ch = body[i];
        if (ch.isDigit()) {
            const bool insideLeadingIso = (i > 0 && body[i - 1] == QLatin1Char('['));
            const bool afterSubTrigger = (i > 0 && (body[i - 1].isLetter() ||
                                                    body[i - 1] == QLatin1Char(')') ||
                                                    body[i - 1] == QLatin1Char(']') ||
                                                    body[i - 1] == QLatin1Char('*')));
            // Continuation of a subscript run
            const bool afterSubDigit = (i > 0 && body[i - 1].isDigit() &&
                                        !formattedBody.isEmpty() &&
                                        formattedBody.back().unicode() >= 0x2080 &&
                                        formattedBody.back().unicode() <= 0x2089);
            if (!insideLeadingIso && (afterSubTrigger || afterSubDigit)) {
                formattedBody.append(unicodeSubscriptDigit(ch));
            } else {
                formattedBody.append(ch);
            }
        } else {
            formattedBody.append(ch);
        }
    }

    QString chargeStr;
    if (charge != 0) {
        const int mag = std::abs(charge);
        if (mag > 1) {
            const QString magStr = QString::number(mag);
            for (QChar d : magStr) chargeStr.append(unicodeSuperscriptDigit(d));
        }
        chargeStr.append(charge > 0 ? QStringLiteral("\u207A") : QStringLiteral("\u207B"));
    }

    return leadMult + formattedBody + chargeStr;
}

QString formatFormulaDisplay(const QString& norm) {
    if (const auto* entry = curatedReagentMap().value(normalizeHyphenatedLookup(norm), nullptr)) {
        if (entry->display && *entry->display) {
            return QString::fromUtf8(entry->display);
        }
    }
    const QStringList parts = splitTopLevelAdducts(norm);
    QStringList formatted;
    formatted.reserve(parts.size());
    for (int i = 0; i < parts.size(); ++i) {
        formatted.append(formatSegmentDisplay(parts[i], i > 0));
    }
    return formatted.join(QStringLiteral("\u00B7"));
}

void computeMassesAndFlags(TextFormulaIdentity& out, const ParsedComposition& comp, const TemplateLibrary* lib) {
    out.counts = comp.counts;
    out.netCharge = comp.netCharge;
    out.totalAtoms = comp.totalAtoms;
    out.hillFormula = ReactionAnalysis::formatHillFormula(comp.counts);

    double mw = comp.extraIsoStandardMassDelta;
    double mono = comp.extraIsoMonoMassDelta;
    int heavy = 0;
    bool hasMetal = false;

    for (auto it = comp.counts.constBegin(); it != comp.counts.constEnd(); ++it) {
        const QString& sym = it.key();
        const int cnt = it.value();
        if (cnt <= 0) continue;
        const auto* info = ElementData::infoFor(sym);
        if (!info) continue;
        if (sym != QLatin1String("H")) heavy += cnt;
        if (isMetalAtomicNumber(info->number)) hasMetal = true;
        mw += info->mass * static_cast<double>(cnt);
        const double pMass = (info->number >= 1 && info->number <= 118)
            ? kPrincipalIsotopeMass[info->number]
            : info->mass;
        mono += pMass * static_cast<double>(cnt);
    }

    if (comp.deuteriumCount > 0) {
        const auto* hInfo = ElementData::infoFor(QStringLiteral("H"));
        const double hStd = hInfo ? hInfo->mass : 1.008;
        mw += (kDeuteriumMass - hStd) * comp.deuteriumCount;
        mono += (kDeuteriumMass - kPrincipalIsotopeMass[1]) * comp.deuteriumCount;
    }
    if (comp.tritiumCount > 0) {
        const auto* hInfo = ElementData::infoFor(QStringLiteral("H"));
        const double hStd = hInfo ? hInfo->mass : 1.008;
        mw += (kTritiumMass - hStd) * comp.tritiumCount;
        mono += (kTritiumMass - kPrincipalIsotopeMass[1]) * comp.tritiumCount;
    }

    out.heavyAtoms = heavy;
    out.molecularWeight = std::max(0.0, mw);
    out.monoisotopicMass = std::max(0.0, mono);

    if (!out.smiles2D.isEmpty()) {
        out.canExpand2D = true;
    } else if (!comp.hadAdduct) {
        const FormulaResolution standalone = resolveStandalone(out.rawNormalized, lib);
        out.canExpand2D = standalone.isValid();
    } else {
        out.canExpand2D = false;
    }

    if (!out.canExpand2D || hasMetal || comp.hadAdduct || comp.hadBrackets || comp.netCharge != 0 ||
        out.smiles2D.contains(QLatin1Char('.'))) {
        out.preferTextMode = true;
    }
}

bool parseFullAdductFormula(const QString& norm, ParsedComposition& out) {
    const QStringList parts = splitTopLevelAdducts(norm);
    if (parts.isEmpty() || parts.size() > 6) return false;
    out.hadAdduct = (parts.size() > 1);

    for (int i = 0; i < parts.size(); ++i) {
        QString seg = parts[i].trimmed();
        if (seg.isEmpty()) return false;

        int segMult = 1;
        if (i > 0) {
            int k = 0;
            while (k < seg.size() && seg[k].isDigit()) ++k;
            if (k > 0) {
                bool ok = false;
                segMult = seg.left(k).toInt(&ok);
                if (!ok || segMult < 1 || segMult > 99) return false;
                seg = seg.mid(k);
                if (seg.isEmpty()) return false;
            }
        } else if (seg[0].isDigit()) {
            // Reject leading bare multipliers on first segment (guards against "298K", "77K", "4A").
            return false;
        }

        // Check if this adduct segment itself is a curated reagent (e.g. "EDCI" in "EDCI.HCl", "THF" in "BH3.THF").
        if (const auto* entry = curatedReagentMap().value(normalizeHyphenatedLookup(seg), nullptr)) {
            if (entry->formula && *entry->formula) {
                QMap<QString, int> mc;
                if (!parsePlainElementalSum(QString::fromLatin1(entry->formula), mc)) return false;
                if (!addCountsChecked(out.counts, mc, segMult, out.totalAtoms)) return false;
                continue;
            }
        }

        QString body;
        int charge = 0;
        if (!splitTrailingCharge(seg, body, charge)) return false;

        ParsedComposition segComp;
        int pos = 0;
        if (!parseSegmentBodyRec(body, pos, 0, QChar(), segComp) || pos != body.size() || segComp.counts.isEmpty()) {
            return false;
        }
        if (!addCountsChecked(out.counts, segComp.counts, segMult, out.totalAtoms)) return false;
        out.netCharge += charge * segMult;
        out.deuteriumCount += segComp.deuteriumCount * segMult;
        out.tritiumCount += segComp.tritiumCount * segMult;
        out.extraIsoStandardMassDelta += segComp.extraIsoStandardMassDelta * segMult;
        out.extraIsoMonoMassDelta += segComp.extraIsoMonoMassDelta * segMult;
        out.hadBrackets = out.hadBrackets || segComp.hadBrackets;
    }
    return !out.counts.isEmpty();
}

} // namespace text_detail

TextFormulaIdentity identifyTextFormula(const QString& rawText,
                                        const TemplateLibrary* lib,
                                        bool strictTextAnnotationMode) {
    TextFormulaIdentity out;
    if (rawText.contains(QLatin1Char('\n')) || rawText.contains(QLatin1Char('\r'))) return out;

    const QString norm = text_detail::normalizeTextFormulaInput(rawText);
    if (norm.isEmpty() || norm.size() > text_detail::kMaxFormulaLength) return out;
    if (text_detail::isBlockedNonChemicalAcronym(norm)) return out;

    const QString lookupKey = text_detail::normalizeHyphenatedLookup(norm);

    // 1. Check curated reagent/organometallic/salt dictionary first (handles THF, NBS, NIS, BINAP, Grubbs II, Pd/C, etc.)
    if (const auto* curated = text_detail::curatedReagentMap().value(lookupKey, nullptr)) {
        text_detail::ParsedComposition comp;
        bool parsed = false;
        if (curated->formula && *curated->formula) {
            QMap<QString, int> fc;
            if (text_detail::parsePlainElementalSum(QString::fromLatin1(curated->formula), fc)) {
                parsed = text_detail::addCountsChecked(comp.counts, fc, 1, comp.totalAtoms);
            }
        } else {
            parsed = text_detail::parseFullAdductFormula(lookupKey, comp);
        }
        if (parsed && !comp.counts.isEmpty()) {
            out.valid = true;
            out.rawNormalized = norm;
            out.formattedDisplay = (curated->display && *curated->display)
                ? QString::fromUtf8(curated->display)
                : text_detail::formatFormulaDisplay(norm);
            out.title = curated->title ? QString::fromUtf8(curated->title) : QString();
            out.smiles2D = (curated->smiles2D && *curated->smiles2D) ? QString::fromLatin1(curated->smiles2D) : QString();
            out.preferTextMode = curated->preferText;
            text_detail::computeMassesAndFlags(out, comp, lib);
            return out;
        }
    }

    // Reject internal spaces for general grammar (curated multi-word entries already matched above).
    for (QChar ch : norm) {
        if (ch.isSpace()) return out;
    }

    // 2. Check existing standalone inorganic table for human-readable titles (K2CO3, NaHCO3, H2SO4, KOtBu, etc.)
    QString knownTitle;
    QString knownSmiles;
    if (const auto* inorg = detail::findStandaloneInorganic(lookupKey)) {
        knownTitle = QString::fromLatin1(inorg->title);
        if (inorg->smiles && *inorg->smiles) knownSmiles = QString::fromLatin1(inorg->smiles);
    }

    // 3. Parse full inorganic + organometallic + hydrate/adduct grammar
    text_detail::ParsedComposition comp;
    if (!text_detail::parseFullAdductFormula(norm, comp)) {
        return out;
    }

    // Strict guard for canvas text annotations: reject bare single uncharged non-metal elements
    // (e.g. compound labels "A", "B", "C", "I", "N", "V", "W", "Y" and words "In", "As", "No", "At", "Am", "He", "Be").
    if (strictTextAnnotationMode &&
        comp.totalAtoms == 1 &&
        comp.netCharge == 0 &&
        comp.deuteriumCount == 0 &&
        comp.tritiumCount == 0 &&
        std::abs(comp.extraIsoStandardMassDelta) < 1e-9 &&
        !comp.hadBrackets &&
        comp.counts.size() == 1) {
        const QString onlySym = comp.counts.constBegin().key();
        if (!text_detail::isAllowedStandaloneMetalInText(onlySym)) {
            return out;
        }
    }

    out.valid = true;
    out.rawNormalized = norm;
    out.formattedDisplay = text_detail::formatFormulaDisplay(norm);
    out.title = knownTitle;
    out.smiles2D = knownSmiles;
    out.preferTextMode = false;
    text_detail::computeMassesAndFlags(out, comp, lib);
    return out;
}

QList<TextFormulaIdentity> extractConditionFormulas(const QString& conditionText,
                                                    const TemplateLibrary* lib) {
    QList<TextFormulaIdentity> results;
    if (conditionText.trimmed().isEmpty()) return results;

    static const QRegularExpression kStepPrefix(QStringLiteral("^\\s*(?:[0-9]+[.)]|i{1,3}[.)])\\s+"));
    static const QRegularExpression kTrailingQty(
        QStringLiteral("\\s*\\([^()]*?(?:mol%|wt%|equiv\\.?|eq\\.?|cat\\.?|excess|xs|M|N|aq\\.?|neat|sat\\.?)[^()]*\\)\\s*$"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kTrailingBareQty(
        QStringLiteral("\\s+(?:[0-9]*\\.?[0-9]+\\s*(?:mol%|wt%|equiv\\.?|eq\\.?|M|N|h|hr|hrs|min|d|°C|K)|cat\\.?|aq\\.?|excess|xs)\\s*$"),
        QRegularExpression::CaseInsensitiveOption);

    const QStringList lines = conditionText.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
    for (QString line : lines) {
        line = line.trimmed();
        line.remove(kStepPrefix);
        // Split top-level by ',', ';', or ' / ' (keeping "Pd/C" and "Pt/C" intact when no spaces surround '/')
        QStringList rawTokens;
        int depth = 0;
        int start = 0;
        for (int i = 0; i < line.size(); ++i) {
            const QChar c = line[i];
            if (c == QLatin1Char('(') || c == QLatin1Char('[')) ++depth;
            else if (c == QLatin1Char(')') || c == QLatin1Char(']')) --depth;
            else if (depth == 0) {
                const bool isSep = (c == QLatin1Char(',') || c == QLatin1Char(';')) ||
                                   (c == QLatin1Char('/') &&
                                    line.mid(start, line.size() - start).trimmed() != QLatin1String("Pd/C") &&
                                    line.mid(start, line.size() - start).trimmed() != QLatin1String("Pt/C"));
                if (isSep) {
                    // Check specifically if token around '/' is Pd/C or Pt/C
                    if (c == QLatin1Char('/')) {
                        const QString around = line.mid(start, i - start + 2).trimmed();
                        if (around.startsWith(QLatin1String("Pd/C")) || around.startsWith(QLatin1String("Pt/C"))) {
                            continue;
                        }
                    }
                    rawTokens.append(line.mid(start, i - start));
                    start = i + 1;
                }
            }
        }
        rawTokens.append(line.mid(start));

        for (QString tok : rawTokens) {
            tok = tok.trimmed();
            tok.remove(kStepPrefix);
            tok.remove(kTrailingQty);
            tok.remove(kTrailingBareQty);
            tok = tok.trimmed();
            if (tok.isEmpty()) continue;

            const TextFormulaIdentity id = identifyTextFormula(tok, lib, /*strictTextAnnotationMode=*/true);
            if (id.valid) {
                results.append(id);
            }
        }
    }
    return results;
}

QList<StandaloneReagentSuggestion> suggestCuratedReagents(const QString& prefix, int limit) {
    QList<StandaloneReagentSuggestion> out;
    const QString norm = text_detail::normalizeTextFormulaInput(prefix);
    if (norm.isEmpty() || limit <= 0) return out;
    const QString low = norm.toLower();
    for (const auto& e : text_detail::kCuratedReagents) {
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
