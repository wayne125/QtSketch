// src/app/NameToStructureFormula.cpp
#include "NameToStructure.h"
#include "molecule/ChemicalFormulaParser.h"
#include "molecule/ChemicalFormulaTables.h"
#include "molecule/TemplateLibrary.h"
#include "indigo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace NameToStructure {

namespace {

// Lab abbreviations in the offline dictionary (stored lower-case) with their usual
// casing. Upper-casing only the first letter turned "etoh" into "Etoh".
const QHash<QString, QString>& abbreviationDisplayNames() {
    static const QHash<QString, QString> names = {
        {QStringLiteral("d2o"), QStringLiteral("D2O")},
        {QStringLiteral("thf"), QStringLiteral("THF")},
        {QStringLiteral("2-methf"), QStringLiteral("2-MeTHF")},
        {QStringLiteral("et2o"), QStringLiteral("Et2O")},
        {QStringLiteral("mtbe"), QStringLiteral("MTBE")},
        {QStringLiteral("dme"), QStringLiteral("DME")},
        {QStringLiteral("dcm"), QStringLiteral("DCM")},
        {QStringLiteral("chcl3"), QStringLiteral("CHCl3")},
        {QStringLiteral("ccl4"), QStringLiteral("CCl4")},
        {QStringLiteral("dce"), QStringLiteral("DCE")},
        {QStringLiteral("dmf"), QStringLiteral("DMF")},
        {QStringLiteral("dma"), QStringLiteral("DMA")},
        {QStringLiteral("dmac"), QStringLiteral("DMAc")},
        {QStringLiteral("nmp"), QStringLiteral("NMP")},
        {QStringLiteral("dmso"), QStringLiteral("DMSO")},
        {QStringLiteral("mecn"), QStringLiteral("MeCN")},
        {QStringLiteral("acn"), QStringLiteral("ACN")},
        {QStringLiteral("etoac"), QStringLiteral("EtOAc")},
        {QStringLiteral("etac"), QStringLiteral("EtOAc")},
        {QStringLiteral("meoh"), QStringLiteral("MeOH")},
        {QStringLiteral("etoh"), QStringLiteral("EtOH")},
        {QStringLiteral("ipoh"), QStringLiteral("iPrOH")},
        {QStringLiteral("ipa"), QStringLiteral("IPA")},
        {QStringLiteral("tbuoh"), QStringLiteral("tBuOH")},
        {QStringLiteral("mek"), QStringLiteral("MEK")},
        {QStringLiteral("tea"), QStringLiteral("TEA")},
        {QStringLiteral("et3n"), QStringLiteral("Et3N")},
        {QStringLiteral("dipea"), QStringLiteral("DIPEA")},
        {QStringLiteral("dbu"), QStringLiteral("DBU")},
        {QStringLiteral("dabco"), QStringLiteral("DABCO")},
        {QStringLiteral("dmap"), QStringLiteral("DMAP")},
        {QStringLiteral("tfa"), QStringLiteral("TFA")},
        {QStringLiteral("tfoh"), QStringLiteral("TfOH")},
    };
    return names;
}

bool isAbbreviation(const QString& raw) {
    return abbreviationDisplayNames().contains(raw);
}

QString displayTitleCase(const QString& raw) {
    if (raw.isEmpty()) return raw;
    const auto it = abbreviationDisplayNames().constFind(raw);
    if (it != abbreviationDisplayNames().constEnd()) return it.value();
    QString out = raw;
    if (out[0].isLower()) out[0] = out[0].toUpper();
    return out;
}

QString resolveTemplatePath(const QString& fileName) {
    QStringList dirs;
    if (qApp) {
        const QString appDir = QCoreApplication::applicationDirPath();
        dirs << (appDir + QStringLiteral("/templates"))
             << (appDir + QStringLiteral("/../templates"))
             << (appDir + QStringLiteral("/../../templates"));
    }
    dirs << (QDir::currentPath() + QStringLiteral("/templates"));
#ifdef SKETCH_SOURCE_DIR
    dirs << (QStringLiteral(SKETCH_SOURCE_DIR) + QStringLiteral("/templates"));
#endif
    for (const QString& d : dirs) {
        const QString p = d + QLatin1Char('/') + fileName;
        if (QFileInfo::exists(p)) return p;
    }
    return {};
}

struct FormulaIndex {
    QHash<QString, QList<FormulaCandidate>> byKey;

