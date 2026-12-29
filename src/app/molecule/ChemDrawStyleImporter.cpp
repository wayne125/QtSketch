// src/app/molecule/ChemDrawStyleImporter.cpp
#include "ChemDrawStyleImporter.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QXmlStreamReader>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace {

constexpr qint64 kMaxStyleFileBytes = 64LL * 1024LL * 1024LL;
constexpr int kCdxHeaderLength = 22;
constexpr double kCdxFixedScale = 65536.0;
constexpr double kCdxBondSpacingMult = 10.0;
constexpr double kCdxFontSizeTwentieths = 20.0;
constexpr int kMaxCdxmlDepth = 64;
constexpr qsizetype kMaxImportedStringChars = 128;

constexpr uint16_t kTagName = 0x0008, kTagFontTable = 0x0100;
constexpr uint16_t kTagShowTerminalCarbonLabels = 0x0442, kTagShowNonTerminalCarbonLabels = 0x0443;
constexpr uint16_t kTagChainAngle = 0x0803, kTagBondSpacing = 0x0804, kTagBondLength = 0x0805;
constexpr uint16_t kTagBoldWidth = 0x0806, kTagLineWidth = 0x0807, kTagMarginWidth = 0x0808, kTagHashSpacing = 0x0809;
constexpr uint16_t kTagLabelStyle = 0x080A, kTagCaptionStyle = 0x080B;
constexpr uint16_t kTagLabelStyleFont = 0x081A, kTagCaptionStyleFont = 0x081B;
constexpr uint16_t kTagLabelStyleSize = 0x081C, kTagCaptionStyleSize = 0x081D;
constexpr uint16_t kTagLabelStyleFace = 0x081E, kTagCaptionStyleFace = 0x081F;
constexpr uint16_t kTagBondSpacingAbs = 0x0822, kTagBondSpacingType = 0x082F;
constexpr uint16_t kTagLabelStyleFontName = 0x0830, kTagCaptionStyleFontName = 0x0831;

constexpr char16_t kMacRomanHi[128] = {
    0x00C4,0x00C5,0x00C7,0x00C9,0x00D1,0x00D6,0x00DC,0x00E1,0x00E0,0x00E2,0x00E4,0x00E3,0x00E5,0x00E7,0x00E9,0x00E8,0x00EA,0x00EB,0x00ED,0x00EC,0x00EE,0x00EF,0x00F1,0x00F3,0x00F2,0x00F4,0x00F6,0x00F5,0x00FA,0x00F9,0x00FB,0x00FC,
    0x2020,0x00B0,0x00A2,0x00A3,0x00A7,0x2022,0x00B6,0x00DF,0x00AE,0x00A9,0x2122,0x00B4,0x00A8,0x2260,0x00C6,0x00D8,0x221E,0x00B1,0x2264,0x2265,0x00A5,0x00B5,0x2202,0x2211,0x220F,0x03C0,0x222B,0x00AA,0x00BA,0x03A9,0x00E6,0x00F8,
    0x00BF,0x00A1,0x00AC,0x221A,0x0192,0x2248,0x2206,0x00AB,0x00BB,0x2026,0x00A0,0x00C0,0x00C3,0x00D5,0x0152,0x0153,0x2013,0x2014,0x201C,0x201D,0x2018,0x2019,0x00F7,0x25CA,0x00FF,0x0178,0x2044,0x20AC,0x2039,0x203A,0xFB01,0xFB02,
    0x2021,0x00B7,0x201A,0x201E,0x2030,0x00C2,0x00CA,0x00C1,0x00CB,0x00C8,0x00CD,0x00CE,0x00CF,0x00CC,0x00D3,0x00D4,0xF8FF,0x00D2,0x00DA,0x00DB,0x00D9,0x0131,0x02C6,0x02DC,0x00AF,0x02D8,0x02D9,0x02DA,0x00B8,0x02DD,0x02DB,0x02C7
};

