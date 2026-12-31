// tests/settings_service_test.cpp
// Tests for SettingsService class
#include <cstdio>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QList>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QUrl>
#include <cmath>
#include "app/molecule/SettingsService.h"
#include "app/molecule/DrawingStyle.h"
#include "app/molecule/PageSettings.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

int main() {
    // SettingsService links Qt6::Gui transitively; use QGuiApplication (not
    // QCoreApplication) -- confirmed real fail-fast crash (0xC0000602) with
    // QCoreApplication before this fix.
    int argc = 0;
    char** argv = nullptr;
    QGuiApplication app(argc, argv);
    
    // Enable test mode for QStandardPaths to avoid writing to real user data
    QStandardPaths::setTestModeEnabled(true);

    std::printf("--- SettingsService Tests ---\n\n");

    // Create SettingsService instance
    SettingsService service;

    // Test 1: initializeDraft correctly seeds draft and original
    std::printf("--- Test 1: initializeDraft ---\n");
    DrawingStyle style1(1.5, 0.6, "Arial", 10, true);
    PageSettings page1(210.0, 297.0, 5.0, 5.0, 5.0, 5.0);
    service.initializeDraft(style1, page1);
    
    CHECK(service.draftBondLength() == 1.5, "draft bond length initialized");
    CHECK(service.draftLineWidth() == 0.6, "draft line width initialized");
    CHECK(service.draftFontFamily() == "Arial", "draft font family initialized");
    CHECK(service.draftFontSize() == 10, "draft font size initialized");
    CHECK(service.draftMonochrome() == true, "draft monochrome initialized");
    CHECK(service.draftPageWidth() == 210.0, "draft page width initialized");
    CHECK(service.draftPageHeight() == 297.0, "draft page height initialized");
    CHECK(service.draftMarginLeft() == 5.0, "draft margin left initialized");
    CHECK(service.draftMarginRight() == 5.0, "draft margin right initialized");
    CHECK(service.draftMarginTop() == 5.0, "draft margin top initialized");
    CHECK(service.draftMarginBottom() == 5.0, "draft margin bottom initialized");

    // Test 2: hasChanges returns false immediately after initializeDraft
    std::printf("--- Test 2: hasChanges after initialize ---\n");
    CHECK(!service.hasChanges(), "hasChanges returns false after initializeDraft");

    // Test 3: Setters update fields and emit draftChanged
    std::printf("--- Test 3: Setters emit draftChanged ---\n");
    QSignalSpy draftChangedSpy(&service, &SettingsService::draftChanged);
    
    service.setDraftBondLength(2.0);
    CHECK(draftChangedSpy.count() == 1, "setDraftBondLength emits draftChanged");
    CHECK(service.draftBondLength() == 2.0, "draft bond length updated");
    CHECK(service.hasChanges(), "hasChanges returns true after setter call");
    
    service.setDraftLineWidth(0.8);
    CHECK(draftChangedSpy.count() == 2, "setDraftLineWidth emits draftChanged");
    CHECK(service.draftLineWidth() == 0.8, "draft line width updated");
    
    service.setDraftFontFamily("Times New Roman");
    CHECK(draftChangedSpy.count() == 3, "setDraftFontFamily emits draftChanged");
    CHECK(service.draftFontFamily() == "Times New Roman", "draft font family updated");
    
    service.setDraftFontSize(12);
    CHECK(draftChangedSpy.count() == 4, "setDraftFontSize emits draftChanged");
    CHECK(service.draftFontSize() == 12, "draft font size updated");
    
    service.setDraftMonochrome(false);
    CHECK(draftChangedSpy.count() == 5, "setDraftMonochrome emits draftChanged");
    CHECK(service.draftMonochrome() == false, "draft monochrome updated");
    
    service.setDraftPageWidth(300.0);
    CHECK(draftChangedSpy.count() == 6, "setDraftPageWidth emits draftChanged");
    CHECK(service.draftPageWidth() == 300.0, "draft page width updated");
    
    service.setDraftPageHeight(400.0);
    CHECK(draftChangedSpy.count() == 7, "setDraftPageHeight emits draftChanged");
    CHECK(service.draftPageHeight() == 400.0, "draft page height updated");
    
    service.setDraftMarginLeft(10.0);
    CHECK(draftChangedSpy.count() == 8, "setDraftMarginLeft emits draftChanged");
    CHECK(service.draftMarginLeft() == 10.0, "draft margin left updated");
    
    service.setDraftMarginRight(15.0);
    CHECK(draftChangedSpy.count() == 9, "setDraftMarginRight emits draftChanged");
    
    service.setDraftMarginTop(20.0);
    CHECK(draftChangedSpy.count() == 10, "setDraftMarginTop emits draftChanged");
    
    service.setDraftMarginBottom(25.0);
    CHECK(draftChangedSpy.count() == 11, "setDraftMarginBottom emits draftChanged");

    // Test 4: cancel resets draft to original and emits cancelRequested
    std::printf("--- Test 4: cancel resets to original ---\n");
    QSignalSpy cancelRequestedSpy(&service, &SettingsService::cancelRequested);
    service.cancel();
    CHECK(draftChangedSpy.count() == 12, "cancel emits draftChanged");
    CHECK(cancelRequestedSpy.count() == 1, "cancel emits cancelRequested");
    CHECK(service.draftBondLength() == 1.5, "draft bond length reset to original");
    CHECK(service.draftLineWidth() == 0.6, "draft line width reset to original");
    CHECK(service.draftFontFamily() == "Arial", "draft font family reset to original");
    CHECK(service.draftFontSize() == 10, "draft font size reset to original");
    CHECK(service.draftMonochrome() == true, "draft monochrome reset to original");
    CHECK(service.draftPageWidth() == 210.0, "draft page width reset to original");
    CHECK(service.draftPageHeight() == 297.0, "draft page height reset to original");
    CHECK(service.draftMarginLeft() == 5.0, "draft margin left reset to original");
    CHECK(!service.hasChanges(), "hasChanges returns false after cancel");

    // Test 5: resetDraftToDefaults
    std::printf("--- Test 5: resetDraftToDefaults ---\n");
    service.resetDraftToDefaults();
    DrawingStyle defaults = DrawingStyle::defaults();
    PageSettings pageDefaults = PageSettings::defaults();
    CHECK(service.draftBondLength() == defaults.bondLength, "draft bond length reset to default");
    CHECK(service.draftLineWidth() == defaults.lineWidth, "draft line width reset to default");
    CHECK(service.draftFontFamily() == defaults.fontFamily, "draft font family reset to default");
    CHECK(service.draftFontSize() == defaults.fontSize, "draft font size reset to default");
    CHECK(service.draftMonochrome() == defaults.monochrome, "draft monochrome reset to default");
    CHECK(service.draftPageWidth() == pageDefaults.widthMm, "draft page width reset to default");
    CHECK(service.draftPageHeight() == pageDefaults.heightMm, "draft page height reset to default");
    CHECK(service.draftMarginLeft() == pageDefaults.marginLeftMm, "draft margin left reset to default");
    CHECK(service.draftMarginRight() == pageDefaults.marginRightMm, "draft margin right reset to default");
    CHECK(service.draftMarginTop() == pageDefaults.marginTopMm, "draft margin top reset to default");
    CHECK(service.draftMarginBottom() == pageDefaults.marginBottomMm, "draft margin bottom reset to default");

    // Test 6: applyToDocument emits applyRequested with docId
    std::printf("--- Test 6: applyToDocument emits applyRequested ---\n");
    QSignalSpy applyRequestedSpy(&service, &SettingsService::applyRequested);
    service.applyToDocument(42);
    CHECK(applyRequestedSpy.count() == 1, "applyToDocument emits applyRequested");
    QList<QVariant> applyArgs = applyRequestedSpy.takeFirst();
    CHECK(applyArgs.size() == 1, "applyRequested has one argument");
    CHECK(applyArgs[0].toInt() == 42, "applyRequested argument is the docId");

    // Test 7: Preset round-trip
    std::printf("--- Test 7: Preset round-trip ---\n");
    // Initialize with known values
    service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
    
    // Get initial presets (should include built-in ones)
    QVariantList presetsBefore = service.getPresets();
    int initialCount = presetsBefore.size();
    CHECK(initialCount > 0, "initial presets list is not empty");
    
    // Save a new preset
    service.setDraftBondLength(3.0);
    bool saved = service.savePreset("Test Preset");
    CHECK(saved, "savePreset returns true");
    
    // Check preset is in the list
    QVariantList presetsAfterSave = service.getPresets();
    CHECK(presetsAfterSave.size() == initialCount + 1, "preset added to list");
    
    // Load the preset
    bool loaded = service.loadPreset(presetsAfterSave.size() - 1);  // Last one should be our test preset
    CHECK(loaded, "loadPreset returns true");
    CHECK(service.draftBondLength() == 3.0, "loaded preset has correct bond length");
    
    // Delete the preset
    bool deleted = service.deletePreset(presetsAfterSave.size() - 1);
    CHECK(deleted, "deletePreset returns true");
    
    QVariantList presetsAfterDelete = service.getPresets();
    CHECK(presetsAfterDelete.size() == initialCount, "preset removed from list");
    // Verify the preset is gone by trying to load it (should fail or have different value)
    service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
    bool shouldFail = !service.loadPreset(presetsAfterSave.size() - 1);  // Index should be out of bounds now
    CHECK(shouldFail, "loadPreset fails for deleted preset index");

    // Test 8: getAvailableFonts returns non-empty list
    std::printf("--- Test 8: getAvailableFonts ---\n");
    QStringList fonts = service.getAvailableFonts();
    // The offscreen platform plugin may expose no font database at all; that is the
    // environment, not SettingsService, so skip rather than fail there.
    if (fonts.isEmpty() && QGuiApplication::platformName() == QLatin1String("offscreen")) {
        std::printf("[SKIP] getAvailableFonts returns non-empty list (no fonts under the offscreen platform)\n");
    } else {
        CHECK(!fonts.isEmpty(), "getAvailableFonts returns non-empty list");
    }

    // Test 9: initializeDraftFromJson converts QJsonObject to draft properties
    std::printf("--- Test 9: initializeDraftFromJson ---\n");
    QJsonObject styleJson;
    styleJson["bondLength"] = 2.5;
    styleJson["lineWidth"] = 0.75;
    styleJson["fontFamily"] = "Helvetica";
    styleJson["fontSize"] = 14;
    styleJson["monochrome"] = false;
    styleJson["modelToMmScale"] = 3.5;

    QJsonObject pageJson;
    pageJson["widthMm"] = 150.0;
    pageJson["heightMm"] = 250.0;
    pageJson["marginLeftMm"] = 12.0;
    pageJson["marginRightMm"] = 13.0;
    pageJson["marginTopMm"] = 14.0;
    pageJson["marginBottomMm"] = 15.0;

    service.initializeDraftFromJson(styleJson, pageJson);
    CHECK(service.draftBondLength() == 2.5, "draft bond length from JSON");
    CHECK(service.draftLineWidth() == 0.75, "draft line width from JSON");
    CHECK(service.draftFontFamily() == "Helvetica", "draft font family from JSON");
    CHECK(service.draftFontSize() == 14, "draft font size from JSON");
    CHECK(service.draftMonochrome() == false, "draft monochrome from JSON");
    CHECK(service.draftPageWidth() == 150.0, "draft page width from JSON");
    CHECK(service.draftPageHeight() == 250.0, "draft page height from JSON");
    CHECK(service.draftMarginLeft() == 12.0, "draft margin left from JSON");
    CHECK(service.draftMarginRight() == 13.0, "draft margin right from JSON");
    CHECK(service.draftMarginTop() == 14.0, "draft margin top from JSON");
    CHECK(service.draftMarginBottom() == 15.0, "draft margin bottom from JSON");

    // Test 10: Preset collision and built-in protection
    std::printf("--- Test 10: Preset protection ---\n");
    QSignalSpy errorSpy(&service, &SettingsService::presetError);
    QSignalSpy promptSpy(&service, &SettingsService::presetOverwritePrompt);

    // Built-in deletion rejected
    CHECK(!service.deletePreset(0), "deletePreset rejects built-in index 0");
    CHECK(errorSpy.count() == 1, "deletePreset emits presetError for built-in");

    // Built-in overwrite rejected
    CHECK(!service.savePreset("ACD/ChemSketch"), "savePreset rejects overwriting built-in ACD/ChemSketch");
    CHECK(errorSpy.count() == 2, "savePreset emits presetError for built-in overwrite attempt");

    // User preset collision prompt
    CHECK(service.savePreset("CustomPreset"), "save new CustomPreset succeeds");
    CHECK(!service.savePreset("CustomPreset", false), "save colliding CustomPreset without allowOverwrite rejected");
    CHECK(promptSpy.count() == 1, "colliding savePreset emits presetOverwritePrompt");
    CHECK(promptSpy.first().at(0).toString() == "CustomPreset", "prompt argument is preset name");

    // User preset overwrite confirmed
    service.setDraftBondLength(4.0);
    CHECK(service.savePreset("CustomPreset", true), "save colliding CustomPreset with allowOverwrite=true succeeds");
    CHECK(service.loadPreset(service.getPresets().size() - 1), "load updated CustomPreset succeeds");
    CHECK(service.draftBondLength() == 4.0, "updated preset has new bond length");

    // Clean up created user preset
    CHECK(service.deletePreset(service.getPresets().size() - 1), "delete custom preset succeeds");

    // Test 11: loadPreset and resetDraftToDefaults preserve document's custom modelToMmScale
    std::printf("--- Test 11: modelToMmScale preserved across loadPreset and resetDraftToDefaults ---\n");
    QJsonObject customScaleStyle = styleJson;
    customScaleStyle["modelToMmScale"] = 4.25;
    service.initializeDraftFromJson(customScaleStyle, pageJson);
    CHECK(service.loadPreset(0), "loadPreset(0) succeeds");
    CHECK(qFuzzyCompare(service.getDraftDrawingStyleJson()["modelToMmScale"].toDouble(), 4.25),
          "loadPreset preserves original document modelToMmScale");
    service.resetDraftToDefaults();
    CHECK(qFuzzyCompare(service.getDraftDrawingStyleJson()["modelToMmScale"].toDouble(), 4.25),
          "resetDraftToDefaults preserves original document modelToMmScale");

    // Test 12: a failed preset write is reported, not swallowed
    std::printf("--- Test 12: failed preset write ---\n");
    {
        const QString presetsFile = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                                    + "/presets/drawing_style_presets.json";
        QFile::remove(presetsFile);
        QDir().mkpath(presetsFile); // a directory where the file should go: the write cannot succeed
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        QSignalSpy failSpy(&service, &SettingsService::presetError);
        CHECK(!service.savePreset("UnwritablePreset"), "savePreset returns false when the file cannot be written");
        CHECK(failSpy.count() == 1, "savePreset emits presetError on a failed write");
        CHECK(!service.deletePreset(service.getPresets().size() - 1),
              "deletePreset returns false while the file still cannot be written");
        QDir().rmdir(presetsFile);
        CHECK(service.savePreset("WritablePreset"), "savePreset succeeds again once the path is writable");
        CHECK(service.deletePreset(service.getPresets().size() - 1), "delete the test preset");
    }

    // Test 13: All 9 built-in presets, provenance, exact metrics, and bold flag
    std::printf("--- Test 13: 9 built-in presets ---\n");
    {
        const QList<StylePreset> builtins = SettingsService::builtInPresets();
        CHECK(builtins.size() == 9, "builtInPresets returns 9 presets");
        auto findPreset = [&](const char* name) -> const StylePreset* {
            for (const auto& p : builtins) {
                if (p.name == QLatin1String(name)) return &p;
            }
            return nullptr;
        };
        const double ptPerModel = (5.08 / 1.5) * (72.0 / 25.4);
        auto near = [](double a, double b, double eps = 0.05) { return std::abs(a - b) <= eps; };

        bool allHaveProvenance = true;
        bool boldOk = true;
        for (const auto& p : builtins) {
            if (p.provenance.trimmed().isEmpty()) allHaveProvenance = false;
            const bool expectBold = (p.name == QLatin1String("Presentation (16:9)"));
            if (p.drawingStyle.atomFontBold != expectBold) boldOk = false;
        }
        CHECK(allHaveProvenance, "all 9 built-in presets carry non-empty provenance");
        CHECK(boldOk, "only Presentation (16:9) sets atomFontBold = true");

        const StylePreset* acd = findPreset("ACD/ChemSketch");
        CHECK(acd && near(acd->drawingStyle.bondLength * acd->drawingStyle.modelToMmScale, 5.00, 0.01)
                  && acd->drawingStyle.effectiveColorMode() == DrawingStyle::ColorMode::CPK
                  && near(acd->drawingStyle.effectiveAtomFontSizePt(), 10.0),
              "ACD/ChemSketch preset is 5.00 mm CPK 10 pt");
        const StylePreset* acs = findPreset("ACS Document 1996");
        CHECK(acs && near(acs->drawingStyle.bondLength * ptPerModel, 14.40)
                  && near(acs->drawingStyle.lineWidth, 0.60)
                  && near(acs->drawingStyle.boldWidthPt, 2.00)
                  && near(acs->drawingStyle.bondSpacingPct, 18.0)
                  && near(acs->drawingStyle.hashSpacingPt, 2.50)
                  && near(acs->drawingStyle.marginWidthPt, 1.60)
                  && acs->drawingStyle.effectiveColorMode() == DrawingStyle::ColorMode::Monochrome,
              "ACS Document 1996 preset metrics match spec");
        const StylePreset* rsc = findPreset("RSC");
        CHECK(rsc && near(rsc->drawingStyle.bondLength * ptPerModel, 12.15)
                  && near(rsc->drawingStyle.bondSpacingPct, 20.0)
                  && near(rsc->drawingStyle.effectiveAtomFontSizePt(), 7.0)
                  && rsc->drawingStyle.fontFamily == QLatin1String("Arial"),
              "RSC preset metrics match spec");
        const StylePreset* jce = findPreset("JCE");
        CHECK(jce && near(jce->drawingStyle.bondLength * ptPerModel, 14.40)
                  && near(jce->drawingStyle.lineWidth, 0.70)
                  && near(jce->drawingStyle.captionFontSizePt, 11.4),
              "JCE preset metrics and 11.4 pt caption match spec");
        const StylePreset* beil = findPreset("Beilstein");
        CHECK(beil && near(beil->drawingStyle.bondLength * ptPerModel, 11.50)
                   && near(beil->drawingStyle.effectiveAtomFontSizePt(), 8.0),
              "Beilstein preset metrics match spec");
        const StylePreset* syn = findPreset("Synthesis / Synlett");
        CHECK(syn && near(syn->drawingStyle.bondLength * ptPerModel, 10.12)
                  && near(syn->drawingStyle.effectiveAtomFontSizePt(), 6.0),
              "Synthesis / Synlett preset metrics match spec");
        const StylePreset* wiley = findPreset("Wiley");
        CHECK(wiley && near(wiley->drawingStyle.bondLength * ptPerModel, 17.00)
                    && wiley->drawingStyle.captionFontFamily == QLatin1String("Times New Roman")
                    && near(wiley->drawingStyle.captionFontSizePt, 10.0),
              "Wiley preset metrics and Times New Roman caption match spec");
        const StylePreset* pres = findPreset("Presentation (16:9)");
        CHECK(pres && near(pres->drawingStyle.bondLength * ptPerModel, 24.00)
                   && near(pres->pageSettings.widthMm, 338.67)
                   && near(pres->pageSettings.heightMm, 190.5)
                   && pres->drawingStyle.effectiveColorMode() == DrawingStyle::ColorMode::CPK,
              "Presentation (16:9) preset metrics and slide size match spec");
        const StylePreset* pat = findPreset("Patent (USPTO)");
        CHECK(pat && near(pat->drawingStyle.bondLength * ptPerModel, 18.00)
                  && near(pat->pageSettings.widthMm, 215.9)
                  && near(pat->pageSettings.heightMm, 279.4),
              "Patent (USPTO) preset metrics and US Letter size match spec");
    }

    // Test 14: Physical unit conversions
    std::printf("--- Test 14: unit conversions ---\n");
    {
        auto near = [](double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; };
        CHECK(near(service.convertLength(72.0, "pt", "in"), 1.0), "72 pt == 1 in");
        CHECK(near(service.convertLength(1.0, "in", "mm"), 25.4), "1 in == 25.4 mm");
        CHECK(near(service.convertLength(2.54, "cm", "in"), 1.0), "2.54 cm == 1 in");
        CHECK(near(service.convertLength(service.convertLength(14.4, "pt", "cm"), "cm", "pt"), 14.4),
              "pt -> cm -> pt round-trips");
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        service.setDraftBondLengthInUnit(5.08, "mm");
        CHECK(near(service.draftBondLength(), 1.5, 1e-3), "5.08 mm sets bondLength to 1.5 model units");
        CHECK(near(service.draftBondLengthInUnit("pt"), 14.4, 1e-2), "draftBondLengthInUnit(pt) returns 14.4");
    }

    // Test 15: defaultNewDocumentPreset persistence and resolution
    std::printf("--- Test 15: defaultNewDocumentPreset ---\n");
    {
        QSignalSpy defSpy(&service, &SettingsService::defaultPresetChanged);
        service.setDefaultNewDocumentPreset("JCE");
        CHECK(service.defaultNewDocumentPreset() == QLatin1String("JCE") && defSpy.count() == 1,
              "setDefaultNewDocumentPreset updates property and emits signal");
        CHECK(SettingsService::resolveDefaultNewDocumentPreset().name == QLatin1String("JCE"),
              "resolveDefaultNewDocumentPreset returns selected preset");
        service.setDefaultNewDocumentPreset("ACD/ChemSketch");
        CHECK(SettingsService::resolveDefaultNewDocumentPreset().name == QLatin1String("ACD/ChemSketch"),
              "resolveDefaultNewDocumentPreset resets to ACD/ChemSketch");
    }

    // Test 16: .qtsstyle.json export/import round-trip and malformed rejection
    std::printf("--- Test 16: .qtsstyle.json export/import ---\n");
    {
        QTemporaryDir tmp;
        CHECK(tmp.isValid(), "temp dir created for style IO");
        const QString outPath = tmp.filePath("exported_test.qtsstyle.json");
        DrawingStyle custom = DrawingStyle::defaults();
        custom.bondSpacingPct = 24.5;
        custom.boldWidthPt = 2.75;
        custom.captionFontFamily = QStringLiteral("Georgia");
        custom.captionFontSizePt = 13.5;
        custom.setColorMode(DrawingStyle::ColorMode::CustomForeground);
        custom.customForegroundHex = QStringLiteral("#0055AA");
        PageSettings customPage = PageSettings::defaults();
        customPage.canvasMode = PageSettings::CanvasMode::Infinite;
        customPage.gridVisible = true;
        customPage.gridSpacingMm = 7.5;
        service.initializeDraft(custom, customPage);
        CHECK(service.exportStyleToFile(QUrl::fromLocalFile(outPath), QString()),
              "exportStyleToFile writes .qtsstyle.json");

        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        CHECK(service.importStyleFromFile(QUrl::fromLocalFile(outPath), true),
              "importStyleFromFile loads .qtsstyle.json");
        const DrawingStyle loaded = service.getDraftDrawingStyle();
        const PageSettings loadedPage = service.getDraftPageSettings();
        CHECK(std::abs(loaded.bondSpacingPct - 24.5) < 1e-4 &&
              std::abs(loaded.boldWidthPt - 2.75) < 1e-4 &&
              loaded.captionFontFamily == QLatin1String("Georgia") &&
              std::abs(loaded.captionFontSizePt - 13.5) < 1e-4 &&
              loaded.effectiveColorMode() == DrawingStyle::ColorMode::CustomForeground &&
              loaded.customForegroundHex == QLatin1String("#0055AA") &&
              loadedPage.canvasMode == PageSettings::CanvasMode::Infinite &&
              loadedPage.gridVisible &&
              std::abs(loadedPage.gridSpacingMm - 7.5) < 1e-4,
              "imported .qtsstyle.json preserves all Phase 1a style and page fields");
        CHECK(service.hasPreset("exported_test"), "imported style saved as custom preset");
        const int idx = service.getPresets().size() - 1;
        CHECK(service.deletePreset(idx), "cleanup imported custom preset");

        const QString badPath = tmp.filePath("bad.qtsstyle.json");
        QFile badFile(badPath);
        if (badFile.open(QIODevice::WriteOnly)) { badFile.write("{\"wrong\":true}"); badFile.close(); }
        QSignalSpy badSpy(&service, &SettingsService::presetError);
        CHECK(!service.importStyleFromFile(QUrl::fromLocalFile(badPath), false) && badSpy.count() == 1,
              "importStyleFromFile rejects JSON missing drawingStyle");
    }

    // Test 17: legacy v1 QJsonArray preset storage migration
    std::printf("--- Test 17: legacy v1 QJsonArray preset migration ---\n");
    {
        const QString presetsFile = SettingsService::defaultPresetsFilePath();
        QDir().mkpath(QFileInfo(presetsFile).dir().path());
        QJsonArray v1;
        QJsonObject legacyBuiltIn;
        legacyBuiltIn["name"] = "Default";
        legacyBuiltIn["isBuiltIn"] = true;
        v1.append(legacyBuiltIn);
        QJsonObject legacyCustom;
        legacyCustom["name"] = "LegacyLab";
        legacyCustom["isBuiltIn"] = false;
        legacyCustom["drawingStyle"] = QJsonObject{{"bondLength", 2.2}, {"lineWidth", 0.9}, {"fontFamily", "Arial"}, {"fontSize", 11}, {"monochrome", false}};
        legacyCustom["pageSettings"] = QJsonObject{{"widthMm", 210.0}, {"heightMm", 297.0}};
        v1.append(legacyCustom);
        QFile f(presetsFile);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(v1).toJson());
            f.close();
        }
        SettingsService migrated;
        CHECK(migrated.hasPreset("LegacyLab") && !migrated.hasPreset("Default"),
              "v1 QJsonArray migration keeps custom preset and replaces legacy built-in");
        CHECK(migrated.loadPresetByName("LegacyLab") && std::abs(migrated.draftBondLength() - 2.2) < 1e-4,
              "migrated custom preset retains legacy values");
        migrated.setDefaultNewDocumentPreset("RSC");
        QFile f2(presetsFile);
        CHECK(f2.open(QIODevice::ReadOnly), "migrated presets file is readable");
        const QJsonDocument v2Doc = QJsonDocument::fromJson(f2.readAll());
        f2.close();
        CHECK(v2Doc.isObject() && v2Doc.object()["schemaVersion"].toInt() == 2 &&
              v2Doc.object()["defaultNewDocumentPreset"].toString() == QLatin1String("RSC"),
              "saving after migration writes v2 schemaVersion=2 object");
        CHECK(migrated.deletePreset(migrated.getPresets().size() - 1), "cleanup LegacyLab preset");
        migrated.setDefaultNewDocumentPreset("ACD/ChemSketch");
    }

    // Test 18: Regression tests for CodeRabbit findings #25, #27, #28
    std::printf("--- Test 18: preset collision preservation, import overwrite prompt, patchDraftStyle isolation ---\n");
    {
        // #27: custom preset colliding with built-in name "RSC" is kept under disambiguated name
        const QString presetsFile = SettingsService::defaultPresetsFilePath();
        QDir().mkpath(QFileInfo(presetsFile).dir().path());
        QJsonObject collidingCustom;
        collidingCustom["name"] = "RSC";
        collidingCustom["isBuiltIn"] = false;
        collidingCustom["drawingStyle"] = QJsonObject{{"bondLength", 2.4}, {"lineWidth", 0.8}, {"fontFamily", "Arial"}, {"fontSize", 11}, {"monochrome", false}};
        collidingCustom["pageSettings"] = QJsonObject{{"widthMm", 210.0}, {"heightMm", 297.0}};
        QJsonObject rootObj;
        rootObj["schemaVersion"] = 2;
        rootObj["defaultNewDocumentPreset"] = "ACD/ChemSketch";
        rootObj["presets"] = QJsonArray{collidingCustom};
        QFile f(presetsFile);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(rootObj).toJson());
            f.close();
        }
        SettingsService collideSvc;
        CHECK(collideSvc.hasPreset("RSC") && collideSvc.hasPreset("RSC (Custom)"),
              "custom preset colliding with built-in RSC is preserved as RSC (Custom)");
        CHECK(collideSvc.loadPresetByName("RSC (Custom)") && std::abs(collideSvc.draftBondLength() - 2.4) < 1e-4,
              "preserved RSC (Custom) retains original custom bondLength");
        CHECK(collideSvc.loadPresetByName("RSC") && std::abs(collideSvc.draftBondLength() - 2.4) > 0.5,
              "built-in RSC preset remains intact");

        // Cleanup RSC (Custom)
        int rscCustomIdx = -1;
        const QVariantList plist = collideSvc.getPresets();
        for (int i = 0; i < plist.size(); ++i) {
            if (plist[i].toMap().value("name").toString() == QLatin1String("RSC (Custom)")) {
                rscCustomIdx = i;
                break;
            }
        }
        CHECK(rscCustomIdx >= 0 && collideSvc.deletePreset(rscCustomIdx), "cleanup RSC (Custom)");

        // #28: importStyleFromFile colliding with custom preset emits overwrite prompt instead of silently replacing
        collideSvc.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        collideSvc.setDraftBondLength(1.8);
        CHECK(collideSvc.savePreset("LabStyle", true), "save LabStyle custom preset");
        QTemporaryDir tmp;
        const QString impPath = tmp.filePath("LabStyle.qtsstyle.json");
        DrawingStyle incoming = DrawingStyle::defaults();
        incoming.bondLength = 3.2;
        collideSvc.initializeDraft(incoming, PageSettings::defaults());
        CHECK(collideSvc.exportStyleToFile(QUrl::fromLocalFile(impPath), QString()), "export incoming LabStyle");
        QSignalSpy owSpy(&collideSvc, &SettingsService::presetOverwritePrompt);
        CHECK(!collideSvc.importStyleFromFile(QUrl::fromLocalFile(impPath), true) && owSpy.count() == 1,
              "importStyleFromFile prompts instead of silently overwriting custom LabStyle");
        CHECK(collideSvc.loadPresetByName("LabStyle") && std::abs(collideSvc.draftBondLength() - 1.8) < 1e-4,
              "existing LabStyle custom preset remains unchanged after blocked import");
        CHECK(collideSvc.deletePreset(collideSvc.getPresets().size() - 1), "cleanup LabStyle preset");

        // #25: patchDraftStyle({fontSize: 12}) when draft == defaults() must not alter captionFontSizePt
        DrawingStyle def = DrawingStyle::defaults();
        collideSvc.initializeDraft(def, PageSettings::defaults());
        collideSvc.patchDraftStyle(QVariantMap{{QStringLiteral("fontSize"), 12}});
        const DrawingStyle patched = collideSvc.getDraftDrawingStyle();
        CHECK(std::abs(patched.effectiveAtomFontSizePt() - 12.0) < 1e-4 &&
              std::abs(patched.captionFontSizePt - 10.0) < 1e-4,
              "patchDraftStyle preserves omitted captionFontSizePt even when base == defaults()");
        const DrawingStyle migratedLegacy = DrawingStyle::fromJson(
            QJsonObject{{"bondLength", 1.5}, {"lineWidth", 0.6}, {"fontFamily", "Courier"}, {"fontSize", 12}, {"monochrome", false}},
            DrawingStyle::defaults(), true);
        CHECK(migratedLegacy.captionFontFamily == QLatin1String("Courier") &&
              std::abs(migratedLegacy.captionFontSizePt - 12.0) < 1e-4,
              "full legacy fromJson still migrates omitted caption font family and size");

        // matchingPresetName compares all visual/appearance fields (ignores preferredLengthUnit)
        QJsonObject acsJson = collideSvc.presetDrawingStyleJson("ACS Document 1996");
        CHECK(collideSvc.matchingPresetName(acsJson) == QLatin1String("ACS Document 1996"),
              "unmodified ACS Document 1996 matches preset name");
        QJsonObject unitChanged = acsJson;
        unitChanged["preferredLengthUnit"] = QStringLiteral("cm");
        CHECK(collideSvc.matchingPresetName(unitChanged) == QLatin1String("ACS Document 1996"),
              "changing preferredLengthUnit still matches ACS Document 1996");
        QJsonObject stereoChanged = acsJson;
        stereoChanged["showStereoLabels"] = !acsJson["showStereoLabels"].toBool();
        CHECK(collideSvc.matchingPresetName(stereoChanged).isEmpty(),
              "changing showStereoLabels clears preset match");
        QJsonObject modeChanged = acsJson;
        modeChanged["colorMode"] = QStringLiteral("cpk");
        CHECK(collideSvc.matchingPresetName(modeChanged).isEmpty(),
              "changing colorMode clears preset match");
    }

    // PR #32 review: presets / imported styles keep their PHYSICAL bond length when the
    // document's modelToMmScale differs from the one they were saved under.
    std::printf("--- Test PR32: preset/import bond length is physical across modelToMmScale ---\n");
    {
        const double defaultScale = 5.08 / 1.5;
        const double legacyScale = 2.54; // legacy doc: bondLength 2.0 model -> 5.08 mm
        CHECK(std::abs(DrawingStyle::defaults().rebasedToScale(legacyScale).bondLengthInUnit("mm") - 5.08) < 1e-9,
              "rebasedToScale keeps the physical bond length");
        DrawingStyle extreme = DrawingStyle::defaults();
        extreme.bondLength = 9.0;
        CHECK(std::abs(extreme.rebasedToScale(defaultScale / 100.0).bondLength - DrawingStyle::kMaxBondLength) < 1e-9,
              "rebasedToScale clamps a converted bond length to the editable range");
        DrawingStyle legacyLong = DrawingStyle::defaults();
        legacyLong.bondLength = 12.0;
        CHECK(legacyLong.rebasedToScale(legacyLong.modelToMmScale).bondLength == 12.0,
              "rebasedToScale to the same scale leaves bondLength untouched");

        SettingsService svc;
        DrawingStyle legacyDoc = DrawingStyle::defaults();
        legacyDoc.bondLength = 2.0;
        legacyDoc.modelToMmScale = legacyScale;
        legacyDoc.lineWidth = 0.77; // not identical to any built-in (defaults == ACS 1996 physically)
        svc.initializeDraft(legacyDoc, PageSettings::defaults());
        CHECK(svc.savePreset(QStringLiteral("PR32 Legacy Scale"), true), "save preset from a legacy-scale doc");

        DrawingStyle newDoc = DrawingStyle::defaults(); // scale 5.08/1.5
        svc.initializeDraft(newDoc, PageSettings::defaults());
        CHECK(svc.loadPresetByName(QStringLiteral("PR32 Legacy Scale")), "load that preset into a default-scale doc");
        const DrawingStyle loaded = svc.getDraftDrawingStyle();
        CHECK(std::abs(loaded.bondLengthInUnit("mm") - 5.08) < 1e-6 && std::abs(loaded.bondLength - 1.5) < 1e-6 &&
              std::abs(loaded.modelToMmScale - defaultScale) < 1e-12,
              "loadPreset converts bond length to the document's scale (5.08 mm, not 6.77 mm)");

        // matchingPresetName compares physically: the legacy doc's style matches the preset,
        // and so does the same physical style expressed in the default scale.
        CHECK(svc.matchingPresetName(legacyDoc.toJson()) == QLatin1String("PR32 Legacy Scale"),
              "matchingPresetName matches the preset in its own scale");
        DrawingStyle sameButDefaultScale = legacyDoc.rebasedToScale(defaultScale);
        CHECK(svc.matchingPresetName(sameButDefaultScale.toJson()) == QLatin1String("PR32 Legacy Scale"),
              "matchingPresetName matches the same physical style under another scale");
        DrawingStyle wrongPhysical = legacyDoc;
        wrongPhysical.modelToMmScale = defaultScale; // same model bondLength, different mm
        CHECK(svc.matchingPresetName(wrongPhysical.toJson()) != QLatin1String("PR32 Legacy Scale"),
              "matchingPresetName rejects a different physical bond length with equal model units");
        CHECK(svc.deletePreset(svc.getPresets().size() - 1), "cleanup PR32 preset");

        // Import: a .qtsstyle.json written under a legacy scale applies at the same physical size.
        QTemporaryDir tmp;
        const QString path = tmp.filePath("pr32_legacy.qtsstyle.json");
        QJsonObject root;
        root["schemaVersion"] = 1;
        root["name"] = "PR32 Import";
        root["drawingStyle"] = legacyDoc.toJson();
        QFile f(path);
        if (f.open(QIODevice::WriteOnly)) { f.write(QJsonDocument(root).toJson()); f.close(); }
        svc.initializeDraft(newDoc, PageSettings::defaults());
        CHECK(svc.importStyleFromFile(QUrl::fromLocalFile(path), false), "import legacy-scale style file");
        const DrawingStyle imported = svc.getDraftDrawingStyle();
        CHECK(std::abs(imported.bondLengthInUnit("mm") - 5.08) < 1e-6 && std::abs(imported.modelToMmScale - defaultScale) < 1e-12,
              "importStyleFromFile keeps the file's physical bond length under the document scale");

        // resetDraftToDefaults: defaults are 5.08 mm physically, whatever the doc scale.
        svc.initializeDraft(legacyDoc, PageSettings::defaults());
        svc.resetDraftToDefaults();
        CHECK(std::abs(svc.getDraftDrawingStyle().bondLengthInUnit("mm") - 5.08) < 1e-6 &&
              std::abs(svc.getDraftDrawingStyle().modelToMmScale - legacyScale) < 1e-12,
              "resetDraftToDefaults gives the default physical bond length under the doc scale");
    }

    // Test 19: Phase 1b importChemDrawStyleFromFile integration (self-contained fixture)
    std::printf("--- Test 19: importChemDrawStyleFromFile ---\n");
    {
        QTemporaryDir tmp;
        auto appendU16 = [](QByteArray& out, quint16 v) {
            out.append(static_cast<char>(v & 0xFF)); out.append(static_cast<char>((v >> 8) & 0xFF));
        };
        auto appendI32 = [](QByteArray& out, qint32 v) {
            const quint32 u = static_cast<quint32>(v);
            out.append(static_cast<char>(u & 0xFF)); out.append(static_cast<char>((u >> 8) & 0xFF));
            out.append(static_cast<char>((u >> 16) & 0xFF)); out.append(static_cast<char>((u >> 24) & 0xFF));
        };
        auto appendProp = [&](QByteArray& out, quint16 tag, const QByteArray& payload) {
            appendU16(out, tag); appendU16(out, static_cast<quint16>(payload.size())); out.append(payload);
        };
        QByteArray jce("VjCD0100\x04\x03\x02\x01\0\0\0\0\0\0\0\0\0\0", 22);
        appendU16(jce, 0x8000); appendI32(jce, 0);
        QByteArray bl; appendI32(bl, 0x000E6600); appendProp(jce, 0x0805, bl);
        QByteArray rel; appendU16(rel, 0x00B4); appendProp(jce, 0x0804, rel);
        QByteArray cap; appendU16(cap, 3); appendU16(cap, 0x0060); appendU16(cap, 0x00E4); appendU16(cap, 3);
        appendProp(jce, 0x080B, cap);
        appendU16(jce, 0x0000);
        const QString jcePath = tmp.filePath("JCE_2018_ChemDraw.cdx");
        QFile jf(jcePath);
        if (jf.open(QIODevice::WriteOnly)) { jf.write(jce); jf.close(); }
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        CHECK(service.importChemDrawStyleFromFile(QUrl::fromLocalFile(jcePath), true),
              "importChemDrawStyleFromFile imports JCE_2018_ChemDraw.cdx");
        const QVariantList presetsAfterJce = service.getPresets();
        const QVariantMap jceMap = presetsAfterJce.last().toMap();
        CHECK(jceMap.value("provenance").toString().startsWith(QLatin1String("Imported ChemDraw style")),
              "imported ChemDraw preset records provenance");
        CHECK(std::abs(jceMap.value("captionFontSizePt").toDouble() - 11.4) < 0.05,
              "imported JCE preset keeps 11.4 pt caption font size");
        CHECK(service.deletePreset(presetsAfterJce.size() - 1), "cleanup imported JCE preset");

        // Built-in collision disambiguation: "RSC" -> "RSC (ChemDraw)"
        const QString rscXml = tmp.filePath("RSC.cdxml");
        QFile xf(rscXml);
        if (xf.open(QIODevice::WriteOnly)) {
            xf.write("<CDXML Name=\"RSC\" BondLength=\"12.15\" BondSpacing=\"20\" LineWidth=\"0.40\"/>");
            xf.close();
        }
        CHECK(service.importChemDrawStyleFromFile(QUrl::fromLocalFile(rscXml), true),
              "importChemDrawStyleFromFile disambiguates built-in collision RSC -> RSC (ChemDraw)");
        CHECK(service.hasPreset("RSC (ChemDraw)"), "RSC (ChemDraw) preset created");

        // Custom collision emits overwrite prompt instead of overwriting
        QSignalSpy owSpy(&service, &SettingsService::presetOverwritePrompt);
        CHECK(!service.importChemDrawStyleFromFile(QUrl::fromLocalFile(rscXml), true) && owSpy.count() == 1,
              "re-importing colliding ChemDraw custom preset prompts for overwrite");
        CHECK(service.deletePreset(service.getPresets().size() - 1), "cleanup RSC (ChemDraw) preset");

        // Invalid file emits presetError
        const QString badCdx = tmp.filePath("invalid.cdx");
        QFile bf(badCdx);
        if (bf.open(QIODevice::WriteOnly)) { bf.write("not chemdraw"); bf.close(); }
        QSignalSpy errSpy(&service, &SettingsService::presetError);
        CHECK(!service.importChemDrawStyleFromFile(QUrl::fromLocalFile(badCdx), true) && errSpy.count() == 1,
              "invalid ChemDraw file emits presetError");

        // Scale preservation: importing BondLength=14.40 pt into a 2x scale doc keeps physical length 14.40 pt
        DrawingStyle doubleScale = DrawingStyle::defaults();
        doubleScale.modelToMmScale = 2.0 * (5.08 / 1.5);
        service.initializeDraft(doubleScale, PageSettings::defaults());
        const QString scaleXml = tmp.filePath("ScaleCheck.cdxml");
        QFile sf(scaleXml);
        if (sf.open(QIODevice::WriteOnly)) {
            sf.write("<CDXML Name=\"ScaleCheck\" BondLength=\"14.40\" LineWidth=\"0.60\"/>");
            sf.close();
        }
        CHECK(service.importChemDrawStyleFromFile(QUrl::fromLocalFile(scaleXml), true),
              "importChemDrawStyleFromFile imports ScaleCheck into 2x scale doc");
        CHECK(std::abs(service.draftBondLengthInUnit("pt") - 14.40) < 0.05 &&
              std::abs(service.draftBondLength() - 0.75) < 0.01 &&
              std::abs(service.getDraftDrawingStyleJson()["modelToMmScale"].toDouble() - doubleScale.modelToMmScale) < 1e-6,
              "imported bondLength adapts to 2x document scale while preserving 14.40 pt");
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        CHECK(service.loadPresetByName("ScaleCheck") &&
              std::abs(service.draftBondLengthInUnit("pt") - 14.40) < 0.05 &&
              std::abs(service.draftBondLength() - 1.5) < 0.01,
              "loadPresetByName adapts ScaleCheck back to 1x scale while preserving 14.40 pt");
        CHECK(service.deletePreset(service.getPresets().size() - 1), "cleanup ScaleCheck preset");

        // Stale provenance isolation: declined ChemDraw overwrite followed by JSON overwrite prompt
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        CHECK(service.savePreset("ProvLeak", true), "create ProvLeak custom preset");
        const QString leakCdx = tmp.filePath("ProvLeak.cdxml");
        QFile lf(leakCdx);
        if (lf.open(QIODevice::WriteOnly)) {
            lf.write("<CDXML Name=\"ProvLeak\" BondLength=\"15.00\" LineWidth=\"0.60\"/>");
            lf.close();
        }
        QSignalSpy leakSpy(&service, &SettingsService::presetOverwritePrompt);
        const double ptBeforeDecline = service.draftBondLengthInUnit("pt");
        QSignalSpy draftSpyDecline(&service, &SettingsService::draftChanged);
        CHECK(!service.importChemDrawStyleFromFile(QUrl::fromLocalFile(leakCdx), true) && leakSpy.count() == 1,
              "ChemDraw import prompts overwrite on ProvLeak");
        CHECK(std::abs(service.draftBondLengthInUnit("pt") - ptBeforeDecline) < 0.01 && draftSpyDecline.count() == 0,
              "declined/pending ChemDraw overwrite leaves previous draft intact and emits no draftChanged");
        // Decline implicitly and export/import a native .qtsstyle.json with the same name
        const QString leakJson = tmp.filePath("ProvLeak.qtsstyle.json");
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        service.setDraftBondLength(1.9);
        CHECK(service.exportStyleToFile(QUrl::fromLocalFile(leakJson), QString()), "export ProvLeak.qtsstyle.json");
        CHECK(!service.importStyleFromFile(QUrl::fromLocalFile(leakJson), true) && leakSpy.count() == 2,
              "JSON import prompts overwrite on ProvLeak");
        CHECK(service.savePreset("ProvLeak", true), "confirm JSON overwrite on ProvLeak");
        const QVariantMap leakMap = service.getPresets().last().toMap();
        CHECK(leakMap.value("name").toString() == QLatin1String("ProvLeak") &&
              leakMap.value("provenance").toString() == QLatin1String("Custom user preset"),
              "JSON overwrite does not inherit stale ChemDraw provenance");
        // Accepting a ChemDraw overwrite applies the imported style as draft and saves it
        service.initializeDraft(DrawingStyle::defaults(), PageSettings::defaults());
        CHECK(!service.importChemDrawStyleFromFile(QUrl::fromLocalFile(leakCdx), true), "ChemDraw re-import prompts again");
        CHECK(service.savePreset("ProvLeak", true) && std::abs(service.draftBondLengthInUnit("pt") - 15.00) < 0.05,
              "accepted ChemDraw overwrite applies imported draft");
        CHECK(service.getPresets().last().toMap().value("provenance").toString().startsWith(QLatin1String("Imported ChemDraw style")),
              "accepted ChemDraw overwrite keeps import provenance");
        CHECK(service.deletePreset(service.getPresets().size() - 1), "cleanup ProvLeak preset");

        // setBondLengthFromUnit clamps only in model units [kMinBondLength, kMaxBondLength]
        // so custom-scale documents accept the full Fixed Length validator range without
        // silent physical 1.5-200 pt distortion.
        DrawingStyle smallScale = DrawingStyle::defaults();
        smallScale.modelToMmScale = 1.0;
        smallScale.setBondLengthFromUnit(0.3, QStringLiteral("mm"));
        CHECK(std::abs(smallScale.bondLength - 0.3) < 1e-6 &&
                  std::abs(smallScale.bondLengthInUnit(QStringLiteral("mm")) - 0.3) < 1e-6,
              "setBondLengthFromUnit preserves 0.3 mm at modelToMmScale=1.0");
        DrawingStyle largeScale = DrawingStyle::defaults();
        largeScale.modelToMmScale = 10.0;
        largeScale.setBondLengthFromUnit(100.0, QStringLiteral("mm"));
        CHECK(std::abs(largeScale.bondLength - 10.0) < 1e-6 &&
                  std::abs(largeScale.bondLengthInUnit(QStringLiteral("mm")) - 100.0) < 1e-6,
              "setBondLengthFromUnit preserves 100.0 mm at modelToMmScale=10.0");
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