    void indexHandle(int m, const QString& title, const QString& source, QSet<QString>& seenCanSmi) {
        if (m < 0 || indigoCountAtoms(m) <= 0) return;
        const QString gross = ChemicalFormulaParser::detail::indigoGrossFormulaString(m);
        const char* smi = indigoSmiles(m);
        if (gross.isEmpty() || !smi) return;
        const QString smiStr = QString::fromUtf8(smi);
        const QString key = ChemicalFormulaParser::canonicalFormulaKeyFromIndigoGross(gross);
        if (key.isEmpty()) return;
        const double mw = indigoMolecularWeight(m);
        QString dedupSmi;
        if (indigoCountAtoms(m) <= 80) {
            const char* cs = indigoCanonicalSmiles(m);
            if (cs) dedupSmi = QString::fromUtf8(cs);
        }
        if (dedupSmi.isEmpty()) dedupSmi = smiStr;
        const QString dedup = key + QLatin1Char('|') + dedupSmi;
        if (seenCanSmi.contains(dedup)) return;
        seenCanSmi.insert(dedup);

        FormulaCandidate cand;
        cand.title = title;
        cand.smiles = smiStr;
        cand.formula = key;
        cand.mw = mw;
        cand.source = source;
        byKey[key].append(cand);
    }

    FormulaIndex() {
        QSet<QString> seen;
        {
            ChemicalFormulaParser::detail::ScratchIndigoSession sess;
            // Full names first, abbreviations second: the first title indexed for a
            // structure is the one shown, so ethanol reads "Ethanol", not "EtOH".
            const QList<QPair<QString, QString>> dict = allDictionaryEntries();
            for (int pass = 0; pass < 2; ++pass) {
                for (const auto& entry : dict) {
                    if (isAbbreviation(entry.first) != (pass == 1)) continue;
                    const int m = indigoLoadMoleculeFromString(entry.second.toUtf8().constData());
                    if (m >= 0) {
                        indexHandle(m, displayTitleCase(entry.first), QStringLiteral("dictionary"), seen);
                        indigoFree(m);
                    }
                }
            }
            for (const auto& entry : ChemicalFormulaParser::detail::allStandaloneInorganics()) {
                const int m = indigoLoadMoleculeFromString(entry.smiles);
                if (m >= 0) {
                    indexHandle(m, QString::fromLatin1(entry.title), QStringLiteral("dictionary"), seen);
                    indigoFree(m);
                }
            }
        }

        const QString libPath = resolveTemplatePath(QStringLiteral("library.sdf"));
        const QString saltsPath = resolveTemplatePath(QStringLiteral("salts-and-solvents.sdf"));
        if (!libPath.isEmpty() || !saltsPath.isEmpty()) {
            TemplateLibrary lib(QString(), libPath, saltsPath);
            QList<QPair<QString, QString>> mols;
            for (const QString& nm : lib.libraryTemplateNames()) {
                const int h = lib.libraryTemplate(nm);
                if (h >= 0) mols.append({nm, lib.molfileText(h)});
            }
            for (const QString& nm : lib.saltOrSolventNames()) {
                const int h = lib.saltOrSolvent(nm);
                if (h >= 0) mols.append({nm, lib.molfileText(h)});
            }
            ChemicalFormulaParser::detail::ScratchIndigoSession sess;
            for (const auto& pair : mols) {
                const int m = indigoLoadMoleculeFromString(pair.second.toUtf8().constData());
                if (m >= 0) {
                    indexHandle(m, pair.first, QStringLiteral("template"), seen);
                    indigoFree(m);
                }
            }
        }
    }
};

const FormulaIndex& offlineFormulaIndex() {
    static const FormulaIndex inst;
    return inst;
}

} // namespace