QString decodeBytesWithCharset(const char* p, int n, uint16_t charSet) {
    if (n <= 0) return {};
    if (charSet == 65001) return QString::fromUtf8(p, n);
    if (charSet == 1200) {
        QString out;
        out.reserve(n / 2);
        for (int i = 0; i + 1 < n; i += 2) out.append(QChar(qFromLittleEndian<quint16>(p + i)));
        return out;
    }
    if (charSet == 10000) {
        QString out;
        out.reserve(n);
        for (int i = 0; i < n; ++i) {
            const unsigned char b = static_cast<unsigned char>(p[i]);
            out.append(b < 0x80 ? QChar(b) : QChar(kMacRomanHi[b - 0x80]));
        }
        return out;
    }
    return QString::fromLatin1(p, n);
}

struct ParsedStyleFields {
    QString docName;
    QHash<uint16_t, QString> fontTable;
    QHash<uint16_t, uint16_t> fontCharsets;
    QByteArray rawDocName, rawLabelFontName, rawCaptionFontName;
    std::optional<double> bondLengthPt, lineWidthPt, boldWidthPt, bondSpacingPct,
        bondSpacingAbsPt, hashSpacingPt, marginWidthPt, chainAngleDeg,
        labelStyleSizePt, overrideLabelSizePt, captionStyleSizePt, overrideCaptionSizePt;
    std::optional<uint16_t> labelStyleFontId, labelStyleFace, overrideLabelFontId, overrideLabelFace,
        captionStyleFontId, captionStyleFace, overrideCaptionFontId, overrideCaptionFace;
    std::optional<QString> overrideLabelFontName, overrideCaptionFontName;
    std::optional<int> bondSpacingType; // 0 = relative, 1 = absolute
    std::optional<bool> showTerminalCarbonLabels, showNonTerminalCarbonLabels;
    int fieldCount = 0;
};

inline uint16_t readU16LE(const char* p) { return qFromLittleEndian<quint16>(p); }
inline int16_t readI16LE(const char* p) { return qFromLittleEndian<qint16>(p); }
inline uint32_t readU32LE(const char* p) { return qFromLittleEndian<quint32>(p); }
inline int32_t readI32LE(const char* p) { return qFromLittleEndian<qint32>(p); }

QString stripChemDrawExtension(QString name) {
    name = name.trimmed();
    static const char* kExts[] = { ".cdxml", ".cds", ".cdx" };
    for (const char* ext : kExts) {
        const QLatin1StringView e(ext);
        if (name.endsWith(e, Qt::CaseInsensitive)) {
            name.chop(e.size());
            break;
        }
    }
    return name.trimmed();
}

bool decodeCdxString(const QByteArray& raw, const QHash<uint16_t, uint16_t>& charsets, QString& out) {
    if (raw.size() < 2) return false;
    const char* data = raw.constData();
    const uint32_t len = static_cast<uint32_t>(raw.size());
    const uint16_t styleRuns = readU16LE(data);
    const uint64_t textOffset = 2ULL + static_cast<uint64_t>(styleRuns) * 10ULL;
    if (textOffset > len) return false;
    const uint32_t textLen = len - static_cast<uint32_t>(textOffset);
    const char* txt = data + textOffset;
    if (styleRuns == 0) {
        out = QString::fromLatin1(txt, static_cast<int>(textLen)).trimmed();
        return true;
    }
    struct Run { uint16_t start; uint16_t fontId; };
    std::vector<Run> runs;
    runs.reserve(styleRuns);
    for (uint16_t i = 0; i < styleRuns; ++i) {
        const char* rp = data + 2 + i * 10;
        runs.push_back({ readU16LE(rp), readU16LE(rp + 2) });
    }
    std::sort(runs.begin(), runs.end(), [](const Run& a, const Run& b) { return a.start < b.start; });
    QString assembled;
    uint32_t cursor = 0;
    for (size_t i = 0; i < runs.size(); ++i) {
        const uint32_t start = std::min<uint32_t>(runs[i].start, textLen);
        if (start > cursor) assembled += QString::fromLatin1(txt + cursor, static_cast<int>(start - cursor));
        const uint32_t end = (i + 1 < runs.size()) ? std::min<uint32_t>(runs[i + 1].start, textLen) : textLen;
        if (end > start) {
            assembled += decodeBytesWithCharset(txt + start, static_cast<int>(end - start), charsets.value(runs[i].fontId, 1252));
        }
        cursor = std::max(cursor, end);
    }
    if (cursor < textLen) assembled += QString::fromLatin1(txt + cursor, static_cast<int>(textLen - cursor));
    out = assembled.trimmed();
    return true;
}

