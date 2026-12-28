// src/app/molecule/DrawingStyle.cpp
#include "DrawingStyle.h"
#include <QColor>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kMmPerInch = 25.4;
constexpr double kPtsPerInch = 72.0;
constexpr double kMmPerPt = kMmPerInch / kPtsPerInch;
constexpr double kDefaultScale = 5.08 / 1.5;

double validPositive(double v, double fallback) {
    return (std::isfinite(v) && v > 0.0) ? v : fallback;
}

double clampedFinite(double v, double lo, double hi, double fallback) {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

QString normalizeUnit(const QString& unit) {
    const QString u = unit.trimmed().toLower();
    if (u == QLatin1String("mm") || u == QLatin1String("cm") || u == QLatin1String("in")) {
        return u;
    }
    return QStringLiteral("pt");
}

QString validHexColor(const QString& raw, const QString& fallback) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return fallback;
    const QColor c(trimmed);
    return c.isValid() ? c.name(QColor::HexRgb).toUpper() : fallback;
}
} // namespace

DrawingStyle::DrawingStyle(double bondLength, double lineWidth,
                           const QString& fontFamily, int fontSize,
                           bool monochrome)
    : bondLength(validPositive(bondLength, 1.5))
    , lineWidth(validPositive(lineWidth, 0.6))
    , fontFamily(fontFamily)
    , fontSize(fontSize > 0 ? fontSize : 10)
    , atomFontSizePt(static_cast<double>(fontSize > 0 ? fontSize : 10))
    , captionFontFamily(fontFamily)
    , captionFontSizePt(static_cast<double>(fontSize > 0 ? fontSize : 10))
    , monochrome(monochrome)
    , colorMode(monochrome ? ColorMode::Monochrome : ColorMode::CPK)
    , modelToMmScale(5.08 / validPositive(bondLength, 1.5))
{
}

double DrawingStyle::effectiveAtomFontSizePt() const {
    if (atomFontSizePt != 10.0 || fontSize == 10) {
        return validPositive(atomFontSizePt, 10.0);
    }
    return static_cast<double>(fontSize > 0 ? fontSize : 10);
}

void DrawingStyle::setAtomFontSizePt(double pt) {
    const double clamped = clampedFinite(pt, 4.0, 72.0, 10.0);
    atomFontSizePt = clamped;
    fontSize = std::max(1, qRound(clamped));
}

DrawingStyle::ColorMode DrawingStyle::effectiveColorMode() const {
    if (monochrome) return ColorMode::Monochrome;
    if (colorMode == ColorMode::CustomForeground) return ColorMode::CustomForeground;
    return ColorMode::CPK;
}

void DrawingStyle::setColorMode(ColorMode mode) {
    colorMode = mode;
    monochrome = (mode == ColorMode::Monochrome);
}

double DrawingStyle::unitToMm(double value, const QString& unit) {
    const QString u = normalizeUnit(unit);
    if (u == QLatin1String("mm")) return value;
    if (u == QLatin1String("cm")) return value * 10.0;
    if (u == QLatin1String("in")) return value * kMmPerInch;
    return value * kMmPerPt;
}

double DrawingStyle::mmToUnit(double mm, const QString& unit) {
    const QString u = normalizeUnit(unit);
    if (u == QLatin1String("mm")) return mm;
    if (u == QLatin1String("cm")) return mm / 10.0;
    if (u == QLatin1String("in")) return mm / kMmPerInch;
    return mm / kMmPerPt;
}

double DrawingStyle::ptToModel(double pt) const {
    const double scale = validPositive(modelToMmScale, kDefaultScale);
    return (pt * kMmPerPt) / scale;
}

double DrawingStyle::modelToPt(double modelUnits) const {
    const double scale = validPositive(modelToMmScale, kDefaultScale);
    return (modelUnits * scale) / kMmPerPt;
}

double DrawingStyle::bondLengthInUnit(const QString& unit) const {
    const double scale = validPositive(modelToMmScale, kDefaultScale);
    return mmToUnit(bondLength * scale, unit);
}

