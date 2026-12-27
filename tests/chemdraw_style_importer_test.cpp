// tests/chemdraw_style_importer_test.cpp
// Tests for ChemDrawStyleImporter (.cds / .cdx binary and .cdxml XML)
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include "app/molecule/ChemDrawStyleImporter.h"
#include "app/molecule/DrawingStyle.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

static bool near(double a, double b, double eps = 0.05) {
    return std::abs(a - b) <= eps;
}

static void appendU16(QByteArray& out, uint16_t v) {
    out.append(static_cast<char>(v & 0xFF));
    out.append(static_cast<char>((v >> 8) & 0xFF));
}

static void appendI16(QByteArray& out, int16_t v) {
    appendU16(out, static_cast<uint16_t>(v));
}

static void appendU32(QByteArray& out, uint32_t v) {
    out.append(static_cast<char>(v & 0xFF));
    out.append(static_cast<char>((v >> 8) & 0xFF));
    out.append(static_cast<char>((v >> 16) & 0xFF));
    out.append(static_cast<char>((v >> 24) & 0xFF));
}

static void appendI32(QByteArray& out, int32_t v) {
    appendU32(out, static_cast<uint32_t>(v));
}

static void appendProp(QByteArray& out, uint16_t tag, const QByteArray& payload) {
    appendU16(out, tag);
    appendU16(out, static_cast<uint16_t>(payload.size()));
    out.append(payload);
}

static QByteArray makeCdxHeader(bool withDocOpener) {
    QByteArray out("VjCD0100", 8);
    out.append(static_cast<char>(0x04));
    out.append(static_cast<char>(0x03));
    out.append(static_cast<char>(0x02));
    out.append(static_cast<char>(0x01));
    out.append(QByteArray(10, '\0'));
    if (withDocOpener) {
        appendU16(out, 0x8000);
        appendU32(out, 0);
    } else {
        out.append(QByteArray(6, '\0'));
    }
    return out;
}