bool decodeFontTable(const char* data, uint32_t len, QHash<uint16_t, QString>& table, QHash<uint16_t, uint16_t>& charsets) {
    if (len < 4) return false;
    const uint16_t count = readU16LE(data + 2);
    uint32_t pos = 4;
    for (uint16_t i = 0; i < count; ++i) {
        if (pos > len || len - pos < 6) return false;
        const uint16_t fontId = readU16LE(data + pos);
        const uint16_t charSet = readU16LE(data + pos + 2);
        const uint16_t nameLen = readU16LE(data + pos + 4);
        pos += 6;
        if (nameLen > len - pos) return false;
        const QString family = decodeBytesWithCharset(data + pos, static_cast<int>(nameLen), charSet).trimmed();
        pos += nameLen;
        charsets.insert(fontId, charSet);
        if (!family.isEmpty()) table.insert(fontId, family);
    }
    return true;
}

void decodeFontStyle(const char* data, uint32_t len,
                     std::optional<uint16_t>& fontId,
                     std::optional<uint16_t>& face,
                     std::optional<double>& sizePt,
                     int& fieldCount) {
    if (len < 6) return;
    fontId = readU16LE(data);
    face = readU16LE(data + 2);
    const uint16_t rawSize = readU16LE(data + 4);
    if (rawSize > 0) sizePt = static_cast<double>(rawSize) / kCdxFontSizeTwentieths;
    ++fieldCount;
}

bool decodeBinaryProperty(uint16_t tag, const char* data, uint32_t len,
                          ParsedStyleFields& f, QString& err) {
    auto readFixed = [&](std::optional<double>& dst) {
        if (len >= 4) { dst = readI32LE(data) / kCdxFixedScale; ++f.fieldCount; }
    };
    auto readU16 = [&](std::optional<uint16_t>& dst) {
        if (len >= 2) { dst = readU16LE(data); ++f.fieldCount; }
    };
    switch (tag) {
    case kTagName: f.rawDocName = QByteArray(data, static_cast<int>(len)); return true;
    case kTagFontTable:
        if (!decodeFontTable(data, len, f.fontTable, f.fontCharsets)) { err = QStringLiteral("Invalid or truncated ChemDraw font table"); return false; }
        return true;
    case kTagChainAngle: readFixed(f.chainAngleDeg); return true;
    case kTagBondSpacing:
        if (len >= 2) { f.bondSpacingPct = readI16LE(data) / kCdxBondSpacingMult; ++f.fieldCount; }
        return true;
    case kTagBondSpacingAbs: readFixed(f.bondSpacingAbsPt); return true;
    case kTagBondSpacingType: if (len >= 1) f.bondSpacingType = static_cast<int>(static_cast<int8_t>(data[0])); return true;
    case kTagBondLength: readFixed(f.bondLengthPt); return true;
    case kTagBoldWidth: readFixed(f.boldWidthPt); return true;
    case kTagLineWidth: readFixed(f.lineWidthPt); return true;
    case kTagMarginWidth: readFixed(f.marginWidthPt); return true;
    case kTagHashSpacing: readFixed(f.hashSpacingPt); return true;
    case kTagLabelStyle: decodeFontStyle(data, len, f.labelStyleFontId, f.labelStyleFace, f.labelStyleSizePt, f.fieldCount); return true;
    case kTagCaptionStyle: decodeFontStyle(data, len, f.captionStyleFontId, f.captionStyleFace, f.captionStyleSizePt, f.fieldCount); return true;
    case kTagLabelStyleFont: readU16(f.overrideLabelFontId); return true;
    case kTagCaptionStyleFont: readU16(f.overrideCaptionFontId); return true;
    case kTagLabelStyleSize: if (len >= 2) { const double pt = readI16LE(data) / kCdxFontSizeTwentieths; if (pt > 0.0) { f.overrideLabelSizePt = pt; ++f.fieldCount; } } return true;
    case kTagCaptionStyleSize: if (len >= 2) { const double pt = readI16LE(data) / kCdxFontSizeTwentieths; if (pt > 0.0) { f.overrideCaptionSizePt = pt; ++f.fieldCount; } } return true;
    case kTagLabelStyleFace: readU16(f.overrideLabelFace); return true;
    case kTagCaptionStyleFace: readU16(f.overrideCaptionFace); return true;
    case kTagLabelStyleFontName: f.rawLabelFontName = QByteArray(data, static_cast<int>(len)); return true;
    case kTagCaptionStyleFontName: f.rawCaptionFontName = QByteArray(data, static_cast<int>(len)); return true;
    case kTagShowTerminalCarbonLabels: f.showTerminalCarbonLabels = (len == 0) ? true : (data[0] != 0); ++f.fieldCount; return true;
    case kTagShowNonTerminalCarbonLabels: f.showNonTerminalCarbonLabels = (len == 0) ? true : (data[0] != 0); ++f.fieldCount; return true;
    default: return true;
    }
}

