// src/app/molecule/PageSettings.cpp
#include "PageSettings.h"
#include <algorithm>
#include <cmath>

PageSettings::PageSettings(double widthMm, double heightMm,
                           double marginLeftMm, double marginRightMm,
                           double marginTopMm, double marginBottomMm)
    : widthMm(widthMm)
    , heightMm(heightMm)
    , marginLeftMm(marginLeftMm)
    , marginRightMm(marginRightMm)
    , marginTopMm(marginTopMm)
    , marginBottomMm(marginBottomMm)
{
}

QString PageSettings::canvasModeToString(CanvasMode mode) {
    return (mode == CanvasMode::Infinite) ? QStringLiteral("infinite") : QStringLiteral("paged");
}

PageSettings::CanvasMode PageSettings::canvasModeFromString(const QString& s, CanvasMode fallback) {
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("infinite")) return CanvasMode::Infinite;
    if (k == QLatin1String("paged")) return CanvasMode::Paged;
    return fallback;
}

QJsonObject PageSettings::toJson() const {
    QJsonObject obj;
    obj[QStringLiteral("canvasMode")] = canvasModeToString(canvasMode);
    obj[QStringLiteral("widthMm")] = widthMm;
    obj[QStringLiteral("heightMm")] = heightMm;
    obj[QStringLiteral("marginLeftMm")] = marginLeftMm;
    obj[QStringLiteral("marginRightMm")] = marginRightMm;
    obj[QStringLiteral("marginTopMm")] = marginTopMm;
    obj[QStringLiteral("marginBottomMm")] = marginBottomMm;
    obj[QStringLiteral("gridVisible")] = gridVisible;
    obj[QStringLiteral("snapToGrid")] = snapToGrid;
    obj[QStringLiteral("gridSpacingMm")] = gridSpacingMm;
    return obj;
}

PageSettings PageSettings::fromJson(const QJsonObject& obj, const PageSettings& base) {
    PageSettings ps = base;
    if (obj.contains(QLatin1String("canvasMode"))) {
        ps.canvasMode = canvasModeFromString(obj[QLatin1String("canvasMode")].toString(), ps.canvasMode);
    }
    if (obj.contains(QLatin1String("widthMm")) && obj[QLatin1String("widthMm")].isDouble()) {
        const double v = obj[QLatin1String("widthMm")].toDouble();
        if (std::isfinite(v) && v > 0.0) ps.widthMm = v;
    }
    if (obj.contains(QLatin1String("heightMm")) && obj[QLatin1String("heightMm")].isDouble()) {
        const double v = obj[QLatin1String("heightMm")].toDouble();
        if (std::isfinite(v) && v > 0.0) ps.heightMm = v;
    }
    const auto readMargin = [&](const char* key, double& dst) {
        const QLatin1StringView k(key);
        if (obj.contains(k) && obj[k].isDouble()) {
            const double v = obj[k].toDouble();
            if (std::isfinite(v) && v >= 0.0) dst = v;
        }
    };
    readMargin("marginLeftMm", ps.marginLeftMm);
    readMargin("marginRightMm", ps.marginRightMm);
    readMargin("marginTopMm", ps.marginTopMm);
    readMargin("marginBottomMm", ps.marginBottomMm);

    if (obj.contains(QLatin1String("gridVisible"))) ps.gridVisible = obj[QLatin1String("gridVisible")].toBool();
    if (obj.contains(QLatin1String("snapToGrid"))) ps.snapToGrid = obj[QLatin1String("snapToGrid")].toBool();
    if (obj.contains(QLatin1String("gridSpacingMm")) && obj[QLatin1String("gridSpacingMm")].isDouble()) {
        const double v = obj[QLatin1String("gridSpacingMm")].toDouble();
        if (std::isfinite(v) && v > 0.0) ps.gridSpacingMm = std::clamp(v, 0.5, 50.0);
    }
    return ps;
}

bool PageSettings::operator==(const PageSettings& other) const {
    return canvasMode == other.canvasMode &&
           widthMm == other.widthMm &&
           heightMm == other.heightMm &&
           marginLeftMm == other.marginLeftMm &&
           marginRightMm == other.marginRightMm &&
           marginTopMm == other.marginTopMm &&
           marginBottomMm == other.marginBottomMm &&
           gridVisible == other.gridVisible &&
           snapToGrid == other.snapToGrid &&
           gridSpacingMm == other.gridSpacingMm;
}

PageSettings PageSettings::defaults() {
    return PageSettings(210.0, 297.0); // A4
}

bool PageSettings::isWithinBounds(double x, double y, double modelToMmScale) const {
    if (canvasMode == CanvasMode::Infinite) return true;
    const double xMm = x * modelToMmScale;
    const double yMm = y * modelToMmScale;
    return xMm >= marginLeftMm && xMm <= (widthMm - marginRightMm) &&
           yMm >= marginBottomMm && yMm <= (heightMm - marginTopMm);
}

void PageSettings::getUsableArea(double* minX, double* minY, double* maxX, double* maxY,
                                 double modelToMmScale) const {
    *minX = marginLeftMm / modelToMmScale;
    *minY = marginBottomMm / modelToMmScale;
    *maxX = (widthMm - marginRightMm) / modelToMmScale;
    *maxY = (heightMm - marginTopMm) / modelToMmScale;
}
