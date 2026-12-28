// src/app/molecule/PageSettings.h
#ifndef PAGESETTINGS_H
#define PAGESETTINGS_H

#include <QJsonObject>
#include <QString>

// Document-level page and canvas settings controlling dimensions, margins,
// paged vs infinite canvas mode, and grid/snap behavior.
class PageSettings {
public:
    enum class CanvasMode {
        Paged = 0,
        Infinite = 1
    };

    PageSettings() = default;
    explicit PageSettings(double widthMm, double heightMm,
                          double marginLeftMm = 0, double marginRightMm = 0,
                          double marginTopMm = 0, double marginBottomMm = 0);

    // Canvas mode (Paged = fixed sheet, Infinite = frameless auto-cropped export)
    CanvasMode canvasMode = CanvasMode::Paged;

    // Page dimensions in millimeters (default: A4 = 210 x 297 mm)
    double widthMm = 210.0;
    double heightMm = 297.0;

    // Margins in millimeters (default: 0)
    double marginLeftMm = 0.0;
    double marginRightMm = 0.0;
    double marginTopMm = 0.0;
    double marginBottomMm = 0.0;

    // Grid settings (per document)
    bool gridVisible = false;
    bool snapToGrid = false;
    double gridSpacingMm = 5.0; // range 0.5..50.0

    static QString canvasModeToString(CanvasMode mode);
    static CanvasMode canvasModeFromString(const QString& s, CanvasMode fallback = CanvasMode::Paged);

    QJsonObject toJson() const;
    static PageSettings fromJson(const QJsonObject& obj, const PageSettings& base = PageSettings::defaults());

    bool operator==(const PageSettings& other) const;
    bool operator!=(const PageSettings& other) const { return !(*this == other); }

    static PageSettings defaults();

    bool isWithinBounds(double x, double y, double modelToMmScale) const;
    void getUsableArea(double* minX, double* minY, double* maxX, double* maxY,
                       double modelToMmScale) const;
};

#endif // PAGESETTINGS_H