bool parseBinaryCdx(const QByteArray& bytes, ParsedStyleFields& fields, QString& err) {
    if (bytes.size() < kCdxHeaderLength) { err = QStringLiteral("ChemDraw binary file is too short (expected at least 22-byte header)"); return false; }
    const char* raw = bytes.constData();
    if (std::memcmp(raw, "VjCD0100", 8) != 0) { err = QStringLiteral("Invalid ChemDraw binary header signature (expected VjCD0100)"); return false; }
    const unsigned char* u = reinterpret_cast<const unsigned char*>(raw);
    if (u[8] != 0x04 || u[9] != 0x03 || u[10] != 0x02 || u[11] != 0x01) { err = QStringLiteral("Invalid ChemDraw binary byte-order magic"); return false; }
    const qsizetype size = bytes.size();
    qsizetype pos = (size >= 28 && u[22] == 0 && u[23] == 0 && u[24] == 0 && u[25] == 0 && u[26] == 0 && u[27] == 0) ? 28 : kCdxHeaderLength;

    std::vector<uint16_t> objectStack;
    while (pos < size) {
        if (size - pos < 2) { err = QStringLiteral("Truncated ChemDraw tag stream"); return false; }
        const uint16_t tag = readU16LE(raw + pos);
        pos += 2;
        if (tag == 0x0000) {
            if (objectStack.empty()) break;
            const uint16_t closed = objectStack.back();
            objectStack.pop_back();
            if (closed == 0x8000 && objectStack.empty()) break;
            continue;
        }
        if ((tag & 0x8000) != 0) {
            if (size - pos < 4) { err = QStringLiteral("Truncated ChemDraw object identifier"); return false; }
            pos += 4;
            objectStack.push_back(tag);
            continue;
        }
        if (size - pos < 2) { err = QStringLiteral("Truncated ChemDraw property length"); return false; }
        uint32_t len = readU16LE(raw + pos);
        pos += 2;
        if (len == 0xFFFF) {
            if (size - pos < 4) { err = QStringLiteral("Truncated ChemDraw extended property length"); return false; }
            len = readU32LE(raw + pos);
            pos += 4;
        }
        if (static_cast<uint64_t>(len) > static_cast<uint64_t>(size - pos)) {
            err = QStringLiteral("Truncated ChemDraw property payload");
            return false;
        }
        const bool inDocumentScope = objectStack.empty() ||
                                     (objectStack.size() == 1 && objectStack.front() == 0x8000);
        if (inDocumentScope && !decodeBinaryProperty(tag, raw + pos, len, fields, err)) return false;
        pos += static_cast<qsizetype>(len);
    }
    QString decoded;
    if (!fields.rawDocName.isEmpty() && decodeCdxString(fields.rawDocName, fields.fontCharsets, decoded) && !decoded.isEmpty()) {
        fields.docName = decoded;
    }
    if (!fields.rawLabelFontName.isEmpty() && decodeCdxString(fields.rawLabelFontName, fields.fontCharsets, decoded) && !decoded.isEmpty()) {
        fields.overrideLabelFontName = decoded;
        ++fields.fieldCount;
    }
    if (!fields.rawCaptionFontName.isEmpty() && decodeCdxString(fields.rawCaptionFontName, fields.fontCharsets, decoded) && !decoded.isEmpty()) {
        fields.overrideCaptionFontName = decoded;
        ++fields.fieldCount;
    }
    return true;
}

