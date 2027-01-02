// tests/chemdraw_style_importer_test.cpp
// Tests for ChemDrawStyleImporter (.cds / .cdx binary and .cdxml XML)
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QString>
#include <QTemporaryDir>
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

static QByteArray makeFontStyle(uint16_t fontId, uint16_t face, uint16_t size20, uint16_t colorIdx) {
    QByteArray out;
    appendU16(out, fontId);
    appendU16(out, face);
    appendU16(out, size20);
    appendU16(out, colorIdx);
    return out;
}

static QByteArray makeFontTable(uint16_t fontId, uint16_t charSet, const QByteArray& name) {
    QByteArray out;
    appendU16(out, 0);
    appendU16(out, 1);
    appendU16(out, fontId);
    appendU16(out, charSet);
    appendU16(out, static_cast<uint16_t>(name.size()));
    out.append(name);
    return out;
}

static QByteArray makeCdxStringProp(const QByteArray& text, bool withStyleRun = false, uint16_t runFontId = 0) {
    QByteArray out;
    if (withStyleRun) {
        appendU16(out, 1);
        appendU16(out, 0);
        appendU16(out, runFontId);
        appendU16(out, 0);
        appendU16(out, 0);
        appendU16(out, 0);
    } else {
        appendU16(out, 0);
    }
    out.append(text);
    return out;
}

