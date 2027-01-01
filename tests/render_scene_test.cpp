// tests/render_scene_test.cpp
// Tests for RenderScene class
#include <cstdio>
#include <cmath>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QFontDatabase>
#include <QFontInfo>
#include "app/render/RenderScene.h"
#include "app/render/Exporter.h"
#include "app/render/ChemImageProvider.h"
#include "app/molecule/RenderPrimitives.h"
#include "app/molecule/DrawingStyle.h"
#include "app/molecule/PageSettings.h"
#include "app/molecule/EditableMolecule.h"
#include "indigo.h"
#include <algorithm>
#include <QTemporaryDir>
#include <QFile>
#include <QFileInfo>
#include <memory>
#include <QSvgRenderer>
#include <QBuffer>
#include <QRegularExpression>
#include <QEventLoop>
#include <QTimer>
#include <QQuickImageResponse>

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

int main(int argc, char** argv) {
    // RenderScene constructs real QFont/QFontMetricsF and paints via QPainter --
    // this needs the GUI platform plugin initialized (QGuiApplication), not just
    // QCoreApplication or no Application object at all (confirmed real crash,
    // 0xC0000602 fail-fast, before this fix).
    QGuiApplication app(argc, argv);
    std::printf("--- RenderScene Tests ---\n\n");

    // Test 1: build with minimal RenderPrimitives returns true
    std::printf("--- Test 1: build with minimal primitives ---\n");
    RenderScene scene;
    
    // Create minimal RenderPrimitives with 2 atoms and 1 bond
    RenderPrimitives prims;
    
    AtomPrim atom1;
    atom1.id = 0;
    atom1.x = 0.0;
    atom1.y = 0.0;
    atom1.label = "C";
    atom1.element = "C";
    prims.atoms.append(atom1);
    
    AtomPrim atom2;
    atom2.id = 1;
    atom2.x = 1.5;
    atom2.y = 0.0;
    atom2.label = "C";
    atom2.element = "C";
    prims.atoms.append(atom2);
    
    BondPrim bond1;
    bond1.id = 0;
    bond1.begin = 0;
    bond1.end = 1;
    bond1.type = 1;
    prims.bonds.append(bond1);
    
    DrawingStyle style;
    style.modelToMmScale = 5.08 / 1.5;
    
    PageSettings page;
    
    bool built = scene.build(prims, style, page);
    CHECK(built, "build returns true with valid primitives");
    
    // Check model bounds. Both atoms sit on y=0 (a flat, collinear 2-atom
    // molecule), so the bounding box has zero height -- a legitimate shape,
    // not an error -- which makes QRectF::isEmpty() (width<=0 || height<=0)
    // the wrong check here. Width is the meaningful invariant for this fixture.
    const QRectF& bounds = scene.modelBounds();
    CHECK(bounds.width() > 0.0, "modelBounds has non-zero width");
    CHECK(bounds.left() <= 0.0, "modelBounds left is correct");
    CHECK(bounds.top() <= 0.0, "modelBounds top is correct");
    CHECK(bounds.right() >= 1.5, "modelBounds right is correct");
    CHECK(bounds.bottom() >= 0.0, "modelBounds bottom is correct");

    // A wavy bond is drawn as a wave, not as the plain line of an ordinary bond.
    {
        RenderPrimitives plainPrims = prims;
        for (AtomPrim& atom : plainPrims.atoms) atom.label.clear();
        RenderPrimitives wavyPrims = plainPrims;
        wavyPrims.bonds[0].stereo = 4;
        auto inkRows = [&](const RenderPrimitives& p) {
            RenderScene s;
            s.build(p, style, page);
            // 1200 DPI at the true size, so that widths given in points have their real proportion.
            const double pxPerUnit = s.modelToMmScale() * 1200.0 / 25.4;
            QImage img(int(1.5 * pxPerUnit) + 100, 200, QImage::Format_RGB32);
            img.setDotsPerMeterX(int(1200 / 0.0254));
            img.setDotsPerMeterY(int(1200 / 0.0254));
            img.fill(Qt::white);
            QPainter painter(&img);
            painter.translate(50, 100);
            painter.scale(pxPerUnit, pxPerUnit);
            s.paint(&painter);
            painter.end();
            // Number of pixel rows with ink: the line width for a straight bond.
            int rows = 0;
            for (int y = 0; y < img.height(); ++y) {
                bool ink = false;
                for (int x = 60; x < img.width() - 60 && !ink; ++x) ink = qGray(img.pixel(x, y)) < 128;
                rows += ink;
            }
            return rows;
        };
        const int plain = inkRows(plainPrims), wavy = inkRows(wavyPrims);
        CHECK(plain > 0 && wavy > plain + 10, "a wavy bond is painted as a wave");
        RenderScene plainScene, wavyScene;
        style.bondLength = 0.01;   // keeps the minimum frame size below the wave
        plainScene.build(plainPrims, style, page);
        wavyScene.build(wavyPrims, style, page);
        CHECK(wavyScene.modelBounds().height() > plainScene.modelBounds().height(), "the frame includes the height of the wave");
        style.bondLength = DrawingStyle().bondLength;
    }

    // Test 2: mmBounds scales modelBounds by modelToMmScale
    std::printf("--- Test 2: mmBounds scaling ---\n");
    QRectF mmBounds = scene.mmBounds();
    double scale = scene.modelToMmScale();
    
    // Check that mmBounds dimensions are scaled versions of modelBounds
    double expectedWidthMm = bounds.width() * scale;
    double expectedHeightMm = bounds.height() * scale;
    
    // Allow for floating point comparison with tolerance
    double tolerance = 0.001 * std::max(expectedWidthMm, expectedHeightMm);
    CHECK(std::abs(mmBounds.width() - expectedWidthMm) < tolerance, 
          "mmBounds width matches modelBounds width * scale");
    CHECK(std::abs(mmBounds.height() - expectedHeightMm) < tolerance, 
          "mmBounds height matches modelBounds height * scale");

    // Test 3: pxBounds scales mmBounds by DPI
    std::printf("--- Test 3: pxBounds scaling ---\n");
    double dpi = 72.0;
    QRectF pxBounds = scene.pxBounds(dpi);
    
    const double kMmPerInch = 25.4;
    const double mmToPx = dpi / kMmPerInch;
    
    expectedWidthMm = mmBounds.width() * mmToPx;
    expectedHeightMm = mmBounds.height() * mmToPx;
    
    tolerance = 0.001 * std::max(expectedWidthMm, expectedHeightMm);
    CHECK(std::abs(pxBounds.width() - expectedWidthMm) < tolerance, 
          "pxBounds width matches mmBounds width * mmToPx");
    CHECK(std::abs(pxBounds.height() - expectedHeightMm) < tolerance, 
          "pxBounds height matches mmBounds height * mmToPx");

    // Test 4: Font substitution detection
    std::printf("--- Test 4: Font substitution ---\n");
    RenderScene scene2;
    RenderPrimitives prims2;
    
    AtomPrim atom3;
    atom3.id = 0;
    atom3.x = 0.0;
    atom3.y = 0.0;
    atom3.label = "C";
    atom3.element = "C";
    prims2.atoms.append(atom3);
    
    DrawingStyle style2;
    style2.fontFamily = "ThisFontDoesNotExist12345";
    style2.fontSize = 10;
    style2.modelToMmScale = 5.08 / 1.5;
    
    scene2.build(prims2, style2, page);
    CHECK(scene2.fontSubstituted(), "fontSubstituted is true for nonexistent font");
    CHECK(scene2.requestedFontFamily() == "ThisFontDoesNotExist12345", 
          "requestedFontFamily matches what we set");
    CHECK(!scene2.resolvedFontFamily().isEmpty(), "resolvedFontFamily is not empty");
    CHECK(scene2.requestedFontFamily() != scene2.resolvedFontFamily(), 
          "requested and resolved font families differ");
    CHECK(!scene2.fontWarnings().isEmpty(), "fontWarnings is non-empty");

    // Test 5: No font substitution for real font
    std::printf("--- Test 5: No font substitution for real font ---\n");
    RenderScene scene3;
    RenderPrimitives prims3;
    
    AtomPrim atom4;
    atom4.id = 0;
    atom4.x = 0.0;
    atom4.y = 0.0;
    atom4.label = "C";
    atom4.element = "C";
    prims3.atoms.append(atom4);
    
    DrawingStyle style3;
    // Arial is not installed on every Linux machine; fall back to whatever
    // family the system resolves for the default font.
    style3.fontFamily = QFontDatabase::families().contains("Arial")
        ? QStringLiteral("Arial") : QFontInfo(QFont()).family();
    style3.fontSize = 10;
    style3.modelToMmScale = 5.08 / 1.5;
    
    scene3.build(prims3, style3, page);
    CHECK(!scene3.fontSubstituted(), "fontSubstituted is false for real font");

    // Test 6: paint on QImage does not crash
    std::printf("--- Test 6: paint on QImage ---\n");
    QImage image(100, 100, QImage::Format_ARGB32);
    image.fill(Qt::white);
    
    QPainter painter(&image);
    bool painterActive = painter.isActive();
    CHECK(painterActive, "QPainter is active on QImage");
    
    scene.paint(&painter);
    painter.end();
    
    CHECK(!image.isNull(), "QImage is still valid after painting");

    // Test 7: clear resets bounds and font tracking
    std::printf("--- Test 7: clear resets state ---\n");
    RenderScene scene4;
    scene4.build(prims, style, page);
    CHECK(scene4.modelBounds().width() > 0.0, "modelBounds has non-zero width before clear");
    
    scene4.clear();
    CHECK(scene4.modelBounds().isEmpty(), "modelBounds is empty after clear");
    CHECK(scene4.requestedFontFamily().isEmpty(), "requestedFontFamily is empty after clear");
    CHECK(scene4.resolvedFontFamily().isEmpty(), "resolvedFontFamily is empty after clear");
    CHECK(!scene4.fontSubstituted(), "fontSubstituted is false after clear");
    CHECK(scene4.fontWarnings().isEmpty(), "fontWarnings is empty after clear");

    // Test 8: build with more complex primitives
    std::printf("--- Test 8: build with complex primitives ---\n");
    RenderScene scene5;
    RenderPrimitives prims5;
    
    // Add 3 atoms in a triangle
    AtomPrim atom5;
    atom5.id = 0;
    atom5.x = 0.0;
    atom5.y = 0.0;
    atom5.label = "C";
    atom5.element = "C";
    prims5.atoms.append(atom5);
    
    AtomPrim atom6;
    atom6.id = 1;
    atom6.x = 1.5;
    atom6.y = 0.0;
    atom6.label = "C";
    atom6.element = "C";
    prims5.atoms.append(atom6);
    
    AtomPrim atom7;
    atom7.id = 2;
    atom7.x = 0.75;
    atom7.y = 1.3;
    atom7.label = "C";
    atom7.element = "C";
    prims5.atoms.append(atom7);
    
    // Add 3 bonds (triangle)
    BondPrim bond2;
    bond2.id = 0;
    bond2.begin = 0;
    bond2.end = 1;
    bond2.type = 1;
    prims5.bonds.append(bond2);
    
    BondPrim bond3;
    bond3.id = 1;
    bond3.begin = 1;
    bond3.end = 2;
    bond3.type = 1;
    prims5.bonds.append(bond3);
    
    BondPrim bond4;
    bond4.id = 2;
    bond4.begin = 2;
    bond4.end = 0;
    bond4.type = 1;
    prims5.bonds.append(bond4);
    
    built = scene5.build(prims5, style, page);
    CHECK(built, "build returns true with complex primitives");
    
    const QRectF& bounds5 = scene5.modelBounds();
    CHECK(!bounds5.isEmpty(), "modelBounds is non-empty for complex primitives");

    // Test 9: PngExporter actually applies modelToMmScale when painting,
    // not just when allocating the image. Regression test for a real bug:
    // the exporter's painter transform used to be a bare Y-flip with no
    // magnification at all, so painted content came out ~1/modelToMmScale
    // the size the allocated canvas expected (here, modelToMmScale is
    // 5.08/1.5 =~ 3.39x) -- everything exported miniature and offset
    // instead of filling the frame.
    std::printf("--- Test 9: PngExporter applies modelToMmScale to painted content ---\n");
    {
        QTemporaryDir dir;
        QString pngPath = dir.filePath("scale_check.png");
        PngExporter exporter;
        exporter.setResolution(300);
        bool exported = exporter.exportToFile(scene5, pngPath);
        CHECK(exported, "PngExporter::exportToFile succeeds");

        QImage img(pngPath);
        CHECK(!img.isNull(), "exported PNG loads back as a valid image");

        int minX = img.width(), maxX = -1, minY = img.height(), maxY = -1;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (img.pixelColor(x, y) != Qt::white) {
                    if (x < minX) minX = x;
                    if (x > maxX) maxX = x;
                    if (y < minY) minY = y;
                    if (y > maxY) maxY = y;
                }
            }
        }
        bool foundPaintedContent = maxX >= minX && maxY >= minY;
        CHECK(foundPaintedContent, "image contains non-background (painted) pixels");

        if (foundPaintedContent) {
            int paintedWidthPx = maxX - minX + 1;
            // Expected: modelBounds width (1.5 units) * modelToMmScale (~3.39)
            // * dpi/25.4 (300/25.4 =~ 11.8) =~ 60px. A bug that skips
            // modelToMmScale entirely would produce ~1.5 * 11.8 =~ 18px --
            // well below this floor.
            CHECK(paintedWidthPx > 40, "painted content spans the full scaled width, not ~1/3.39 of it");
        }
    }

    // Test 10: export stays inside the frame wherever the scene sits.
    std::printf("--- Test 10: PNG/SVG export frames a scene that is away from the model origin ---\n");
    {
        const double offsets[][2] = {{0.0, 0.0}, {0.0, -0.75}, {10.0, 7.0}, {-7.0, -9.0}};
        for (const auto& off : offsets) {
            RenderPrimitives p;
            const double pts[3][2] = {{off[0] + 3.0, off[1]}, {off[0], off[1]}, {off[0], off[1] + 1.5}};
            for (int i = 0; i < 3; ++i) {
                AtomPrim a; a.id = i; a.x = pts[i][0]; a.y = pts[i][1]; a.element = "C";
                p.atoms.append(a);
            }
            for (int i = 0; i < 2; ++i) {
                BondPrim b; b.id = i; b.begin = i; b.end = i + 1; b.type = 1;
                p.bonds.append(b);
            }
            RenderScene s;
            s.build(p, style, page);

            auto inkBox = [](const QImage& img, int& minX, int& maxX, int& minY, int& maxY) {
                minX = img.width(); maxX = -1; minY = img.height(); maxY = -1;
                for (int y = 0; y < img.height(); ++y)
                    for (int x = 0; x < img.width(); ++x) {
                        if (img.pixelColor(x, y) != Qt::white) {
                            minX = qMin(minX, x); maxX = qMax(maxX, x);
                            minY = qMin(minY, y); maxY = qMax(maxY, y);
                        }
                    }
            };

            QTemporaryDir dir;
            const QString pngPath = dir.filePath("offset.png");
            PngExporter png;
            png.setResolution(300);
            png.exportToFile(s, pngPath);
            QImage img(pngPath);
            int minX, maxX, minY, maxY;
            inkBox(img, minX, maxX, minY, maxY);
            // 3.0 x 1.5 model units at 300 dpi is about 120 x 60 px.
            CHECK(maxX - minX > img.width() * 0.9 && maxY - minY > img.height() * 0.9,
                  "PNG: both bonds are drawn across the full frame");

            const QString svgPath = dir.filePath("offset.svg");
            SvgExporter svg;
            svg.exportToFile(s, svgPath);
            QSvgRenderer renderer(svgPath);
            QImage svgImg(240, 120, QImage::Format_ARGB32);
            svgImg.fill(Qt::white);
            { QPainter sp(&svgImg); renderer.render(&sp); }
            inkBox(svgImg, minX, maxX, minY, maxY);
            CHECK(renderer.isValid() && maxX - minX > svgImg.width() * 0.9 && maxY - minY > svgImg.height() * 0.9,
                  "SVG: both bonds are visible across the full viewBox");
        }
    }

    // Test 11: atom labels reach the exported file at a readable size.
    std::printf("--- Test 11: PNG/SVG export draws atom labels ---\n");
    {
        RenderPrimitives p;
        AtomPrim o; o.id = 0; o.x = 4.0; o.y = 2.0; o.element = "O"; o.label = "O";
        p.atoms.append(o);
        RenderScene s;
        s.build(p, style, page);

        auto inkBox = [](const QImage& img, int& minX, int& maxX, int& minY, int& maxY) {
            minX = img.width(); maxX = -1; minY = img.height(); maxY = -1;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qGray(img.pixel(x, y)) < 128) {
                        minX = qMin(minX, x); maxX = qMax(maxX, x);
                        minY = qMin(minY, y); maxY = qMax(maxY, y);
                    }
        };

        QTemporaryDir dir;
        const QString pngPath = dir.filePath("label.png");
        PngExporter png;
        png.setResolution(300);
        CHECK(png.exportToFile(s, pngPath), "PNG export succeeds");
        QImage img(pngPath);
        int minX, maxX, minY, maxY;
        inkBox(img, minX, maxX, minY, maxY);
        CHECK(maxX >= minX, "PNG: the O label is drawn");
        // 10 pt at 300 dpi is about 42 px per em; a capital O is roughly 30 px tall.
        const int h = maxY - minY + 1;
        CHECK(h > 15 && h < 60, "PNG: the label is drawn at its point size");
        CHECK(minX > 0 && minY > 0 && maxX < img.width() - 1 && maxY < img.height() - 1,
              "PNG: the label is not clipped by the frame");

        const QString svgPath = dir.filePath("label.svg");
        SvgExporter svg;
        CHECK(svg.exportToFile(s, svgPath), "SVG export succeeds");
        QSvgRenderer renderer(svgPath);
        QImage svgImg(renderer.defaultSize() * 4, QImage::Format_ARGB32);
        svgImg.fill(Qt::white);
        { QPainter sp(&svgImg); renderer.render(&sp); }
        inkBox(svgImg, minX, maxX, minY, maxY);
        CHECK(renderer.isValid() && maxX >= minX, "SVG: the O label is drawn");

        const QString pdfPath = dir.filePath("label.pdf");
        PdfExporter pdf;
        CHECK(pdf.exportToFile(s, pdfPath), "PDF export succeeds");
        QFile pf(pdfPath);
        CHECK(pf.open(QIODevice::ReadOnly) && pf.read(5) == "%PDF-", "PDF: the file has a PDF header");
    }

    // Test 12: outer double/triple bond offset lines on unlabelled carbons stay unclipped.
    std::printf("--- Test 12: outer triple-bond offset lines included in bounds ---\n");
    {
        RenderPrimitives p;
        // Bent carbon chain with a horizontal triple bond along the top edge (y = 1.5):
        // the upper offset line sits at y = 1.5 + 0.15 = 1.65, above any atom center.
        const double pts[3][2] = {{0.0, 0.0}, {0.75, 1.5}, {2.25, 1.5}};
        for (int i = 0; i < 3; ++i) {
            AtomPrim a; a.id = i; a.x = pts[i][0]; a.y = pts[i][1];
            a.element = "C"; a.label = "C";
            p.atoms.append(a);
        }
        BondPrim b0; b0.id = 0; b0.begin = 0; b0.end = 1; b0.type = 1;
        BondPrim b1; b1.id = 1; b1.begin = 1; b1.end = 2; b1.type = 3;
        p.bonds.append(b0);
        p.bonds.append(b1);

        RenderScene s;
        CHECK(s.build(p, style, page), "scene builds with outer horizontal triple bond");
        CHECK(s.modelBounds().bottom() > 1.65,
              "modelBounds includes outer triple-bond offset line (+0.15 model units) plus stroke");

        QTemporaryDir dir;
        const QString pngPath = dir.filePath("triple_edge.png");
        PngExporter png;
        png.setResolution(300);
        CHECK(png.exportToFile(s, pngPath), "PNG export of outer triple bond succeeds");
        QImage img(pngPath);
        bool topRowClear = true;
        bool bottomRowClear = true;
        for (int x = 0; x < img.width(); ++x) {
            if (qGray(img.pixel(x, 0)) < 128) { topRowClear = false; break; }
        }
        for (int x = 0; x < img.width(); ++x) {
            if (qGray(img.pixel(x, img.height() - 1)) < 128) { bottomRowClear = false; break; }
        }
        CHECK(!img.isNull() && topRowClear && bottomRowClear,
              "PNG top and bottom pixel rows are unclipped past outer triple-bond line");
    }

    // Test 13: Export preserves +Y-down canvas orientation (no vertical stereocenter flip)
    // and resolves collapsed superatom bonds cleanly when AtomId == 1 exists.
    std::printf("--- Test 13: Y-down orientation preserved & disjoint superatom bond rendered ---\n");
    {
        RenderPrimitives p;
        // Wide horizontal bar at top (y = -2.0) and single stem at bottom (y = +2.0)
        AtomPrim t0; t0.id = 1; t0.x = -5.0; t0.y = -2.0; t0.element = "C"; t0.label = "C";
        AtomPrim t1; t1.id = 2; t1.x =  0.0; t1.y = -2.0; t1.element = "C"; t1.label = "C";
        AtomPrim t2; t2.id = 3; t2.x =  5.0; t2.y = -2.0; t2.element = "C"; t2.label = "C";
        AtomPrim btm; btm.id = 1; btm.x = 0.0; btm.y = 2.0; btm.isSgroup = true; btm.label = "Me";
        p.atoms.append(t0); p.atoms.append(t1); p.atoms.append(t2); p.atoms.append(btm);

        BondPrim bTopL; bTopL.id = 1; bTopL.begin = 1; bTopL.end = 2; bTopL.type = 1;
        BondPrim bTopR; bTopR.id = 2; bTopR.begin = 2; bTopR.end = 3; bTopR.type = 1;
        BondPrim bStem; bStem.id = 3; bStem.begin = 2; bStem.end = 1; bStem.type = 1; bStem.endIsSgroup = true;
        p.bonds.append(bTopL); p.bonds.append(bTopR); p.bonds.append(bStem);

        SgroupPrim sg; sg.id = 1; sg.label = "Me"; sg.x = 0.0; sg.y = 2.0; sg.attachAtomId = 2;
        p.sgroups.append(sg);

        RenderScene s;
        CHECK(s.build(p, style, page), "T-shaped scene with collapsed superatom builds");
        QTemporaryDir dir;
        const QString pngPath = dir.filePath("ydown_t.png");
        PngExporter png;
        png.setResolution(150);
        CHECK(png.exportToFile(s, pngPath), "PNG export of T-shaped scene succeeds");
        QImage img(pngPath);
        int topQuarterMinX = img.width(), topQuarterMaxX = -1;
        int botQuarterMinX = img.width(), botQuarterMaxX = -1;
        for (int y = 0; y < img.height() / 3; ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (qGray(img.pixel(x, y)) < 200) {
                    topQuarterMinX = std::min(topQuarterMinX, x);
                    topQuarterMaxX = std::max(topQuarterMaxX, x);
                }
            }
        }
        for (int y = (img.height() * 2) / 3; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                if (qGray(img.pixel(x, y)) < 200) {
                    botQuarterMinX = std::min(botQuarterMinX, x);
                    botQuarterMaxX = std::max(botQuarterMaxX, x);
                }
            }
        }
        int midStemInkPixels = 0;
        for (int y = img.height() / 3; y < (img.height() * 2) / 3; ++y) {
            for (int x = img.width() / 4; x < (img.width() * 3) / 4; ++x) {
                if (qGray(img.pixel(x, y)) < 200) ++midStemInkPixels;
            }
        }
        const int topSpan = topQuarterMaxX - topQuarterMinX;
        const int botSpan = botQuarterMaxX - botQuarterMinX;
        CHECK(topSpan > botSpan && botQuarterMaxX >= botQuarterMinX,
              "wide y=-2.0 bar renders at the top of PNG and collapsed superatom renders at the bottom");
        CHECK(midStemInkPixels > 0,
              "connecting stem bond between molecule and collapsed superatom renders ink in middle corridor");
    }

    // Test 14: R-group atom label remains legible (not obliterated by badge) & PngExporter guards extreme DPI
    std::printf("--- Test 14: R-group badge legibility, multitail bounds, and PngExporter DPI guard ---\n");
    {
        RenderPrimitives p;
        AtomPrim rg;
        rg.id = 1;
        rg.x = 0.0;
        rg.y = 0.0;
        rg.label = QStringLiteral("R1");
        rg.element = QStringLiteral("R1");
        rg.isRGroup = true;
        p.atoms.append(rg);

        MultitailArrowPrim ma;
        ma.id = 1;
        ma.headX = 2.0;
        ma.headY = 0.0;
        ma.height = 4.5;
        ma.headOffsetX = 3.0;
        ma.headOffsetY = 0.0;
        ma.tails.append(QPointF(-1.0, 2.0));
        p.multitailArrows.append(ma);

        DrawingStyle colorStyle = style;
        colorStyle.monochrome = false;
        RenderScene s;
        CHECK(s.build(p, colorStyle, page), "scene with R-group atom and multitail arrow builds");
        CHECK(s.modelBounds().right() >= 5.0 && s.modelBounds().bottom() >= 4.5,
              "modelBounds covers multitail arrow head offset and spine height");

        QTemporaryDir dir;
        PngExporter badPng;
        badPng.setResolution(100000);
        CHECK(!badPng.exportToFile(s, dir.filePath("huge.png")),
              "PngExporter rejects out-of-range DPI cleanly without overflow");

        PngExporter okPng;
        okPng.setResolution(300);
        const QString rgPath = dir.filePath("rgroup.png");
        CHECK(okPng.exportToFile(s, rgPath), "PngExporter renders R-group + multitail scene at 300 DPI");
        QImage img(rgPath);
        int whiteInterior = 0, purpleInk = 0;
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width() / 2; ++x) {
                const QColor c = img.pixelColor(x, y);
                if (c.red() > 245 && c.green() > 245 && c.blue() > 245) ++whiteInterior;
                if (c.blue() > c.green() + 30 && c.red() < 200) ++purpleInk;
            }
        }
        CHECK(!img.isNull() && whiteInterior > 20 && purpleInk > 10,
              "R-group badge renders purple stroke/text over white interior instead of solid obliterating circle");
    }

    // Multitail head bounds and the zero-offset spine case.
    {
        RenderPrimitives p;
        MultitailArrowPrim ma{};
        ma.height = 4.0;
        ma.headOffsetX = 3.0;
        ma.headOffsetY = -4.0;
        p.multitailArrows.append(ma);
        RenderScene s;
        CHECK(s.build(p, style, page), "diagonal multitail arrow builds");
        const QRectF bounds = s.modelBounds();
        CHECK(bounds.right() > 3.0 && bounds.right() < 3.15 && bounds.top() < -4.0 && bounds.top() > -4.15,
              "multitail arrow bounds end at the tip and its stroke");
        // The vertical head has wings extending past both sides of its shaft.
        p.multitailArrows[0].headOffsetX = 0.0;
        DrawingStyle arrowStyle = style;
        arrowStyle.bondLength = 0.5;
        CHECK(s.build(p, arrowStyle, page), "vertical multitail arrow builds");
        CHECK(s.modelBounds().left() < -0.3 && s.modelBounds().right() > 0.3,
              "multitail arrow bounds include both wings and their stroke");
        p.multitailArrows[0].headOffsetY = 0.0;
        CHECK(s.build(p, arrowStyle, page), "spine-only multitail arrow builds");
        CHECK(s.modelBounds().top() <= 0.0 && s.modelBounds().top() > -0.3
                  && s.modelBounds().bottom() >= 4.0 && s.modelBounds().bottom() < 4.3
                  && s.modelBounds().width() < 0.6,
              "zero head offset bounds only the spine");
    }

    {
        RenderPrimitives p;
        BracketPrim bracket;
        bracket.minX = bracket.minY = 0;
        bracket.maxX = 1e7;
        bracket.maxY = 1;
        p.brackets.append(bracket);
        RenderScene s;
        CHECK(s.build(p, style, page), "scene wider than the SVG limit builds");
        QTemporaryDir dir;
        SvgExporter svg;
        const QString path = dir.filePath("oversize.svg");
        CHECK(dir.isValid() && !svg.exportToFile(s, path) && !svg.lastError().isEmpty()
                  && !QFile::exists(path), "oversize SVG fails without creating a clipped file");

        PdfExporter pdf;
        PageSettings hugePage = page;
        hugePage.widthMm = 8000.0;
        hugePage.heightMm = 4000.0;
        RenderPrimitives smallPrims;
        AtomPrim c0; c0.id = 0; c0.x = 0.0; c0.y = 0.0; c0.element = "C"; c0.label = "C";
        AtomPrim c1; c1.id = 1; c1.x = 1.5; c1.y = 0.0; c1.element = "O"; c1.label = "O";
        BondPrim b01; b01.id = 0; b01.begin = 0; b01.end = 1; b01.type = 1;
        smallPrims.atoms.append(c0);
        smallPrims.atoms.append(c1);
        smallPrims.bonds.append(b01);
        RxnArrowPrim arr;
        arr.id = 0; arr.p1x = 0.0; arr.p1y = 0.0; arr.p2x = 3.0; arr.p2y = 0.0;
        arr.mode = QStringLiteral("filled-triangle");
        smallPrims.rxnArrows.append(arr);
        RenderScene arrowScene;
        CHECK(arrowScene.build(smallPrims, style, hugePage), "scene with horizontal reaction arrow builds");
        CHECK(arrowScene.modelBounds().height() > 0.25,
              "horizontal reaction arrow bounds include filled-triangle arrowhead wings");
        const QString pdfPath = dir.filePath("capped_mediabox.pdf");
        CHECK(pdf.exportToFile(arrowScene, pdfPath) && QFileInfo(pdfPath).size() > 100,
              "PdfExporter caps >5080 mm pages within PDF 1.4 MediaBox limit and exports cleanly");

        // R-group range label bounds scale pt->model units rather than inflating bounds ~10x
        RenderPrimitives rgRangePrims;
        AtomPrim rgA0; rgA0.id = 10; rgA0.x = 0.0; rgA0.y = 0.0; rgA0.element = "C"; rgA0.label = "C";
        AtomPrim rgA1; rgA1.id = 11; rgA1.x = 1.5; rgA1.y = 0.0; rgA1.element = "O"; rgA1.label = "O";
        BondPrim rgB; rgB.id = 1; rgB.begin = 10; rgB.end = 11; rgB.type = 1;
        rgRangePrims.atoms.append(rgA0);
        rgRangePrims.atoms.append(rgA1);
        rgRangePrims.bonds.append(rgB);
        RGroupPrim rgDef;
        rgDef.number = 1;
        rgDef.range = QStringLiteral("1-3");
        rgDef.members.append(RGroupMemberPrim{0, {10, 11}});
        rgRangePrims.rgroups.append(rgDef);
        RenderScene rgRangeScene;
        CHECK(rgRangeScene.build(rgRangePrims, style, page) && rgRangeScene.modelBounds().width() < 8.0,
              "R-group range label bounds convert text points to model units without 10x inflation");

        // PngExporter downscales raster DPI cleanly on wide ±5000 canvas scenes within 16384 px
        RenderPrimitives widePrims;
        AtomPrim w0; w0.id = 0; w0.x = -900.0; w0.y = 0.0; w0.element = "C"; w0.label = "C";
        AtomPrim w1; w1.id = 1; w1.x = 900.0; w1.y = 10.0; w1.element = "O"; w1.label = "O";
        BondPrim wb; wb.id = 0; wb.begin = 0; wb.end = 1; wb.type = 1;
        widePrims.atoms.append(w0);
        widePrims.atoms.append(w1);
        widePrims.bonds.append(wb);
        RenderScene wideScene;
        PngExporter widePng;
        widePng.setResolution(300);
        const QString widePngPath = dir.filePath("wide_canvas.png");
        CHECK(wideScene.build(widePrims, style, page) && widePng.exportToFile(wideScene, widePngPath),
              "PngExporter automatically downscales wide canvas scenes instead of failing >16384 px");
        QImage wideImg(widePngPath);
        CHECK(!wideImg.isNull() && wideImg.width() <= 16384 && wideImg.height() <= 16384,
              "downscaled wide PNG stays within 16384 px raster dimension cap");
    }

    // Test 15: text annotation bounds, arrow-kind bounds, background fallback, write failures
    std::printf("--- Test 15: text/arrow export fixes and exporter error paths ---\n");
    {
        QTemporaryDir dir;
        CHECK(dir.isValid(), "temp dir for Test 15");

        auto textScene = [&](const QString& content, RenderScene& out) {
            RenderPrimitives p;
            TextPrim t; t.id = 0; t.x = 10.0; t.y = 10.0; t.content = content; t.bold = false; t.italic = false;
            p.texts.append(t);
            return out.build(p, style, page);
        };
        RenderScene oneLine, threeLines;
        CHECK(textScene(QStringLiteral("Hello"), oneLine) && textScene(QStringLiteral("Hello\nHello\nHello"), threeLines),
              "text-only scenes build");
        CHECK(oneLine.modelBounds().left() > 9.0 && oneLine.modelBounds().left() <= 10.0,
              "text annotation bounds are left-anchored at x, not centred");
        CHECK(threeLines.modelBounds().height() > oneLine.modelBounds().height() * 2.0,
              "multi-line text bounds cover every line");

        auto arrowScene = [&](const QString& mode, RenderScene& out) {
            RenderPrimitives p;
            RxnArrowPrim a; a.id = 0; a.p1x = 0.0; a.p1y = 0.0; a.p2x = 3.0; a.p2y = 0.0; a.mode = mode;
            p.rxnArrows.append(a);
            return out.build(p, style, page);
        };
        RenderScene filled, equilibrium, openAngle;
        CHECK(arrowScene(QStringLiteral("filled-triangle"), filled)
                  && arrowScene(QStringLiteral("equilibrium-FF"), equilibrium)
                  && arrowScene(QStringLiteral("open-angle"), openAngle),
              "arrow-kind scenes build");
        // Every head ends at the arrow's own end point, as on the canvas.
        CHECK(filled.modelBounds().right() > 3.0 && filled.modelBounds().right() < 3.15
                  && equilibrium.modelBounds().left() < 0.0 && equilibrium.modelBounds().left() > -0.15,
              "filled arrowheads do not extend past the end points");
        CHECK(equilibrium.modelBounds().height() > 0.4, "equilibrium arrow bounds include the head wings");
        CHECK(openAngle.modelBounds().right() > 3.0 && openAngle.modelBounds().right() < 3.15 &&
                  openAngle.modelBounds().top() < -0.29 &&
                  openAngle.modelBounds().bottom() > 0.29,
              "open-angle arrow places its apex at the endpoint and includes rear wings");

        // ---- What the painted picture holds (points are in model units) ----
        PngExporter painter300;
        painter300.setResolution(300);
        auto inkAt = [](const RenderScene& sc, const QImage& img, double x, double y) {
            const double k = sc.modelToMmScale() * 300.0 / 25.4;
            const int px = qRound((x - sc.modelBounds().left()) * k), py = qRound((y - sc.modelBounds().top()) * k);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (img.rect().contains(px + dx, py + dy) && qGray(img.pixel(px + dx, py + dy)) < 128) return true;
            return false;
        };
        auto inkInRect = [&](const RenderScene& sc, const QImage& img, double x0, double y0, double x1, double y1) {
            for (double y = y0; y <= y1; y += 0.02)
                for (double x = x0; x <= x1; x += 0.02)
                    if (inkAt(sc, img, x, y)) return true;
            return false;
        };
        {
            const QImage img = painter300.exportToImage(equilibrium);
            CHECK(!img.isNull() && inkAt(equilibrium, img, 1.5, 0.0), "the equilibrium arrow has a shaft");
            CHECK(inkAt(equilibrium, img, 0.30, 0.1) && inkAt(equilibrium, img, 2.70, 0.1),
                  "both equilibrium heads lie inside the arrow");
        }
        // Text beside an arrow: always next to the line, never across it.
        auto textArrow = [&](double x2, double y2, RenderScene& out) {
            RenderPrimitives p;
            RxnArrowPrim a; a.id = 0; a.p1x = 0.0; a.p1y = 0.0; a.p2x = x2; a.p2y = y2;
            a.mode = QStringLiteral("filled-triangle");
            a.conditionsAbove = QStringLiteral("reagent");
            p.rxnArrows.append(a);
            return out.build(p, style, page);
        };
        {
            RenderScene vertical, slanted;
            CHECK(textArrow(0.0, 6.0, vertical) && textArrow(6.0, 6.0, slanted), "arrows with text build");
            const QImage img = painter300.exportToImage(vertical);
            CHECK(!inkInRect(vertical, img, 0.08, 2.0, 0.13, 4.0) && !inkInRect(vertical, img, -1.0, 2.0, -0.08, 4.0)
                      && inkInRect(vertical, img, 0.2, 2.5, 1.5, 3.5),
                  "text of a vertical arrow stands beside the line");
            const QImage diag = painter300.exportToImage(slanted);
            bool clear = true;
            for (double t = 1.5; t < 4.5; t += 0.02)
                if (inkAt(slanted, diag, t + 0.08, t - 0.08) || inkAt(slanted, diag, t - 0.08, t + 0.08)) clear = false;
            CHECK(clear, "text of a slanted arrow does not touch the line");
            CHECK(vertical.modelBounds().right() > 1.0 && vertical.modelBounds().left() > -0.45,
                  "the bounds follow the text to its side of the arrow");
        }
        // Double bond: second line 18% of bond length (0.27) from the first and 15% shorter at each end.
        auto twoCarbons = [&](int order, int aam, const QString& label) {
            RenderPrimitives p;
            AtomPrim a0; a0.id = 1; a0.x = 0.0; a0.y = 0.0; a0.element = label; a0.label = label; a0.aam = aam;
            AtomPrim a1; a1.id = 2; a1.x = 1.5; a1.y = 0.0; a1.element = "C"; a1.label = "C";
            BondPrim b; b.id = 1; b.begin = 1; b.end = 2; b.type = order;
            p.atoms = {a0, a1};
            p.bonds.append(b);
            return p;
        };
        {
            RenderScene s2;
            s2.build(twoCarbons(2, 0, QStringLiteral("C")), style, page);
            const QImage img = painter300.exportToImage(s2);
            CHECK(inkAt(s2, img, 0.75, 0.27) && inkAt(s2, img, 0.28, 0.27) && inkAt(s2, img, 1.22, 0.27),
                  "the second line of a double bond lies 0.27 (18% of 1.5) from the first");
            CHECK(!inkAt(s2, img, 0.14, 0.27) && !inkAt(s2, img, 1.36, 0.27),
                  "the second line of a double bond is shortened at both ends");
        }
        {
            RenderScene sN;
            sN.build(twoCarbons(2, 0, QStringLiteral("N")), style, page);
            const QImage imgN = painter300.exportToImage(sN);
            CHECK(inkAt(sN, imgN, 1.22, 0.27) && !inkAt(sN, imgN, 1.36, 0.27),
                  "N=C double bond keeps 15% shortening at the unlabeled carbon end");
            double primaryStartX = -1.0;
            for (double x = 0.90; x >= 0.20; x -= 0.01) {
                if (inkAt(sN, imgN, x, 0.0)) primaryStartX = x;
                else break;
            }
            double innerStartX = -1.0;
            for (double x = 0.90; x >= 0.20; x -= 0.01) {
                if (inkAt(sN, imgN, x, 0.27)) innerStartX = x;
                else break;
            }
            CHECK(primaryStartX > 0.35 && innerStartX > 0.35 && std::abs(innerStartX - primaryStartX) < 0.05,
                  "N=C double bond inner line starts flush at the heteroatom margin without double-shrinking");
        }
        // Map numbers are exported; R/S labels and attachment-point marks are not.
        {
            RenderScene plain, mapped, hetero, heteroMapped, marks;
            plain.build(twoCarbons(1, 0, QStringLiteral("C")), style, page);
            mapped.build(twoCarbons(1, 12, QStringLiteral("C")), style, page);
            hetero.build(twoCarbons(1, 0, QStringLiteral("N")), style, page);
            heteroMapped.build(twoCarbons(1, 12, QStringLiteral("N")), style, page);
            const QImage plainImg = painter300.exportToImage(plain);
            const QImage mappedImg = painter300.exportToImage(mapped);
            CHECK(mapped.modelBounds().width() > plain.modelBounds().width() + 0.1,
                  "the bounds include the map number of a plain carbon");
            CHECK(inkInRect(mapped, mappedImg, -0.9, -0.3, -0.06, 0.3), "a plain carbon shows its map number");
            CHECK(heteroMapped.modelBounds().top() <= hetero.modelBounds().top()
                      && painter300.exportToImage(heteroMapped) != painter300.exportToImage(hetero),
                  "a labelled atom shows its map number");
            RenderPrimitives p = twoCarbons(1, 0, QStringLiteral("N"));
            p.atoms[0].cipLabel = QStringLiteral("R");
            p.atoms[0].attachmentPoints = 1;
            marks.build(p, style, page);
            CHECK(painter300.exportToImage(marks) == painter300.exportToImage(hetero),
                  "R/S labels and attachment-point marks are left out");
            CHECK(!plainImg.isNull(), "setup: the plain picture renders");
        }

        // Curved mechanism arrow with coinciding endpoints still includes control point & head bounds.
        {
            RenderPrimitives p;
            RxnArrowPrim a; a.id = 0; a.p1x = 0.0; a.p1y = 0.0; a.p2x = 0.0; a.p2y = 0.0;
            a.mode = QStringLiteral("curved-mechanism");
            a.hasCurvature = true; a.curvatureX = 0.0; a.curvatureY = -3.0;
            p.rxnArrows.append(a);
            RenderScene curvedLoop;
            CHECK(curvedLoop.build(p, style, page) && curvedLoop.modelBounds().top() <= -3.0,
                  "coincident-endpoint curved arrow includes its control point in bounds");
        }

        // A retrosynthetic arrow too short for a crossbar, far from the origin: the
        // bounds must stay near the arrow and not reach back to (0,0).
        {
            RenderPrimitives p;
            RxnArrowPrim a; a.id = 0; a.p1x = 100.0; a.p1y = 100.0; a.p2x = 100.0001; a.p2y = 100.0;
            a.mode = QStringLiteral("retrosynthetic");
            p.rxnArrows.append(a);
            RenderScene tiny;
            CHECK(tiny.build(p, style, page) && tiny.modelBounds().left() > 90.0 && tiny.modelBounds().top() > 90.0,
                  "a very short retrosynthetic arrow does not stretch the bounds to the origin");
        }

        // An italic annotation builds and exports. Its width is measured with the italic
        // face; whether that differs from the upright face depends on the font, so the
        // width itself is not asserted here.
        {
            RenderPrimitives p;
            TextPrim t; t.id = 0; t.x = 10.0; t.y = 10.0; t.content = QString(60, QLatin1Char('W')); t.bold = false; t.italic = true;
            p.texts.append(t);
            RenderScene italic;
            PngExporter png;
            const QString path = dir.filePath("italic.png");
            CHECK(italic.build(p, style, page) && png.exportToFile(italic, path) && !QImage(path).isNull(),
                  "an italic text annotation builds and exports");
        }

        // Rich text annotations: larger fontSize expands bounds; custom color honored only when monochrome == false.
        {
            RenderPrimitives pSmall, pLarge;
            TextPrim ts; ts.id = 0; ts.x = 0.0; ts.y = 0.0; ts.content = QStringLiteral("Aspirin\nC9H8O4");
            ts.fontSize = 10.0; ts.align = QStringLiteral("center"); ts.underline = true;
            TextPrim tl = ts; tl.fontSize = 36.0;
            pSmall.texts.append(ts);
            pLarge.texts.append(tl);
            RenderScene sSmall, sLarge;
            CHECK(sSmall.build(pSmall, style, page) && sLarge.build(pLarge, style, page) &&
                  sLarge.modelBounds().width() > sSmall.modelBounds().width() * 2.0 &&
                  sLarge.modelBounds().height() > sSmall.modelBounds().height() * 2.0,
                  "larger per-text fontSize expands RenderScene modelBounds");

            struct InkCounts {
                bool built = false;
                bool validImage = false;
                int redPixels = 0;
                int blackPixels = 0;
            };
            auto inspectTextInk = [&](bool mono) {
                InkCounts counts;
                DrawingStyle st = style;
                st.monochrome = mono;
                RenderPrimitives pc;
                TextPrim tc; tc.id = 0; tc.x = 0.0; tc.y = 0.0; tc.content = QStringLiteral("RED");
                tc.bold = true; tc.fontSize = 24.0; tc.color = QStringLiteral("#C42B1C");
                pc.texts.append(tc);
                RenderScene sc;
                if (!sc.build(pc, st, page)) return counts;
                counts.built = true;
                PngExporter exp;
                QImage im = exp.exportToImage(sc);
                if (im.isNull()) return counts;
                counts.validImage = true;
                for (int y = 0; y < im.height(); ++y) {
                    for (int x = 0; x < im.width(); ++x) {
                        const QColor c = im.pixelColor(x, y);
                        if (c.red() > 140 && c.green() < 90 && c.blue() < 90) ++counts.redPixels;
                        if (c.red() < 60 && c.green() < 60 && c.blue() < 60) ++counts.blackPixels;
                    }
                }
                return counts;
            };
            const InkCounts colorInk = inspectTextInk(false);
            const InkCounts monoInk = inspectTextInk(true);
            CHECK(colorInk.built && colorInk.validImage && colorInk.redPixels > 0,
                  "non-monochrome export paints custom red text color");
            CHECK(monoInk.built && monoInk.validImage && monoInk.blackPixels > 0 && monoInk.redPixels == 0,
                  "monochrome export forces custom text color to black");

            RenderPrimitives pItalic;
            TextPrim ti; ti.id = 0; ti.x = 0.0; ti.y = 0.0; ti.content = QStringLiteral("fj");
            ti.italic = true; ti.fontSize = 144.0;
            pItalic.texts.append(ti);
            RenderScene sItalic;
            QFont italicFont(style.fontFamily);
            italicFont.setPointSizeF(144.0);
            italicFont.setItalic(true);
            QImage dpiDev(1, 1, QImage::Format_RGB32);
            dpiDev.setDotsPerMeterX(qRound(72.0 / 0.0254));
            dpiDev.setDotsPerMeterY(qRound(72.0 / 0.0254));
            const double leftPt = std::min(0.0, QFontMetricsF(italicFont, &dpiDev).boundingRect(ti.content).left());
            const double expectedLeftMm = leftPt * (25.4 / 72.0);
            CHECK(sItalic.build(pItalic, style, page) && sItalic.mmBounds().left() <= expectedLeftMm + 1e-6,
                  "large italic text mmBounds includes negative left bearing");
        }

        PngExporter bgPng;
        QVariantMap opts;
        opts["backgroundColor"] = QStringLiteral("not-a-colour");
        bgPng.setExportOptions(opts);
        const QString bgPath = dir.filePath("bad_bg.png");
        CHECK(bgPng.exportToFile(filled, bgPath), "PNG export with an invalid background colour succeeds");
        QImage bgImg(bgPath);
        CHECK(!bgImg.isNull() && bgImg.pixelColor(0, 0) == QColor(Qt::white),
              "invalid PNG background colour falls back to white, not black");

        const QString badSvg = dir.filePath("no_such_dir/out.svg");
        const QString badPdf = dir.filePath("no_such_dir/out.pdf");
        SvgExporter svgBad;
        PdfExporter pdfBad;
        CHECK(!svgBad.exportToFile(filled, badSvg) && !svgBad.lastError().isEmpty(),
              "SVG export to an unwritable path returns false with an error");
        CHECK(!pdfBad.exportToFile(filled, badPdf) && !pdfBad.lastError().isEmpty(),
              "PDF export to an unwritable path returns false with an error");

        PngExporter pngExp;
        const QImage img = pngExp.exportToImage(filled);
        CHECK(!img.isNull() && img.width() > 0 && img.height() > 0 && pngExp.lastError().isEmpty(),
              "PngExporter::exportToImage renders a non-empty QImage");

        // #10: Huge ~304800 mm scene (paintDpi < 1.0) must not crop right/bottom content in exportToImage.
        {
            QImage blackPx(1, 1, QImage::Format_ARGB32);
            blackPx.fill(Qt::black);
            QByteArray blackPng;
            { QBuffer buf(&blackPng); buf.open(QIODevice::WriteOnly); blackPx.save(&buf, "PNG"); }
            RenderPrimitives hp;
            hp.images = {
                ImagePrim{0, 0.0, 0.0, 10000.0, 10000.0, blackPng},
                ImagePrim{1, 80000.0, 80000.0, 10000.0, 10000.0, blackPng},
            };
            RenderScene hugeScene;
            CHECK(hugeScene.build(hp, style, page), "huge ~304800 mm scene builds");
            PngExporter hugePng;
            hugePng.setResolution(300);
            const QImage hugeImg = hugePng.exportToImage(hugeScene);
            CHECK(!hugeImg.isNull() && hugeImg.width() > 4000 && hugeImg.height() > 4000,
                  "huge ~304800 mm scene allocates downscaled raster image");
            const int probeX = (hugeImg.width() * 19) / 20;
            const int probeY = (hugeImg.height() * 19) / 20;
            CHECK(qGray(hugeImg.pixel(probeX, probeY)) < 128,
                  "huge scene with m_dpi*rasterScale < 1 keeps painting aligned to image without right/bottom crop");
        }

        // Enhanced stereo group labels (&1 / or1) appear in exported SVG. Labels come from
        // RenderPrimitiveBuilder, so the INDIGO_AND -> "&N" / INDIGO_OR -> "orN" mapping is exercised.
        {
            const unsigned long long sid = indigoAllocSessionId();
            indigoSetSessionId(sid);
            RenderPrimitives sp;
            AtomId andId = -1, orId = -1;
            {
                EditableMolecule em(QStringLiteral("C[C@H](O)[C@@H](N)C"));
                QList<AtomId> centers;
                for (AtomId id : em.atomIds()) {
                    if (em.stereocenterType(id) > 0) centers.append(id);
                }
                std::sort(centers.begin(), centers.end());
                const bool setOk = centers.size() == 2 &&
                                   em.setStereocenterGroup(centers[0], 3, 1) &&   // INDIGO_AND
                                   em.setStereocenterGroup(centers[1], 2, 1);     // INDIGO_OR
                CHECK(setOk, "stereo label fixture has an AND and an OR stereocenter");
                if (setOk) { andId = centers[0]; orId = centers[1]; }
                sp = RenderPrimitiveBuilder::build(em, false);
            }
            indigoReleaseSessionId(sid);
            QString andLabel, orLabel;
            for (const AtomPrim& ap : sp.atoms) {
                if (ap.id == andId) andLabel = ap.stereoLabel;
                if (ap.id == orId) orLabel = ap.stereoLabel;
            }
            CHECK(andLabel == QStringLiteral("&1") && orLabel == QStringLiteral("or1"),
                  "INDIGO_AND renders as &1 and INDIGO_OR as or1");
            RenderScene stereoScene;
            CHECK(stereoScene.build(sp, style, page), "enhanced stereo group scene builds");
            const QString stereoSvgPath = dir.filePath("stereo_labels.svg");
            SvgExporter stereoSvg;
            CHECK(stereoSvg.exportToFile(stereoScene, stereoSvgPath), "enhanced stereo group SVG exports");
            QFile sf(stereoSvgPath);
            const bool opened = sf.open(QIODevice::ReadOnly);
            const QByteArray svgBytes = opened ? sf.readAll() : QByteArray();
            const QString svgText = QString::fromUtf8(svgBytes);
            // A raw "&1" is malformed XML; it must be written as "&amp;1".
            const QString rawAmp = QString(svgText).replace(QStringLiteral("&amp;"), QString());
            CHECK(opened && svgText.contains(QStringLiteral("&amp;1")) && !rawAmp.contains(QStringLiteral("&1")) &&
                  svgText.contains(QStringLiteral("or1")),
                  "exported SVG includes escaped &amp;1 and or1 labels");
            QSvgRenderer svgParse(svgBytes);
            CHECK(svgParse.isValid(), "exported stereo-label SVG parses with QSvgRenderer");
        }

        // A mapped stereocentre puts its group marker clear of every bond and of the map number
        // (3-connected centre with bonds near 120 degrees, where "opposite the map number" is a bond).
        {
            RenderPrimitives gp;
            const double pi = std::acos(-1.0);
            const double bondAngles[3] = {0.0, 108.4 * pi / 180.0, -108.4 * pi / 180.0};
            AtomPrim c;
            c.id = 0; c.x = 0.0; c.y = 0.0; c.label = QString(); c.element = QStringLiteral("C");
            c.aam = 1; c.stereoType = 3; c.stereoGroup = 1; c.stereoLabel = QStringLiteral("&1");
            gp.atoms.append(c);
            for (int i = 0; i < 3; ++i) {
                AtomPrim n;
                n.id = i + 1; n.x = 1.5 * std::cos(bondAngles[i]); n.y = 1.5 * std::sin(bondAngles[i]);
                n.label = QString(); n.element = QStringLiteral("C");
                gp.atoms.append(n);
                BondPrim b;
                b.id = i; b.begin = 0; b.end = i + 1; b.type = 1;
                gp.bonds.append(b);
            }
            RenderScene gapScene;
            CHECK(gapScene.build(gp, style, page), "mapped stereocentre scene builds");
            const QPointF st = gapScene.stereoLabelOffsetPt(gp.atoms[0]);
            const QPointF mn = gapScene.mapNumberOffsetPt(gp.atoms[0]);
            const double stAngle = std::atan2(st.y(), st.x());
            auto angDist = [pi](double a, double b) {
                double d = std::fmod(std::abs(a - b), 2 * pi);
                return d > pi ? 2 * pi - d : d;
            };
            double minToBond = pi;
            for (double a : bondAngles) minToBond = std::min(minToBond, angDist(stAngle, a));
            const double toMap = angDist(stAngle, std::atan2(mn.y(), mn.x()));
            std::printf("  stereo marker angle %.1f deg, nearest bond %.1f deg, map number %.1f deg\n",
                        stAngle * 180.0 / pi, minToBond * 180.0 / pi, toMap * 180.0 / pi);
            CHECK(minToBond > 30.0 * pi / 180.0 && toMap > 30.0 * pi / 180.0,
                  "stereo group marker of a mapped centre avoids bonds and the map number");
        }

        // Phase 1a WYSIWYG style tokens: bondSpacingPct, boldWidthPt, hashSpacingPt, CarbonDisplay, ColorMode, Infinite crop
        {
            DrawingStyle wideStyle = style;
            wideStyle.bondSpacingPct = 25.0; // 0.25 * 1.5 = 0.375
            RenderScene sWide;
            sWide.build(twoCarbons(2, 0, QStringLiteral("C")), wideStyle, page);
            const QImage wideImg = painter300.exportToImage(sWide);
            CHECK(inkAt(sWide, wideImg, 0.75, 0.375) && !inkAt(sWide, wideImg, 0.75, 0.27),
                  "bondSpacingPct=25 shifts second double-bond line to 0.375 model units");

            RenderPrimitives wedgePrims;
            AtomPrim wa0; wa0.id = 1; wa0.x = 0.0; wa0.y = 0.0; wa0.element = "C"; wa0.label = "C";
            AtomPrim wa1; wa1.id = 2; wa1.x = 1.5; wa1.y = 0.0; wa1.element = "C"; wa1.label = "C";
            BondPrim wb; wb.id = 1; wb.begin = 1; wb.end = 2; wb.type = 1; wb.stereo = 1;
            wedgePrims.atoms = {wa0, wa1};
            wedgePrims.bonds.append(wb);
            DrawingStyle thinW = style; thinW.boldWidthPt = 1.2;
            DrawingStyle thickW = style; thickW.boldWidthPt = 4.0;
            RenderScene sThinW, sThickW;
            sThinW.build(wedgePrims, thinW, page);
            sThickW.build(wedgePrims, thickW, page);
            auto darkCount = [](const QImage& im) {
                int c = 0;
                for (int y = 0; y < im.height(); ++y)
                    for (int x = 0; x < im.width(); ++x)
                        if (qGray(im.pixel(x, y)) < 128) ++c;
                return c;
            };
            CHECK(darkCount(painter300.exportToImage(sThickW)) > darkCount(painter300.exportToImage(sThinW)),
                  "boldWidthPt=4.0 paints thicker wedge than boldWidthPt=1.2");

            wedgePrims.bonds[0].stereo = 6; // hash
            DrawingStyle denseH = style; denseH.hashSpacingPt = 1.5;
            DrawingStyle sparseH = style; sparseH.hashSpacingPt = 4.5;
            RenderScene sDenseH, sSparseH;
            sDenseH.build(wedgePrims, denseH, page);
            sSparseH.build(wedgePrims, sparseH, page);
            CHECK(painter300.exportToImage(sDenseH) != painter300.exportToImage(sSparseH),
                  "hashSpacingPt alters rendered hash bond output");

            // CarbonDisplay: Skeletal vs TerminalMethyl vs AllCarbons
            RenderPrimitives chain;
            for (int i = 0; i < 3; ++i) {
                AtomPrim ca; ca.id = i + 1; ca.x = i * 1.5; ca.y = (i % 2 == 0 ? 0.0 : 0.8);
                ca.element = "C"; ca.label = "C"; ca.implicitHCount = (i == 1 ? 2 : 3); ca.degree = (i == 1 ? 2 : 1);
                chain.atoms.append(ca);
            }
            chain.bonds.append(BondPrim{1, 1, 2, 1, 0});
            chain.bonds.append(BondPrim{2, 2, 3, 1, 0});
            DrawingStyle stSkel = style; stSkel.carbonDisplay = DrawingStyle::CarbonDisplay::Skeletal;
            DrawingStyle stTerm = style; stTerm.carbonDisplay = DrawingStyle::CarbonDisplay::TerminalMethyl;
            DrawingStyle stAll = style; stAll.carbonDisplay = DrawingStyle::CarbonDisplay::AllCarbons;
            RenderScene sSkel, sTerm, sAll;
            sSkel.build(chain, stSkel, page);
            sTerm.build(chain, stTerm, page);
            sAll.build(chain, stAll, page);
            CHECK(sTerm.modelBounds().width() > sSkel.modelBounds().width() + 0.1,
                  "TerminalMethyl expands bounds beyond Skeletal");
            CHECK(painter300.exportToImage(sAll) != painter300.exportToImage(sTerm),
                  "AllCarbons renders internal CH2 label unlike TerminalMethyl");

            // ColorMode: CPK vs Monochrome vs CustomForeground
            RenderPrimitives oxy;
            AtomPrim oa0; oa0.id = 1; oa0.x = 0.0; oa0.y = 0.0; oa0.element = "C"; oa0.label = "C";
            AtomPrim oa1; oa1.id = 2; oa1.x = 1.5; oa1.y = 0.0; oa1.element = "O"; oa1.label = "O"; oa1.implicitHCount = 1; oa1.color = QStringLiteral("#FF0D0D");
            oxy.atoms = {oa0, oa1};
            oxy.bonds.append(BondPrim{1, 1, 2, 1, 0});
            DrawingStyle stCpk = style; stCpk.setColorMode(DrawingStyle::ColorMode::CPK);
            DrawingStyle stMono = style; stMono.setColorMode(DrawingStyle::ColorMode::Monochrome);
            DrawingStyle stCustom = style; stCustom.setColorMode(DrawingStyle::ColorMode::CustomForeground);
            stCustom.customForegroundHex = QStringLiteral("#0055AA");
            RenderScene sCpk, sMono, sCustom;
            sCpk.build(oxy, stCpk, page);
            sMono.build(oxy, stMono, page);
            sCustom.build(oxy, stCustom, page);
            const QImage cpkImg = painter300.exportToImage(sCpk);
            const QImage monoImg = painter300.exportToImage(sMono);
            const QImage customImg = painter300.exportToImage(sCustom);
            auto countRed = [](const QImage& im) {
                int r = 0;
                for (int y = 0; y < im.height(); ++y)
                    for (int x = 0; x < im.width(); ++x) {
                        const QColor c = im.pixelColor(x, y);
                        if (c.red() > 140 && c.green() < 90 && c.blue() < 90) ++r;
                    }
                return r;
            };
            int bluePx = 0;
            for (int y = 0; y < customImg.height(); ++y)
                for (int x = 0; x < customImg.width(); ++x) {
                    const QColor c = customImg.pixelColor(x, y);
                    if (c.blue() > 120 && c.red() < 60) ++bluePx;
                }
            CHECK(countRed(cpkImg) > 0, "CPK mode renders oxygen in red");
            CHECK(countRed(monoImg) == 0, "Monochrome mode renders oxygen without red pixels");
            CHECK(bluePx > 0 && countRed(customImg) == 0, "CustomForeground mode renders in custom blue #0055AA without red pixels");

            // Infinite canvas tight-crops PDF MediaBox instead of full A4
            PageSettings infPage = page;
            infPage.canvasMode = PageSettings::CanvasMode::Infinite;
            RenderScene sPaged, sInf;
            sPaged.build(oxy, style, page);
            sInf.build(oxy, style, infPage);
            const QString pagedPdf = dir.filePath("paged.pdf");
            const QString infPdf = dir.filePath("infinite.pdf");
            PdfExporter pdfExp;
            pdfExp.setCropMarginPt(6.0);
            CHECK(pdfExp.exportToFile(sPaged, pagedPdf) && pdfExp.exportToFile(sInf, infPdf),
                  "Paged and Infinite PDF exports succeed");
            auto pdfBoxArea = [](const QString& path) -> double {
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) return -1.0;
                const QString text = QString::fromLatin1(f.readAll());
                const QRegularExpression re(QStringLiteral("/MediaBox\\s*\\[\\s*([\\d.\\-]+)\\s+([\\d.\\-]+)\\s+([\\d.\\-]+)\\s+([\\d.\\-]+)\\s*\\]"));
                const auto m = re.match(text);
                if (!m.hasMatch()) return -1.0;
                return (m.captured(3).toDouble() - m.captured(1).toDouble()) *
                       (m.captured(4).toDouble() - m.captured(2).toDouble());
            };
            const double pagedArea = pdfBoxArea(pagedPdf);
            const double infArea = pdfBoxArea(infPdf);
            CHECK(pagedArea > 0.0 && infArea > 0.0 && infArea < pagedArea * 0.2,
                  "Infinite canvas PDF tightly crops MediaBox compared to A4 Paged PDF");

            // #26: Infinite PDF applies 6.0 pt crop margin once (+12.0 pt total per axis), not twice
            auto pdfBoxSize = [](const QString& path) -> QSizeF {
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) return QSizeF(-1, -1);
                const QString text = QString::fromLatin1(f.readAll());
                const QRegularExpression re(QStringLiteral("/MediaBox\\s*\\[\\s*([\\d.\\-]+)\\s+([\\d.\\-]+)\\s+([\\d.\\-]+)\\s+([\\d.\\-]+)\\s*\\]"));
                const auto m = re.match(text);
                if (!m.hasMatch()) return QSizeF(-1, -1);
                return QSizeF(m.captured(3).toDouble() - m.captured(1).toDouble(),
                              m.captured(4).toDouble() - m.captured(2).toDouble());
            };
            const QSizeF infPt = pdfBoxSize(infPdf);
            const double expectW = sInf.mmBounds().width() * (72.0 / 25.4) + 12.0;
            const double expectH = sInf.mmBounds().height() * (72.0 / 25.4) + 12.0;
            CHECK(std::abs(infPt.width() - expectW) <= 1.0 && std::abs(infPt.height() - expectH) <= 1.0,
                  "Infinite PDF applies 6 pt crop margin once per side");

            // #29: atomFontBold uses bold font metrics for contracted S-group pill bounds
            RenderPrimitives sgPrims;
            SgroupPrim sg; sg.id = 1; sg.label = QStringLiteral("COOCH2CH3"); sg.x = 0.0; sg.y = 0.0; sg.attachAtomId = -1;
            sgPrims.sgroups.append(sg);
            DrawingStyle regSt = style; regSt.atomFontBold = false; regSt.setAtomFontSizePt(24.0);
            DrawingStyle boldSt = style; boldSt.atomFontBold = true; boldSt.setAtomFontSizePt(24.0);
            RenderScene sReg, sBold;
            sReg.build(sgPrims, regSt, page);
            sBold.build(sgPrims, boldSt, page);
            QImage ptDev(1, 1, QImage::Format_ARGB32);
            ptDev.setDotsPerMeterX(qRound(72.0 / 0.0254));
            ptDev.setDotsPerMeterY(qRound(72.0 / 0.0254));
            QFont fReg(regSt.fontFamily); fReg.setPointSizeF(24.0); fReg.setBold(false);
            QFont fBold(boldSt.fontFamily); fBold.setPointSizeF(24.0); fBold.setBold(true);
            const double ptToModel = (25.4 / 72.0) / style.modelToMmScale;
            const double strokePad = (style.lineWidth * 0.7071 + 0.25) * ptToModel;
            const double expectRegW = QFontMetricsF(fReg, &ptDev).size(Qt::TextSingleLine, sg.label).width() * ptToModel + 1.6 + 2.0 * strokePad;
            const double expectBoldW = QFontMetricsF(fBold, &ptDev).size(Qt::TextSingleLine, sg.label).width() * ptToModel + 1.6 + 2.0 * strokePad;
            CHECK(std::abs(sReg.modelBounds().width() - expectRegW) < 1e-4 &&
                  std::abs(sBold.modelBounds().width() - expectBoldW) < 1e-4 &&
                  (expectBoldW <= expectRegW || sBold.modelBounds().width() > sReg.modelBounds().width()),
                  "atomFontBold measures S-group pill modelBounds with bold font metrics");
            if (expectBoldW <= expectRegW) {
                std::printf("  (note: font '%s' regular=%.4f bold=%.4f)\n", qPrintable(fReg.family()), expectRegW, expectBoldW);
            }

            // #30: hollow-triangle arrow renders cleanly and differs from filled-triangle
            RenderPrimitives arFilled, arHollow;
            RxnArrowPrim af; af.id = 1; af.p1x = 0.0; af.p1y = 0.0; af.p2x = 4.0; af.p2y = 0.0; af.mode = QStringLiteral("filled-triangle");
            RxnArrowPrim ah = af; ah.mode = QStringLiteral("hollow-triangle");
            arFilled.rxnArrows.append(af);
            arHollow.rxnArrows.append(ah);
            RenderScene sArF, sArH;
            sArF.build(arFilled, style, page);
            sArH.build(arHollow, style, page);
            const QImage imgArF = painter300.exportToImage(sArF);
            const QImage imgArH = painter300.exportToImage(sArH);
            CHECK(!imgArH.isNull() && imgArH != imgArF,
                  "hollow-triangle arrow renders distinctly from filled-triangle");

            // Empty scene with Infinite crop margin must be rejected before padding creates fake bounds.
            RenderPrimitives emptyPrims;
            RenderScene emptyScene;
            PageSettings emptyInfPage = page;
            emptyInfPage.canvasMode = PageSettings::CanvasMode::Infinite;
            emptyScene.build(emptyPrims, style, emptyInfPage);
            PdfExporter emptyPdf;
            SvgExporter emptySvg;
            PngExporter emptyPng;
            QByteArray tmpBuf;
            CHECK(!emptyPdf.exportToBuffer(emptyScene, tmpBuf) &&
                  !emptySvg.exportToBuffer(emptyScene, tmpBuf) &&
                  emptyPng.exportToImage(emptyScene).isNull(),
                  "empty Infinite scene rejected by PDF/SVG/PNG exporters before crop margin padding");

            // Bracket modelBounds include half-stroke padding on left/right/top/bottom.
            RenderPrimitives brPrims;
            BracketPrim bp; bp.minX = 0.0; bp.minY = 0.0; bp.maxX = 2.0; bp.maxY = 2.0;
            brPrims.brackets.append(bp);
            RenderScene brScene;
            brScene.build(brPrims, style, page);
            const double brPad = style.bracketPaddingPt * ptToModel;
            const double brHalfStroke = style.lineWidth * ptToModel / 2.0;
            CHECK(brScene.modelBounds().left() <= -brPad - brHalfStroke + 1e-6 &&
                  brScene.modelBounds().right() >= 2.0 + brPad + brHalfStroke - 1e-6,
                  "bracket modelBounds include bracket padding and half stroke width");

            // Curved-mechanism arrow without explicit curvature synthesizes default upward arc.
            RenderPrimitives curvedDefPrims;
            RxnArrowPrim ca;
            ca.id = 1; ca.p1x = 0.0; ca.p1y = 0.0; ca.p2x = 4.0; ca.p2y = 0.0;
            ca.mode = QStringLiteral("curved-mechanism");
            ca.hasCurvature = false;
            curvedDefPrims.rxnArrows.append(ca);
            RenderScene curvedDefScene;
            CHECK(curvedDefScene.build(curvedDefPrims, style, page) &&
                  curvedDefScene.modelBounds().top() < -0.5,
                  "curved-mechanism arrow without explicit curvature expands bounds upward for default arc");
            const QImage curvedDefImg = painter300.exportToImage(curvedDefScene);
            CHECK(!curvedDefImg.isNull() && inkInRect(curvedDefScene, curvedDefImg, 1.8, -0.9, 2.2, -0.4),
                  "curved-mechanism arrow without explicit curvature paints curved arc above chord");

            // Chemical H-subscript labels (NH2 / H3C) build and paint cleanly with custom card foreground.
            RenderPrimitives subPrims;
            AtomPrim subN; subN.id = 1; subN.x = 0.0; subN.y = 0.0;
            subN.element = QStringLiteral("N"); subN.label = QStringLiteral("NH2");
            subN.implicitHCount = 2; subN.degree = 1;
            AtomPrim subC; subC.id = 2; subC.x = 1.5; subC.y = 0.0;
            subC.element = QStringLiteral("C"); subC.label = QStringLiteral("C");
            subC.implicitHCount = 3; subC.degree = 1; subC.hOnLeft = true;
            subPrims.atoms = {subN, subC};
            subPrims.bonds.append(BondPrim{1, 1, 2, 1, 0});
            DrawingStyle subStyle = style;
            subStyle.carbonDisplay = DrawingStyle::CarbonDisplay::TerminalMethyl;
            RenderScene subScene;
            subScene.setDefaultForegroundColor(QColor(QStringLiteral("#ECECEC")));
            CHECK(subScene.build(subPrims, subStyle, page), "scene with subscripted NH2 and H3C builds");
            const QImage subImg = painter300.exportToImage(subScene);
            CHECK(!subImg.isNull() && subImg.width() > 30 && subImg.height() > 15,
                  "subscripted NH2 and H3C scene exports non-empty PNG");

            // PR #35 Fix 8: downward bond from 72 pt NH2 retracts past subscript '2' baseline.
            {
                RenderPrimitives withBond, noBond;
                AtomPrim nh2; nh2.id = 1; nh2.x = 0.0; nh2.y = 0.0;
                nh2.element = QStringLiteral("N"); nh2.label = QStringLiteral("NH2");
                nh2.implicitHCount = 2; nh2.degree = 1;
                AtomPrim cBot; cBot.id = 2; cBot.x = 0.0; cBot.y = 12.0;
                cBot.element = QStringLiteral("C"); cBot.label = QStringLiteral("C");
                cBot.degree = 1;
                withBond.atoms = {nh2, cBot};
                withBond.bonds.append(BondPrim{1, 1, 2, 1, 0});
                noBond.atoms = {nh2, cBot};

                DrawingStyle bigSt = style;
                bigSt.setAtomFontSizePt(72.0);
                bigSt.marginWidthPt = 1.6;
                bigSt.carbonDisplay = DrawingStyle::CarbonDisplay::Skeletal;
                RenderScene sBond, sNoBond;
                CHECK(sBond.build(withBond, bigSt, page) && sNoBond.build(noBond, bigSt, page) &&
                      sBond.modelBounds() == sNoBond.modelBounds(),
                      "72 pt NH2 downward-bond and label-only scenes share identical bounds");
                const QImage imgBond = painter300.exportToImage(sBond);
                const QImage imgNoBond = painter300.exportToImage(sNoBond);
                CHECK(!imgBond.isNull() && imgBond.size() == imgNoBond.size(),
                      "72 pt NH2 downward-bond and label-only PNGs have identical dimensions");
                int minBondY = imgBond.height();
                for (int y = 0; y < imgBond.height(); ++y) {
                    for (int x = 0; x < imgBond.width(); ++x) {
                        if (imgBond.pixel(x, y) != imgNoBond.pixel(x, y)) {
                            minBondY = std::min(minBondY, y);
                        }
                    }
                }
                QFont f72(bigSt.fontFamily);
                f72.setPointSizeF(72.0);
                f72.setBold(bigSt.atomFontBold);
                const QFontMetricsF fm72(f72, &ptDev);
                const double subBottomPt = (fm72.ascent() - fm72.descent()) * 0.5 + fm72.ascent() * 0.24;
                const double k300 = sBond.modelToMmScale() * 300.0 / 25.4;
                const double anchorY = (0.0 - sBond.modelBounds().top()) * k300;
                const double subBottomPx = subBottomPt * (300.0 / 72.0);
                CHECK(minBondY < imgBond.height() && minBondY > anchorY + subBottomPx,
                      "72 pt NH2 downward bond starts strictly below subscript '2' baseline");
            }

            // PR #35 Fix 7: ChemImageProvider lays out raw coordinate-less SMILES before rendering.
            {
                const QImage smilesImg = ChemImageProvider::renderStructureImage(
                    QStringLiteral("c1ccccc1C(=O)O"), false, QSize(288, 176), false);
                CHECK(!smilesImg.isNull() && smilesImg.width() == 288 && smilesImg.height() == 176,
                      "ChemImageProvider renders raw coordinate-less SMILES image");
                int minInkX = smilesImg.width(), maxInkX = -1, minInkY = smilesImg.height(), maxInkY = -1;
                for (int y = 0; y < smilesImg.height(); ++y) {
                    for (int x = 0; x < smilesImg.width(); ++x) {
                        if (qAlpha(smilesImg.pixel(x, y)) > 32) {
                            minInkX = std::min(minInkX, x);
                            maxInkX = std::max(maxInkX, x);
                            minInkY = std::min(minInkY, y);
                            maxInkY = std::max(maxInkY, y);
                        }
                    }
                }
                CHECK((maxInkX - minInkX) > 40 && (maxInkY - minInkY) > 25,
                      "raw SMILES depiction spans 2D layout rather than collapsing at origin");
            }

            // PR #35 Fix 10: transient batch depictions evict on release while pinned templates stay.
            {
                const int baseCount = ChemImageProvider::storedStructureCount();
                const QString kPinned = ChemImageProvider::internStructure(QStringLiteral("CCO"), false);
                const QString kBatch1 = ChemImageProvider::retainBatchStructure(QStringLiteral("CCCC"));
                const QString kBatchShared = ChemImageProvider::retainBatchStructure(QStringLiteral("CCO"));
                CHECK(!kPinned.isEmpty() && !kBatch1.isEmpty() && kBatchShared == kPinned &&
                      ChemImageProvider::storedStructureCount() == baseCount + 2,
                      "ChemImageProvider retains pinned and batch structures distinctly");
                ChemImageProvider::releaseBatchStructures({kBatch1, kBatchShared});
                CHECK(ChemImageProvider::storedStructureCount() == baseCount + 1,
                      "releaseBatchStructures evicts unpinned batch entry while keeping pinned template");
            }

            // PR #35 Major: 3 uncached polycyclic cage depictions (C20H20) must not starve an
            // ethanol depiction queued right behind them in ChemImageProvider.
            {
                QString cageLibMol;
                const QStringList libCandidates = {
                    QStringLiteral("templates/library.sdf"),
                    QStringLiteral("../templates/library.sdf")
                };
                for (const QString& p : libCandidates) {
                    QFile lf(p);
                    if (!lf.open(QIODevice::ReadOnly)) continue;
                    const QString all = QString::fromUtf8(lf.readAll());
                    lf.close();
                    const int pos = all.indexOf(QLatin1String("\nC20H20\n"));
                    if (pos >= 0) {
                        const int endPos = all.indexOf(QLatin1String("M  END"), pos);
                        if (endPos > pos) {
                            cageLibMol = all.mid(pos + 1, endPos - (pos + 1) + 6) + QLatin1Char('\n');
                            break;
                        }
                    }
                }
                const QString cageSmiles = QStringLiteral("C12C3C4C5C1C6C7C2C8C3C9C4C%10C5C6C%11C7C8C9C%10%11");
                const QString cageSmilesF = QStringLiteral("C12C3C4C5C1C6C7C2C8C3C9C4C%10C5C6C%11C7C8C9[C@]%10%11F");
                const QString cage1 = cageLibMol.isEmpty() ? cageSmilesF : cageLibMol;
                QString cage2 = cage1;
                if (cage2.startsWith(QLatin1String("C20H20\n"))) {
                    cage2.replace(0, 6, QStringLiteral("C20H20_v2"));
                } else {
                    cage2 = QStringLiteral("FC12C3C4C5C1C6C7C2C8C3C9C4C%10C5C6C%11C7C8C9C%10%11");
                }
                const QString cage3 = cageSmiles;
                const QString kCage1 = ChemImageProvider::retainBatchStructure(cage1);
                const QString kCage2 = ChemImageProvider::retainBatchStructure(cage2);
                const QString kCage3 = ChemImageProvider::retainBatchStructure(cage3);
                const QString kEthanol = ChemImageProvider::retainBatchStructure(QStringLiteral("CCO"));
                CHECK(kCage1 != kCage2 && kCage1 != kCage3 && kCage2 != kCage3,
                      "3 cage fixtures have distinct uncached depiction keys");

                ChemImageProvider provider;
                const QSize testSz(240, 148); // distinct from 288x176 so all 4 miss image cache
                QEventLoop loop;
                bool ethDone = false;
                int cagesDone = 0;
                bool timedOut = false;
                auto maybeQuit = [&]() {
                    if (ethDone && cagesDone == 3) loop.quit();
                };
                QQuickImageResponse* rC1 = provider.requestImageResponse(kCage1, testSz);
                QObject::connect(rC1, &QQuickImageResponse::finished, &loop, [&]() { ++cagesDone; maybeQuit(); });
                QQuickImageResponse* rC2 = provider.requestImageResponse(kCage2, testSz);
                QObject::connect(rC2, &QQuickImageResponse::finished, &loop, [&]() { ++cagesDone; maybeQuit(); });
                QQuickImageResponse* rC3 = provider.requestImageResponse(kCage3, testSz);
                QObject::connect(rC3, &QQuickImageResponse::finished, &loop, [&]() { ++cagesDone; maybeQuit(); });
                QQuickImageResponse* rEth = provider.requestImageResponse(kEthanol, testSz);
                QObject::connect(rEth, &QQuickImageResponse::finished, &loop, [&]() { ethDone = true; maybeQuit(); });
                QTimer::singleShot(3000, &loop, [&]() {
                    timedOut = true;
                    loop.quit();
                });
                loop.exec();

                auto hasInk = [](QQuickImageResponse* resp) {
                    std::unique_ptr<QQuickTextureFactory> tf(resp->textureFactory());
                    if (!tf) return false;
                    const QImage im = tf->image();
                    if (im.isNull()) return false;
                    for (int y = 0; y < im.height(); ++y) {
                        for (int x = 0; x < im.width(); ++x) {
                            if (qAlpha(im.pixel(x, y)) > 32) return true;
                        }
                    }
                    return false;
                };
                CHECK(!timedOut && ethDone && hasInk(rEth),
                      "ethanol depiction finishes quickly without starving behind 3 uncached C20H20 cages");
                CHECK(!timedOut && cagesDone == 3 && hasInk(rC1) && hasInk(rC2) && hasInk(rC3),
                      "all 3 uncached C20H20 cage depictions finish bounded within timeout with valid ink");

                rEth->cancel();
                rC1->cancel();
                rC2->cancel();
                rC3->cancel();
                delete rEth;
                delete rC1;
                delete rC2;
                delete rC3;
                ChemImageProvider::releaseBatchStructures({kCage1, kCage2, kCage3, kEthanol});
            }

            // Scoped saved-template retention: retain-new-then-release-old evicts deleted
            // user templates while keeping surviving user templates and pinned bundled entries.
            {
                const QString kPinned = ChemImageProvider::internStructure(QStringLiteral("c1ccccc1"), false);
                const int baseline = ChemImageProvider::storedStructureCount();
                const QString kSaved1 = ChemImageProvider::retainBatchStructure(QStringLiteral("CC(=O)O"));
                const QString kSaved2 = ChemImageProvider::retainBatchStructure(QStringLiteral("CCN"));
                CHECK(!kPinned.isEmpty() && !kSaved1.isEmpty() && !kSaved2.isEmpty() &&
                          ChemImageProvider::storedStructureCount() == baseline + 2,
                      "saved user templates retained as releasable transient depictions");

                // Retain survivor before releasing previous set (simulates deleting kSaved2)
                const QString kSaved1Keep = ChemImageProvider::retainBatchStructure(QStringLiteral("CC(=O)O"));
                ChemImageProvider::releaseBatchStructures({kSaved1, kSaved2});
                CHECK(kSaved1Keep == kSaved1 && ChemImageProvider::storedStructureCount() == baseline + 1,
                      "deleting a saved template evicts its payload while keeping survivor and pinned templates");

                // Closing dialog releases remaining saved keys; pinned bundled template remains
                ChemImageProvider::releaseBatchStructures({kSaved1Keep});
                CHECK(ChemImageProvider::storedStructureCount() == baseline,
                      "releasing remaining saved templates restores store count without evicting pinned templates");

                // Catalog reload lifetime: retain new FG & MOL catalog keys before releasing previous keys.
                const QString kCatFgShared = ChemImageProvider::retainStructure(QStringLiteral("CC(=O)O"), true);
                const QString kCatFgOld = ChemImageProvider::retainStructure(QStringLiteral("CCC(=O)O"), true);
                const QString kCatMolOld = ChemImageProvider::retainStructure(QStringLiteral("c1ccncc1"), false);
                CHECK(!kCatFgShared.isEmpty() && !kCatFgOld.isEmpty() && !kCatMolOld.isEmpty() &&
                          ChemImageProvider::storedStructureCount() == baseline + 3,
                      "catalog v1 retains FG and MOL depictions distinctly by prefix");
                const QString kCatFgSharedV2 = ChemImageProvider::retainStructure(QStringLiteral("CC(=O)O"), true);
                const QString kCatMolNew = ChemImageProvider::retainStructure(QStringLiteral("c1ccoc1"), false);
                ChemImageProvider::releaseStructures({kCatFgShared, kCatFgOld, kCatMolOld});
                CHECK(kCatFgSharedV2 == kCatFgShared && !kCatMolNew.isEmpty() &&
                          ChemImageProvider::storedStructureCount() == baseline + 2,
                      "catalog reload keeps shared FG depiction while evicting replaced FG and MOL depictions");
                ChemImageProvider::releaseStructures({kCatFgSharedV2, kCatMolNew});
                CHECK(ChemImageProvider::storedStructureCount() == baseline,
                      "releasing v2 catalog depictions restores store count cleanly");

                // Releasing a transient structure must evict its cached image and prevent
                // an in-flight depiction from leaving an orphaned cache entry behind.
                auto fetchHasInk = [](ChemImageProvider& prov, const QString& key, const QSize& sz, bool releaseWhileInFlight) {
                    QEventLoop ev;
                    bool done = false;
                    QQuickImageResponse* resp = prov.requestImageResponse(key, sz);
                    QObject::connect(resp, &QQuickImageResponse::finished, &ev, [&]() {
                        done = true;
                        ev.quit();
                    });
                    if (releaseWhileInFlight) {
                        ChemImageProvider::releaseBatchStructures({key});
                    }
                    QTimer::singleShot(2000, &ev, &QEventLoop::quit);
                    ev.exec();
                    bool ink = false;
                    if (done) {
                        std::unique_ptr<QQuickTextureFactory> tf(resp->textureFactory());
                        if (tf) {
                            const QImage im = tf->image();
                            for (int y = 0; y < im.height() && !ink; ++y) {
                                for (int x = 0; x < im.width(); ++x) {
                                    if (qAlpha(im.pixel(x, y)) > 32) { ink = true; break; }
                                }
                            }
                        }
                        delete resp;
                    }
                    return std::pair<bool, bool>{done, ink};
                };

                ChemImageProvider cacheProv;
                const QSize evictSz(172, 116);
                const QString kEvict = ChemImageProvider::retainBatchStructure(QStringLiteral("CCCCC(=O)O"));
                const auto rFirst = fetchHasInk(cacheProv, kEvict, evictSz, false);
                ChemImageProvider::releaseBatchStructures({kEvict});
                const auto rAfterRelease = fetchHasInk(cacheProv, kEvict, evictSz, false);
                CHECK(rFirst.first && rFirst.second && rAfterRelease.first && !rAfterRelease.second,
                      "releaseStructures evicts cached image so unretained lookup returns transparent image");

                const QSize raceSz(176, 118);
                const QString kRace = ChemImageProvider::retainBatchStructure(QStringLiteral("CCCCCC(=O)O"));
                const auto rInFlight = fetchHasInk(cacheProv, kRace, raceSz, true);
                const auto rPostRace = fetchHasInk(cacheProv, kRace, raceSz, false);
                CHECK(rInFlight.first && rPostRace.first && !rPostRace.second,
                      "concurrent releaseStructures during depiction leaves no orphaned cached image");
            }

            // Cancelled async responses must still emit finished() exactly once so QML releases them.
            {
                const QString kCancel = ChemImageProvider::retainBatchStructure(QStringLiteral("CCCC(=O)O"));
                ChemImageProvider provider;
                QEventLoop loop;
                int finishedCount = 0;
                bool timedOut = false;
                QQuickImageResponse* rCancel = provider.requestImageResponse(kCancel, QSize(160, 120));
                QObject::connect(rCancel, &QQuickImageResponse::finished, &loop, [&]() {
                    ++finishedCount;
                    loop.quit();
                });
                rCancel->cancel();
                QTimer::singleShot(2000, &loop, [&]() {
                    timedOut = true;
                    loop.quit();
                });
                loop.exec();
                std::unique_ptr<QQuickTextureFactory> tf(rCancel->textureFactory());
                const bool emptyAfterCancel = !tf || tf->image().isNull();
                CHECK(!timedOut && finishedCount == 1 && emptyAfterCancel,
                      "cancelled ChemImageProvider response emits finished() once with empty image");
                delete rCancel;
                ChemImageProvider::releaseBatchStructures({kCancel});
            }
        }
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
