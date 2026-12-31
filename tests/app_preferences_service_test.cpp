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
#include "app/molecule/TemplateLibrary.h"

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

    // 11. Corrupt backup failure preserves original file
    {
        const QString path = dir.filePath("corrupt_guard/preferences.json");
        const QString corruptDir = path + QStringLiteral(".corrupt");
        QDir().mkpath(corruptDir); // directory blocks QFile::copy()
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly), "created corrupt file with blocked backup target");
        const QByteArray origBytes("{broken-json");
        f.write(origBytes);
        f.close();

        AppPreferencesService prefs(path, false);
        CHECK(!prefs.lastError().isEmpty() && prefs.lastError().contains(QLatin1String("preserved")),
              "failed corrupt backup records preserved error");
        QFile check(path);
        CHECK(check.open(QIODevice::ReadOnly) && check.readAll() == origBytes,
              "original corrupt preferences file preserved when backup fails");
    }

    // 12. Preserve trailing whitespace in filesystem paths & sync defaultStylePresetSnapshot
    {
        const QString path = dir.filePath("spaces/preferences.json");
        const QString spacedDir = dir.filePath(QStringLiteral("templates with trailing "));
        const QString spacedKet = dir.filePath(QStringLiteral("monomers with trailing .ket "));
        const QString spacedSession = dir.filePath(QStringLiteral("doc trailing.qtsketch "));
        {
            AppPreferencesService prefs(path, false);
            prefs.setCustomTemplatesDir(spacedDir);
            prefs.setCustomMonomerKetPath(spacedKet);
            prefs.setLastSessionFiles({spacedSession});
            prefs.setDefaultStylePreset(QStringLiteral("ACS Document 1996"));
            CHECK(prefs.localPathToUrl(spacedKet).toLocalFile() == spacedKet,
                  "localPathToUrl preserves trailing whitespace");
            CHECK(AppPreferencesService::defaultStylePresetSnapshot() == "ACS Document 1996",
                  "defaultStylePresetSnapshot updated by setDefaultStylePreset");
        }
        AppPreferencesService reloaded(path, false);
        CHECK(reloaded.customTemplatesDir() == spacedDir,
              "customTemplatesDir preserves trailing whitespace across reload");
        CHECK(reloaded.customMonomerKetPath() == spacedKet,
              "customMonomerKetPath preserves trailing whitespace across reload");
        CHECK(reloaded.lastSessionFiles().size() == 1 && reloaded.lastSessionFiles().first() == spacedSession,
              "lastSessionFiles preserves trailing whitespace across reload");
        reloaded.setDefaultStylePreset(QStringLiteral("ACD/ChemSketch"));
        CHECK(AppPreferencesService::defaultStylePresetSnapshot() == "ACD/ChemSketch",
              "defaultStylePresetSnapshot updated on reset to ACD/ChemSketch");
    }

    // 13. TemplateLibrary transactional in-place reload preserves catalog on open failure
    {
        QTemporaryDir tdir;
        CHECK(tdir.isValid(), "templateLibraryReloadInPlace: temp dir created");
        auto writeSdf = [&](const QString& name, const QByteArray& molName) {
            const QString p = tdir.filePath(name);
            QFile f(p);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(molName + "\n"
                        "  Test    01012600002D\n\n"
                        "  2  1  0  0  0  0  0  0  0  0999 V2000\n"
                        "    0.0000    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0  0\n"
                        "    1.5000    0.0000    0.0000 O   0  0  0  0  0  0  0  0  0  0  0  0\n"
                        "  1  2  1  0  0  0  0\n"
                        "M  END\n$$$$\n");
                f.close();
            }
            return p;
        };
        const QString fg1 = writeSdf(QStringLiteral("fg1.sdf"), "GrpA");
        const QString fg2 = writeSdf(QStringLiteral("fg2.sdf"), "GrpB");
        const QString unreadable = tdir.filePath(QStringLiteral("unreadable_dir.sdf"));
        QDir().mkpath(unreadable);

        TemplateLibrary lib(fg1, QString(), QString());
        TemplateLibrary* const stablePtr = &lib;
        CHECK(lib.functionalGroupNames() == QStringList({"GrpA"}) && lib.functionalGroup(QStringLiteral("GrpA")) >= 0,
              "templateLibraryReloadInPlace: initial load has GrpA");
        QString err;
        CHECK(lib.reload(fg2, QString(), QString(), &err) && err.isEmpty() &&
              stablePtr == &lib &&
              lib.functionalGroupNames() == QStringList({"GrpB"}) &&
              lib.functionalGroup(QStringLiteral("GrpA")) < 0 &&
              lib.functionalGroup(QStringLiteral("GrpB")) >= 0,
              "templateLibraryReloadInPlace: reload swaps records in place");
        CHECK(!lib.reload(unreadable, QString(), QString(), &err) &&
              err.contains(QLatin1String("unreadable_dir.sdf")) &&
              lib.functionalGroupNames() == QStringList({"GrpB"}) &&
              lib.functionalGroup(QStringLiteral("GrpB")) >= 0,
              "templateLibraryReloadInPlace: unreadable SDF reports error and keeps previous catalog");

        const QString badAll = tdir.filePath(QStringLiteral("bad_all.sdf"));
        {
            QFile bf(badAll);
            if (bf.open(QIODevice::WriteOnly)) { bf.write("not a molfile\n$$$$\n"); bf.close(); }
        }
        CHECK(!lib.reload(badAll, QString(), QString(), &err) &&
              !err.isEmpty() &&
              lib.functionalGroupNames() == QStringList({"GrpB"}),
              "templateLibraryReloadInPlace: all-invalid SDF rejected and preserves previous catalog");

        const QString partial = tdir.filePath(QStringLiteral("partial.sdf"));
        {
            QFile pf(partial);
            if (pf.open(QIODevice::WriteOnly)) {
                pf.write("not a molfile\n$$$$\n\n"
                         "GrpC\n  Test    01012600002D\n\n"
                         "  2  1  0  0  0  0  0  0  0  0999 V2000\n"
                         "    0.0000    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0  0\n"
                         "    1.5000    0.0000    0.0000 O   0  0  0  0  0  0  0  0  0  0  0  0\n"
                         "  1  2  1  0  0  0  0\nM  END\n$$$$\n");
                pf.close();
            }
        }
        CHECK(lib.reload(partial, QString(), QString(), &err) &&
              lib.functionalGroupNames() == QStringList({"GrpC"}) &&
              err.contains(QLatin1String("Skipped 1 invalid record(s)")),
              "templateLibraryReloadInPlace: partial-invalid SDF commits valid records and warns");
    }

    // 14. Blocked persistence: setters must not overwrite an unreadable/un-backup-able file
    {
        const QString path = dir.filePath("blocked/preferences.json");
        QDir().mkpath(path + QStringLiteral(".corrupt")); // directory blocks QFile::copy()
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly), "blocked: created corrupt file");
        const QByteArray origBytes("{broken-json");
        f.write(origBytes);
        f.close();
        AppPreferencesService prefs(path, false);
        prefs.setCompactDensity(true);
        prefs.setLastSessionFiles({QStringLiteral("C:/x.qtsketch")});
        {
            QFile check(path);
            CHECK(check.open(QIODevice::ReadOnly) && check.readAll() == origBytes,
                  "blocked: setters do not overwrite original preferences file");
        }
        CHECK(prefs.compactDensity() && prefs.lastError().contains(QLatin1String("not saved")),
              "blocked: in-memory change kept and truthful error reported");
        // Explicit reset is a deliberate replacement and unblocks persistence.
        prefs.resetToFactoryDefaults();
        QFile check2(path);
        CHECK(check2.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(check2.readAll()).isObject(),
              "blocked: explicit reset replaces the file");
    }

    // 15. Newer schemaVersion / unknown keys are preserved on rewrite
    {
        const QString path = dir.filePath("newer/preferences.json");
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly), "schema: created newer-version file");
        f.write(R"({"schemaVersion": 7, "migratedFromQtSettings": true, "themeMode": "dark", "futureKey": {"a": 1}})");
        f.close();
        {
            AppPreferencesService prefs(path, false);
            CHECK(prefs.themeMode() == "dark", "schema: known keys of newer file loaded");
            prefs.setCompactDensity(true);
        }
        QFile rf(path);
        CHECK(rf.open(QIODevice::ReadOnly), "schema: reopen rewritten file");
        const QJsonObject o = QJsonDocument::fromJson(rf.readAll()).object();
        CHECK(o.value("schemaVersion").toInt() == 7, "schema: newer schemaVersion not downgraded");
        CHECK(o.value("futureKey").toObject().value("a").toInt() == 1, "schema: unknown key preserved on save");
        CHECK(o.value("compactDensity").toBool(), "schema: new change persisted");
    }

    // 16. Library path validation
    {
        const QString path = dir.filePath("paths/preferences.json");
        AppPreferencesService prefs(path, false);
        prefs.setCustomTemplatesDir(dir.filePath("tpl"));
        const QString good = prefs.customTemplatesDir();
        prefs.setCustomTemplatesDir(QStringLiteral("relative/dir"));
        CHECK(prefs.customTemplatesDir() == good && !prefs.lastError().isEmpty(), "relative templates dir rejected");
        prefs.setCustomMonomerKetPath(QStringLiteral("rel.ket"));
        CHECK(prefs.customMonomerKetPath().isEmpty(), "relative monomer path rejected");
        prefs.setCustomTemplatesDir(QString());
        CHECK(prefs.customTemplatesDir().isEmpty(), "empty clears templates dir");
        CHECK(AppPreferencesService::isNetworkPath(QStringLiteral("\\\\host\\share\\x")), "UNC detected");
        CHECK(AppPreferencesService::isNetworkPath(QStringLiteral("//host/share/x")), "forward UNC detected");
        CHECK(!AppPreferencesService::isNetworkPath(QStringLiteral("C:/x")), "drive path not network");
        prefs.setStrictOfflineMode(true);
        prefs.setCustomTemplatesDir(QStringLiteral("\\\\host\\share\\tpl"));
        CHECK(prefs.customTemplatesDir().isEmpty(), "UNC templates dir rejected in Strict Offline");
        prefs.setCustomMonomerKetPath(QStringLiteral("//host/share/m.ket"));
        CHECK(prefs.customMonomerKetPath().isEmpty(), "UNC monomer path rejected in Strict Offline");
        prefs.setStrictOfflineMode(false);
        prefs.setCustomTemplatesDir(QStringLiteral("//host/share/tpl"));
        CHECK(prefs.customTemplatesDir() == QStringLiteral("//host/share/tpl"), "UNC allowed when not strict offline");
        CHECK(AppPreferencesService::customTemplatesDirSnapshot() == QStringLiteral("//host/share/tpl"), "snapshot has UNC when online");
        prefs.setStrictOfflineMode(true);
        CHECK(AppPreferencesService::customTemplatesDirSnapshot().isEmpty(), "snapshot hides UNC once Strict Offline enabled");
        {
            // Reloading while Strict Offline is enabled preserves the stored UNC path on disk
            // while keeping the active snapshot empty until Strict Offline is disabled.
            AppPreferencesService reloadedOffline(path, false);
            CHECK(reloadedOffline.strictOfflineMode() &&
                  reloadedOffline.customTemplatesDir() == QStringLiteral("//host/share/tpl"),
                  "reload under Strict Offline preserves stored UNC customTemplatesDir");
            CHECK(AppPreferencesService::customTemplatesDirSnapshot().isEmpty(),
                  "reloaded snapshot still hides UNC while Strict Offline is enabled");
            reloadedOffline.setStrictOfflineMode(false);
            CHECK(AppPreferencesService::customTemplatesDirSnapshot() == QStringLiteral("//host/share/tpl"),
                  "disabling Strict Offline after reload restores UNC customTemplatesDir snapshot");
        }
        prefs.setStrictOfflineMode(false);

        // Startup bootstrap corrupt-JSON recovery carries lastError to live singleton
        {
            const QString bootCorrupt = dir.filePath("bootstrap_corrupt/preferences.json");
            QDir().mkpath(QFileInfo(bootCorrupt).absolutePath());
            QFile cf(bootCorrupt);
            CHECK(cf.open(QIODevice::WriteOnly), "bootstrap corrupt: fixture created");
            cf.write("{ not valid json");
            cf.close();
            AppPreferencesService::applyStartupColorScheme(bootCorrupt);
            AppPreferencesService liveAfterBoot(bootCorrupt, false);
            CHECK(liveAfterBoot.lastError().contains(QStringLiteral(".corrupt")),
                  "startup bootstrap carries corrupt-JSON recovery error to live AppPreferencesService");
            AppPreferencesService secondLoad(bootCorrupt, false);
            CHECK(secondLoad.lastError().isEmpty(),
                  "bootstrap recovery error is consumed once");
        }

        // Import with relative path ignored
        const QString imp = dir.filePath("paths/import.json");
        QFile f(imp);
        CHECK(f.open(QIODevice::WriteOnly), "paths: import file created");
        f.write(R"({"customTemplatesDir": "relative", "customMonomerKetPath": "also/rel.ket"})");
        f.close();
        prefs.setCustomTemplatesDir(QString());
        CHECK(prefs.importPreferencesJson(imp) && prefs.customTemplatesDir().isEmpty() && prefs.customMonomerKetPath().isEmpty(),
              "import ignores relative library paths");

        // Importing an exported future-schema preferences file preserves schemaVersion & unknownKeys
        // and restores prior metadata if persistence fails during import.
        {
            const QString srcPath = dir.filePath("import_meta_src/preferences.json");
            const QString exportPath = dir.filePath("import_meta_export.json");
            const QString dstPath = dir.filePath("import_meta_dst/preferences.json");
            QDir().mkpath(QFileInfo(srcPath).absolutePath());
            {
                QFile sf(srcPath);
                CHECK(sf.open(QIODevice::WriteOnly), "import-meta: created future-schema source");
                sf.write(R"({"schemaVersion": 7, "migratedFromQtSettings": true, "themeMode": "dark", "futureKey": {"keep": 99}})");
                sf.close();
            }
            AppPreferencesService srcPrefs(srcPath, false);
            CHECK(srcPrefs.exportPreferencesJson(exportPath), "import-meta: exported future-schema prefs");

            AppPreferencesService dstPrefs(dstPath, false);
            CHECK(dstPrefs.importPreferencesJson(exportPath), "import-meta: imported future-schema prefs");
            dstPrefs.setCompactDensity(true);
            {
                QFile df(dstPath);
                CHECK(df.open(QIODevice::ReadOnly), "import-meta: read saved destination prefs");
                const QJsonObject saved = QJsonDocument::fromJson(df.readAll()).object();
                CHECK(saved.value("schemaVersion").toInt() == 7 &&
                          saved.value("futureKey").toObject().value("keep").toInt() == 99 &&
                          saved.value("compactDensity").toBool(),
                      "import-meta: imported schemaVersion=7 and futureKey preserved across subsequent saves");
            }

            // Failed save during import restores prior schemaVersion and unknownKeys
            const QString rollbackPath = dir.filePath("import_meta_rb/preferences.json");
            const QString otherImport = dir.filePath("import_meta_other.json");
            QDir().mkpath(QFileInfo(rollbackPath).absolutePath());
            {
                QFile rf(rollbackPath);
                CHECK(rf.open(QIODevice::WriteOnly), "import-meta rollback: seeded v5 file");
                rf.write(R"({"schemaVersion": 5, "migratedFromQtSettings": true, "themeMode": "light", "priorKey": "stay"})");
                rf.close();
                QFile of(otherImport);
                CHECK(of.open(QIODevice::WriteOnly), "import-meta rollback: seeded v9 import");
                of.write(R"({"schemaVersion": 9, "themeMode": "dark", "otherKey": 123})");
                of.close();
            }
            AppPreferencesService rbPrefs(rollbackPath, false);
            QFile::remove(rollbackPath);
            QDir().mkpath(rollbackPath); // block QSaveFile::commit() by turning target path into a directory
            CHECK(!rbPrefs.importPreferencesJson(otherImport), "import-meta rollback: import fails when target path is a directory");
            QDir().rmdir(rollbackPath);
            const QString rbExport = dir.filePath("import_meta_rb_check.json");
            CHECK(rbPrefs.exportPreferencesJson(rbExport), "import-meta rollback: export after rollback");
            {
                QFile ef(rbExport);
                CHECK(ef.open(QIODevice::ReadOnly), "import-meta rollback: read exported rollback state");
                const QJsonObject rbObj = QJsonDocument::fromJson(ef.readAll()).object();
                CHECK(rbObj.value("schemaVersion").toInt() == 5 &&
                          rbObj.value("priorKey").toString() == QLatin1String("stay") &&
                          !rbObj.contains(QLatin1String("otherKey")),
                      "import-meta rollback: prior schemaVersion=5 and priorKey restored on failed import save");
            }
        }
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