static QString writeTempFixture(QTemporaryDir& dir, const QString& name, const QByteArray& bytes) {
    const QString path = dir.filePath(name);
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(bytes);
        f.close();
    }
    return path;
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    CHECK(tmp.isValid(), "temp dir created for synthetic ChemDraw fixtures");
    std::printf("--- ChemDrawStyleImporter Tests ---\n\n");

    const double ptPerModel = (5.08 / 1.5) * (72.0 / 25.4);

    // 1. Beilstein_ChemDraw_Template.cds fixture (with 0x8000 document opener)
    {
        QByteArray bin = makeCdxHeader(true);
        appendProp(bin, 0x0100, makeFontTable(3, 1252, "Arial"));
        QByteArray v;
        v.clear(); appendI32(v, 0x780000); appendProp(bin, 0x0803, v);
        v.clear(); appendI16(v, 0x00B4); appendProp(bin, 0x0804, v);
        v.clear(); appendI32(v, 0x000B8000); appendProp(bin, 0x0805, v);
        v.clear(); appendI32(v, 0x00019999); appendProp(bin, 0x0806, v);
        v.clear(); appendI32(v, 0x00008000); appendProp(bin, 0x0807, v);
        v.clear(); appendI32(v, 0x00014CCC); appendProp(bin, 0x0808, v);
        v.clear(); appendI32(v, 0x00020000); appendProp(bin, 0x0809, v);
        appendProp(bin, 0x080A, makeFontStyle(3, 0x0060, 0x00A0, 3));
        appendProp(bin, 0x080B, makeFontStyle(3, 0x0000, 0x00A0, 3));
        appendU16(bin, 0x0000);
        const auto res = ChemDrawStyleImporter::importFromFile(writeTempFixture(tmp, "Beilstein_ChemDraw_Template.cds", bin));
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

    // 2. JCE_2018_ChemDraw.cdx fixture (0x8000 opener, negative BondSpacingAbs with no BondSpacingType)
    {
        QByteArray bin = makeCdxHeader(true);
        appendProp(bin, 0x0100, makeFontTable(0xB820, 10000, "Arial"));
        QByteArray v;
        v.clear(); appendI32(v, 0x780000); appendProp(bin, 0x0803, v);
        v.clear(); appendI16(v, 0x00B4); appendProp(bin, 0x0804, v);
        v.clear(); appendI32(v, static_cast<int32_t>(0xFFFD68F6u)); appendProp(bin, 0x0822, v);
        v.clear(); appendI32(v, 0x000E6600); appendProp(bin, 0x0805, v);
        v.clear(); appendI32(v, 0x00020000); appendProp(bin, 0x0806, v);
        v.clear(); appendI32(v, 0x0000B333); appendProp(bin, 0x0807, v);
        v.clear(); appendI32(v, 0x00019A00); appendProp(bin, 0x0808, v);
        v.clear(); appendI32(v, 0x00028000); appendProp(bin, 0x0809, v);
        appendProp(bin, 0x080A, makeFontStyle(0xB820, 0x0060, 0x00C8, 3));
        appendProp(bin, 0x080B, makeFontStyle(0xB820, 0x0060, 0x00E4, 3));
        appendU16(bin, 0x0000);
        const auto res = ChemDrawStyleImporter::importFromFile(writeTempFixture(tmp, "JCE_2018_ChemDraw.cdx", bin));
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

    // 3. RSC zero-padded no-opener layout fixture (double.cdx, single.cdx, ga.cdx)
    for (const char* name : { "double.cdx", "single.cdx", "ga.cdx" }) {
        QByteArray bin = makeCdxHeader(false);
        QByteArray v;
        v.clear(); appendI32(v, 0x780000); appendProp(bin, 0x0803, v);
        v.clear(); appendI32(v, 0x000C2666); appendProp(bin, 0x0805, v);
        v.clear(); appendI32(v, 0x00018CCC); appendProp(bin, 0x0806, v);
        v.clear(); appendI32(v, 0x00006666); appendProp(bin, 0x0807, v);
        v.clear(); appendI32(v, 0x00014000); appendProp(bin, 0x0808, v);
        v.clear(); appendI32(v, 0x0001C000); appendProp(bin, 0x0809, v);
        v.clear(); appendI16(v, 0x00C8); appendProp(bin, 0x0804, v);
        appendProp(bin, 0x080A, makeFontStyle(3, 0x0060, 0x008C, 3));
        appendProp(bin, 0x080B, makeFontStyle(3, 0x0000, 0x008C, 3));
        appendProp(bin, 0x0100, makeFontTable(3, 1252, "Arial"));
        appendU16(bin, 0x0000);
        const auto res = ChemDrawStyleImporter::importFromFile(writeTempFixture(tmp, QString::fromLatin1(name), bin));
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

    // 5. Synthetic ACS-like CDXML + UTF-8 BOM + UTF-16LE/BE CDXML + Latin-1/MacRoman deferred strings + extreme scales
    {
        const QByteArray acsXml(
            "<CDXML BondLength=\"14.40\" LineWidth=\"0.60\" BoldWidth=\"2.00\" BondSpacing=\"18\" "
            "HashSpacing=\"2.50\" MarginWidth=\"1.60\" ChainAngle=\"120\" "
            "LabelFont=\"58\" LabelSize=\"10\" LabelFace=\"96\">"
            "<fonttable><font id=\"58\" name=\"Arial\"/></fonttable></CDXML>");
        const auto res = ChemDrawStyleImporter::importFromBytes(acsXml, QStringLiteral("AlcoholOxidation_Rxn1.cdxml"));
        CHECK(res.ok, "synthetic ACS-like CDXML imports");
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
              "ACS-like .cdxml extracts exact style values and resolves fonttable id=58 to Arial");

        // UTF-16LE BOM CDXML
        const QString u16Text = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-16\"?><CDXML Name=\"U16LE\" BondLength=\"15.00\" LineWidth=\"0.65\"/>");
        QByteArray u16Le("\xFF\xFE", 2);
        for (QChar ch : u16Text) appendU16(u16Le, ch.unicode());
        const auto u16LeRes = ChemDrawStyleImporter::importFromBytes(u16Le, QStringLiteral("u16le.cdxml"));
        CHECK(u16LeRes.ok && u16LeRes.name == QLatin1String("U16LE") && near(u16LeRes.drawingStyle.bondLength * ptPerModel, 15.00),
              "UTF-16LE BOM CDXML imports cleanly");

        // UTF-16BE BOM-less CDXML
        const QString u16BeText = QStringLiteral("<CDXML Name=\"U16BE\" BondLength=\"13.50\"/>");
        QByteArray u16Be;
        for (QChar ch : u16BeText) {
            u16Be.append(static_cast<char>((ch.unicode() >> 8) & 0xFF));
            u16Be.append(static_cast<char>(ch.unicode() & 0xFF));
        }
        const auto u16BeRes = ChemDrawStyleImporter::importFromBytes(u16Be, QStringLiteral("u16be.cdxml"));
        CHECK(u16BeRes.ok && u16BeRes.name == QLatin1String("U16BE") && near(u16BeRes.drawingStyle.bondLength * ptPerModel, 13.50),
              "UTF-16BE BOM-less CDXML imports cleanly");

        // Deferred CDX string decoding: 0x0008 precedes 0x0100; MacRoman 0x8E == 'é' ("Café"), zero-run Latin-1 0xE9 == 'é'
        QByteArray macBin = makeCdxHeader(true);
        appendProp(macBin, 0x0008, makeCdxStringProp(QByteArray("Caf\x8E", 4), true, 7));
        appendProp(macBin, 0x0100, makeFontTable(7, 10000, "Arial"));
        QByteArray bl14; appendI32(bl14, qRound(14.40 * 65536.0)); appendProp(macBin, 0x0805, bl14);
        appendU16(macBin, 0x0000);
        const auto macRes = ChemDrawStyleImporter::importFromBytes(macBin, QStringLiteral("mac.cdx"));
        CHECK(macRes.ok && macRes.name == QString::fromUtf8("Café"),
              "deferred CDX string decodes MacRoman 0x8E as Café after font table 0x0100");

        QByteArray latBin = makeCdxHeader(true);
        appendProp(latBin, 0x0008, makeCdxStringProp(QByteArray("Caf\xE9", 4), false));
        appendProp(latBin, 0x0805, bl14);
        appendU16(latBin, 0x0000);
        const auto latRes = ChemDrawStyleImporter::importFromBytes(latBin, QStringLiteral("lat.cdx"));
        CHECK(latRes.ok && latRes.name == QString::fromUtf8("Café"),
              "zero-run CDX string decodes Latin-1 0xE9 as Café");

        // Extreme document scales (0.1 and 25.4 mm/model): physical bondLength clamped in 1.5..200 pt without [0.2, 10] model clamp
        for (double scale : { 0.1, 25.4 }) {
            DrawingStyle base = DrawingStyle::defaults();
            base.modelToMmScale = scale;
            const auto extRes = ChemDrawStyleImporter::importFromBytes(acsXml, QStringLiteral("ext.cdxml"), base);
            const double actualPt = extRes.drawingStyle.bondLengthInUnit(QStringLiteral("pt"));
            CHECK(extRes.ok && near(actualPt, 14.40, 0.01),
                  "extreme modelToMmScale preserves physical 14.40 pt without [0.2, 10.0] clamp");
        }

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

    // 7. Review fixes: 0x081A-0x081F override tags, CDXML short-circuit/depth, string sanitising
    {
        QByteArray ov = makeCdxHeader(true);
        QByteArray bl7; appendI32(bl7, qRound(14.40 * 65536.0)); appendProp(ov, 0x0805, bl7);
        QByteArray sz; appendI16(sz, 200); appendProp(ov, 0x081C, sz);   // LabelSize 200/20 = 10 pt
        QByteArray csz; appendI16(csz, 180); appendProp(ov, 0x081D, csz); // CaptionSize 180/20 = 9 pt
        QByteArray lface; appendU16(lface, 0x0001); appendProp(ov, 0x081E, lface); // LabelFace bold
        QByteArray cface; appendU16(cface, 0x0000); appendProp(ov, 0x081F, cface); // CaptionFace plain
        QByteArray lfont; appendU16(lfont, 7); appendProp(ov, 0x081A, lfont);
        QByteArray cfont; appendU16(cfont, 7); appendProp(ov, 0x081B, cfont);
        appendProp(ov, 0x0100, makeFontTable(7, 1252, "Verdana"));
        appendU16(ov, 0x0000);
        const auto ovRes = ChemDrawStyleImporter::importFromBytes(ov, QStringLiteral("ov.cdx"));
        CHECK(ovRes.ok, "0x081A-0x081F override fixture imports");
        CHECK(near(ovRes.drawingStyle.effectiveAtomFontSizePt(), 10.0), "0x081C LabelSize decoded in 1/20 pt (200 -> 10 pt)");
        CHECK(near(ovRes.drawingStyle.captionFontSizePt, 9.0), "0x081D CaptionSize decoded in 1/20 pt (180 -> 9 pt)");
        CHECK(ovRes.drawingStyle.atomFontBold && !ovRes.drawingStyle.captionFontBold, "0x081E/0x081F face overrides applied");
        CHECK(ovRes.drawingStyle.fontFamily == QLatin1String("Verdana") &&
              ovRes.drawingStyle.captionFontFamily == QLatin1String("Verdana"), "0x081A/0x081B font id overrides resolve via font table");

        // CDXML: nothing after the first <page> is parsed
        const auto pageCut = ChemDrawStyleImporter::importFromBytes(
            QByteArray("<CDXML BondLength=\"14.4\"><page><broken"), QStringLiteral("p.cdxml"));
        CHECK(pageCut.ok && near(pageCut.drawingStyle.bondLength * ptPerModel, 14.4),
              "CDXML parsing stops at first <page> (later malformed content ignored)");

        // CDXML: excessive nesting before <page> is rejected
        QByteArray deep("<CDXML BondLength=\"14.4\">");
        for (int i = 0; i < 200; ++i) deep.append("<a>");
        const auto deepRes = ChemDrawStyleImporter::importFromBytes(deep, QStringLiteral("deep.cdxml"));
        CHECK(!deepRes.ok && deepRes.errorMessage.contains(QLatin1String("deep")), "CDXML nesting depth limit enforced");

        // Name / font strings: control chars stripped, length capped
        QByteArray longName("<CDXML BondLength=\"14.4\" Name=\"A&#x7F;B");
        longName.append(QByteArray(5000, 'x'));
        longName.append("\"><fonttable><font id=\"3\" name=\"Ar&#x7F;ial");
        longName.append(QByteArray(5000, 'y'));
        longName.append("\"/></fonttable><labelfont/></CDXML>");
        QByteArray withFont = longName;
        withFont.replace("<labelfont/>", "");
        withFont.replace("BondLength=", "LabelFont=\"3\" BondLength=");
        const auto longRes = ChemDrawStyleImporter::importFromBytes(withFont, QStringLiteral("long.cdxml"));
        CHECK(longRes.ok && longRes.name.size() <= 128 && longRes.name.startsWith(QLatin1String("AB")) &&
              !longRes.name.contains(QChar(0x7F)), "imported preset name capped and control chars stripped");
        CHECK(longRes.ok && longRes.drawingStyle.fontFamily.size() <= 128 && longRes.drawingStyle.fontFamily.startsWith(QLatin1String("Arial")) &&
              !longRes.drawingStyle.fontFamily.contains(QChar(0x7F)), "imported font family capped and control chars stripped");
    }

    std::printf("\nSummary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