bool parseBoolAttr(const QString& s, bool& out) {
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("yes") || k == QLatin1String("true") || k == QLatin1String("1")) { out = true; return true; }
    if (k == QLatin1String("no") || k == QLatin1String("false") || k == QLatin1String("0")) { out = false; return true; }
    return false;
}

void parseCdxmlRootAttrs(const QXmlStreamAttributes& attrs, ParsedStyleFields& f) {
    auto parseFontAttr = [&](const QString& val, std::optional<uint16_t>& idOut, std::optional<QString>& nameOut) {
        bool idOk = false;
        const uint id = val.toUInt(&idOk);
        if (idOk && id <= 0xFFFFu) idOut = static_cast<uint16_t>(id);
        else nameOut = val;
        ++f.fieldCount;
    };
    auto parseFaceAttr = [&](const QString& val, std::optional<uint16_t>& out) {
        bool faceOk = false;
        const uint face = val.toUInt(&faceOk);
        if (faceOk && face <= 0xFFFFu) { out = static_cast<uint16_t>(face); ++f.fieldCount; }
    };
    for (const QXmlStreamAttribute& attr : attrs) {
        const QString key = attr.name().toString().toLower();
        const QString val = attr.value().toString().trimmed();
        if (val.isEmpty()) continue;
        bool numOk = false, bVal = false;
        const double num = val.toDouble(&numOk);
        const bool finite = numOk && std::isfinite(num);

        if (key == QLatin1String("name")) f.docName = val;
        else if (key == QLatin1String("bondlength") && finite) { f.bondLengthPt = num; ++f.fieldCount; }
        else if (key == QLatin1String("linewidth") && finite) { f.lineWidthPt = num; ++f.fieldCount; }
        else if (key == QLatin1String("boldwidth") && finite) { f.boldWidthPt = num; ++f.fieldCount; }
        else if (key == QLatin1String("bondspacing") && finite) { f.bondSpacingPct = num; ++f.fieldCount; }
        else if (key == QLatin1String("bondspacingabs") && finite) { f.bondSpacingAbsPt = num; ++f.fieldCount; }
        else if (key == QLatin1String("bondspacingtype")) {
            const QString k = val.toLower();
            if (k == QLatin1String("1") || k == QLatin1String("absolute")) f.bondSpacingType = 1;
            else if (k == QLatin1String("0") || k == QLatin1String("relative")) f.bondSpacingType = 0;
        }
        else if (key == QLatin1String("hashspacing") && finite) { f.hashSpacingPt = num; ++f.fieldCount; }
        else if (key == QLatin1String("marginwidth") && finite) { f.marginWidthPt = num; ++f.fieldCount; }
        else if (key == QLatin1String("chainangle") && finite) { f.chainAngleDeg = num; ++f.fieldCount; }
        else if (key == QLatin1String("labelfont")) parseFontAttr(val, f.overrideLabelFontId, f.overrideLabelFontName);
        else if (key == QLatin1String("labelstylefontname")) { f.overrideLabelFontName = val; ++f.fieldCount; }
        else if (key == QLatin1String("labelsize") && finite && num > 0.0) { f.overrideLabelSizePt = num; ++f.fieldCount; }
        else if (key == QLatin1String("labelface")) parseFaceAttr(val, f.overrideLabelFace);
        else if (key == QLatin1String("captionfont")) parseFontAttr(val, f.overrideCaptionFontId, f.overrideCaptionFontName);
        else if (key == QLatin1String("captionstylefontname")) { f.overrideCaptionFontName = val; ++f.fieldCount; }
        else if (key == QLatin1String("captionsize") && finite && num > 0.0) { f.overrideCaptionSizePt = num; ++f.fieldCount; }
        else if (key == QLatin1String("captionface")) parseFaceAttr(val, f.overrideCaptionFace);
        else if (key == QLatin1String("showterminalcarbonlabels") && parseBoolAttr(val, bVal)) { f.showTerminalCarbonLabels = bVal; ++f.fieldCount; }
        else if (key == QLatin1String("shownonterminalcarbonlabels") && parseBoolAttr(val, bVal)) { f.showNonTerminalCarbonLabels = bVal; ++f.fieldCount; }
    }
}

