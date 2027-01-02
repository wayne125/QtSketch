// tests/export_manager_test.cpp
// Tests for ExportManager class
#include <cmath>
#include <cstdio>
#include <QGuiApplication>
#include <QEventLoop>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QFile>
#include <QImage>
#include <QUrl>
#include <QVariantMap>
#include <QTimer>
#include <QThreadPool>
#include "app/AppPreferencesService.h"
#include "app/render/ExportManager.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

// Simple molfile for a benzene ring
static const QString benzeneMolfile =
    "\n"
    "  Marvin  02170812212D\n"
    "\n"
    "  6  6  0  0  0  0  0  0  0  0999 V2000\n"
    "   -0.6668    1.7792    0.0000 C   0  0  0  0  0  0  0  0  0  0  0\n"
    "    0.6668    1.7792    0.0000 C   0  0  0  0  0  0  0  0  0  0  0\n"
    "    1.3335    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0\n"
    "    0.6668   -1.7792    0.0000 C   0  0  0  0  0  0  0  0  0  0  0\n"
    "   -0.6668   -1.7792    0.0000 C   0  0  0  0  0  0  0  0  0  0  0\n"
    "   -1.3335    0.0000    0.0000 C   0  0  0  0  0  0  0  0  0  0  0\n"
    "  1  2  1  0  0  0  0\n"
    "  2  3  1  0  0  0  0\n"
    "  3  4  1  0  0  0  0\n"
    "  4  5  1  0  0  0  0\n"
    "  5  6  1  0  0  0  0\n"
    "  6  1  1  0  0  0  0\n"
    "M  END\n";

// Helper to wait for export to complete with timeout
bool waitForExport(ExportManager& manager, QSignalSpy& spy, int timeoutMs = 10000) {
    if (spy.count() > 0) return true;
    QEventLoop loop;
    QTimer timeoutTimer;
    timeoutTimer.setSingleShot(true);
    timeoutTimer.setInterval(timeoutMs);
    
    QObject::connect(&manager, &ExportManager::exportFinished, &loop, &QEventLoop::quit);
    QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
    
    if (spy.count() > 0) return true;
    timeoutTimer.start();
    loop.exec();
    
    return spy.count() > 0;
}