void DrawingStyle::setBondLengthFromUnit(double value, const QString& unit) {
    if (!std::isfinite(value) || value <= 0.0) return;
    const double scale = validPositive(modelToMmScale, kDefaultScale);
    const double clampedMm = std::clamp(unitToMm(value, unit), 1.5 * kMmPerPt, 200.0 * kMmPerPt);
    const double nextModel = clampedMm / scale;
    if (std::isfinite(nextModel) && nextModel > 0.0) {
        bondLength = std::clamp(nextModel, kMinBondLength, kMaxBondLength);
    }
}

DrawingStyle DrawingStyle::rebasedToScale(double targetScale) const {
    DrawingStyle out = *this;
    if (!std::isfinite(targetScale) || targetScale <= 0.0) return out;
    const double ownScale = validPositive(modelToMmScale, kDefaultScale);
    if (ownScale == targetScale) {
        out.modelToMmScale = targetScale;
        return out;
    }
    const double physicalMm = validPositive(bondLength, 1.5) * ownScale;
    const double rebased = physicalMm / targetScale;
    if (std::isfinite(rebased) && rebased > 0.0) {
        out.bondLength = std::clamp(rebased, kMinBondLength, kMaxBondLength);
    }
    out.modelToMmScale = targetScale;
    return out;
}

QString DrawingStyle::colorModeToString(ColorMode mode) {
    switch (mode) {
        case ColorMode::CPK: return QStringLiteral("cpk");
        case ColorMode::CustomForeground: return QStringLiteral("custom");
        case ColorMode::Monochrome: default: return QStringLiteral("monochrome");
    }
}

DrawingStyle::ColorMode DrawingStyle::colorModeFromString(const QString& s, ColorMode fallback) {
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("cpk")) return ColorMode::CPK;
    if (k == QLatin1String("monochrome") || k == QLatin1String("mono")) return ColorMode::Monochrome;
    if (k == QLatin1String("custom") || k == QLatin1String("customforeground")) return ColorMode::CustomForeground;
    return fallback;
}

QString DrawingStyle::carbonDisplayToString(CarbonDisplay mode) {
    switch (mode) {
        case CarbonDisplay::TerminalMethyl: return QStringLiteral("terminal");
        case CarbonDisplay::AllCarbons: return QStringLiteral("all");
        case CarbonDisplay::Skeletal: default: return QStringLiteral("skeletal");
    }
}

DrawingStyle::CarbonDisplay DrawingStyle::carbonDisplayFromString(const QString& s, CarbonDisplay fallback) {
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("skeletal")) return CarbonDisplay::Skeletal;
    if (k == QLatin1String("terminal") || k == QLatin1String("terminalmethyl")) return CarbonDisplay::TerminalMethyl;
    if (k == QLatin1String("all") || k == QLatin1String("allcarbons")) return CarbonDisplay::AllCarbons;
    return fallback;
}

QString DrawingStyle::arrowHeadStyleToString(ArrowHeadStyle style) {
    switch (style) {
        case ArrowHeadStyle::Open: return QStringLiteral("open");
        case ArrowHeadStyle::Angled: return QStringLiteral("angled");
        case ArrowHeadStyle::Filled: default: return QStringLiteral("filled");
    }
}

DrawingStyle::ArrowHeadStyle DrawingStyle::arrowHeadStyleFromString(const QString& s, ArrowHeadStyle fallback) {
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("filled")) return ArrowHeadStyle::Filled;
    if (k == QLatin1String("open")) return ArrowHeadStyle::Open;
    if (k == QLatin1String("angled")) return ArrowHeadStyle::Angled;
    return fallback;
}