bool parseCdxml(const QByteArray& bytes, ParsedStyleFields& fields, QString& err) {
    QXmlStreamReader xml(bytes);
    xml.setEntityExpansionLimit(64);
    bool seenRoot = false;
    bool inFontTable = false;
    int depth = 0;

    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const QString tag = xml.name().toString().toLower();
            // Style data lives in the root attributes and <fonttable>, both before the first <page>.
            if (seenRoot && tag == QLatin1String("page")) break;
            if (++depth > kMaxCdxmlDepth) {
                err = QStringLiteral("CDXML nesting is too deep");
                return false;
            }
            if (!seenRoot) {
                if (tag != QLatin1String("cdxml")) {
                    err = QStringLiteral("Expected <CDXML> root element, found <%1>").arg(xml.name().toString());
                    return false;
                }
                seenRoot = true;
                parseCdxmlRootAttrs(xml.attributes(), fields);
            } else if (tag == QLatin1String("fonttable")) {
                inFontTable = true;
            } else if (inFontTable && tag == QLatin1String("font")) {
                bool idOk = false;
                const uint id = xml.attributes().value(QLatin1String("id")).toUInt(&idOk);
                const QString name = xml.attributes().value(QLatin1String("name")).toString().trimmed();
                if (idOk && id <= 0xFFFFu && !name.isEmpty()) {
                    fields.fontTable.insert(static_cast<uint16_t>(id), name);
                }
            }
        } else if (token == QXmlStreamReader::EndElement) {
            --depth;
            if (xml.name().toString().compare(QLatin1String("fonttable"), Qt::CaseInsensitive) == 0) {
                inFontTable = false;
            }
        }
    }

    if (xml.hasError()) { err = QStringLiteral("Malformed CDXML: %1").arg(xml.errorString()); return false; }
    if (!seenRoot) { err = QStringLiteral("CDXML document is missing <CDXML> root element"); return false; }
    return true;
}

QString sanitizeImportedString(const QString& in) {
    QString out;
    out.reserve(std::min<qsizetype>(in.size(), kMaxImportedStringChars));
    for (const QChar c : in) {
        if (out.size() >= kMaxImportedStringChars) break;
        if (c.category() == QChar::Other_Control || c.category() == QChar::Other_Format ||
            c.category() == QChar::Separator_Line || c.category() == QChar::Separator_Paragraph) continue;
        out.append(c);
    }
    return out.trimmed();
}

QString resolveFontName(const ParsedStyleFields& f,
                        const std::optional<QString>& overrideName,
                        const std::optional<uint16_t>& overrideId,
                        const std::optional<uint16_t>& styleId) {
    if (overrideName && !sanitizeImportedString(*overrideName).isEmpty()) return sanitizeImportedString(*overrideName);
    if (overrideId && f.fontTable.contains(*overrideId)) return sanitizeImportedString(f.fontTable.value(*overrideId));
    if (styleId && f.fontTable.contains(*styleId)) return sanitizeImportedString(f.fontTable.value(*styleId));
    return {};
}

