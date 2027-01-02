// src/app/NameToStructure.cpp
#include "NameToStructure.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

struct RawDictEntry {
    const char* name;
    const char* smiles;
};

// Curated offline dictionary of high-frequency drugs, common organic trivial names,
// solvents, bases, acids, protecting groups, coupling reagents, amino acids,
// nucleobases, and core aromatic/aliphatic heterocycles.
// Systematic alkanes (e.g. heptane, nonane) are intentionally omitted so Tier 2
// (indigoNameToStructure) is exercised for simple systematic names.
constexpr RawDictEntry kOfflineEntries[] = {
    // Drugs / bioactives & IUPAC synonyms
    {"aspirin", "CC(=O)Oc1ccccc1C(=O)O"},
    {"acetylsalicylic acid", "CC(=O)Oc1ccccc1C(=O)O"},
    {"2-(acetyloxy)benzoic acid", "CC(=O)Oc1ccccc1C(=O)O"},
    {"2-acetoxybenzoic acid", "CC(=O)Oc1ccccc1C(=O)O"},
    {"salicylic acid", "OC(=O)c1ccccc1O"},
    {"2-hydroxybenzoic acid", "OC(=O)c1ccccc1O"},
    {"paracetamol", "CC(=O)Nc1ccc(O)cc1"},
    {"acetaminophen", "CC(=O)Nc1ccc(O)cc1"},
    {"n-(4-hydroxyphenyl)acetamide", "CC(=O)Nc1ccc(O)cc1"},
    {"ibuprofen", "CC(C)Cc1ccc(C(C)C(=O)O)cc1"},
    {"naproxen", "COc1ccc2cc([C@H](C)C(=O)O)ccc2c1"},
    {"caffeine", "Cn1cnc2c1c(=O)n(C)c(=O)n2C"},
    {"theobromine", "Cn1cnc2c1c(=O)[nH]c(=O)n2C"},
    {"theophylline", "Cn1c(=O)c2[nH]cnc2n(C)c1=O"},
    {"nicotine", "CN1CCC[C@H]1c1cccnc1"},
    {"penicillin g", "CC1(C)S[C@@H]2[C@H](NC(=O)Cc3ccccc3)C(=O)N2[C@H]1C(=O)O"},
    {"benzylpenicillin", "CC1(C)S[C@@H]2[C@H](NC(=O)Cc3ccccc3)C(=O)N2[C@H]1C(=O)O"},
    {"amoxicillin", "CC1(C)S[C@@H]2[C@H](NC(=O)[C@H](N)c3ccc(O)cc3)C(=O)N2[C@H]1C(=O)O"},
    {"metformin", "CN(C)C(=N)NC(=N)N"},
    {"lidocaine", "CCN(CC)CC(=O)Nc1c(C)cccc1C"},
    {"dopamine", "NCCc1ccc(O)c(O)c1"},
    {"serotonin", "NCCc1c[nH]c2ccc(O)cc12"},
    {"adrenaline", "CNC[C@H](O)c1ccc(O)c(O)c1"},
    {"epinephrine", "CNC[C@H](O)c1ccc(O)c(O)c1"},
    {"histamine", "NCCc1c[nH]cn1"},
    {"melatonin", "COc1ccc2[nH]cc(CCNC(C)=O)c2c1"},
    {"warfarin", "CC(=O)CC(c1ccccc1)c1c(O)c2ccccc2oc1=O"},
    {"fluoxetine", "CNCCC(Oc1ccc(C(F)(F)F)cc1)c1ccccc1"},
    {"diazepam", "CN1C(=O)CN=C(c2ccccc2)c2cc(Cl)ccc21"},
    {"omeprazole", "COc1ccc2[nH]c(S(=O)Cc3ncc(C)c(OC)c3C)nc2c1"},
    {"isoniazid", "NNC(=O)c1ccncc1"},
    {"sulfanilamide", "Nc1ccc(S(N)(=O)=O)cc1"},
    {"cholesterol", "CC(C)CCC[C@@H](C)[C@H]1CC[C@H]2[C@@H]3CC=C4C[C@@H](O)CC[C@]4(C)[C@H]3CC[C@@]12C"},
    {"testosterone", "C[C@]12CC[C@H]3[C@@H](CCC4=CC(=O)CC[C@@]43C)[C@@H]1CC[C@@H]2O"},
    {"estradiol", "C[C@]12CC[C@H]3c4ccc(O)cc4CC[C@H]3[C@@H]1CC[C@@H]2O"},

    // Solvents & lab abbreviations
    {"water", "O"},
    {"d2o", "[2H]O[2H]"},
    {"heavy water", "[2H]O[2H]"},
    {"thf", "C1CCOC1"},
    {"tetrahydrofuran", "C1CCOC1"},
    {"2-methyltetrahydrofuran", "CC1CCCO1"},
    {"2-methf", "CC1CCCO1"},
    {"1,4-dioxane", "C1COCCO1"},
    {"dioxane", "C1COCCO1"},
    {"diethyl ether", "CCOCC"},
    {"ether", "CCOCC"},
    {"et2o", "CCOCC"},
    {"mtbe", "COC(C)(C)C"},
    {"tert-butyl methyl ether", "COC(C)(C)C"},
    {"dme", "COCCOC"},
    {"1,2-dimethoxyethane", "COCCOC"},
    {"dcm", "ClCCl"},
    {"dichloromethane", "ClCCl"},
    {"methylene chloride", "ClCCl"},
    {"chloroform", "ClC(Cl)Cl"},
    {"chcl3", "ClC(Cl)Cl"},
    {"carbon tetrachloride", "ClC(Cl)(Cl)Cl"},
    {"ccl4", "ClC(Cl)(Cl)Cl"},
    {"dce", "ClCCCl"},
    {"1,2-dichloroethane", "ClCCCl"},
    {"dmf", "CN(C)C=O"},
    {"n,n-dimethylformamide", "CN(C)C=O"},
    {"dma", "CC(=O)N(C)C"},
    {"dmac", "CC(=O)N(C)C"},
    {"n,n-dimethylacetamide", "CC(=O)N(C)C"},
    {"nmp", "CN1CCCC1=O"},
    {"n-methyl-2-pyrrolidone", "CN1CCCC1=O"},
    {"dmso", "CS(C)=O"},
    {"dimethyl sulfoxide", "CS(C)=O"},
    {"mecn", "CC#N"},
    {"acn", "CC#N"},
    {"acetonitrile", "CC#N"},
    {"etoac", "CCOC(C)=O"},
    {"etac", "CCOC(C)=O"},
    {"ethyl acetate", "CCOC(C)=O"},
    {"meoh", "CO"},
    {"methanol", "CO"},
    {"etoh", "CCO"},
    {"ethanol", "CCO"},
    {"ipoh", "CC(C)O"},
    {"ipa", "CC(C)O"},
    {"isopropanol", "CC(C)O"},
    {"propan-2-ol", "CC(C)O"},
    {"tbuoh", "CC(C)(C)O"},
    {"tert-butanol", "CC(C)(C)O"},
    {"t-butanol", "CC(C)(C)O"},
    {"acetone", "CC(C)=O"},
    {"mek", "CCC(C)=O"},
    {"2-butanone", "CCC(C)=O"},
    {"toluene", "Cc1ccccc1"},
    {"o-xylene", "Cc1ccccc1C"},
    {"m-xylene", "Cc1cccc(C)c1"},
    {"p-xylene", "Cc1ccc(C)cc1"},
    {"anisole", "COc1ccccc1"},
    {"chlorobenzene", "Clc1ccccc1"},
    {"nitromethane", "C[N+](=O)[O-]"},
    {"ethylene glycol", "OCCO"},
    {"glycerol", "OCC(O)CO"},
    {"cyclohexane", "C1CCCCC1"},

    // Reagents, bases, acids, protecting & coupling agents
    {"tea", "CCN(CC)CC"},
    {"et3n", "CCN(CC)CC"},
    {"triethylamine", "CCN(CC)CC"},
    {"dipea", "CCN(C(C)C)C(C)C"},
    {"hunig's base", "CCN(C(C)C)C(C)C"},
    {"n,n-diisopropylethylamine", "CCN(C(C)C)C(C)C"},
    {"dbu", "C1CCC2=NCCCN2CC1"},
    {"dabco", "C1CN2CCN1CC2"},
    {"dmap", "CN(C)c1ccncc1"},
    {"4-dimethylaminopyridine", "CN(C)c1ccncc1"},
    {"tfa", "O=C(O)C(F)(F)F"},
    {"trifluoroacetic acid", "O=C(O)C(F)(F)F"},
    {"tfoh", "OS(=O)(=O)C(F)(F)F"},
    {"triflic acid", "OS(=O)(=O)C(F)(F)F"},
    {"tf2o", "O=S(=O)(OS(=O)(=O)C(F)(F)F)C(F)(F)F"},
    {"triflic anhydride", "O=S(=O)(OS(=O)(=O)C(F)(F)F)C(F)(F)F"},
    {"tsoh", "Cc1ccc(S(=O)(=O)O)cc1"},
    {"p-toluenesulfonic acid", "Cc1ccc(S(=O)(=O)O)cc1"},
    {"tosic acid", "Cc1ccc(S(=O)(=O)O)cc1"},
    {"tscl", "Cc1ccc(S(=O)(=O)Cl)cc1"},
    {"tosyl chloride", "Cc1ccc(S(=O)(=O)Cl)cc1"},
    {"mscl", "CS(=O)(=O)Cl"},
    {"mesyl chloride", "CS(=O)(=O)Cl"},
    {"acetic acid", "CC(=O)O"},
    {"acoh", "CC(=O)O"},
    {"acetic anhydride", "CC(=O)OC(C)=O"},
    {"ac2o", "CC(=O)OC(C)=O"},
    {"formic acid", "O=CO"},
    {"benzoic acid", "O=C(O)c1ccccc1"},
    {"oxalic acid", "O=C(O)C(=O)O"},
    {"citric acid", "O=C(O)CC(O)(CC(=O)O)C(=O)O"},
    {"l-lactic acid", "C[C@H](O)C(=O)O"},
    {"lactic acid", "CC(O)C(=O)O"},
    {"l-tartaric acid", "O[C@H]([C@@H](O)C(=O)O)C(=O)O"},
    {"tartaric acid", "OC(C(O)C(=O)O)C(=O)O"},
    {"boc2o", "CC(C)(C)OC(=O)OC(=O)OC(C)(C)C"},
    {"di-tert-butyl dicarbonate", "CC(C)(C)OC(=O)OC(=O)OC(C)(C)C"},
    {"fmoc-cl", "O=C(Cl)OCC1c2ccccc2-c2ccccc21"},
    {"cbz-cl", "O=C(Cl)OCc1ccccc1"},
    {"benzyl chloroformate", "O=C(Cl)OCc1ccccc1"},
    {"tbscl", "CC(C)(C)[Si](C)(C)Cl"},
    {"tbdmscl", "CC(C)(C)[Si](C)(C)Cl"},
    {"dcc", "C1CCC(CC1)N=C=NC1CCCCC1"},
    {"dic", "CC(C)N=C=NC(C)C"},
    {"edci", "CCN=C=NCCCN(C)C"},
    {"edc", "CCN=C=NCCCN(C)C"},
    {"hobt", "On1nnc2ccccc21"},
    {"nhs", "O=C1CCC(=O)N1O"},
    {"n-hydroxysuccinimide", "O=C1CCC(=O)N1O"},
    {"nbs", "O=C1CCC(=O)N1Br"},
    {"n-bromosuccinimide", "O=C1CCC(=O)N1Br"},
    {"ncs", "O=C1CCC(=O)N1Cl"},
    {"n-chlorosuccinimide", "O=C1CCC(=O)N1Cl"},
    {"nis", "O=C1CCC(=O)N1I"},
    {"n-iodosuccinimide", "O=C1CCC(=O)N1I"},
    {"mcpba", "O=C(OO)c1cccc(Cl)c1"},
    {"aibn", "CC(C)(C#N)N=NC(C)(C)C#N"},
    {"pph3", "c1ccc(P(c2ccccc2)c2ccccc2)cc1"},
    {"triphenylphosphine", "c1ccc(P(c2ccccc2)c2ccccc2)cc1"},
    {"dead", "CCOC(=O)N=NC(=O)OCC"},
    {"diad", "CC(C)OC(=O)N=NC(=O)OC(C)C"},
    {"nabh4", "[BH4-].[Na+]"},
    {"sodium borohydride", "[BH4-].[Na+]"},
    {"lialh4", "[AlH4-].[Li+]"},
    {"lah", "[AlH4-].[Li+]"},
    {"naoh", "[OH-].[Na+]"},
    {"koh", "[OH-].[K+]"},
    {"nahco3", "O=C([O-])O.[Na+]"},
    {"na2co3", "O=C([O-])[O-].[Na+].[Na+]"},
    {"k2co3", "O=C([O-])[O-].[K+].[K+]"},
    {"nacl", "[Na+].[Cl-]"},
    {"hcl", "Cl"},
    {"h2so4", "OS(=O)(=O)O"},
    {"sulfuric acid", "OS(=O)(=O)O"},
    {"hno3", "O=[N+]([O-])O"},
    {"nitric acid", "O=[N+]([O-])O"},
    {"h3po4", "OP(=O)(O)O"},
    {"phosphoric acid", "OP(=O)(O)O"},
    {"ammonia", "N"},
    {"hydrogen peroxide", "OO"},
    {"urea", "NC(=O)N"},
    {"formaldehyde", "C=O"},
    {"acetaldehyde", "CC=O"},
    {"dimethyl ether", "COC"},
    {"propanal", "CCC=O"},
    {"1-propanol", "CCCO"},
    {"allyl alcohol", "C=CCO"},
    {"propylene oxide", "CC1CO1"},
    {"ethylbenzene", "CCc1ccccc1"},
    {"catechol", "Oc1ccccc1O"},
    {"resorcinol", "Oc1cccc(O)c1"},
    {"hydroquinone", "Oc1ccc(O)cc1"},
    {"calcium carbonate", "[Ca+2].[O-]C([O-])=O"},
    {"ferric chloride", "Cl[Fe](Cl)Cl"},
    {"iron(iii) chloride", "Cl[Fe](Cl)Cl"},
    {"magnesium sulfate", "[Mg+2].[O-]S([O-])(=O)=O"},
    {"sodium sulfate", "[Na+].[Na+].[O-]S([O-])(=O)=O"},
    {"potassium permanganate", "[K+].[O-][Mn](=O)(=O)=O"},
    {"sodium azide", "[Na+].[N-]=[N+]=[N-]"},
    {"calcium hydroxide", "[Ca+2].[OH-].[OH-]"},
    {"sodium acetate", "[Na+].CC([O-])=O"},
    {"potassium tert-butoxide", "[K+].CC(C)(C)[O-]"},
    {"aluminum chloride", "Cl[Al](Cl)Cl"},
    {"thionyl chloride", "ClS(Cl)=O"},
    {"boron trifluoride", "FB(F)F"},

    // 20 natural L-amino acids
    {"glycine", "NCC(=O)O"},
    {"l-glycine", "NCC(=O)O"},
    {"alanine", "C[C@H](N)C(=O)O"},
    {"l-alanine", "C[C@H](N)C(=O)O"},
    {"valine", "CC(C)[C@H](N)C(=O)O"},
    {"l-valine", "CC(C)[C@H](N)C(=O)O"},
    {"leucine", "CC(C)C[C@H](N)C(=O)O"},
    {"l-leucine", "CC(C)C[C@H](N)C(=O)O"},
    {"isoleucine", "CC[C@H](C)[C@H](N)C(=O)O"},
    {"l-isoleucine", "CC[C@H](C)[C@H](N)C(=O)O"},
    {"proline", "O=C(O)[C@@H]1CCCN1"},
    {"l-proline", "O=C(O)[C@@H]1CCCN1"},
    {"phenylalanine", "N[C@@H](Cc1ccccc1)C(=O)O"},
    {"l-phenylalanine", "N[C@@H](Cc1ccccc1)C(=O)O"},
    {"tyrosine", "N[C@@H](Cc1ccc(O)cc1)C(=O)O"},
    {"l-tyrosine", "N[C@@H](Cc1ccc(O)cc1)C(=O)O"},
    {"tryptophan", "N[C@@H](Cc1c[nH]c2ccccc12)C(=O)O"},
    {"l-tryptophan", "N[C@@H](Cc1c[nH]c2ccccc12)C(=O)O"},
    {"serine", "N[C@@H](CO)C(=O)O"},
    {"l-serine", "N[C@@H](CO)C(=O)O"},
    {"threonine", "C[C@@H](O)[C@H](N)C(=O)O"},
    {"l-threonine", "C[C@@H](O)[C@H](N)C(=O)O"},
    {"cysteine", "N[C@@H](CS)C(=O)O"},
    {"l-cysteine", "N[C@@H](CS)C(=O)O"},
    {"methionine", "CSCC[C@H](N)C(=O)O"},
    {"l-methionine", "CSCC[C@H](N)C(=O)O"},
    {"asparagine", "NC(=O)C[C@H](N)C(=O)O"},
    {"l-asparagine", "NC(=O)C[C@H](N)C(=O)O"},
    {"glutamine", "NC(=O)CC[C@H](N)C(=O)O"},
    {"l-glutamine", "NC(=O)CC[C@H](N)C(=O)O"},
    {"aspartic acid", "N[C@@H](CC(=O)O)C(=O)O"},
    {"l-aspartic acid", "N[C@@H](CC(=O)O)C(=O)O"},
    {"glutamic acid", "N[C@@H](CCC(=O)O)C(=O)O"},
    {"l-glutamic acid", "N[C@@H](CCC(=O)O)C(=O)O"},
    {"lysine", "NCCCC[C@H](N)C(=O)O"},
    {"l-lysine", "NCCCC[C@H](N)C(=O)O"},
    {"arginine", "NC(=N)NCCC[C@H](N)C(=O)O"},
    {"l-arginine", "NC(=N)NCCC[C@H](N)C(=O)O"},
    {"histidine", "N[C@@H](Cc1c[nH]cn1)C(=O)O"},
    {"l-histidine", "N[C@@H](Cc1c[nH]cn1)C(=O)O"},

    // Nucleobases & sugars
    {"adenine", "Nc1ncnc2[nH]cnc12"},
    {"guanine", "Nc1nc2[nH]cnc2c(=O)[nH]1"},
    {"cytosine", "Nc1cc[nH]c(=O)n1"},
    {"thymine", "Cc1c[nH]c(=O)[nH]c1=O"},
    {"uracil", "O=c1cc[nH]c(=O)[nH]1"},
    {"glucose", "OC[C@H]1OC(O)[C@H](O)[C@@H](O)[C@@H]1O"},
    {"d-glucose", "OC[C@H]1OC(O)[C@H](O)[C@@H](O)[C@@H]1O"},
    {"sucrose", "OC[C@H]1O[C@H](O[C@]2(CO)O[C@H](CO)[C@@H](O)[C@@H]2O)[C@H](O)[C@@H](O)[C@@H]1O"},

    // Core aromatic, polycyclic & heterocyclic parents
    {"benzene", "c1ccccc1"},
    {"phenol", "Oc1ccccc1"},
    {"aniline", "Nc1ccccc1"},
    {"benzaldehyde", "O=Cc1ccccc1"},
    {"acetophenone", "CC(=O)c1ccccc1"},
    {"styrene", "C=Cc1ccccc1"},
    {"biphenyl", "c1ccc(-c2ccccc2)cc1"},
    {"naphthalene", "c1ccc2ccccc2c1"},
    {"anthracene", "c1ccc2cc3ccccc3cc2c1"},
    {"phenanthrene", "c1ccc2c(c1)ccc1ccccc12"},
    {"pyrene", "c1cc2ccc3cccc4ccc(c1)c2c34"},
    {"fluorene", "c1ccc2c(c1)Cc1ccccc1-2"},
    {"adamantane", "C1C2CC3CC1CC(C2)C3"},
    {"pyridine", "c1ccncc1"},
    {"pyrimidine", "c1cncnc1"},
    {"pyrazine", "c1cnccn1"},
    {"pyridazine", "c1ccnnc1"},
    {"pyrrole", "c1cc[nH]c1"},
    {"furan", "c1ccoc1"},
    {"thiophene", "c1ccsc1"},
    {"imidazole", "c1c[nH]cn1"},
    {"pyrazole", "c1cc[nH]n1"},
    {"oxazole", "c1cocn1"},
    {"isoxazole", "c1ccon1"},
    {"thiazole", "c1cscn1"},
    {"indole", "c1ccc2[nH]ccc2c1"},
    {"benzofuran", "c1ccc2occc2c1"},
    {"benzothiophene", "c1ccc2sccc2c1"},
    {"benzimidazole", "c1ccc2[nH]cnc2c1"},
    {"quinoline", "c1ccc2ncccc2c1"},
    {"isoquinoline", "c1ccc2cnccc2c1"},
    {"purine", "c1ncc2[nH]cnc2n1"},
    {"carbazole", "c1ccc2c(c1)[nH]c1ccccc12"},
    {"acridine", "c1ccc2nc3ccccc3cc2c1"},
    {"piperidine", "C1CCNCC1"},
    {"piperazine", "C1CNCCN1"},
    {"morpholine", "C1COCCN1"},
    {"pyrrolidine", "C1CCNC1"},
};

