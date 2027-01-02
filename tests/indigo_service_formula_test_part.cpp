// tests/indigo_service_formula_test_part.cpp
#include "indigo_service_test_common.h"

#include <QEventLoop>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <cmath>
#include <tuple>

#include "app/AppPreferencesService.h"
#include "app/IndigoService.h"
#include "app/NameToStructure.h"
#include "app/molecule/ChemicalFormulaParser.h"
#include "app/molecule/ChemicalFormulaTables.h"
#include "indigo.h"

static QString grossKeyOfMolfile(const QString& mf) {
    if (mf.isEmpty()) return QString();
    ChemicalFormulaParser::detail::ScratchIndigoSession sess;
    const int m = indigoLoadMoleculeFromString(mf.toUtf8().constData());
    if (m < 0) return QString();
    const QString g = ChemicalFormulaParser::detail::indigoGrossFormulaString(m);
    indigoFree(m);
    return ChemicalFormulaParser::canonicalFormulaKeyFromIndigoGross(g);
}

void runFormulaIndigoServiceTests() {
    std::printf("--- Formula identification tests (NameToStructure + IndigoService) ---\n");
    IndigoService& service = *g_service;

    // 1. Offline Hill molecular formula lookup
    {
        const auto c9 = NameToStructure::lookupOfflineFormulaCandidates(QStringLiteral("C9H8O4"));
        bool foundAspirin = false;
        for (const auto& c : c9) {
            if (c.title.contains(QLatin1String("Aspirin"), Qt::CaseInsensitive)) foundAspirin = true;
        }
        CHECK(!c9.isEmpty() && foundAspirin, "offline formula lookup identifies Aspirin for C9H8O4");

        const auto c2h6o = NameToStructure::lookupOfflineFormulaCandidates(QStringLiteral("C2H6O"));
        CHECK(c2h6o.size() >= 2, "offline formula lookup identifies >= 2 isomers for C2H6O (ethanol + dimethyl ether)");
        bool ethanolTitled = false, badCasing = false;
        for (const auto& c : c2h6o) {
            if (c.title == QLatin1String("Ethanol")) ethanolTitled = true;
            if (c.title == QLatin1String("Etoh")) badCasing = true;
        }
        CHECK(ethanolTitled && !badCasing, "C2H6O shows ethanol as \"Ethanol\", not the abbreviation \"Etoh\"");
        const auto c4h8o = NameToStructure::lookupOfflineFormulaCandidates(QStringLiteral("C4H8O"));
        bool thfTitled = false;
        for (const auto& c : c4h8o) {
            if (c.title == QLatin1String("Tetrahydrofuran")) thfTitled = true;
            if (c.title == QLatin1String("Thf")) badCasing = true;
        }
        CHECK(thfTitled && !badCasing, "C4H8O shows THF by its full name, never as \"Thf\"");

        const auto c3h6o = NameToStructure::lookupOfflineFormulaCandidates(QStringLiteral("C3H6O"));
        CHECK(c3h6o.size() >= 2, "offline formula lookup identifies >= 2 isomers for C3H6O (acetone + propanal)");
    }

    // 2. PubChem fastformula URL and JSON extraction helpers
    {
        const QUrl cidUrl = NameToStructure::buildPubChemFormulaCidsUrl(QStringLiteral("C9H8O4"), 12);
        CHECK(cidUrl.toString().contains(QLatin1String("/compound/fastformula/C9H8O4/cids/JSON?MaxRecords=12")),
              "PubChem fastformula CID URL builds cleanly");

        const QList<qint64> cids = NameToStructure::extractCidsFromPubChemJson(
            R"({"IdentifierList":{"CID":[2244,702,8254]}})", 12);
        CHECK(cids.size() == 3 && cids[0] == 2244 && cids[2] == 8254,
              "extractCidsFromPubChemJson parses CID list");

        const QUrl propUrl = NameToStructure::buildPubChemCidPropertiesUrl(cids);
        CHECK(propUrl.toString().contains(QLatin1String("/compound/cid/2244,702,8254/property/")),
              "buildPubChemCidPropertiesUrl encodes comma-separated CIDs");

        const auto parsed = NameToStructure::extractFormulaCandidatesFromPubChemJson(
            R"({"PropertyTable":{"Properties":[
                {"CID":2244,"Title":"Aspirin","MolecularFormula":"C9H8O4","MolecularWeight":"180.16","IsomericSMILES":"CC(=O)Oc1ccccc1C(=O)O"},
                {"CID":702,"Title":"Ethanol","MolecularFormula":"C2H6O","MolecularWeight":46.07,"ConnectivitySMILES":"CCO"}
            ]}})");
        CHECK(parsed.size() == 2 && parsed[0].title == QLatin1String("Aspirin") &&
                  parsed[0].smiles == QLatin1String("CC(=O)Oc1ccccc1C(=O)O") &&
                  std::abs(parsed[0].mw - 180.16) < 1e-2 &&
                  parsed[1].smiles == QLatin1String("CCO") && parsed[1].source == QLatin1String("pubchem") &&
                  std::abs(parsed[1].mw - 46.07) < 1e-2,
              "extractFormulaCandidatesFromPubChemJson parses titles, weights, and SMILES");
    }

    // 3. IndigoService::identifyNameOrFormula synchronous harness
    auto identifySync = [&](const QString& q, bool allowOnline, int reqId = 0) {
        QVariantList cands;
        QString mol, title, src, err;
        int gotReqId = -1;
        QEventLoop loop;
        const auto c = QObject::connect(&service, &IndigoService::nameOrFormulaIdentified, &loop,
            [&](const QVariantList& cs, const QString& m, const QString& t, const QString& s, const QString& e, int rid) {
                cands = cs; mol = m; title = t; src = s; err = e; gotReqId = rid; loop.quit();
            });
        QTimer::singleShot(15000, &loop, &QEventLoop::quit);
        QTimer::singleShot(0, &loop, [&]() { service.identifyNameOrFormula(q, allowOnline, reqId); });
        loop.exec();
        QObject::disconnect(c);
        return std::make_tuple(cands, mol, title, src, err, gotReqId);
    };

    {
        auto [cands, mol, title, src, err, rid] = identifySync(QStringLiteral("CH3CH2COOH"), false, 42);
        CHECK(!mol.isEmpty() && grossKeyOfMolfile(mol) == QLatin1String("C3H6O2") && err.isEmpty() && rid == 42,
              "identifyNameOrFormula resolves condensed CH3CH2COOH directly to propanoic acid and preserves requestId");
    }
    {
        auto [cands, mol, title, src, err, rid] = identifySync(QStringLiteral("NBS"), false, 7);
        CHECK(!mol.isEmpty() && grossKeyOfMolfile(mol) == QLatin1String("C4H4BrNO2") &&
                  src == QLatin1String("dictionary") && err.isEmpty() && rid == 7,
              "identifyNameOrFormula resolves reagent abbreviation NBS via dictionary instead of N-B-S formula");
    }
    {
        auto [cands, mol, title, src, err, rid] = identifySync(QStringLiteral("THF"), false, 8);
        CHECK(!mol.isEmpty() && grossKeyOfMolfile(mol) == QLatin1String("C4H8O") &&
                  src == QLatin1String("dictionary") && err.isEmpty() && rid == 8,
              "identifyNameOrFormula resolves reagent abbreviation THF via dictionary instead of Th-F formula");
    }
    {
        auto [cands, mol, title, src, err, rid] = identifySync(QStringLiteral("C2H6O"), false);
        CHECK(cands.size() >= 2 && mol.isEmpty() && err.isEmpty(),
              "identifyNameOrFormula returns multi-isomer candidates for C2H6O");
    }
    {
        auto [cands, mol, title, src, err, rid] = identifySync(QStringLiteral("C9H8O4"), false);
        CHECK((!mol.isEmpty() || !cands.isEmpty()) && err.isEmpty(),
              "identifyNameOrFormula identifies C9H8O4 offline");
    }
    {
        const bool prevStrict = AppPreferencesService::isStrictOfflineModeActive();
        AppPreferencesService::setStrictOfflineModeForTesting(true);
        auto [cands, mol, title, src, err, rid] = identifySync(QStringLiteral("C99H198O7"), true, 19);
        CHECK(cands.isEmpty() && mol.isEmpty() && err.contains(QLatin1String("Strict Offline Mode")) && rid == 19,
              "Strict Offline Mode blocks online PubChem molecular formula search");
        AppPreferencesService::setStrictOfflineModeForTesting(prevStrict);
    }

    // 4. Input classification helper
    CHECK(service.classifyNameOrFormulaInput(QStringLiteral("C9H8O4")) == QLatin1String("molecular_formula"),
          "classifyNameOrFormulaInput identifies C9H8O4 as molecular_formula");
    CHECK(service.classifyNameOrFormulaInput(QStringLiteral("CH3CH2OH")) == QLatin1String("condensed_formula"),
          "classifyNameOrFormulaInput identifies CH3CH2OH as condensed_formula");
    CHECK(service.classifyNameOrFormulaInput(QStringLiteral("aspirin")) == QLatin1String("name"),
          "classifyNameOrFormulaInput identifies aspirin as name");
    CHECK(service.classifyNameOrFormulaInput(QStringLiteral("NBS")) == QLatin1String("name") &&
              service.classifyNameOrFormulaInput(QStringLiteral("THF")) == QLatin1String("name"),
          "classifyNameOrFormulaInput identifies dictionary abbreviations NBS and THF as name");
}