ChemDrawStyleImporter::ImportResult finalizeResult(const ParsedStyleFields& f,
                                                   const QString& sourceHint,
                                                   const DrawingStyle& base) {
    ChemDrawStyleImporter::ImportResult res;
    if (f.fieldCount <= 0) {
        res.errorMessage = QStringLiteral("No ChemDraw style properties found in file");
        return res;
    }

    DrawingStyle ds = base;
    if (base == DrawingStyle::defaults()) {
        ds.setColorMode(DrawingStyle::ColorMode::Monochrome);
    }

    auto applyClamped = [](const std::optional<double>& opt, bool requirePos, double lo, double hi, double& dst) {
        if (opt && std::isfinite(*opt) && (!requirePos || *opt > 0.0) && (requirePos || *opt >= 0.0)) {
            dst = std::clamp(*opt, lo, hi);
        }
    };
    double effBondLengthPt = ds.modelToPt(ds.bondLength);
    if (f.bondLengthPt && std::isfinite(*f.bondLengthPt) && *f.bondLengthPt > 0.0) {
        effBondLengthPt = std::clamp(*f.bondLengthPt, 1.5, 200.0);
        ds.bondLength = ds.ptToModel(effBondLengthPt);
    }
    applyClamped(f.lineWidthPt, true, 0.1, 6.0, ds.lineWidth);
    applyClamped(f.boldWidthPt, true, 0.2, 12.0, ds.boldWidthPt);
    applyClamped(f.hashSpacingPt, true, 0.5, 8.0, ds.hashSpacingPt);
    applyClamped(f.marginWidthPt, false, 0.0, 6.0, ds.marginWidthPt);
    if (f.chainAngleDeg && std::isfinite(*f.chainAngleDeg)) ds.chainAngleDeg = std::clamp(*f.chainAngleDeg, 60.0, 150.0);

    // Relative BondSpacing wins unless BondSpacingType == 1 with positive BondSpacingAbs,
    // or relative BondSpacing is absent and BondSpacingType is not explicitly 0.
    const bool hasPositiveAbs = f.bondSpacingAbsPt && std::isfinite(*f.bondSpacingAbsPt) && *f.bondSpacingAbsPt > 0.0;
    const bool explicitAbs = (f.bondSpacingType.value_or(-1) == 1) && hasPositiveAbs;
    const bool fallbackAbs = !f.bondSpacingPct.has_value() && (f.bondSpacingType.value_or(-1) != 0) && hasPositiveAbs;
    if ((explicitAbs || fallbackAbs) && effBondLengthPt > 0.0) {
        ds.bondSpacingPct = std::clamp((*f.bondSpacingAbsPt / effBondLengthPt) * 100.0, 5.0, 40.0);
    } else if (f.bondSpacingPct && std::isfinite(*f.bondSpacingPct) && *f.bondSpacingPct > 0.0) {
        ds.bondSpacingPct = std::clamp(*f.bondSpacingPct, 5.0, 40.0);
    }

    const QString labelFamily = resolveFontName(f, f.overrideLabelFontName, f.overrideLabelFontId, f.labelStyleFontId);
    if (!labelFamily.isEmpty()) ds.fontFamily = labelFamily;
    const std::optional<double> labelSize = f.overrideLabelSizePt.has_value() ? f.overrideLabelSizePt : f.labelStyleSizePt;
    if (labelSize && std::isfinite(*labelSize) && *labelSize > 0.0) {
        ds.setAtomFontSizePt(std::clamp(*labelSize, 4.0, 72.0));
    }
    const std::optional<uint16_t> labelFace = f.overrideLabelFace.has_value() ? f.overrideLabelFace : f.labelStyleFace;
    if (labelFace) ds.atomFontBold = ((*labelFace & 0x0001u) != 0);

    const QString capFamily = resolveFontName(f, f.overrideCaptionFontName, f.overrideCaptionFontId, f.captionStyleFontId);
    if (!capFamily.isEmpty()) ds.captionFontFamily = capFamily;
    else if (!labelFamily.isEmpty()) ds.captionFontFamily = labelFamily;

    const std::optional<double> capSize = f.overrideCaptionSizePt.has_value() ? f.overrideCaptionSizePt : f.captionStyleSizePt;
    if (capSize && std::isfinite(*capSize) && *capSize > 0.0) {
        ds.captionFontSizePt = std::clamp(*capSize, 4.0, 72.0);
    } else if (labelSize && std::isfinite(*labelSize) && *labelSize > 0.0) {
        ds.captionFontSizePt = ds.effectiveAtomFontSizePt();
    }
    const std::optional<uint16_t> capFace = f.overrideCaptionFace.has_value() ? f.overrideCaptionFace : f.captionStyleFace;
    if (capFace) ds.captionFontBold = ((*capFace & 0x0001u) != 0);

    if (f.showNonTerminalCarbonLabels && *f.showNonTerminalCarbonLabels) {
        ds.carbonDisplay = DrawingStyle::CarbonDisplay::AllCarbons;
    } else if (f.showTerminalCarbonLabels && *f.showTerminalCarbonLabels) {
        ds.carbonDisplay = DrawingStyle::CarbonDisplay::TerminalMethyl;
    } else if (f.showTerminalCarbonLabels || f.showNonTerminalCarbonLabels) {
        ds.carbonDisplay = DrawingStyle::CarbonDisplay::Skeletal;
    }

    const QString fileLabel = !sourceHint.isEmpty() ? QFileInfo(sourceHint).fileName() : QStringLiteral("ChemDraw");
    QString derivedName = sanitizeImportedString(stripChemDrawExtension(f.docName));
    if (derivedName.isEmpty() && !sourceHint.isEmpty()) {
        derivedName = sanitizeImportedString(stripChemDrawExtension(QFileInfo(sourceHint).fileName()));
    }
    if (derivedName.isEmpty()) derivedName = QStringLiteral("Imported ChemDraw Style");

    res.ok = true;
    res.name = derivedName;
    res.provenance = QStringLiteral("Imported ChemDraw style (%1)").arg(fileLabel);
    res.drawingStyle = ds;
    res.importedFieldCount = f.fieldCount;
    return res;
}

} // namespace