QString compactKey(const QString& normalized) {
    QString out;
    out.reserve(normalized.size());
    for (QChar ch : normalized) {
        if (ch == QLatin1Char(' ') || ch == QLatin1Char('-')) continue;
        out.append(ch);
    }
    return out;
}

struct OfflineTables {
    QHash<QString, QString> exact;
    QHash<QString, QString> compact;

    OfflineTables() {
        for (const RawDictEntry& e : kOfflineEntries) {
            const QString k = NameToStructure::normalizeKey(QString::fromUtf8(e.name));
            const QString smi = QString::fromUtf8(e.smiles);
            exact.insert(k, smi);
            const QString ck = compactKey(k);
            if (ck.size() >= 5 && !compact.contains(ck)) {
                compact.insert(ck, smi);
            }
        }
    }
};

const OfflineTables& tables() {
    static const OfflineTables inst;
    return inst;
}

} // namespace

QString NameToStructure::cleanChemicalName(const QString& rawName) {
    QString s = rawName.trimmed();
    if (s.size() >= 2 &&
        ((s.front() == QLatin1Char('"') && s.back() == QLatin1Char('"')) ||
         (s.front() == QLatin1Char('\'') && s.back() == QLatin1Char('\'')))) {
        s = s.mid(1, s.size() - 2).trimmed();
    }
    for (QChar& ch : s) {
        const ushort u = ch.unicode();
        if (u == 0x2010 || u == 0x2011 || u == 0x2012 || u == 0x2013 || u == 0x2014 || u == 0x2212) {
            ch = QLatin1Char('-');
        }
    }
    static const QRegularExpression multiSpace(QStringLiteral("\\s+"));
    s.replace(multiSpace, QStringLiteral(" "));
    return s;
}