QList<FormulaCandidate> lookupOfflineFormulaCandidates(const QString& rawFormula) {
    QMap<QString, int> counts;
    if (!ChemicalFormulaParser::isMolecularFormulaQuery(rawFormula, &counts)) {
        return {};
    }
    const QString key = ChemicalFormulaParser::canonicalFormulaKey(counts);
    return offlineFormulaIndex().byKey.value(key);
}

QUrl buildPubChemFormulaCidsUrl(const QString& formulaKey, int maxRecords) {
    const QString cleaned = ChemicalFormulaParser::normalizeInput(formulaKey);
    const QString encoded = QString::fromLatin1(QUrl::toPercentEncoding(cleaned));
    const int capped = qBound(1, maxRecords, 25);
    return QUrl(QStringLiteral(
                    "https://pubchem.ncbi.nlm.nih.gov/rest/pug/compound/fastformula/%1/cids/JSON?MaxRecords=%2")
                    .arg(encoded)
                    .arg(capped),
                QUrl::StrictMode);
}

QList<qint64> extractCidsFromPubChemJson(const QByteArray& jsonBytes, int maxRecords) {
    QList<qint64> out;
    if (jsonBytes.isEmpty()) return out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const QJsonArray cids = doc.object()
                                .value(QStringLiteral("IdentifierList"))
                                .toObject()
                                .value(QStringLiteral("CID"))
                                .toArray();
    const int capped = qBound(1, maxRecords, 25);
    for (const QJsonValue& v : cids) {
        const qint64 id = v.toInteger(0);
        if (id > 0) {
            out.append(id);
            if (out.size() >= capped) break;
        }
    }
    return out;
}

QUrl buildPubChemCidPropertiesUrl(const QList<qint64>& cids) {
    QStringList parts;
    parts.reserve(cids.size());
    for (qint64 id : cids) {
        if (id > 0) parts.append(QString::number(id));
    }
    return QUrl(QStringLiteral(
                    "https://pubchem.ncbi.nlm.nih.gov/rest/pug/compound/cid/%1/property/"
                    "Title,MolecularFormula,MolecularWeight,IsomericSMILES,CanonicalSMILES,ConnectivitySMILES/JSON")
                    .arg(parts.join(QLatin1Char(','))),
                QUrl::StrictMode);
}

QList<FormulaCandidate> extractFormulaCandidatesFromPubChemJson(const QByteArray& jsonBytes) {
    QList<FormulaCandidate> out;
    if (jsonBytes.isEmpty()) return out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const QJsonArray props = doc.object()
                                 .value(QStringLiteral("PropertyTable"))
                                 .toObject()
                                 .value(QStringLiteral("Properties"))
                                 .toArray();
    static const char* const kSmilesKeys[] = {
        "IsomericSMILES", "SMILES", "CanonicalSMILES", "ConnectivitySMILES"
    };
    for (const QJsonValue& v : props) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        QString smi;
        for (const char* k : kSmilesKeys) {
            const QString cand = obj.value(QLatin1String(k)).toString().trimmed();
            if (!cand.isEmpty()) { smi = cand; break; }
        }
        if (smi.isEmpty()) continue;
        FormulaCandidate c;
        c.smiles = smi;
        c.title = obj.value(QStringLiteral("Title")).toString().trimmed();
        if (c.title.isEmpty()) {
            const qint64 cid = obj.value(QStringLiteral("CID")).toInteger(0);
            c.title = cid > 0 ? QStringLiteral("PubChem CID %1").arg(cid) : smi;
        }
        c.formula = obj.value(QStringLiteral("MolecularFormula")).toString().trimmed();
        const QJsonValue mwVal = obj.value(QStringLiteral("MolecularWeight"));
        c.mw = mwVal.isDouble() ? mwVal.toDouble() : mwVal.toString().toDouble();
        c.source = QStringLiteral("pubchem");
        out.append(c);
    }
    return out;
}

} // namespace NameToStructure
