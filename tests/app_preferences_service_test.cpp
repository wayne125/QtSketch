// tests/app_preferences_service_test.cpp
#include <cstdio>
#include <cmath>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include "app/AppPreferencesService.h"
#include "app/ClipboardMimeBuilder.h"
#include "app/molecule/EditableMolecule.h"

void runAppPreferencesIoTests(const QTemporaryDir& dir, int& passCount, int& failCount);

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

int main(int argc, char** argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication app(argc, argv);

    QTemporaryDir dir;
    CHECK(dir.isValid(), "temp dir created");

    // 1. Factory defaults
    {
        const QString path = dir.filePath("defaults/preferences.json");
        AppPreferencesService prefs(path, false);
        CHECK(prefs.themeMode() == "light", "default themeMode is light");
        CHECK(!prefs.effectiveDarkMode(), "default effectiveDarkMode is false");
        CHECK(!prefs.keepCanvasPaperWhiteInDarkMode(), "default keepCanvasPaperWhiteInDarkMode is false");
        CHECK(!prefs.compactDensity(), "default compactDensity is false");
        CHECK(prefs.defaultRibbonMode() == "classic", "default ribbonMode is classic");
        CHECK(!prefs.reducedMotion(), "default reducedMotion is false");
        CHECK(prefs.defaultShowRulers(), "default defaultShowRulers is true");
        CHECK(!prefs.defaultShowGrid(), "default defaultShowGrid is false");
        CHECK(prefs.defaultShowPageFrame(), "default defaultShowPageFrame is true");
        CHECK(prefs.defaultShowInspector(), "default defaultShowInspector is true");
        CHECK(prefs.startupBehavior() == "blank", "default startupBehavior is blank");
        CHECK(prefs.defaultStylePreset() == "ACD/ChemSketch", "default style preset is ACD/ChemSketch");
        CHECK(prefs.newDocColorModeOverride().isEmpty(), "default color override is empty");
        CHECK(prefs.defaultFgExpanded(), "default FG placement is expanded");
        CHECK(prefs.crashRecoveryIntervalSec() == 60, "default autosave interval is 60s");
        CHECK(!prefs.autoSaveSavedFilesInPlace(), "default autoSaveSavedFilesInPlace is false");
        CHECK(prefs.exportPngDpi() == 600, "default exportPngDpi is 600");
        CHECK(prefs.exportPngBackground() == "white", "default exportPngBackground is white");
        CHECK(std::abs(prefs.exportCropMarginPt() - 6.0) < 1e-6, "default exportCropMarginPt is 6.0");
        CHECK(!prefs.strictOfflineMode(), "default strictOfflineMode is false");
        CHECK(!prefs.allowPubChemNameLookup(), "default allowPubChemNameLookup is false");
        CHECK(!prefs.effectiveOnlineLookupAllowed(), "default effectiveOnlineLookupAllowed is false");
        CHECK(QFile::exists(path), "preferences.json written via QSaveFile");
    }

    // 2. Persistence round-trip & validation/clamping
    {
        const QString path = dir.filePath("persist/preferences.json");
        {
            AppPreferencesService prefs(path, false);
            prefs.setThemeMode("DARK");
            prefs.setKeepCanvasPaperWhiteInDarkMode(true);
            prefs.setCompactDensity(true);
            prefs.setDefaultRibbonMode("simplified");
            prefs.setReducedMotion(true);
            prefs.setDefaultShowRulers(false);
            prefs.setDefaultShowGrid(true);
            prefs.setDefaultShowPageFrame(false);
            prefs.setDefaultShowInspector(false);
            prefs.setStartupBehavior("restore");
            prefs.setLastSessionFiles({QStringLiteral("C:/a.qtsketch"), QStringLiteral("C:/b.qtsketch")});
            prefs.setDefaultStylePreset("ACS Document 1996");
            prefs.setDefaultFgExpanded(false);
            prefs.setCrashRecoveryIntervalSec(30);
            prefs.setAutoSaveSavedFilesInPlace(true);
            prefs.setCustomTemplatesDir("C:/my_templates");
            prefs.setCustomMonomerKetPath("C:/my_monomers.ket");
            prefs.setExportPngDpi(1200);
            prefs.setExportPngBackground("transparent");
            prefs.setExportCropMarginPt(999.0);
            CHECK(std::abs(prefs.exportCropMarginPt() - 36.0) < 1e-6, "exportCropMarginPt clamped to 36");
            prefs.setExportCropMarginPt(-10.0);
            CHECK(std::abs(prefs.exportCropMarginPt() - 0.0) < 1e-6, "exportCropMarginPt clamped to 0");
            prefs.setExportCropMarginPt(18.0);
            prefs.setExportPngDpi(310);
            CHECK(prefs.exportPngDpi() == 300, "invalid DPI normalized to nearest allowed (300)");
            prefs.setThemeMode("bogus");
            CHECK(prefs.themeMode() == "light", "invalid themeMode normalized to light");
            prefs.setThemeMode("dark");
        }
        AppPreferencesService reloaded(path, false);
        CHECK(reloaded.themeMode() == "dark" && reloaded.effectiveDarkMode(), "dark theme persisted");
        CHECK(reloaded.keepCanvasPaperWhiteInDarkMode(), "white paper option persisted");
        CHECK(reloaded.compactDensity(), "compactDensity persisted");
        CHECK(reloaded.defaultRibbonMode() == "simplified", "defaultRibbonMode persisted");
        CHECK(reloaded.reducedMotion(), "reducedMotion persisted");
        CHECK(!reloaded.defaultShowRulers() && reloaded.defaultShowGrid() && !reloaded.defaultShowPageFrame() && !reloaded.defaultShowInspector(),
              "workspace overlay defaults persisted");
        CHECK(reloaded.startupBehavior() == "restore" && reloaded.lastSessionFiles().size() == 2,
              "startup behavior and session files persisted");
        CHECK(reloaded.defaultStylePreset() == "ACS Document 1996", "defaultStylePreset persisted");
        CHECK(!reloaded.defaultFgExpanded(), "defaultFgExpanded persisted");
        CHECK(reloaded.crashRecoveryIntervalSec() == 30 && reloaded.autoSaveSavedFilesInPlace(),
              "autosave settings persisted");
        CHECK(reloaded.customTemplatesDir() == "C:/my_templates", "customTemplatesDir persisted");
        CHECK(reloaded.customMonomerKetPath() == "C:/my_monomers.ket", "customMonomerKetPath persisted");
        CHECK(reloaded.exportPngDpi() == 300 && reloaded.exportPngBackground() == "transparent" && std::abs(reloaded.exportCropMarginPt() - 18.0) < 1e-6,
              "export defaults persisted");
        CHECK(AppPreferencesService::exportPngDpiSnapshot() == 300, "exportPngDpiSnapshot updated");
        CHECK(AppPreferencesService::exportPngBackgroundSnapshot() == "transparent", "exportPngBackgroundSnapshot updated");
        CHECK(std::abs(AppPreferencesService::exportCropMarginPtSnapshot() - 18.0) < 1e-6, "exportCropMarginPtSnapshot updated");
    }

    // 3. Corrupt JSON recovery (.corrupt backup)
    {
        const QString path = dir.filePath("corrupt/preferences.json");
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly), "created corrupt file");
        f.write("{not valid json!!");
        f.close();

        AppPreferencesService prefs(path, false);
        CHECK(prefs.themeMode() == "light", "corrupt file falls back to defaults");
        CHECK(QFile::exists(path + ".corrupt"), "corrupt backup created");
        CHECK(!prefs.lastError().isEmpty(), "corrupt recovery recorded lastError");

        QFile rewritten(path);
        CHECK(rewritten.open(QIODevice::ReadOnly), "rewritten preferences.json readable");
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(rewritten.readAll(), &pe);
        CHECK(pe.error == QJsonParseError::NoError && doc.isObject(), "rewritten preferences.json is valid JSON");
    }

    // 4. One-time legacy QSettings migration
    {
        const QString iniPath = dir.filePath("legacy/ui.ini");
        QSettings legacy(iniPath, QSettings::IniFormat);
        legacy.beginGroup("ui");
        legacy.setValue("cpkColorsEnabled", false);
        legacy.setValue("allowPubChemNameLookup", true);
        legacy.setValue("compactDensityV2", true);
        legacy.setValue("ribbonMode", "simplified");
        legacy.setValue("fgFullStructure", false);
        legacy.setValue("panelState", "collapsed");
        legacy.endGroup();
        legacy.sync();

        const QString path = dir.filePath("legacy/preferences.json");
        AppPreferencesService prefs(path, false);
        prefs.migrateFromQSettings(legacy);
        CHECK(prefs.migratedFromQtSettings(), "migratedFromQtSettings flag set");
        CHECK(prefs.newDocColorModeOverride() == "monochrome", "disabled CPK migrated to monochrome override");
        CHECK(prefs.allowPubChemNameLookup(), "allowPubChemNameLookup migrated");
        CHECK(prefs.compactDensity(), "compactDensityV2 migrated");
        CHECK(prefs.defaultRibbonMode() == "simplified", "ribbonMode migrated");
        CHECK(!prefs.defaultFgExpanded(), "fgFullStructure migrated");
        CHECK(!prefs.defaultShowInspector(), "panelState collapsed migrated");

        // Reloading should preserve new values without re-running migration.
        prefs.setAllowPubChemNameLookup(false);
        prefs.setNewDocColorModeOverride("");
        AppPreferencesService reloaded(path, false);
        CHECK(reloaded.migratedFromQtSettings(), "migratedFromQtSettings persisted");
        CHECK(!reloaded.allowPubChemNameLookup(), "migrated override change stays persisted");
        CHECK(reloaded.newDocColorModeOverride().isEmpty(), "cleared color override stays cleared");
    }

    // 5. Strict Offline Mode precedence over allowPubChemNameLookup
    {
        const QString path = dir.filePath("privacy/preferences.json");
        AppPreferencesService prefs(path, false);
        QSignalSpy effSpy(&prefs, &AppPreferencesService::effectiveOnlineLookupAllowedChanged);
        prefs.setAllowPubChemNameLookup(true);
        CHECK(prefs.effectiveOnlineLookupAllowed(), "PubChem allowed when strictOffline=false");
        CHECK(!AppPreferencesService::isStrictOfflineModeActive(), "snapshot strictOffline is false");

        prefs.setStrictOfflineMode(true);
        CHECK(!prefs.effectiveOnlineLookupAllowed(), "strictOffline overrides allowPubChemNameLookup");
        CHECK(prefs.allowPubChemNameLookup(), "allowPubChemNameLookup preference preserved under strictOffline");
        CHECK(AppPreferencesService::isStrictOfflineModeActive(), "snapshot strictOffline is true");
        CHECK(effSpy.count() == 2, "effectiveOnlineLookupAllowedChanged emitted on both transitions");

        prefs.setStrictOfflineMode(false);
        CHECK(prefs.effectiveOnlineLookupAllowed(), "disabling strictOffline restores saved PubChem allowance");
        CHECK(!AppPreferencesService::isStrictOfflineModeActive(), "snapshot strictOffline cleared");
    }

    // 6. System theme mode signal transitions
    {
        const QString path = dir.filePath("sys/preferences.json");
        AppPreferencesService prefs(path, false);
        QSignalSpy darkSpy(&prefs, &AppPreferencesService::effectiveDarkModeChanged);
        prefs.setThemeMode("system");
        prefs.simulateSystemColorSchemeForTesting(Qt::ColorScheme::Dark);
        CHECK(prefs.effectiveDarkMode(), "system Dark switches effectiveDarkMode to true");
        prefs.simulateSystemColorSchemeForTesting(Qt::ColorScheme::Light);
        CHECK(!prefs.effectiveDarkMode(), "system Light switches effectiveDarkMode to false");
        CHECK(darkSpy.count() >= 2, "effectiveDarkModeChanged emitted on system scheme flips");
    }

    // 7. Export, import, invalid import guard, and reset
    {
        const QString path = dir.filePath("backup/preferences.json");
        const QString exportPath = dir.filePath("backup/exported.json");
        const QString badImportPath = dir.filePath("backup/bad.json");
        AppPreferencesService prefs(path, false);
        prefs.setThemeMode("dark");
        prefs.setExportPngDpi(1200);
        prefs.setStrictOfflineMode(true);
        CHECK(prefs.exportPreferencesJson(exportPath), "exportPreferencesJson succeeded");

        QSignalSpy migSpy(&prefs, &AppPreferencesService::migratedFromQtSettingsChanged);
        prefs.resetToFactoryDefaults();
        CHECK(migSpy.count() == 1, "resetToFactoryDefaults emits migratedFromQtSettingsChanged on transition");
        CHECK(prefs.themeMode() == "light" && prefs.exportPngDpi() == 600 && !prefs.strictOfflineMode(),
              "resetToFactoryDefaults restored defaults");

        QFile bad(badImportPath);
        CHECK(bad.open(QIODevice::WriteOnly), "created bad import json");
        bad.write("[1,2,3]");
        bad.close();
        CHECK(!prefs.importPreferencesJson(badImportPath), "invalid import JSON rejected");
        CHECK(prefs.themeMode() == "light", "failed import leaves current preferences intact");

        CHECK(prefs.importPreferencesJson(exportPath), "importPreferencesJson succeeded");
        CHECK(prefs.themeMode() == "dark" && prefs.exportPngDpi() == 1200 && prefs.strictOfflineMode(),
              "imported preferences applied");
        prefs.resetToFactoryDefaults();
    }

    // 8. applyStartupColorScheme primes static snapshots & strictOffline before QML loads
    {
        const QString startupPath = dir.filePath("startup/preferences.json");
        QDir().mkpath(QFileInfo(startupPath).absolutePath());
        QFile sf(startupPath);
        CHECK(sf.open(QIODevice::WriteOnly), "created startup preferences.json");
        QJsonObject obj;
        obj.insert(QStringLiteral("themeMode"), QStringLiteral("dark"));
        obj.insert(QStringLiteral("strictOfflineMode"), true);
        obj.insert(QStringLiteral("exportPngDpi"), 1200);
        obj.insert(QStringLiteral("newDocColorModeOverride"), QStringLiteral("monochrome"));
        obj.insert(QStringLiteral("defaultShowGrid"), true);
        obj.insert(QStringLiteral("defaultShowPageFrame"), false);
        sf.write(QJsonDocument(obj).toJson());
        sf.close();

        AppPreferencesService::setStrictOfflineModeForTesting(false);
        AppPreferencesService::applyStartupColorScheme(startupPath);
        CHECK(AppPreferencesService::isStrictOfflineModeActive(), "startup bootstrap primes strictOffline snapshot");
        CHECK(AppPreferencesService::exportPngDpiSnapshot() == 1200, "startup bootstrap primes exportPngDpi snapshot");
        CHECK(AppPreferencesService::newDocColorModeOverrideSnapshot() == "monochrome",
              "startup bootstrap primes newDocColorModeOverride snapshot");
        CHECK(AppPreferencesService::defaultShowGridSnapshot(), "startup bootstrap primes defaultShowGrid snapshot");
        CHECK(!AppPreferencesService::defaultShowPageFrameSnapshot(), "startup bootstrap primes defaultShowPageFrame snapshot");

        AppPreferencesService reset(startupPath, false);
        reset.resetToFactoryDefaults();
    }

    // 9. localPathToUrl preserves reserved URL characters (#, ?, %, space)
    {
        const QString path = dir.filePath("urls/preferences.json");
        AppPreferencesService prefs(path, false);
        const QString tricky = dir.filePath(QStringLiteral("projects/run#1%20sample?.qtsketch"));
        const QUrl u = prefs.localPathToUrl(tricky);
        CHECK(u.isLocalFile() && u.toLocalFile() == tricky,
              "localPathToUrl preserves #, %, ?, and spaces without fragment truncation");
        const QUrl alreadyUrl = QUrl::fromLocalFile(tricky);
        CHECK(prefs.localPathToUrl(alreadyUrl.toString(QUrl::FullyEncoded)).toLocalFile() == tricky,
              "localPathToUrl preserves existing file URL");
    }

    // 10. importPreferencesJson returns false when saveToDisk fails
    {
        const QString blockerFile = dir.filePath("unwritable_parent");
        QFile bf(blockerFile);
        CHECK(bf.open(QIODevice::WriteOnly), "created blocker file for unwritable parent");
        bf.write("x");
        bf.close();

        const QString exportPath = dir.filePath("unwritable/exported.json");
        {
            AppPreferencesService src(dir.filePath("unwritable/src.json"), false);
            src.setThemeMode("dark");
            CHECK(src.exportPreferencesJson(exportPath), "exported valid JSON for failed-save import test");
        }
        AppPreferencesService badTarget(blockerFile + QStringLiteral("/preferences.json"), false);
        QSignalSpy badMigSpy(&badTarget, &AppPreferencesService::migratedFromQtSettingsChanged);
        CHECK(!badTarget.importPreferencesJson(exportPath),
              "importPreferencesJson returns false when saveToDisk fails");
        CHECK(!badTarget.lastError().isEmpty() && badTarget.lastError().contains(QLatin1String("restored")),
              "importPreferencesJson records restored error when saveToDisk fails");
        CHECK(badTarget.themeMode() == "light",
              "failed save during import restores previous live preferences");
        CHECK(badMigSpy.count() == 0,
              "failed save during import does not emit migratedFromQtSettingsChanged");
    }

    runAppPreferencesIoTests(dir, g_pass, g_fail);

    // 17. Phase 3 preferences, clamping, snapshots, JSON round-trip
    {
        const QString p3Path = dir.filePath("phase3/preferences.json");
        {
            AppPreferencesService prefs(p3Path, false);
            CHECK(prefs.undoMaxSteps() == 200, "phase3 default undoMaxSteps == 200");
            CHECK(prefs.undoMaxMemoryMiB() == 64, "phase3 default undoMaxMemoryMiB == 64");
            CHECK(prefs.wheelMode() == "zoom", "phase3 default wheelMode == zoom");
            CHECK(std::abs(prefs.wheelZoomFactor() - 1.15) < 1e-6, "phase3 default wheelZoomFactor == 1.15");
            CHECK(prefs.atomSnapRadiusPx() == 14, "phase3 default atomSnapRadiusPx == 14");
            CHECK(prefs.validationMode() == "live", "phase3 default validationMode == live");
            CHECK(prefs.checkValence() && prefs.checkStereo() && prefs.checkOverlapAtoms() &&
                      prefs.checkOverlapBonds() && prefs.checkRadicals() && prefs.checkQueryRGroups(),
                  "phase3 all 6 validation rules default true");
            CHECK(prefs.clipboardCopyPng() && prefs.clipboardCopySvg() &&
                      prefs.clipboardCopyMolfile() && prefs.clipboardCopySmiles(),
                  "phase3 all 4 clipboard formats default true");

            prefs.setUndoMaxSteps(9999);
            CHECK(prefs.undoMaxSteps() == 500, "undoMaxSteps clamped high to 500");
            prefs.setUndoMaxSteps(1);
            CHECK(prefs.undoMaxSteps() == 25, "undoMaxSteps clamped low to 25");
            prefs.setUndoMaxMemoryMiB(1024);
            CHECK(prefs.undoMaxMemoryMiB() == 256, "undoMaxMemoryMiB clamped high to 256");
            prefs.setUndoMaxMemoryMiB(2);
            CHECK(prefs.undoMaxMemoryMiB() == 16, "undoMaxMemoryMiB clamped low to 16");
            prefs.setWheelMode("PAN");
            prefs.setWheelZoomFactor(2.5);
            CHECK(std::abs(prefs.wheelZoomFactor() - 1.35) < 1e-6, "wheelZoomFactor clamped high to 1.35");
            prefs.setWheelZoomFactor(std::numeric_limits<double>::quiet_NaN());
            CHECK(std::abs(prefs.wheelZoomFactor() - 1.15) < 1e-6, "wheelZoomFactor NaN falls back to 1.15");
            prefs.setWheelZoomFactor(1.22);
            prefs.setAtomSnapRadiusPx(99);
            CHECK(prefs.atomSnapRadiusPx() == 28, "atomSnapRadiusPx clamped high to 28");
            prefs.setAtomSnapRadiusPx(1);
            CHECK(prefs.atomSnapRadiusPx() == 6, "atomSnapRadiusPx clamped low to 6");
            prefs.setAtomSnapRadiusPx(18);
            prefs.setValidationMode("ON_DEMAND");
            prefs.setCheckRadicals(false);
            prefs.setCheckStereo(false);
            prefs.setClipboardCopySvg(false);
            prefs.setClipboardCopySmiles(false);

            CHECK(AppPreferencesService::undoMaxStepsSnapshot() == 25, "undoMaxStepsSnapshot synced");
            CHECK(AppPreferencesService::undoMaxMemoryMiBSnapshot() == 16, "undoMaxMemoryMiBSnapshot synced");
            const auto vr = AppPreferencesService::validationRulesSnapshot();
            CHECK(vr.valence && !vr.stereo && !vr.radicals && vr.overlapAtoms && vr.overlapBonds && vr.queryRGroups,
                  "validationRulesSnapshot synced");
            const auto cf = AppPreferencesService::clipboardFormatsSnapshot();
            CHECK(cf.png && !cf.svg && cf.molfile && !cf.smiles, "clipboardFormatsSnapshot synced");
        }
        AppPreferencesService reloaded(p3Path, false);
        CHECK(reloaded.undoMaxSteps() == 25 && reloaded.undoMaxMemoryMiB() == 16 &&
                  reloaded.wheelMode() == "pan" && std::abs(reloaded.wheelZoomFactor() - 1.22) < 1e-6 &&
                  reloaded.atomSnapRadiusPx() == 18 && reloaded.validationMode() == "on_demand" &&
                  !reloaded.checkStereo() && !reloaded.checkRadicals() &&
                  !reloaded.clipboardCopySvg() && !reloaded.clipboardCopySmiles(),
              "phase3 preferences round-trip cleanly from disk");
    }

    // 18. ClipboardMimeBuilder multi-format MIME assembly
    {
        EditableMolecule mol(QStringLiteral("CCO"));
        CHECK(mol.isValid(), "ethanol valid for ClipboardMimeBuilder test");
        const QString molfile = mol.toMolfile().value;
        DrawingStyle ds = DrawingStyle::defaults();

        AppPreferencesService::ClipboardFormatsSnapshot allOn{true, true, true, true};
        auto mimeAll = ClipboardMimeBuilder::buildFragmentMimeData(
            mol, molfile, QJsonObject(), ds, false, allOn, 150, QStringLiteral("white"), 6.0);
        CHECK(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kQtSketchFragmentMime)),
              "clipboard has internal QtSketch fragment MIME");
        CHECK(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kPngMime)) && mimeAll->hasImage(),
              "clipboard has PNG MIME and QImage");
        CHECK(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kSvgMime)),
              "clipboard has SVG MIME");
        CHECK(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kMdlMolfileMime)),
              "clipboard has MDL Molfile MIME");
        CHECK(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kDaylightSmilesMime)),
              "clipboard has SMILES MIME");
        CHECK(mimeAll->text() == QString::fromUtf8(mimeAll->data(QLatin1String(ClipboardMimeBuilder::kDaylightSmilesMime))),
              "clipboard plain text prefers SMILES when enabled");

        AppPreferencesService::ClipboardFormatsSnapshot molOnly{false, false, true, false};
        auto mimeMol = ClipboardMimeBuilder::buildFragmentMimeData(
            mol, molfile, QJsonObject(), ds, false, molOnly, 150, QStringLiteral("white"), 6.0);
        CHECK(mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kQtSketchFragmentMime)) &&
                  !mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kPngMime)) &&
                  !mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kSvgMime)) &&
                  !mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kDaylightSmilesMime)) &&
                  mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kMdlMolfileMime)) &&
                  mimeMol->text() == molfile,
              "clipboard respects per-format toggles and falls back text to molfile");

        AppPreferencesService::ClipboardFormatsSnapshot noneExternal{false, false, false, false};
        auto mimeNone = ClipboardMimeBuilder::buildFragmentMimeData(
            mol, molfile, QJsonObject(), ds, false, noneExternal, 150, QStringLiteral("white"), 6.0);
        CHECK(mimeNone->hasFormat(QLatin1String(ClipboardMimeBuilder::kQtSketchFragmentMime)) &&
                  !mimeNone->hasText(),
              "clipboard omits external text when molfile & smiles off but keeps lossless internal MIME");
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