QJsonObject DrawingStyle::toJson() const {
    const double effAtomPt = effectiveAtomFontSizePt();
    const ColorMode effColor = effectiveColorMode();
    QJsonObject obj;
    // Legacy v1 keys
    obj[QStringLiteral("bondLength")] = bondLength;
    obj[QStringLiteral("lineWidth")] = lineWidth;
    obj[QStringLiteral("fontFamily")] = fontFamily;
    obj[QStringLiteral("fontSize")] = std::max(1, qRound(effAtomPt));
    obj[QStringLiteral("monochrome")] = (effColor == ColorMode::Monochrome);
    obj[QStringLiteral("modelToMmScale")] = modelToMmScale;

    // Phase 1a WYSIWYG keys
    obj[QStringLiteral("preferredLengthUnit")] = normalizeUnit(preferredLengthUnit);
    obj[QStringLiteral("lineWidthPt")] = lineWidth;
    obj[QStringLiteral("boldWidthPt")] = boldWidthPt;
    obj[QStringLiteral("bondSpacingPct")] = bondSpacingPct;
    obj[QStringLiteral("hashSpacingPt")] = hashSpacingPt;
    obj[QStringLiteral("marginWidthPt")] = marginWidthPt;
    obj[QStringLiteral("chainAngleDeg")] = chainAngleDeg;
    obj[QStringLiteral("fixedAngleSnapDeg")] = fixedAngleSnapDeg;
    obj[QStringLiteral("atomFontFamily")] = fontFamily;
    obj[QStringLiteral("atomFontSizePt")] = effAtomPt;
    obj[QStringLiteral("atomFontBold")] = atomFontBold;
    obj[QStringLiteral("captionFontFamily")] = captionFontFamily;
    obj[QStringLiteral("captionFontSizePt")] = captionFontSizePt;
    obj[QStringLiteral("captionFontBold")] = captionFontBold;
    obj[QStringLiteral("colorMode")] = colorModeToString(effColor);
    obj[QStringLiteral("customForegroundHex")] = validHexColor(customForegroundHex, QStringLiteral("#1B1B1B"));
    obj[QStringLiteral("carbonDisplay")] = carbonDisplayToString(carbonDisplay);
    obj[QStringLiteral("showExplicitH")] = showExplicitH;
    obj[QStringLiteral("showStereoLabels")] = showStereoLabels;
    obj[QStringLiteral("showCheckWarningBadges")] = showCheckWarningBadges;
    obj[QStringLiteral("arrowHeadLengthPt")] = arrowHeadLengthPt;
    obj[QStringLiteral("arrowHeadWidthPt")] = arrowHeadWidthPt;
    obj[QStringLiteral("arrowHeadStyle")] = arrowHeadStyleToString(arrowHeadStyle);
    obj[QStringLiteral("rxnPlusSizePt")] = rxnPlusSizePt;
    obj[QStringLiteral("bracketLipRatio")] = bracketLipRatio;
    obj[QStringLiteral("bracketPaddingPt")] = bracketPaddingPt;
    return obj;
}

