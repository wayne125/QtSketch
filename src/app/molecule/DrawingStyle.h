// src/app/molecule/DrawingStyle.h
#ifndef DRAWINGSTYLE_H
#define DRAWINGSTYLE_H

#include <QJsonObject>
#include <QString>

// Document-level drawing style settings controlling both live canvas rendering
// and PDF/SVG/PNG export. Serialized inside .qtsketch project files.
//
// C++ struct defaults stay at bondLength = 1.5 (14.40 pt / 5.08 mm), monochrome = true
// so unit tests and legacy files without style metadata never silently rescale.
// Interactive new tabs seed SettingsService's default preset (ACD/ChemSketch, CPK).
class DrawingStyle {
public:
    enum class ColorMode {
        CPK = 0,
        Monochrome = 1,
        CustomForeground = 2
    };

    enum class CarbonDisplay {
        Skeletal = 0,
        TerminalMethyl = 1,
        AllCarbons = 2
    };

    enum class ArrowHeadStyle {
        Filled = 0,
        Open = 1,
        Angled = 2
    };

    DrawingStyle() = default;
    explicit DrawingStyle(double bondLength, double lineWidth,
                          const QString& fontFamily, int fontSize,
                          bool monochrome);

    // Bonds & Geometry
    double bondLength = 1.5;                          // model units (1.5 = 14.40 pt = 5.08 mm)
    QString preferredLengthUnit = QStringLiteral("pt"); // "pt" | "mm" | "cm" | "in"
    double lineWidth = 0.6;                           // points (legacy name kept for compat)
    double boldWidthPt = 2.0;                         // wedge tip / bold bond width (pt)
    double bondSpacingPct = 18.0;                     // % of bond length (5..40)
    double hashSpacingPt = 2.5;                       // hash wedge spacing (pt)
    double marginWidthPt = 1.6;                       // label clearance margin (pt)
    double chainAngleDeg = 120.0;                     // default acyclic chain angle (deg)
    double fixedAngleSnapDeg = 15.0;                  // bond drag / rotate snap (0 = free)

    // Typography (legacy fontFamily/fontSize stay synced with atom font)
    QString fontFamily = QStringLiteral("Arial");
    int fontSize = 10;
    double atomFontSizePt = 10.0;
    bool atomFontBold = false;
    QString captionFontFamily = QStringLiteral("Arial");
    double captionFontSizePt = 10.0;
    bool captionFontBold = false;

    // Chemical Display (legacy monochrome stays synced with colorMode)
    bool monochrome = true;
    ColorMode colorMode = ColorMode::Monochrome;
    QString customForegroundHex = QStringLiteral("#1B1B1B");
    CarbonDisplay carbonDisplay = CarbonDisplay::Skeletal;
    bool showExplicitH = false;
    bool showStereoLabels = true;
    bool showCheckWarningBadges = true;

    // Arrows & Brackets
    double arrowHeadLengthPt = 4.5;
    double arrowHeadWidthPt = 2.2;
    ArrowHeadStyle arrowHeadStyle = ArrowHeadStyle::Filled;
    double rxnPlusSizePt = 4.5;                       // half-size of reaction '+' glyph (pt)
    double bracketLipRatio = 0.15;                    // horizontal lip / height ratio
    double bracketPaddingPt = 3.0;                    // padding around bracketed contents (pt)

    // Fixed physical scale: model coordinates -> millimeters (5.08 / 1.5 mm/unit)
    double modelToMmScale = 5.08 / 1.5;

    // Compatibility & semantic accessors
    double lineWidthPt() const { return lineWidth; }
    void setLineWidthPt(double pt) { lineWidth = pt; }
    QString atomFontFamily() const { return fontFamily; }
    void setAtomFontFamily(const QString& family) { fontFamily = family; }
    double effectiveAtomFontSizePt() const;
    void setAtomFontSizePt(double pt);
    ColorMode effectiveColorMode() const;
    void setColorMode(ColorMode mode);

    // Physical unit conversion helpers
    static double unitToMm(double value, const QString& unit);
    static double mmToUnit(double mm, const QString& unit);
    double ptToModel(double pt) const;
    double modelToPt(double modelUnits) const;
    double bondLengthInUnit(const QString& unit) const;
    void setBondLengthFromUnit(double value, const QString& unit);
    // Same physical bond length, re-expressed under targetScale (mm per model unit):
    // bondLength is converted by modelToMmScale/targetScale and modelToMmScale becomes
    // targetScale. Presets and imported styles carry their own scale, so this is how they
    // are applied to a document whose fixed scale differs. A converted result is clamped
    // to the editable bond-length range; an equal scale or invalid targetScale leaves
    // bondLength untouched.
    DrawingStyle rebasedToScale(double targetScale) const;
    void adaptToModelToMmScale(double targetScale);
    static constexpr double kMinBondLength = 0.2;
    static constexpr double kMaxBondLength = 10.0;

    // Enum <-> JSON string helpers
    static QString colorModeToString(ColorMode mode);
    static ColorMode colorModeFromString(const QString& s, ColorMode fallback = ColorMode::Monochrome);
    static QString carbonDisplayToString(CarbonDisplay mode);
    static CarbonDisplay carbonDisplayFromString(const QString& s, CarbonDisplay fallback = CarbonDisplay::Skeletal);
    static QString arrowHeadStyleToString(ArrowHeadStyle style);
    static ArrowHeadStyle arrowHeadStyleFromString(const QString& s, ArrowHeadStyle fallback = ArrowHeadStyle::Filled);

    // Serialization (backward compatible with v1 .qtsketch style objects)
    QJsonObject toJson() const;
    static DrawingStyle fromJson(const QJsonObject& obj, const DrawingStyle& base = DrawingStyle::defaults(),
                                 bool allowLegacyCaptionFallback = true,
                                 bool clampFontSizes = false);

    bool operator==(const DrawingStyle& other) const;
    bool operator!=(const DrawingStyle& other) const { return !(*this == other); }

    static DrawingStyle defaults();
    void captureLegacyScale(double legacyBondLengthMm);
};

#endif // DRAWINGSTYLE_H