ChemDrawStyleImporter::ImportResult ChemDrawStyleImporter::importFromFile(const QString& filePath,
                                                                          const DrawingStyle& base) {
    ImportResult res;
    if (filePath.trimmed().isEmpty()) { res.errorMessage = QStringLiteral("ChemDraw style file path is empty"); return res; }
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) { res.errorMessage = QStringLiteral("Failed to open ChemDraw file '%1'").arg(filePath); return res; }
    if (file.size() > kMaxStyleFileBytes) { res.errorMessage = QStringLiteral("ChemDraw file exceeds maximum supported size (64 MiB)"); return res; }
    return importFromBytes(file.readAll(), filePath, base);
}

ChemDrawStyleImporter::ImportResult ChemDrawStyleImporter::importFromBytes(const QByteArray& bytes,
                                                                           const QString& sourceHint,
                                                                           const DrawingStyle& base) {
    ImportResult res;
    if (bytes.isEmpty()) { res.errorMessage = QStringLiteral("ChemDraw style file is empty"); return res; }
    if (bytes.size() > kMaxStyleFileBytes) { res.errorMessage = QStringLiteral("ChemDraw file exceeds maximum supported size (64 MiB)"); return res; }

    ParsedStyleFields fields;
    QString err;
    bool parsed = false;
    if (bytes.startsWith("VjCD")) {
        parsed = parseBinaryCdx(bytes, fields, err);
    } else {
        QByteArray xmlBytes;
        const auto u = reinterpret_cast<const unsigned char*>(bytes.constData());
        const bool isUtf16Le = (bytes.size() >= 2 && u[0] == 0xFF && u[1] == 0xFE) ||
                               (bytes.size() >= 2 && u[0] == '<' && u[1] == 0x00);
        const bool isUtf16Be = (bytes.size() >= 2 && u[0] == 0xFE && u[1] == 0xFF) ||
                               (bytes.size() >= 2 && u[0] == 0x00 && u[1] == '<');
        if (isUtf16Le || isUtf16Be) {
            const qsizetype off = (u[0] == 0xFF || u[0] == 0xFE) ? 2 : 0;
            QString decoded;
            decoded.reserve((bytes.size() - off) / 2);
            for (qsizetype i = off; i + 1 < bytes.size(); i += 2) {
                const uint16_t ch = isUtf16Le ? qFromLittleEndian<quint16>(bytes.constData() + i)
                                              : qFromBigEndian<quint16>(bytes.constData() + i);
                decoded.append(QChar(ch));
            }
            decoded.replace(QStringLiteral("encoding=\"UTF-16\""), QStringLiteral("encoding=\"UTF-8\""), Qt::CaseInsensitive);
            decoded.replace(QStringLiteral("encoding='UTF-16'"), QStringLiteral("encoding='UTF-8'"), Qt::CaseInsensitive);
            xmlBytes = decoded.toUtf8();
        } else {
            xmlBytes = bytes.startsWith("\xEF\xBB\xBF") ? bytes.mid(3) : bytes;
        }
        int start = 0;
        while (start < xmlBytes.size() && (xmlBytes[start] == ' ' || xmlBytes[start] == '\t' || xmlBytes[start] == '\r' || xmlBytes[start] == '\n')) ++start;
        if (start < xmlBytes.size() && xmlBytes[start] == '<') parsed = parseCdxml(xmlBytes.mid(start), fields, err);
        else err = QStringLiteral("Unrecognized ChemDraw format (expected VjCD0100 binary or <CDXML> XML)");
    }
    if (!parsed) { res.errorMessage = err; return res; }
    return finalizeResult(fields, sourceHint, base);
}