DrawingStyle DrawingStyle::fromJson(const QJsonObject& obj, const DrawingStyle& base,
                                   bool allowLegacyCaptionFallback,
                                   bool clampFontSizes) {
    DrawingStyle ds = base;
    const auto readClamped = [&](const char* key, double lo, double hi, double& dst) {
        const QLatin1StringView k(key);
        if (!obj.contains(k) || !obj[k].isDouble()) return;
        dst = clampedFinite(obj[k].toDouble(), lo, hi, dst);
    };

    if (obj.contains(QLatin1String("bondLength")) && obj[QLatin1String("bondLength")].isDouble()) {
        const double v = obj[QLatin1String("bondLength")].toDouble();
        if (std::isfinite(v) && v > 0.0) ds.bondLength = v;
    }
    if (obj.contains(QLatin1String("preferredLengthUnit"))) {
        ds.preferredLengthUnit = normalizeUnit(obj[QLatin1String("preferredLengthUnit")].toString());
    }
    if (obj.contains(QLatin1String("lineWidthPt")) && obj[QLatin1String("lineWidthPt")].isDouble()) {
        readClamped("lineWidthPt", 0.1, 6.0, ds.lineWidth);
    } else if (obj.contains(QLatin1String("lineWidth")) && obj[QLatin1String("lineWidth")].isDouble()) {
        readClamped("lineWidth", 0.1, 6.0, ds.lineWidth);
    }
    readClamped("boldWidthPt", 0.2, 12.0, ds.boldWidthPt);
    readClamped("bondSpacingPct", 5.0, 40.0, ds.bondSpacingPct);
    readClamped("hashSpacingPt", 0.5, 8.0, ds.hashSpacingPt);
    readClamped("marginWidthPt", 0.0, 6.0, ds.marginWidthPt);
    readClamped("chainAngleDeg", 60.0, 150.0, ds.chainAngleDeg);
    readClamped("fixedAngleSnapDeg", 0.0, 90.0, ds.fixedAngleSnapDeg);

    const bool hasAtomFam = obj.contains(QLatin1String("atomFontFamily"));
    const bool hasLegacyFam = obj.contains(QLatin1String("fontFamily"));
    if (hasAtomFam) {
        const QString f = obj[QLatin1String("atomFontFamily")].toString();
        if (!f.trimmed().isEmpty()) ds.fontFamily = f;
    } else if (hasLegacyFam) {
        const QString f = obj[QLatin1String("fontFamily")].toString();
        if (!f.trimmed().isEmpty()) ds.fontFamily = f;
    }

    const bool hasAtomSize = obj.contains(QLatin1String("atomFontSizePt")) && obj[QLatin1String("atomFontSizePt")].isDouble();
    const bool hasLegacySize = obj.contains(QLatin1String("fontSize")) && obj[QLatin1String("fontSize")].isDouble();
    if (hasAtomSize || hasLegacySize) {
        const double v = hasAtomSize
            ? obj[QLatin1String("atomFontSizePt")].toDouble()
            : obj[QLatin1String("fontSize")].toDouble();
        if (std::isfinite(v) && v > 0.0) {
            if (clampFontSizes) {
                ds.setAtomFontSizePt(v);
            } else {
                ds.atomFontSizePt = v;
                ds.fontSize = std::max(1, qRound(v));
            }
        }
    }

    if (obj.contains(QLatin1String("atomFontBold"))) ds.atomFontBold = obj[QLatin1String("atomFontBold")].toBool();

    const bool hasCapFam = obj.contains(QLatin1String("captionFontFamily"));
    if (hasCapFam) {
        const QString f = obj[QLatin1String("captionFontFamily")].toString();
        if (!f.trimmed().isEmpty()) ds.captionFontFamily = f;
    } else if (!hasAtomFam && hasLegacyFam && allowLegacyCaptionFallback) {
        ds.captionFontFamily = ds.fontFamily;
    }

    const bool hasCapSize = obj.contains(QLatin1String("captionFontSizePt")) && obj[QLatin1String("captionFontSizePt")].isDouble();
    if (hasCapSize) {
        if (clampFontSizes) {
            readClamped("captionFontSizePt", 4.0, 72.0, ds.captionFontSizePt);
        } else {
            const double v = obj[QLatin1String("captionFontSizePt")].toDouble();
            if (std::isfinite(v) && v > 0.0) ds.captionFontSizePt = v;
        }
    } else if (!hasAtomSize && hasLegacySize && allowLegacyCaptionFallback) {
        ds.captionFontSizePt = ds.effectiveAtomFontSizePt();
    }

    if (obj.contains(QLatin1String("captionFontBold"))) ds.captionFontBold = obj[QLatin1String("captionFontBold")].toBool();

    if (obj.contains(QLatin1String("colorMode"))) {
        ds.setColorMode(colorModeFromString(obj[QLatin1String("colorMode")].toString(), ds.effectiveColorMode()));
    } else if (obj.contains(QLatin1String("monochrome"))) {
        const bool mono = obj[QLatin1String("monochrome")].toBool();
        ds.setColorMode(mono ? ColorMode::Monochrome : ColorMode::CPK);
    }

    if (obj.contains(QLatin1String("customForegroundHex"))) {
        ds.customForegroundHex = validHexColor(obj[QLatin1String("customForegroundHex")].toString(), ds.customForegroundHex);
    }
    if (obj.contains(QLatin1String("carbonDisplay"))) {
        ds.carbonDisplay = carbonDisplayFromString(obj[QLatin1String("carbonDisplay")].toString(), ds.carbonDisplay);
    }
    if (obj.contains(QLatin1String("showExplicitH"))) ds.showExplicitH = obj[QLatin1String("showExplicitH")].toBool();
    if (obj.contains(QLatin1String("showStereoLabels"))) ds.showStereoLabels = obj[QLatin1String("showStereoLabels")].toBool();
    if (obj.contains(QLatin1String("showCheckWarningBadges"))) ds.showCheckWarningBadges = obj[QLatin1String("showCheckWarningBadges")].toBool();

    readClamped("arrowHeadLengthPt", 1.5, 18.0, ds.arrowHeadLengthPt);
    readClamped("arrowHeadWidthPt", 0.8, 10.0, ds.arrowHeadWidthPt);
    if (obj.contains(QLatin1String("arrowHeadStyle"))) {
        ds.arrowHeadStyle = arrowHeadStyleFromString(obj[QLatin1String("arrowHeadStyle")].toString(), ds.arrowHeadStyle);
    }
    readClamped("rxnPlusSizePt", 2.0, 18.0, ds.rxnPlusSizePt);
    readClamped("bracketLipRatio", 0.05, 0.40, ds.bracketLipRatio);
    readClamped("bracketPaddingPt", 0.5, 12.0, ds.bracketPaddingPt);

    if (obj.contains(QLatin1String("modelToMmScale")) && obj[QLatin1String("modelToMmScale")].isDouble()) {
        const double v = obj[QLatin1String("modelToMmScale")].toDouble();
        if (std::isfinite(v) && v > 0.0) ds.modelToMmScale = v;
    }
    return ds;
}