QString NameToStructure::normalizeKey(const QString& rawName) {
    return cleanChemicalName(rawName).toLower();
}

QString NameToStructure::lookupOfflineSmiles(const QString& rawName) {
    const QString key = normalizeKey(rawName);
    if (key.isEmpty()) return QString();
    const OfflineTables& t = tables();
    const auto it = t.exact.constFind(key);
    if (it != t.exact.constEnd()) return it.value();
    const QString ck = compactKey(key);
    if (ck.size() >= 5) {
        const auto cit = t.compact.constFind(ck);
        if (cit != t.compact.constEnd()) return cit.value();
    }
    return QString();
}

QList<QPair<QString, QString>> NameToStructure::allDictionaryEntries() {
    QList<QPair<QString, QString>> out;
    out.reserve(static_cast<qsizetype>(sizeof(kOfflineEntries) / sizeof(kOfflineEntries[0])));
    for (const RawDictEntry& e : kOfflineEntries) {
        out.append({QString::fromUtf8(e.name), QString::fromUtf8(e.smiles)});
    }
    return out;
}

QUrl NameToStructure::buildPubChemUrl(const QString& rawName) {
    const QString cleaned = cleanChemicalName(rawName);
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(cleaned));
    if (cleaned.contains(QLatin1Char('/')) || cleaned.contains(QLatin1Char('\\'))) {
        return QUrl(QStringLiteral(
                        "https://pubchem.ncbi.nlm.nih.gov/rest/pug/compound/name/property/"
                        "IsomericSMILES,CanonicalSMILES,ConnectivitySMILES/JSON?name=%1")
                        .arg(encoded),
                    QUrl::StrictMode);
    }
    return QUrl(QStringLiteral(
                    "https://pubchem.ncbi.nlm.nih.gov/rest/pug/compound/name/%1/property/"
                    "IsomericSMILES,CanonicalSMILES,ConnectivitySMILES/JSON")
                    .arg(encoded),
                QUrl::StrictMode);
}

QString NameToStructure::extractSmilesFromPubChemJson(const QByteArray& jsonBytes) {
    if (jsonBytes.isEmpty()) return QString();
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return QString();
    const QJsonObject root = doc.object();
    const QJsonArray props = root.value(QStringLiteral("PropertyTable"))
                                 .toObject()
                                 .value(QStringLiteral("Properties"))
                                 .toArray();
    if (props.isEmpty() || !props.first().isObject()) return QString();
    const QJsonObject first = props.first().toObject();
    static const char* const kKeys[] = {
        "IsomericSMILES",
        "SMILES",
        "CanonicalSMILES",
        "ConnectivitySMILES",
    };
    for (const char* key : kKeys) {
        const QString val = first.value(QLatin1String(key)).toString().trimmed();
        if (!val.isEmpty()) return val;
    }
    return QString();
}