int main(int argc, char** argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication app(argc, argv);

    std::printf("--- ExportManager Tests ---\n\n");

    ExportManager manager;

    // Test 1: availableFormats
    std::printf("--- Test 1: availableFormats ---\n");
    QStringList formats = manager.availableFormats();
    CHECK(formats.contains("pdf"), "availableFormats includes pdf");
    CHECK(formats.contains("svg"), "availableFormats includes svg");
    CHECK(formats.contains("png"), "availableFormats includes png");

    // Test 2: defaultOptions
    std::printf("--- Test 2: defaultOptions ---\n");
    CHECK(!manager.defaultOptions("pdf").isEmpty(), "defaultOptions for pdf is non-empty");
    CHECK(!manager.defaultOptions("svg").isEmpty(), "defaultOptions for svg is non-empty");
    CHECK(!manager.defaultOptions("png").isEmpty(), "defaultOptions for png is non-empty");

    // Test 3-6: File-based tests
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        std::printf("[WARN] Could not create temp directory, skipping file-based tests\n");
    } else {
        // Test 3: PNG export
        std::printf("--- Test 3: exportToFile PNG ---\n");
        QString pngPath = tempDir.filePath("test_export.png");
        QUrl pngUrl = QUrl::fromLocalFile(pngPath);
        QSignalSpy spyPng(&manager, &ExportManager::exportFinished);
        manager.exportToFile(benzeneMolfile, pngUrl, "png");
        bool finished = waitForExport(manager, spyPng, 10000);
        CHECK(finished, "exportToFile PNG finished");
        CHECK(spyPng.count() == 1, "exportFinished signal emitted for PNG");
        QFile pngFile(pngPath);
        CHECK(pngFile.exists(), "PNG file was created");
        CHECK(pngFile.size() > 0, "PNG file is non-empty");
        QList<QVariant> args = spyPng.takeFirst();
        CHECK(args.size() == 2, "exportFinished has 2 arguments");
        CHECK(args[0].toBool() == true, "exportFinished success is true");
        CHECK(args[1].toString().isEmpty(), "exportFinished error is empty");
        pngFile.remove();

        // Test 4: SVG export
        std::printf("--- Test 4: exportToFile SVG ---\n");
        QString svgPath = tempDir.filePath("test_export.svg");
        QUrl svgUrl = QUrl::fromLocalFile(svgPath);
        QSignalSpy spySvg(&manager, &ExportManager::exportFinished);
        manager.exportToFile(benzeneMolfile, svgUrl, "svg");
        finished = waitForExport(manager, spySvg, 10000);
        CHECK(finished, "exportToFile SVG finished");
        CHECK(spySvg.count() == 1, "exportFinished signal emitted for SVG");
        QFile svgFile(svgPath);
        CHECK(svgFile.exists(), "SVG file was created");
        CHECK(svgFile.size() > 0, "SVG file is non-empty");
        args = spySvg.takeFirst();
        CHECK(args.size() == 2, "exportFinished has 2 arguments for SVG");
        CHECK(args[0].toBool() == true, "exportFinished success is true for SVG");
        svgFile.remove();

        // Test 5: PDF export
        std::printf("--- Test 5: exportToFile PDF ---\n");
        QString pdfPath = tempDir.filePath("test_export.pdf");
        QUrl pdfUrl = QUrl::fromLocalFile(pdfPath);
        QSignalSpy spyPdf(&manager, &ExportManager::exportFinished);
        manager.exportToFile(benzeneMolfile, pdfUrl, "pdf");
        finished = waitForExport(manager, spyPdf, 10000);
        CHECK(finished, "exportToFile PDF finished");
        CHECK(spyPdf.count() == 1, "exportFinished signal emitted for PDF");
        QFile pdfFile(pdfPath);
        CHECK(pdfFile.exists(), "PDF file was created");
        CHECK(pdfFile.size() > 0, "PDF file is non-empty");
        args = spyPdf.takeFirst();
        CHECK(args.size() == 2, "exportFinished has 2 arguments for PDF");
        CHECK(args[0].toBool() == true, "exportFinished success is true for PDF");
        pdfFile.remove();

        // Test 5b: document style/page settings actually flow through options
        // -- regression test for the old hardcoded-default-style bug (every
        // export used to ignore the real document's bondLength/page size
        // entirely, confirmed by direct code read before this fix).
        std::printf("--- Test 5b: custom drawingStyle/pageSettings via options ---\n");
        {
            QString customPath = tempDir.filePath("test_custom_style.png");
            QUrl customUrl = QUrl::fromLocalFile(customPath);
            QVariantMap drawingStyle;
            drawingStyle["bondLength"] = 1.5;
            drawingStyle["modelToMmScale"] = 10.0; // deliberately far from the 5.08/1.5 default
            QVariantMap opts;
            opts["drawingStyle"] = drawingStyle;
            QSignalSpy spyCustom(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, customUrl, "png", opts);
            bool customFinished = waitForExport(manager, spyCustom, 10000);
            CHECK(customFinished, "exportToFile with custom options finished");
            CHECK(QFile::exists(customPath), "custom-style PNG was created");

            // Also export with defaults (no options) for comparison.
            QString defaultPath = tempDir.filePath("test_default_style.png");
            QUrl defaultUrl = QUrl::fromLocalFile(defaultPath);
            QSignalSpy spyDefault(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, defaultUrl, "png");
            waitForExport(manager, spyDefault, 10000);

            QImage customImg(customPath);
            QImage defaultImg(defaultPath);
            CHECK(!customImg.isNull() && !defaultImg.isNull(), "both images load");
            // modelToMmScale=10.0 is roughly 3x the ~3.39 default, so the
            // custom-style PNG (same DPI) must come out noticeably larger --
            // confirms the style actually reached RenderScene, not just that
            // the call didn't crash.
            CHECK(customImg.width() > defaultImg.width() * 2,
                  "custom modelToMmScale produces a visibly larger export than the default");
            QFile::remove(customPath);
            QFile::remove(defaultPath);
        }

        std::printf("--- Test 5c: invalid drawingStyle values fall back like project load ---\n");
        {
            QString badPath = tempDir.filePath("test_bad_style.png");
            QString defaultPath = tempDir.filePath("test_default_style2.png");
            QVariantMap drawingStyle;
            drawingStyle["bondLength"] = 0.0;
            drawingStyle["modelToMmScale"] = -2.0;
            QVariantMap opts;
            opts["drawingStyle"] = drawingStyle;
            QSignalSpy spyBad(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(badPath), "png", opts);
            CHECK(waitForExport(manager, spyBad, 10000), "export with invalid style finished");
            CHECK(spyBad.count() == 1 && spyBad.takeFirst()[0].toBool(), "export with invalid style succeeded");
            QSignalSpy spyDefault(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(defaultPath), "png");
            waitForExport(manager, spyDefault, 10000);
            QImage badImg(badPath), defaultImg(defaultPath);
            CHECK(!badImg.isNull() && badImg.size() == defaultImg.size(),
                  "invalid bondLength/modelToMmScale are ignored (same size as defaults)");
            QFile::remove(badPath);
            QFile::remove(defaultPath);
        }

        std::printf("--- Test 5d: showExplicitH option propagates to drawingStyle ---\n");
        {
            const QString hOffPath = tempDir.filePath("test_explicit_h_off.png");
            const QString hOnPath = tempDir.filePath("test_explicit_h_on.png");
            QVariantMap optsOff;
            optsOff["showExplicitH"] = false;
            QVariantMap optsOn;
            optsOn["showExplicitH"] = true;
            QSignalSpy spyOff(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(hOffPath), "png", optsOff);
            CHECK(waitForExport(manager, spyOff, 10000) && spyOff.takeFirst()[0].toBool(),
                  "export with showExplicitH=false succeeded");
            QSignalSpy spyOn(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(hOnPath), "png", optsOn);
            CHECK(waitForExport(manager, spyOn, 10000) && spyOn.takeFirst()[0].toBool(),
                  "export with showExplicitH=true succeeded");
            const QImage imgOff(hOffPath);
            const QImage imgOn(hOnPath);
            CHECK(!imgOff.isNull() && !imgOn.isNull() && imgOn != imgOff,
                  "showExplicitH=true changes rendered benzene PNG versus false");
            QFile::remove(hOffPath);
            QFile::remove(hOnPath);
        }

        // Test 6: unsupported format
        std::printf("--- Test 6: exportToFile with unsupported format ---\n");
        QString bogusPath = tempDir.filePath("test_export.bogus");
        QUrl bogusUrl = QUrl::fromLocalFile(bogusPath);
        QSignalSpy spyBogus(&manager, &ExportManager::exportFinished);
        manager.exportToFile(benzeneMolfile, bogusUrl, "bogus_format");
        finished = waitForExport(manager, spyBogus, 10000);
        CHECK(finished, "exportToFile with bogus format finished");
        CHECK(spyBogus.count() == 1, "exportFinished signal emitted for bogus format");
        args = spyBogus.takeFirst();
        CHECK(args.size() == 2, "exportFinished has 2 arguments for bogus format");
        CHECK(args[0].toBool() == false, "exportFinished success is false for bogus format");
        CHECK(!args[1].toString().isEmpty(), "exportFinished error is non-empty for bogus format");

        // Test 7: case-insensitive format strings ("PNG", "SVG")
        std::printf("--- Test 7: case-insensitive format strings ---\n");
        QString upperPngPath = tempDir.filePath("test_upper.PNG");
        QSignalSpy spyUpper(&manager, &ExportManager::exportFinished);
        manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(upperPngPath), "PNG");
        CHECK(waitForExport(manager, spyUpper, 10000), "exportToFile with uppercase PNG finished");
        CHECK(spyUpper.count() == 1 && spyUpper.takeFirst()[0].toBool(), "uppercase PNG export succeeded");
        CHECK(QFileInfo::exists(upperPngPath), "uppercase PNG output file exists");
        QFile::remove(upperPngPath);

        // Test 8: batch grid rendering through in-memory Indigo buffer + atomic save, and cancelPendingExports
        std::printf("--- Test 8: batch grid export and cancellation ---\n");
        QString gridPngPath = tempDir.filePath("test_grid.png");
        QSignalSpy spyGrid(&manager, &ExportManager::exportFinished);
        manager.exportBatchGridToFile({benzeneMolfile, benzeneMolfile}, QUrl::fromLocalFile(gridPngPath), "png");
        CHECK(waitForExport(manager, spyGrid, 10000), "exportBatchGridToFile finished");
        CHECK(spyGrid.count() == 1 && spyGrid.takeFirst()[0].toBool(), "exportBatchGridToFile succeeded");
        CHECK(QFileInfo(gridPngPath).size() > 0, "grid PNG output file is non-empty");
        QFile::remove(gridPngPath);

        {
            const QString prefsPath = tempDir.filePath("export_prefs.json");
            AppPreferencesService prefs(prefsPath, false);
            prefs.setThemeMode("dark");
            prefs.setKeepCanvasPaperWhiteInDarkMode(false);
            prefs.setExportPngDpi(150);
            prefs.setExportPngBackground("transparent");
            prefs.setExportCropMarginPt(24.0);

            // Default crop margin only applies to Infinite canvas (matches PDF); paged output is unpadded.
            QVariantMap infinitePage;
            infinitePage["canvasMode"] = "infinite";
            QVariantMap infiniteOpts;
            infiniteOpts["pageSettings"] = infinitePage;

            QString prefPngPath = tempDir.filePath("test_pref_export.png");
            QSignalSpy spyPref(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(prefPngPath), "png", infiniteOpts);
            CHECK(waitForExport(manager, spyPref, 10000), "pref-driven PNG export finished");
            CHECK(spyPref.count() == 1 && spyPref.takeFirst()[0].toBool(), "pref-driven PNG export succeeded");
            QImage prefImg(prefPngPath);
            CHECK(!prefImg.isNull(), "pref-driven PNG loads");
            CHECK(prefImg.pixelColor(0, 0).alpha() == 0, "transparent background preference yields alpha=0 corner");

            // Verify dark strokes (not dark-mode light strokes) are rendered even with Dark Mode active.
            bool foundDarkStroke = false;
            for (int y = 0; y < prefImg.height() && !foundDarkStroke; ++y) {
                for (int x = 0; x < prefImg.width(); ++x) {
                    const QColor c = prefImg.pixelColor(x, y);
                    if (c.alpha() > 200 && c.red() < 60 && c.green() < 60 && c.blue() < 60) {
                        foundDarkStroke = true;
                        break;
                    }
                }
            }
            CHECK(foundDarkStroke, "export always renders dark publication strokes even in Dark Mode");

            // Stronger guard: output must be pixel-identical regardless of theme mode, so any
            // future wiring of Theme/themeMode into the export pipeline fails here.
            prefs.setThemeMode("light");
            QString lightPngPath = tempDir.filePath("test_pref_export_light.png");
            QSignalSpy spyLight(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(lightPngPath), "png", infiniteOpts);
            CHECK(waitForExport(manager, spyLight, 10000) && spyLight.takeFirst()[0].toBool(), "light-theme PNG export succeeded");
            QImage lightImg(lightPngPath);
            CHECK(!lightImg.isNull() && lightImg == prefImg, "export output identical in light and dark theme modes");
            QFile::remove(lightPngPath);
            prefs.setThemeMode("dark");

            // Explicit caller override still beats preference default.
            QString overridePath = tempDir.filePath("test_override_export.png");
            QVariantMap overrideOpts = infiniteOpts;
            overrideOpts["dpi"] = 600;
            overrideOpts["backgroundColor"] = "white";
            QSignalSpy spyOvr(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(overridePath), "png", overrideOpts);
            CHECK(waitForExport(manager, spyOvr, 10000) && spyOvr.takeFirst()[0].toBool(), "explicit override PNG succeeded");
            QImage ovrImg(overridePath);
            CHECK(!ovrImg.isNull() && ovrImg.width() > prefImg.width() * 3, "explicit dpi=600 overrides pref dpi=150");
            CHECK(ovrImg.pixelColor(0, 0).alpha() == 255 && ovrImg.pixelColor(0, 0).red() == 255,
                  "explicit white background overrides transparent pref");

            // Direct cropMarginPt check: 24 pt vs 0 pt at 150 DPI adds 2 * 24 * 150 / 72 = 100 px per axis.
            QString margin0Path = tempDir.filePath("test_crop_0pt.png");
            QVariantMap margin0Opts = infiniteOpts;
            margin0Opts["cropMarginPt"] = 0.0;
            QSignalSpy spyM0(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(margin0Path), "png", margin0Opts);
            CHECK(waitForExport(manager, spyM0, 10000) && spyM0.takeFirst()[0].toBool(), "cropMarginPt=0.0 override succeeded");
            QImage m0Img(margin0Path);
            CHECK(!m0Img.isNull() &&
                  std::abs((prefImg.width() - m0Img.width()) - 100) <= 1 &&
                  std::abs((prefImg.height() - m0Img.height()) - 100) <= 1,
                  "exportCropMarginPt=24 vs 0.0 adds 100 +/- 1 px per axis at 150 DPI");

            // Regression: paged document with default prefs must NOT receive the 24 pt default margin.
            QString pagedPath = tempDir.filePath("test_paged_default.png");
            QSignalSpy spyPaged(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(pagedPath), "png");
            CHECK(waitForExport(manager, spyPaged, 10000) && spyPaged.takeFirst()[0].toBool(), "paged default PNG export succeeded");
            QImage pagedImg(pagedPath);
            CHECK(!pagedImg.isNull() && std::abs(pagedImg.width() - m0Img.width()) <= 1 &&
                  std::abs(pagedImg.height() - m0Img.height()) <= 1,
                  "paged PNG default export has no crop margin padding");
            CHECK(!manager.defaultOptions("png").contains("cropMarginPt") &&
                  !manager.defaultOptions("svg").contains("cropMarginPt"),
                  "png/svg defaultOptions do not force cropMarginPt");
            QFile::remove(pagedPath);

            QFile::remove(margin0Path);
            QFile::remove(prefPngPath);
            QFile::remove(overridePath);
            prefs.resetToFactoryDefaults();
        }

        // Regression: PDF export must NOT force portrait A4 when caller omits page-size options.
        {
            QString landPath = tempDir.filePath("test_landscape.pdf");
            QVariantMap pageSettings;
            pageSettings["canvasMode"] = "paged";
            pageSettings["widthMm"] = 150.0;
            pageSettings["heightMm"] = 100.0;
            QVariantMap opts;
            opts["pageSettings"] = pageSettings;
            QSignalSpy spyLand(&manager, &ExportManager::exportFinished);
            manager.exportToFile(benzeneMolfile, QUrl::fromLocalFile(landPath), "pdf", opts);
            CHECK(waitForExport(manager, spyLand, 10000) && spyLand.takeFirst()[0].toBool(),
                  "landscape 150x100 mm PDF export succeeded");
            QFile lf(landPath);
            CHECK(lf.open(QIODevice::ReadOnly), "landscape PDF readable");
            const QByteArray pdfBytes = lf.readAll();
            lf.close();
            // 150 mm = 425.2 pt, 100 mm = 283.5 pt (must NOT be A4 595 x 842 pt)
            static const QRegularExpression mbRe(
                QStringLiteral("/MediaBox\\s*\\[\\s*([-0-9.]+)\\s+([-0-9.]+)\\s+([-0-9.]+)\\s+([-0-9.]+)\\s*\\]"));
            const QRegularExpressionMatch mb = mbRe.match(QString::fromLatin1(pdfBytes));
            const double wPt = mb.hasMatch() ? (mb.captured(3).toDouble() - mb.captured(1).toDouble()) : -1.0;
            const double hPt = mb.hasMatch() ? (mb.captured(4).toDouble() - mb.captured(2).toDouble()) : -1.0;
            CHECK(mb.hasMatch() && std::abs(wPt - (150.0 * 72.0 / 25.4)) < 1.5 && std::abs(hPt - (100.0 * 72.0 / 25.4)) < 1.5,
                  "PDF export preserves custom 150x100 mm landscape MediaBox instead of forcing A4 portrait");
            QFile::remove(landPath);
        }

        {
            ExportManager transient;
            transient.exportToFile(benzeneMolfile, QUrl::fromLocalFile(tempDir.filePath("transient.png")), "png");
            transient.cancelPendingExports();
        }
        QThreadPool::globalInstance()->waitForDone(5000);
        CHECK(true, "cancelPendingExports and ~ExportManager teardown complete cleanly");
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