bool DrawingStyle::adaptToModelToMmScale(double targetScale) {
    if (!std::isfinite(targetScale) || targetScale <= 0.0) return false;
    if (!std::isfinite(modelToMmScale) || modelToMmScale <= 0.0) return false;
    *this = rebasedToScale(targetScale);
    return std::isfinite(bondLength) && bondLength > 0.0;
}

bool DrawingStyle::operator==(const DrawingStyle& other) const {
    return bondLength == other.bondLength &&
           preferredLengthUnit == other.preferredLengthUnit &&
           lineWidth == other.lineWidth &&
           boldWidthPt == other.boldWidthPt &&
           bondSpacingPct == other.bondSpacingPct &&
           hashSpacingPt == other.hashSpacingPt &&
           marginWidthPt == other.marginWidthPt &&
           chainAngleDeg == other.chainAngleDeg &&
           fixedAngleSnapDeg == other.fixedAngleSnapDeg &&
           fontFamily == other.fontFamily &&
           effectiveAtomFontSizePt() == other.effectiveAtomFontSizePt() &&
           atomFontBold == other.atomFontBold &&
           captionFontFamily == other.captionFontFamily &&
           captionFontSizePt == other.captionFontSizePt &&
           captionFontBold == other.captionFontBold &&
           effectiveColorMode() == other.effectiveColorMode() &&
           customForegroundHex == other.customForegroundHex &&
           carbonDisplay == other.carbonDisplay &&
           showExplicitH == other.showExplicitH &&
           showStereoLabels == other.showStereoLabels &&
           showCheckWarningBadges == other.showCheckWarningBadges &&
           arrowHeadLengthPt == other.arrowHeadLengthPt &&
           arrowHeadWidthPt == other.arrowHeadWidthPt &&
           arrowHeadStyle == other.arrowHeadStyle &&
           rxnPlusSizePt == other.rxnPlusSizePt &&
           bracketLipRatio == other.bracketLipRatio &&
           bracketPaddingPt == other.bracketPaddingPt &&
           modelToMmScale == other.modelToMmScale;
}

DrawingStyle DrawingStyle::defaults() {
    return DrawingStyle(1.5, 0.6, QStringLiteral("Arial"), 10, true);
}

void DrawingStyle::captureLegacyScale(double legacyBondLengthMm) {
    if (legacyBondLengthMm > 0.0) {
        modelToMmScale = legacyBondLengthMm / bondLength;
    }
}