static QString fixture(const char* rel) {
    return QStringLiteral(SKETCH_SOURCE_DIR "/") + QString::fromUtf8(rel);
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    std::printf("--- ChemDrawStyleImporter Tests ---\n\n");

    const double ptPerModel = (5.08 / 1.5) * (72.0 / 25.4);

    // 1. Beilstein_ChemDraw_Template.cds (with 0x8000 document opener)
    {
        const auto res = ChemDrawStyleImporter::importFromFile(
            fixture("Journal Templates/Beilstein_ChemDraw_Template.cds"));
        CHECK(res.ok, "Beilstein .cds imports cleanly");
        const DrawingStyle& ds = res.drawingStyle;
        CHECK(near(ds.bondLength * ptPerModel, 11.50), "Beilstein bondLength == 11.50 pt");
        CHECK(near(ds.lineWidth, 0.50), "Beilstein lineWidth == 0.50 pt");
        CHECK(near(ds.boldWidthPt, 1.60), "Beilstein boldWidthPt == 1.60 pt");
        CHECK(near(ds.bondSpacingPct, 18.0), "Beilstein bondSpacingPct == 18.0%");
        CHECK(near(ds.hashSpacingPt, 2.00), "Beilstein hashSpacingPt == 2.00 pt");
        CHECK(near(ds.marginWidthPt, 1.30), "Beilstein marginWidthPt == 1.30 pt");
        CHECK(near(ds.chainAngleDeg, 120.0), "Beilstein chainAngleDeg == 120.0");
        CHECK(ds.fontFamily == QLatin1String("Arial") && near(ds.effectiveAtomFontSizePt(), 8.0),
              "Beilstein label font == Arial 8.0 pt");
        CHECK(!ds.atomFontBold, "Beilstein atomFontBold == false (0x0060 is not bold)");
        CHECK(ds.effectiveColorMode() == DrawingStyle::ColorMode::Monochrome,
              "Beilstein imports as Monochrome from default base");
        CHECK(!res.provenance.isEmpty(), "Beilstein provenance is populated");
    }

    // 2. JCE_2018_ChemDraw.cdx (0x8000 opener, negative BondSpacingAbs with no BondSpacingType)
    {
        const auto res = ChemDrawStyleImporter::importFromFile(
            fixture("Journal Templates/JCE_2018_ChemDraw.cdx"));
        CHECK(res.ok, "JCE .cdx imports cleanly");
        const DrawingStyle& ds = res.drawingStyle;
        CHECK(near(ds.bondLength * ptPerModel, 14.40), "JCE bondLength == 14.40 pt");
        CHECK(near(ds.lineWidth, 0.70), "JCE lineWidth == 0.70 pt");
        CHECK(near(ds.boldWidthPt, 2.00), "JCE boldWidthPt == 2.00 pt");
        CHECK(near(ds.bondSpacingPct, 18.0),
              "JCE keeps relative 18.0% despite negative BondSpacingAbs and missing BondSpacingType");
        CHECK(near(ds.hashSpacingPt, 2.50), "JCE hashSpacingPt == 2.50 pt");
        CHECK(near(ds.marginWidthPt, 1.60), "JCE marginWidthPt == 1.60 pt");
        CHECK(ds.fontFamily == QLatin1String("Arial") && near(ds.effectiveAtomFontSizePt(), 10.0) && !ds.atomFontBold,
              "JCE label font == Arial 10.0 pt plain");
        CHECK(ds.captionFontFamily == QLatin1String("Arial") && near(ds.captionFontSizePt, 11.4) && !ds.captionFontBold,
              "JCE caption font == Arial 11.4 pt plain");
    }

    // 3. RSC zero-padded no-opener layout (double.cdx, single.cdx, ga.cdx)
    for (const char* rel : {
             "Journal Templates/chemdraw-for-pc/double.cdx",
             "Journal Templates/chemdraw-for-pc/single.cdx",
             "Journal Templates/chemdraw-for-pc/ga.cdx" }) {
        const auto res = ChemDrawStyleImporter::importFromFile(fixture(rel));
        CHECK(res.ok, "RSC zero-padded .cdx imports cleanly");
        const DrawingStyle& ds = res.drawingStyle;
        CHECK(near(ds.bondLength * ptPerModel, 12.15) &&
              near(ds.lineWidth, 0.40) &&
              near(ds.boldWidthPt, 1.55) &&
              near(ds.bondSpacingPct, 20.0) &&
              near(ds.hashSpacingPt, 1.75) &&
              near(ds.marginWidthPt, 1.25) &&
              ds.fontFamily == QLatin1String("Arial") &&
              near(ds.effectiveAtomFontSizePt(), 7.0) &&
              !ds.atomFontBold,
              "RSC .cdx decoded exact metrics and Arial 7.0 pt plain");
    }

    // 4. Synthetic binary .cdx: BondSpacingType=1 abs positive, abs negative fallback, bold face 0x0061, fontName override
    {
        QByteArray bin = makeCdxHeader(true);
        QByteArray bl; appendI32(bl, qRound(14.40 * 65536.0)); appendProp(bin, 0x0805, bl);
        QByteArray rel; appendI16(rel, 180); appendProp(bin, 0x0804, rel);
        QByteArray abs; appendI32(abs, qRound(3.60 * 65536.0)); appendProp(bin, 0x0822, abs);
        QByteArray typ; typ.append(static_cast<char>(1)); appendProp(bin, 0x082F, typ);
        QByteArray ls; appendU16(ls, 3); appendU16(ls, 0x0061); appendU16(ls, 240); appendU16(ls, 3); appendProp(bin, 0x080A, ls);
        QByteArray fn; appendU16(fn, 0); fn.append("Helvetica"); appendProp(bin, 0x0830, fn);
        appendU16(bin, 0x0000);

        const auto res = ChemDrawStyleImporter::importFromBytes(bin, QStringLiteral("synth.cdx"));
        CHECK(res.ok, "synthetic binary .cdx imports");
        CHECK(near(res.drawingStyle.bondSpacingPct, 25.0), "BondSpacingType=1 uses positive BondSpacingAbs (3.60/14.40 = 25%)");
        CHECK(res.drawingStyle.atomFontBold, "face 0x0061 sets atomFontBold = true");
        CHECK(res.drawingStyle.fontFamily == QLatin1String("Helvetica"), "0x0830 LabelStyleFontName overrides font table");
        CHECK(near(res.drawingStyle.effectiveAtomFontSizePt(), 12.0), "LabelStyle 240/20 == 12.0 pt");

        QByteArray negBin = makeCdxHeader(false);
        appendProp(negBin, 0x0805, bl);
        appendProp(negBin, 0x0804, rel);
        QByteArray negAbs; appendI32(negAbs, qRound(-2.0 * 65536.0)); appendProp(negBin, 0x0822, negAbs);
        appendProp(negBin, 0x082F, typ);
        appendU16(negBin, 0x0000);
        const auto negRes = ChemDrawStyleImporter::importFromBytes(negBin, QStringLiteral("neg.cdx"));
        CHECK(negRes.ok && near(negRes.drawingStyle.bondSpacingPct, 18.0),
              "BondSpacingType=1 with negative BondSpacingAbs falls back to relative 18.0%");

        // 28-byte header (22 + 6 zero bytes) followed by 0x8000 Document opener at offset 28,
        // zero-length CDXBooleanImplied 0x0442, and nested Page/Node overrides that must be ignored.
        QByteArray std28 = makeCdxHeader(false);
        appendU16(std28, 0x8000); appendU32(std28, 1); // Document opener at offset 28
        appendProp(std28, 0x0805, bl);                  // Document BondLength = 14.40 pt
        appendProp(std28, 0x0442, QByteArray());        // zero-length CDXBooleanImplied -> TerminalMethyl
        appendU16(std28, 0x8001); appendU32(std28, 2);  // Page opener
        appendU16(std28, 0x8004); appendU32(std28, 3);  // Node opener
        QByteArray nodeBl; appendI32(nodeBl, qRound(24.0 * 65536.0));
        appendProp(std28, 0x0805, nodeBl);              // Node override must be ignored
        appendProp(std28, 0x0443, QByteArray());        // Node 0x0443 must be ignored
        appendU16(std28, 0x0000);                       // close Node
        appendU16(std28, 0x0000);                       // close Page
        appendU16(std28, 0x0000);                       // close Document
        const auto std28Res = ChemDrawStyleImporter::importFromBytes(std28, QStringLiteral("std28.cdx"));
        CHECK(std28Res.ok && near(std28Res.drawingStyle.bondLength * ptPerModel, 14.40),
              "28-byte header + 0x8000 opener at offset 28 decodes Document BondLength and ignores nested overrides");
        CHECK(std28Res.drawingStyle.carbonDisplay == DrawingStyle::CarbonDisplay::TerminalMethyl,
              "zero-length CDXBooleanImplied 0x0442 enables TerminalMethyl");

        // Zero-length CDXBooleanImplied 0x0443 enables AllCarbons
        QByteArray impliedAll = makeCdxHeader(false);
        appendProp(impliedAll, 0x0805, bl);
        appendProp(impliedAll, 0x0443, QByteArray());
        appendU16(impliedAll, 0x0000);
        const auto allRes = ChemDrawStyleImporter::importFromBytes(impliedAll, QStringLiteral("all.cdx"));
        CHECK(allRes.ok && allRes.drawingStyle.carbonDisplay == DrawingStyle::CarbonDisplay::AllCarbons,
              "zero-length CDXBooleanImplied 0x0443 enables AllCarbons");
    }

    // 5. Bundled CDXML + synthetic CDXML (BOM, bold face 97, caption font/size/face, abs spacing, carbon labels)
    {
        const auto res = ChemDrawStyleImporter::importFromFile(
            fixture("Indigo-indigo-1.45.0/Indigo-indigo-1.45.0/api/tests/integration/tests/formats/cdxml/AlcoholOxidation_Rxn1.cdxml"));
        CHECK(res.ok, "bundled Indigo AlcoholOxidation_Rxn1.cdxml imports");
        CHECK(near(res.drawingStyle.bondLength * ptPerModel, 14.40) &&
              near(res.drawingStyle.lineWidth, 0.60) &&
              near(res.drawingStyle.boldWidthPt, 2.00) &&
              near(res.drawingStyle.bondSpacingPct, 18.0) &&
              near(res.drawingStyle.hashSpacingPt, 2.50) &&
              near(res.drawingStyle.marginWidthPt, 1.60) &&
              near(res.drawingStyle.chainAngleDeg, 120.0) &&
              res.drawingStyle.fontFamily == QLatin1String("Arial") &&
              near(res.drawingStyle.effectiveAtomFontSizePt(), 10.0) &&
              !res.drawingStyle.atomFontBold,
              "bundled .cdxml extracts ACS-like style values and resolves fonttable id=58 to Arial");

        QByteArray xml("\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<CDXML BondLength=\"16.0\" BondSpacing=\"15\" BondSpacingAbs=\"4.0\" BondSpacingType=\"1\" "
                       "LabelFont=\"2\" LabelSize=\"11\" LabelFace=\"97\" "
                       "CaptionFont=\"3\" CaptionSize=\"13\" CaptionFace=\"1\" "
                       "ShowTerminalCarbonLabels=\"yes\" ShowNonTerminalCarbonLabels=\"yes\">"
                       "<fonttable><font id=\"2\" name=\"Helvetica\"/><font id=\"3\" name=\"Georgia\"/></fonttable>"
                       "</CDXML>");
        const auto sres = ChemDrawStyleImporter::importFromBytes(xml, QStringLiteral("custom.cdxml"));
        CHECK(sres.ok, "synthetic CDXML with UTF-8 BOM imports");
        CHECK(near(sres.drawingStyle.bondSpacingPct, 25.0), "CDXML BondSpacingType=1 uses BondSpacingAbs (4/16 = 25%)");
        CHECK(sres.drawingStyle.fontFamily == QLatin1String("Helvetica") &&
              near(sres.drawingStyle.effectiveAtomFontSizePt(), 11.0) &&
              sres.drawingStyle.atomFontBold,
              "CDXML LabelFace=97 sets atomFontBold=true and resolves Helvetica 11 pt");
        CHECK(sres.drawingStyle.captionFontFamily == QLatin1String("Georgia") &&
              near(sres.drawingStyle.captionFontSizePt, 13.0) &&
              sres.drawingStyle.captionFontBold,
              "CDXML CaptionFont/Size/Face resolves Georgia 13 pt bold");
        CHECK(sres.drawingStyle.carbonDisplay == DrawingStyle::CarbonDisplay::AllCarbons,
              "CDXML ShowNonTerminalCarbonLabels=yes sets AllCarbons");
    }

    // 6. Malformed & negative inputs
    {
        CHECK(!ChemDrawStyleImporter::importFromBytes(QByteArray()).ok, "rejects empty buffer");
        CHECK(!ChemDrawStyleImporter::importFromBytes(QByteArray("VjCD0100", 8)).ok, "rejects <22 byte CDX");
        QByteArray badSig("VjCD9999\x04\x03\x02\x01\0\0\0\0\0\0\0\0\0\0", 22);
        CHECK(!ChemDrawStyleImporter::importFromBytes(badSig).ok, "rejects bad VjCD signature");

        QByteArray truncProp = makeCdxHeader(true);
        appendU16(truncProp, 0x0805);
        appendU16(truncProp, 4);
        truncProp.append("ab", 2);
        CHECK(!ChemDrawStyleImporter::importFromBytes(truncProp).ok, "rejects truncated property payload");

        QByteArray overflowProp = makeCdxHeader(true);
        appendU16(overflowProp, 0x0805);
        appendU16(overflowProp, 0xFFFF);
        appendU32(overflowProp, 0xFFFFFFFFu);
        CHECK(!ChemDrawStyleImporter::importFromBytes(overflowProp).ok, "rejects extended length overflow");

        CHECK(!ChemDrawStyleImporter::importFromBytes(QByteArray("<CDXML broken")).ok, "rejects malformed XML");
        CHECK(!ChemDrawStyleImporter::importFromBytes(QByteArray("<html><body/></html>")).ok, "rejects non-CDXML XML root");
        const auto emptyCdxml = ChemDrawStyleImporter::importFromBytes(QByteArray("<CDXML/>"));
        CHECK(!emptyCdxml.ok && !emptyCdxml.errorMessage.isEmpty(), "rejects empty <CDXML/> with no style properties");
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
