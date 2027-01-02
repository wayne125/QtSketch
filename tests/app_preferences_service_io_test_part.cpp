// tests/app_preferences_service_io_test_part.cpp
#include <cstdio>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include "app/AppPreferencesService.h"
#include "app/molecule/TemplateLibrary.h"

void runAppPreferencesIoTests(const QTemporaryDir& dir, int& passCount, int& failCount) {
    auto check = [&](bool cond, const char* name, int line) {
        if (cond) { ++passCount; std::printf("[PASS] %s\n", name); }
        else { ++failCount; std::printf("[FAIL] %s (line %d)\n", name, line); }
    };
#define IO_CHECK(cond, name) check((cond), (name), __LINE__)

    // 11. Corrupt backup failure preserves original file
    {
        const QString path = dir.filePath("corrupt_guard/preferences.json");
        const QString corruptDir = path + QStringLiteral(".corrupt");
        QDir().mkpath(corruptDir); // directory blocks QFile::copy()
        QFile f(path);
        IO_CHECK(f.open(QIODevice::WriteOnly), "created corrupt file with blocked backup target");
        const QByteArray origBytes("{broken-json");
        f.write(origBytes);
        f.close();

        AppPreferencesService prefs(path, false);
        IO_CHECK(!prefs.lastError().isEmpty() && prefs.lastError().contains(QLatin1String("preserved")),
                 "failed corrupt backup records preserved error");
        QFile checkFile(path);
        IO_CHECK(checkFile.open(QIODevice::ReadOnly) && checkFile.readAll() == origBytes,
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
            IO_CHECK(prefs.localPathToUrl(spacedKet).toLocalFile() == spacedKet,
                     "localPathToUrl preserves trailing whitespace");
            IO_CHECK(AppPreferencesService::defaultStylePresetSnapshot() == "ACS Document 1996",
                     "defaultStylePresetSnapshot updated by setDefaultStylePreset");
        }
        AppPreferencesService reloaded(path, false);
        IO_CHECK(reloaded.customTemplatesDir() == spacedDir,
                 "customTemplatesDir preserves trailing whitespace across reload");
        IO_CHECK(reloaded.customMonomerKetPath() == spacedKet,
                 "customMonomerKetPath preserves trailing whitespace across reload");
        IO_CHECK(reloaded.lastSessionFiles().size() == 1 && reloaded.lastSessionFiles().first() == spacedSession,
                 "lastSessionFiles preserves trailing whitespace across reload");
        reloaded.setDefaultStylePreset(QStringLiteral("ACD/ChemSketch"));
        IO_CHECK(AppPreferencesService::defaultStylePresetSnapshot() == "ACD/ChemSketch",
                 "defaultStylePresetSnapshot updated on reset to ACD/ChemSketch");
    }

    // 13. TemplateLibrary transactional in-place reload preserves catalog on open failure
    {
        QTemporaryDir tdir;
        IO_CHECK(tdir.isValid(), "templateLibraryReloadInPlace: temp dir created");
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
        IO_CHECK(lib.functionalGroupNames() == QStringList({"GrpA"}) && lib.functionalGroup(QStringLiteral("GrpA")) >= 0,
                 "templateLibraryReloadInPlace: initial load has GrpA");
        QString err;
        IO_CHECK(lib.reload(fg2, QString(), QString(), &err) && err.isEmpty() &&
                 stablePtr == &lib &&
                 lib.functionalGroupNames() == QStringList({"GrpB"}) &&
                 lib.functionalGroup(QStringLiteral("GrpA")) < 0 &&
                 lib.functionalGroup(QStringLiteral("GrpB")) >= 0,
                 "templateLibraryReloadInPlace: reload swaps records in place");
        IO_CHECK(!lib.reload(unreadable, QString(), QString(), &err) &&
                 err.contains(QLatin1String("unreadable_dir.sdf")) &&
                 lib.functionalGroupNames() == QStringList({"GrpB"}) &&
                 lib.functionalGroup(QStringLiteral("GrpB")) >= 0,
                 "templateLibraryReloadInPlace: unreadable SDF reports error and keeps previous catalog");

        const QString badAll = tdir.filePath(QStringLiteral("bad_all.sdf"));
        {
            QFile bf(badAll);
            if (bf.open(QIODevice::WriteOnly)) { bf.write("not a molfile\n$$$$\n"); bf.close(); }
        }
        IO_CHECK(!lib.reload(badAll, QString(), QString(), &err) &&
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
        IO_CHECK(lib.reload(partial, QString(), QString(), &err) &&
                 lib.functionalGroupNames() == QStringList({"GrpC"}) &&
                 err.contains(QLatin1String("Skipped 1 invalid record(s)")),
                 "templateLibraryReloadInPlace: partial-invalid SDF commits valid records and warns");
    }

    // 14. Blocked persistence: setters must not overwrite an unreadable/un-backup-able file
    {
        const QString path = dir.filePath("blocked/preferences.json");
        QDir().mkpath(path + QStringLiteral(".corrupt")); // directory blocks QFile::copy()
        QFile f(path);
        IO_CHECK(f.open(QIODevice::WriteOnly), "blocked: created corrupt file");
        const QByteArray origBytes("{broken-json");
        f.write(origBytes);
        f.close();
        AppPreferencesService prefs(path, false);
        prefs.setCompactDensity(true);
        prefs.setLastSessionFiles({QStringLiteral("C:/x.qtsketch")});
        {
            QFile checkFile(path);
            IO_CHECK(checkFile.open(QIODevice::ReadOnly) && checkFile.readAll() == origBytes,
                     "blocked: setters do not overwrite original preferences file");
        }
        IO_CHECK(prefs.compactDensity() && prefs.lastError().contains(QLatin1String("not saved")),
                 "blocked: in-memory change kept and truthful error reported");
        // Explicit reset is a deliberate replacement and unblocks persistence.
        prefs.resetToFactoryDefaults();
        QFile check2(path);
        IO_CHECK(check2.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(check2.readAll()).isObject(),
                 "blocked: explicit reset replaces the file");
    }

    // 15. Newer schemaVersion / unknown keys are preserved on rewrite
    {
        const QString path = dir.filePath("newer/preferences.json");
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        IO_CHECK(f.open(QIODevice::WriteOnly), "schema: created newer-version file");
        f.write(R"({"schemaVersion": 7, "migratedFromQtSettings": true, "themeMode": "dark", "futureKey": {"a": 1}})");
        f.close();
        {
            AppPreferencesService prefs(path, false);
            IO_CHECK(prefs.themeMode() == "dark", "schema: known keys of newer file loaded");
            prefs.setCompactDensity(true);
        }
        QFile rf(path);
        IO_CHECK(rf.open(QIODevice::ReadOnly), "schema: reopen rewritten file");
        const QJsonObject o = QJsonDocument::fromJson(rf.readAll()).object();
        IO_CHECK(o.value("schemaVersion").toInt() == 7, "schema: newer schemaVersion not downgraded");
        IO_CHECK(o.value("futureKey").toObject().value("a").toInt() == 1, "schema: unknown key preserved on save");
        IO_CHECK(o.value("compactDensity").toBool(), "schema: new change persisted");
    }

    // 16. Library path validation, bootstrap recovery, import metadata rollback, and startup write failure
    {
        const QString path = dir.filePath("paths/preferences.json");
        AppPreferencesService prefs(path, false);
        prefs.setCustomTemplatesDir(dir.filePath("tpl"));
        const QString good = prefs.customTemplatesDir();
        prefs.setCustomTemplatesDir(QStringLiteral("relative/dir"));
        IO_CHECK(prefs.customTemplatesDir() == good && !prefs.lastError().isEmpty(), "relative templates dir rejected");
        prefs.setCustomMonomerKetPath(QStringLiteral("rel.ket"));
        IO_CHECK(prefs.customMonomerKetPath().isEmpty(), "relative monomer path rejected");
        prefs.setCustomTemplatesDir(QString());
        IO_CHECK(prefs.customTemplatesDir().isEmpty(), "empty clears templates dir");
        IO_CHECK(AppPreferencesService::isNetworkPath(QStringLiteral("\\\\host\\share\\x")), "UNC detected");
        IO_CHECK(AppPreferencesService::isNetworkPath(QStringLiteral("//host/share/x")), "forward UNC detected");
        IO_CHECK(!AppPreferencesService::isNetworkPath(QStringLiteral("C:/x")), "drive path not network");
        prefs.setStrictOfflineMode(true);
        prefs.setCustomTemplatesDir(QStringLiteral("\\\\host\\share\\tpl"));
        IO_CHECK(prefs.customTemplatesDir().isEmpty(), "UNC templates dir rejected in Strict Offline");
        prefs.setCustomMonomerKetPath(QStringLiteral("//host/share/m.ket"));
        IO_CHECK(prefs.customMonomerKetPath().isEmpty(), "UNC monomer path rejected in Strict Offline");
        prefs.setStrictOfflineMode(false);
        prefs.setCustomTemplatesDir(QStringLiteral("//host/share/tpl"));
        IO_CHECK(prefs.customTemplatesDir() == QStringLiteral("//host/share/tpl"), "UNC allowed when not strict offline");
        IO_CHECK(AppPreferencesService::customTemplatesDirSnapshot() == QStringLiteral("//host/share/tpl"), "snapshot has UNC when online");
        prefs.setStrictOfflineMode(true);
        IO_CHECK(AppPreferencesService::customTemplatesDirSnapshot().isEmpty(), "snapshot hides UNC once Strict Offline enabled");
        {
            AppPreferencesService reloadedOffline(path, false);
            IO_CHECK(reloadedOffline.strictOfflineMode() &&
                     reloadedOffline.customTemplatesDir() == QStringLiteral("//host/share/tpl"),
                     "reload under Strict Offline preserves stored UNC customTemplatesDir");
            IO_CHECK(AppPreferencesService::customTemplatesDirSnapshot().isEmpty(),
                     "reloaded snapshot still hides UNC while Strict Offline is enabled");
            reloadedOffline.setStrictOfflineMode(false);
            IO_CHECK(AppPreferencesService::customTemplatesDirSnapshot() == QStringLiteral("//host/share/tpl"),
                     "disabling Strict Offline after reload restores UNC customTemplatesDir snapshot");
        }
        prefs.setStrictOfflineMode(false);

        // Startup bootstrap corrupt-JSON recovery carries lastError to live singleton
        {
            const QString bootCorrupt = dir.filePath("bootstrap_corrupt/preferences.json");
            QDir().mkpath(QFileInfo(bootCorrupt).absolutePath());
            QFile cf(bootCorrupt);
            IO_CHECK(cf.open(QIODevice::WriteOnly), "bootstrap corrupt: fixture created");
            cf.write("{ not valid json");
            cf.close();
            AppPreferencesService::applyStartupColorScheme(bootCorrupt);
            AppPreferencesService liveAfterBoot(bootCorrupt, false);
            IO_CHECK(liveAfterBoot.lastError().contains(QStringLiteral(".corrupt")),
                     "startup bootstrap carries corrupt-JSON recovery error to live AppPreferencesService");
            AppPreferencesService secondLoad(bootCorrupt, false);
            IO_CHECK(secondLoad.lastError().isEmpty(),
                     "bootstrap recovery error is consumed once");
        }

        // Startup write failure & migration write failure both report lastError
        {
            const QString blocker = dir.filePath("startup_unwritable_parent");
            QFile bf(blocker);
            IO_CHECK(bf.open(QIODevice::WriteOnly), "startup write failure: blocker file created");
            bf.write("x");
            bf.close();
            const QString unwritablePrefs = blocker + QStringLiteral("/preferences.json");
            AppPreferencesService freshUnwritable(unwritablePrefs, false);
            IO_CHECK(freshUnwritable.lastError().contains(QLatin1String("Could not save preferences")),
                     "startup write failure on unwritable parent sets lastError");

            const QString iniPath = dir.filePath("startup_mig_unwritable.ini");
            QSettings legacy(iniPath, QSettings::IniFormat);
            legacy.beginGroup("ui");
            legacy.setValue("compactDensityV2", true);
            legacy.endGroup();
            legacy.sync();
            AppPreferencesService migUnwritable(unwritablePrefs, false);
            migUnwritable.migrateFromQSettings(legacy);
            IO_CHECK(migUnwritable.lastError().contains(QLatin1String("Could not save preferences")),
                     "migration write failure on unwritable parent sets lastError");
        }

        // Import with relative path ignored
        const QString imp = dir.filePath("paths/import.json");
        QFile f(imp);
        IO_CHECK(f.open(QIODevice::WriteOnly), "paths: import file created");
        f.write(R"({"customTemplatesDir": "relative", "customMonomerKetPath": "also/rel.ket"})");
        f.close();
        prefs.setCustomTemplatesDir(QString());
        IO_CHECK(prefs.importPreferencesJson(imp) && prefs.customTemplatesDir().isEmpty() && prefs.customMonomerKetPath().isEmpty(),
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
                IO_CHECK(sf.open(QIODevice::WriteOnly), "import-meta: created future-schema source");
                sf.write(R"({"schemaVersion": 7, "migratedFromQtSettings": true, "themeMode": "dark", "futureKey": {"keep": 99}})");
                sf.close();
            }
            AppPreferencesService srcPrefs(srcPath, false);
            IO_CHECK(srcPrefs.exportPreferencesJson(exportPath), "import-meta: exported future-schema prefs");

            AppPreferencesService dstPrefs(dstPath, false);
            IO_CHECK(dstPrefs.importPreferencesJson(exportPath), "import-meta: imported future-schema prefs");
            dstPrefs.setCompactDensity(true);
            {
                QFile df(dstPath);
                IO_CHECK(df.open(QIODevice::ReadOnly), "import-meta: read saved destination prefs");
                const QJsonObject saved = QJsonDocument::fromJson(df.readAll()).object();
                IO_CHECK(saved.value("schemaVersion").toInt() == 7 &&
                             saved.value("futureKey").toObject().value("keep").toInt() == 99 &&
                             saved.value("compactDensity").toBool(),
                         "import-meta: imported schemaVersion=7 and futureKey preserved across subsequent saves");
            }

            const QString rollbackPath = dir.filePath("import_meta_rb/preferences.json");
            const QString otherImport = dir.filePath("import_meta_other.json");
            QDir().mkpath(QFileInfo(rollbackPath).absolutePath());
            {
                QFile rf(rollbackPath);
                IO_CHECK(rf.open(QIODevice::WriteOnly), "import-meta rollback: seeded v5 file");
                rf.write(R"({"schemaVersion": 5, "migratedFromQtSettings": true, "themeMode": "light", "priorKey": "stay"})");
                rf.close();
                QFile of(otherImport);
                IO_CHECK(of.open(QIODevice::WriteOnly), "import-meta rollback: seeded v9 import");
                of.write(R"({"schemaVersion": 9, "themeMode": "dark", "otherKey": 123})");
                of.close();
            }
            AppPreferencesService rbPrefs(rollbackPath, false);
            QFile::remove(rollbackPath);
            QDir().mkpath(rollbackPath);
            IO_CHECK(!rbPrefs.importPreferencesJson(otherImport), "import-meta rollback: import fails when target path is a directory");
            QDir().rmdir(rollbackPath);
            const QString rbExport = dir.filePath("import_meta_rb_check.json");
            IO_CHECK(rbPrefs.exportPreferencesJson(rbExport), "import-meta rollback: export after rollback");
            {
                QFile ef(rbExport);
                IO_CHECK(ef.open(QIODevice::ReadOnly), "import-meta rollback: read exported rollback state");
                const QJsonObject rbObj = QJsonDocument::fromJson(ef.readAll()).object();
                IO_CHECK(rbObj.value("schemaVersion").toInt() == 5 &&
                             rbObj.value("priorKey").toString() == QLatin1String("stay") &&
                             !rbObj.contains(QLatin1String("otherKey")),
                         "import-meta rollback: prior schemaVersion=5 and priorKey restored on failed import save");
            }
        }
    }
#undef IO_CHECK
}
