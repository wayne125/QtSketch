// src/app/render/RenderScene.cpp
#include "RenderScene.h"
#include <QPainter>
#include <QPolygonF>
#include <QPainterPath>
#include <QStringList>
#include <QColor>
#include <QFontDatabase>
#include <QDebug>
#include <QFile>
#include <QImage>
#include <algorithm>
#include <cmath>
#include "molecule/RenderPrimitives.h"

namespace {
    QFont resolveTextPrimFont(const TextPrim& text, const DrawingStyle& style) {
        const QString fallbackFamily = !style.captionFontFamily.trimmed().isEmpty()
            ? style.captionFontFamily : style.fontFamily;
        const QString family = !text.fontFamily.isEmpty() ? text.fontFamily : fallbackFamily;
        const double fallbackPt = style.captionFontSizePt > 0.0
            ? style.captionFontSizePt : style.effectiveAtomFontSizePt();
        const double pt = (std::isfinite(text.fontSize) && text.fontSize > 0.0)
            ? text.fontSize : fallbackPt;
        QFont font(family);
        font.setPointSizeF(pt);
        font.setBold(text.bold);
        font.setItalic(text.italic);
        font.setUnderline(text.underline);
        return font;
    }

    // Constants for rendering
    const double kMmPerInch = 25.4;
    const double kPtsPerInch = 72.0;
    const double kDoubleBondShrink = 0.15;

    // Atom rendering
    const double kSgroupPillRadius = 0.8;
    const double kRGroupCircleRadius = 0.7;

    // Head of an arrow that ends at `tip`: one wing, the tip, the other wing. The wings are pulled
    // back along the shaft, so nothing extends past the end point (matches MoleculeLayer.qml).
    QPolygonF arrowheadPolygon(const QPointF& tip, const QPointF& from, double headLen, double headHalfW) {
        QPointF dir = tip - from;
        const double length = std::hypot(dir.x(), dir.y());
        if (length < 0.001) return {};
        dir /= length;
        const QPointF back = tip - dir * headLen;
        const QPointF wing = QPointF(-dir.y(), dir.x()) * headHalfW;
        return QPolygonF() << back + wing << tip << back - wing;
    }

    // Shaft of a straight arrow, cut back at each end so that it stops inside a filled head.
    // Null when the arrow is too short to leave a shaft.
    QLineF shortenedShaft(const QPointF& p1, const QPointF& p2, double cutStart, double cutEnd) {
        const QPointF d = p2 - p1;
        const double length = std::hypot(d.x(), d.y());
        if (length <= cutStart + cutEnd || length < 0.001) return QLineF();
        return QLineF(p1 + d * (cutStart / length), p2 - d * (cutEnd / length));
    }

    // Arrow kinds offered on the canvas; an empty mode means filled-triangle there too.
    bool isEquilibriumMode(const QString& mode) {
        return mode == QStringLiteral("equilibrium-FF") || mode == QStringLiteral("equilibrium-FH");
    }

    double bracketLipArm(const QRectF& rect, double lipRatio) {
        return std::clamp(rect.height() * lipRatio, 0.08, std::max(0.12, rect.width() * 0.45));
    }

    // Short crossbar of a retrosynthetic arrow, 25% along the shaft, perpendicular to it.
    QLineF retroCrossbar(const QPointF& p1, const QPointF& p2, double halfLen) {
        const QPointF d = p2 - p1;
        const double len = std::hypot(d.x(), d.y());
        if (len < 0.001) return QLineF();
        const QPointF perp(-d.y() / len, d.x() / len);
        const QPointF c = p1 + d * 0.25;
        return QLineF(c + perp * halfLen, c - perp * halfLen);
    }

    // Open V head stroked from wing to apex to wing.
    void drawOpenArrowhead(QPainter* painter, const QPointF& tip, const QPointF& from,
                           double headLen, double headHalfW) {
        const QPolygonF head = arrowheadPolygon(tip, from, headLen, headHalfW);
        if (head.size() != 3) return;
        painter->save();
        painter->setBrush(Qt::NoBrush);
        painter->drawPolyline(head);
        painter->restore();
    }

    // Theme.wavyWaveSpacing and the usual StyleSheets wavyAmplitude, in points.
    const double kWavySpacingPt = 5.0;
    const double kWavyAmplitudePt = 1.44;
    const double kSubscriptScale = 0.74;
    const double kSubscriptDropFactor = 0.24;

    struct ChemicalLabelRun {
        QString text;
        bool subscript = false;
    };

    bool hasChemicalHydrogenSubscript(const AtomPrim& atom, const QString& text) {
        if (atom.isRGroup || atom.isSgroup || atom.isAtomList || text.size() < 2) return false;
        for (int i = 1; i < text.size(); ++i) {
            if (text[i].isDigit() && text[i - 1] == QLatin1Char('H')) {
                return true;
            }
        }
        return false;
    }

    QList<ChemicalLabelRun> splitChemicalLabelRuns(const QString& text) {
        QList<ChemicalLabelRun> runs;
        bool afterH = false;
        for (int i = 0; i < text.size(); ++i) {
            const QChar ch = text[i];
            const bool isSub = ch.isDigit() && afterH;
            if (!isSub) {
                afterH = (ch == QLatin1Char('H'));
            }
            if (!runs.isEmpty() && runs.last().subscript == isSub) {
                runs.last().text.append(ch);
            } else {
                runs.append({QString(ch), isSub});
            }
        }
        return runs;
    }

    QPointF effectiveCurvedArrowControl(const RxnArrowPrim& arrow) {
        if (arrow.hasCurvature) {
            return QPointF(arrow.curvatureX, arrow.curvatureY);
        }
        const double dx = arrow.p2x - arrow.p1x;
        const double dy = arrow.p2y - arrow.p1y;
        return QPointF((arrow.p1x + arrow.p2x) * 0.5 + dy * 0.38,
                       (arrow.p1y + arrow.p2y) * 0.5 - dx * 0.38);
    }

    QString effectiveAtomLabel(const AtomPrim& atom, const DrawingStyle& style) {
        if (atom.isSgroup) return {};
        const bool isPlainCarbon =
            atom.element == QStringLiteral("C")
            && atom.charge == 0
            && atom.isotope <= 0
            && atom.radical <= 0
            && atom.explicitValence < 0
            && atom.attachmentPoints <= 0;
        if (isPlainCarbon && atom.label == QStringLiteral("C")) {
            const bool showByMode =
                style.carbonDisplay == DrawingStyle::CarbonDisplay::AllCarbons ||
                (style.carbonDisplay == DrawingStyle::CarbonDisplay::TerminalMethyl && atom.degree == 1) ||
                style.showExplicitH;
            if (!showByMode) return {};
            QString out = QStringLiteral("C");
            if (atom.implicitHCount > 0) {
                const QString hPart = (atom.implicitHCount == 1)
                    ? QStringLiteral("H")
                    : (QStringLiteral("H") + QString::number(atom.implicitHCount));
                out = atom.hOnLeft ? (hPart + out) : (out + hPart);
            }
            return out;
        }
        if (atom.hOnLeft && atom.implicitHCount > 0
            && !atom.isAtomList && !atom.isRGroup
            && atom.element != QStringLiteral("H")) {
            const QString hPart = (atom.implicitHCount == 1)
                ? QStringLiteral("H")
                : (QStringLiteral("H") + QString::number(atom.implicitHCount));
            if (atom.label == atom.element + hPart) {
                return hPart + atom.element;
            }
        }
        return atom.label;
    }

    // Middle of the text beside an arrow, as an offset in points from the middle of the arrow.
    // The text stays horizontal and moves sideways from the line, to the same side as on the
    // canvas, until its box clears the line by gapPt.
    QPointF arrowTextOffsetPt(const QPointF& p1, const QPointF& p2, const QSizeF& textPt, bool above) {
        const double gapPt = 2.0;
        const QPointF d = p2 - p1;
        const double length = std::hypot(d.x(), d.y());
        QPointF normal = length < 0.001 ? QPointF(0, -1) : QPointF(d.y() / length, -d.x() / length);
        if (!above) normal = -normal;
        return normal * (gapPt + std::abs(normal.x()) * textPt.width() / 2
                               + std::abs(normal.y()) * textPt.height() / 2);
    }

    // Direction from an atom to the middle of the widest gap between its bonds.
    QPointF widestGapDirection(QList<double> bondAngles) {
        const double pi = std::acos(-1.0);
        if (bondAngles.isEmpty()) return QPointF(std::cos(-pi / 4), std::sin(-pi / 4));
        std::sort(bondAngles.begin(), bondAngles.end());
        double best = -1.0, angle = 0.0;
        for (int i = 0; i < bondAngles.size(); ++i) {
            const double next = i + 1 < bondAngles.size() ? bondAngles[i + 1] : bondAngles[0] + 2 * pi;
            if (next - bondAngles[i] > best + 1e-6) { best = next - bondAngles[i]; angle = (next + bondAngles[i]) / 2; }
        }
        return QPointF(std::cos(angle), std::sin(angle));
    }
}

RenderScene::RenderScene(QObject* parent) 
    : QObject(parent)
    , m_modelToMmScale(5.08 / 1.5)  // Default: 1.5 model units = 5.08 mm
    , m_fontSubstituted(false)
    , m_regularFontMetrics(QFont())
    , m_boldFontMetrics(QFont())
    , m_mapFontMetrics(QFont())
{
}

RenderScene::~RenderScene() {
    clear();
}

bool RenderScene::build(const RenderPrimitives& prims,
                        const DrawingStyle& drawingStyle,
                        const PageSettings& pageSettings) {
    clear();
    
    m_prims = prims;
    m_drawingStyle = drawingStyle;
    m_pageSettings = pageSettings;
    m_modelToMmScale = drawingStyle.modelToMmScale;
    
    // Build model bounds from primitives
    if (prims.bbox.valid) {
        m_modelBounds = QRectF(
            prims.bbox.minX, prims.bbox.minY,
            prims.bbox.maxX - prims.bbox.minX,
            prims.bbox.maxY - prims.bbox.minY
        );
    } else {
        // Compute from atoms
        double minX = 0, minY = 0, maxX = 0, maxY = 0;
        bool first = true;
        for (const AtomPrim& atom : prims.atoms) {
            if (first) {
                minX = maxX = atom.x;
                minY = maxY = atom.y;
                first = false;
            } else {
                if (atom.x < minX) minX = atom.x;
                if (atom.x > maxX) maxX = atom.x;
                if (atom.y < minY) minY = atom.y;
                if (atom.y > maxY) maxY = atom.y;
            }
        }
        if (!first) {
            m_modelBounds = QRectF(minX, minY, maxX - minX, maxY - minY);
        }
    }
    
    // Set up fonts
    m_requestedFontFamily = drawingStyle.fontFamily;
    const double atomPt = drawingStyle.effectiveAtomFontSizePt();

    m_regularFont = QFont(m_requestedFontFamily);
    m_regularFont.setPointSizeF(atomPt);
    m_regularFont.setBold(false);
    m_boldFont = QFont(m_requestedFontFamily);
    m_boldFont.setPointSizeF(atomPt);
    m_boldFont.setBold(true);
    m_mapFont = m_regularFont;
    m_mapFont.setPointSizeF(atomPt * 0.7);
    
    // Check if font family was substituted
    QFontInfo regularInfo(m_regularFont);
    m_resolvedFontFamily = regularInfo.family();
    m_fontSubstituted = (m_requestedFontFamily != m_resolvedFontFamily);
    
    if (m_fontSubstituted) {
        m_fontWarnings.append(
            QStringLiteral("Font '%1' not available, using '%2'").arg(m_requestedFontFamily, m_resolvedFontFamily)
        );
    }
    
    // Measure on a 72 dpi device so metrics are in points.
    QImage pointDevice(1, 1, QImage::Format_ARGB32);
    pointDevice.setDotsPerMeterX(qRound(kPtsPerInch / 0.0254));
    pointDevice.setDotsPerMeterY(qRound(kPtsPerInch / 0.0254));
    m_regularFontMetrics = QFontMetricsF(m_regularFont, &pointDevice);
    m_boldFontMetrics = QFontMetricsF(m_boldFont, &pointDevice);
    m_mapFontMetrics = QFontMetricsF(m_mapFont, &pointDevice);

    // Expand bounds to cover every painted primitive, not just atom
    // positions -- an annotation, image, or bracket placed away from the
    // molecule (or an atom's own label, wider than a zero-size point) used
    // to be silently excluded and clipped in export. Requires fonts to
    // already be set up (measureText), so this runs after the block above.
    bool haveBounds = !m_prims.atoms.isEmpty() || prims.bbox.valid;
    auto includePoint = [&](double x, double y) {
        if (!haveBounds) {
            m_modelBounds = QRectF(x, y, 0, 0);
            haveBounds = true;
        } else {
            if (x < m_modelBounds.left()) m_modelBounds.setLeft(x);
            if (x > m_modelBounds.right()) m_modelBounds.setRight(x);
            if (y < m_modelBounds.top()) m_modelBounds.setTop(y);
            if (y > m_modelBounds.bottom()) m_modelBounds.setBottom(y);
        }
    };
    auto includeRect = [&](double x0, double y0, double x1, double y1) {
        includePoint(x0, y0);
        includePoint(x1, y1);
    };

    // Label boxes: points -> mm -> model units.
    const double ptToModelUnits = (m_modelToMmScale > 0.0)
        ? (kMmPerInch / kPtsPerInch) / m_modelToMmScale : 0.0;
    auto includeBox = [&](double cx, double cy, const QSizeF& sizePt) {
        const double hw = sizePt.width() * ptToModelUnits / 2.0;
        const double hh = sizePt.height() * ptToModelUnits / 2.0;
        includeRect(cx - hw, cy - hh, cx + hw, cy + hh);
    };
    for (const AtomPrim& atom : m_prims.atoms) {
        if (atom.isSgroup) continue;
        const QString visLabel = effectiveAtomLabel(atom, m_drawingStyle);
        const QSizeF labelSz = visLabel.isEmpty() ? QSizeF() : measureAtomLabel(atom, visLabel);
        const double halfLabelPt = labelSz.width() / 2;
        if (!visLabel.isEmpty())
            includeBox(atom.x, atom.y, labelSz);
        // Charge and isotope, placed above atom.y (-Y in Y-down canvas/model coordinates, matching paintAtoms).
        const double superY = atom.y - atomFontMetrics().ascent() / 2 * ptToModelUnits;
        if (atom.charge != 0) {
            const QSizeF sz = measureText(QString(std::abs(atom.charge), atom.charge > 0 ? '+' : '-'), m_drawingStyle.atomFontBold);
            includeBox(atom.x + (halfLabelPt + sz.width() / 2) * ptToModelUnits, superY, sz);
        }
        if (atom.isotope > 0) {
            const QSizeF sz = measureText(QString::number(atom.isotope), m_drawingStyle.atomFontBold);
            includeBox(atom.x - (halfLabelPt + sz.width() / 2) * ptToModelUnits, superY, sz);
        }
        if (atom.aam > 0) {
            const QPointF at = mapNumberOffsetPt(atom) * ptToModelUnits;
            includeBox(atom.x + at.x(), atom.y + at.y(),
                       m_mapFontMetrics.size(Qt::TextSingleLine, QString::number(atom.aam)));
        }
        if (m_drawingStyle.showStereoLabels && (atom.stereoType == 2 || atom.stereoType == 3) && !atom.stereoLabel.isEmpty()) {
            const QPointF at = stereoLabelOffsetPt(atom) * ptToModelUnits;
            includeBox(atom.x + at.x(), atom.y + at.y(),
                       m_mapFontMetrics.size(Qt::TextSingleLine, atom.stereoLabel));
        }
        if (atom.isRGroup) {
            const double radius = kRGroupCircleRadius * 0.5;
            includeRect(atom.x - radius, atom.y - radius, atom.x + radius, atom.y + radius);
        }
        if (atom.radical > 0 && ptToModelUnits > 0.0) {
            const double dotR = std::max(0.035, 1.5 * ptToModelUnits);
            const double dotY = atom.y - (atomFontMetrics().height() * 0.5 + 2.0) * ptToModelUnits - dotR;
            double halfSpan = dotR;
            if (atom.radical == 101 || atom.radical == 2) {
                halfSpan = dotR * 2.1;
            } else if (atom.radical != 102 && atom.radical != 1) {
                halfSpan = dotR * 3.0;
            }
            includeRect(atom.x - halfSpan, dotY - dotR, atom.x + halfSpan, dotY + dotR);
        }
    }
    for (const SgroupPrim& sg : m_prims.sgroups) {
        const QSizeF labelModel = measureText(sg.label, m_drawingStyle.atomFontBold) * ptToModelUnits;
        const double halfW = labelModel.width() * 0.5 + kSgroupPillRadius;
        const double halfH = std::max(labelModel.height() * 0.5, kSgroupPillRadius);
        includeRect(sg.x - halfW, sg.y - halfH, sg.x + halfW, sg.y + halfH);
    }
    for (const TextPrim& text : m_prims.texts) {
        // Left/top anchored, one line per '\n' at 1.25x the font size (matches LabelLayer.qml).
        const QStringList lines = text.content.split(QLatin1Char('\n'));
        double maxWidthPt = 0.0;
        const QFont textFont = resolveTextPrimFont(text, m_drawingStyle);
        const QFontMetricsF fm(textFont, &pointDevice);
        for (const QString& line : lines) {
            const double widthPt = std::max(fm.horizontalAdvance(line),
                                            fm.size(Qt::TextSingleLine, line).width());
            maxWidthPt = std::max(maxWidthPt, widthPt);
        }
        double minLeftPt = 0.0;
        double maxRightPt = maxWidthPt;
        for (const QString& line : lines) {
            if (line.isEmpty()) continue;
            const double advPt = fm.horizontalAdvance(line);
            double lineOriginXPt = 0.0;
            if (text.align == QLatin1String("center")) {
                lineOriginXPt = (maxWidthPt - advPt) * 0.5;
            } else if (text.align == QLatin1String("right")) {
                lineOriginXPt = maxWidthPt - advPt;
            }
            const QRectF br = fm.boundingRect(line);
            minLeftPt = std::min(minLeftPt, lineOriginXPt + br.left());
            maxRightPt = std::max(maxRightPt, lineOriginXPt + std::max(advPt, br.right()));
        }
        const double lineStepPt = textFont.pointSizeF() * 1.25;
        const double heightPt = (lines.size() - 1) * lineStepPt + fm.height();
        // Include negative left bearing and right overhang (accounting for alignment).
        includeRect(text.x + minLeftPt * ptToModelUnits, text.y,
                    text.x + (maxRightPt + 2.0) * ptToModelUnits,
                    text.y + heightPt * ptToModelUnits);
    }
    for (const ImagePrim& img : m_prims.images) {
        includeRect(img.x, img.y, img.x + img.w, img.y + img.h);
    }
    for (const BracketPrim& br : m_prims.brackets) {
        const double pad = m_drawingStyle.bracketPaddingPt * ptToModelUnits;
        const double halfStroke = m_drawingStyle.lineWidth * ptToModelUnits / 2.0;
        QRectF rect(br.minX, br.minY, br.maxX - br.minX, br.maxY - br.minY);
        rect = rect.marginsAdded(QMarginsF(pad, pad, pad, pad));
        const double arm = bracketLipArm(rect, m_drawingStyle.bracketLipRatio);
        includeRect(rect.left() - halfStroke, rect.top() - halfStroke,
                    rect.right() + halfStroke, rect.bottom() + halfStroke);
        includeRect(rect.left() + arm + halfStroke, rect.top() - halfStroke,
                    rect.right() - arm - halfStroke, rect.bottom() + halfStroke);
    }
    const double arrowHeadLen = m_drawingStyle.arrowHeadLengthPt * ptToModelUnits;
    const double arrowHeadHalfW = m_drawingStyle.arrowHeadWidthPt * ptToModelUnits;
    const double arrowHalfStroke = m_drawingStyle.lineWidth * ptToModelUnits / 2.0;
    for (const RxnArrowPrim& arrow : m_prims.rxnArrows) {
        includePoint(arrow.p1x, arrow.p1y);
        includePoint(arrow.p2x, arrow.p2y);
        const QPointF d(arrow.p2x - arrow.p1x, arrow.p2y - arrow.p1y);
        const double len = std::hypot(d.x(), d.y());
        const bool curved = arrow.mode == QStringLiteral("curved-mechanism") && (arrow.hasCurvature || len > 1e-9);
        const bool equilibrium = isEquilibriumMode(arrow.mode);
        const QPointF p1(arrow.p1x, arrow.p1y);
        const QPointF p2(arrow.p2x, arrow.p2y);
        const QPointF ctrl = effectiveCurvedArrowControl(arrow);
        auto includeHead = [&](const QPointF& tipPt, const QPointF& fromPt) {
            for (const QPointF& vertex : arrowheadPolygon(tipPt, fromPt, arrowHeadLen, arrowHeadHalfW)) {
                includeRect(vertex.x() - arrowHalfStroke, vertex.y() - arrowHalfStroke,
                            vertex.x() + arrowHalfStroke, vertex.y() + arrowHalfStroke);
            }
        };
        if (curved) {
            includeRect(ctrl.x() - arrowHalfStroke, ctrl.y() - arrowHalfStroke,
                        ctrl.x() + arrowHalfStroke, ctrl.y() + arrowHalfStroke);
            includeHead(p2, ctrl);
        }
        if (len > 1e-9) {
            if (!curved) includeHead(p2, p1);
            if (equilibrium) includeHead(p1, p2);
            if (arrow.mode == QStringLiteral("retrosynthetic")) {
                const QLineF bar = retroCrossbar(p1, p2, arrowHeadHalfW * 1.1);
                if (!bar.isNull()) {
                    includePoint(bar.x1(), bar.y1());
                    includePoint(bar.x2(), bar.y2());
                }
            }
        }
        const QPointF mid = (p1 + p2) / 2;
        auto includeText = [&](const QString& text, bool above) {
            if (text.isEmpty()) return;
            const QSizeF size = measureText(text);
            const QPointF at = mid + arrowTextOffsetPt(p1, p2, size, above) * ptToModelUnits;
            includeBox(at.x(), at.y(), size);
        };
        includeText(arrow.conditionsAbove, true);
        includeText(arrow.conditionsBelow, false);
    }
    for (const RxnPlusPrim& plus : m_prims.rxnPluses) {
        const double r = m_drawingStyle.rxnPlusSizePt * ptToModelUnits + arrowHalfStroke;
        includeRect(plus.x - r, plus.y - r, plus.x + r, plus.y + r);
    }
    for (const MultitailArrowPrim& ma : m_prims.multitailArrows) {
        includePoint(ma.headX, ma.headY);
        includePoint(ma.headX, ma.headY + ma.height);
        if (ma.headOffsetX != 0.0 || ma.headOffsetY != 0.0) {
            const double tipX = ma.headX + ma.headOffsetX;
            const double tipY = ma.headY + ma.headOffsetY;
            includePoint(tipX, tipY);
            const QPolygonF head = arrowheadPolygon(QPointF(tipX, tipY), QPointF(ma.headX, ma.headY),
                                                    arrowHeadLen, arrowHeadHalfW);
            for (const QPointF& vertex : head) {
                includeRect(vertex.x() - arrowHalfStroke, vertex.y() - arrowHalfStroke,
                            vertex.x() + arrowHalfStroke, vertex.y() + arrowHalfStroke);
            }
        }
        for (const QPointF& tail : ma.tails) {
            includePoint(tail.x(), tail.y());
            includePoint(ma.headX, tail.y());
        }
    }
    // Include stereo wedge/hash wide-end vertices and double/triple-bond offset lines
    // so tapered stereo bonds and outer multiple-bond strokes never clip at frame edges.
    for (const BondPrim& bond : m_prims.bonds) {
        const bool wavy = bond.stereo == 3 || bond.stereo == 4;
        if (bond.stereo != 1 && bond.stereo != 6 && !wavy && bond.type != 2 && bond.type != 3) continue;
        QPointF p0, p1;
        bool f0 = false, f1 = false;
        for (const AtomPrim& atom : m_prims.atoms) {
            if (atom.id == bond.begin && atom.isSgroup == bond.beginIsSgroup) { p0 = QPointF(atom.x, atom.y); f0 = true; }
            if (atom.id == bond.end && atom.isSgroup == bond.endIsSgroup)     { p1 = QPointF(atom.x, atom.y); f1 = true; }
        }
        if (!f0 || !f1) {
            for (const SgroupPrim& sg : m_prims.sgroups) {
                if (!f0 && bond.beginIsSgroup && sg.id == bond.begin) { p0 = QPointF(sg.x, sg.y); f0 = true; }
                if (!f1 && bond.endIsSgroup && sg.id == bond.end)     { p1 = QPointF(sg.x, sg.y); f1 = true; }
            }
        }
        if (!f0 || !f1) continue;

        if (bond.stereo == 1 || bond.stereo == 6) {
            const QPointF d = p1 - p0;
            const double len = std::hypot(d.x(), d.y());
            if (len > 1e-9) {
                const double w = std::min(m_drawingStyle.boldWidthPt * ptToModelUnits, 0.4 * len);
                const QPointF n(d.y() / len * w, -d.x() / len * w);
                includePoint(p1.x() + n.x(), p1.y() + n.y());
                includePoint(p1.x() - n.x(), p1.y() - n.y());
            }
        } else if (wavy) {
            // A quadratic curve reaches at most half of its control point's offset.
            const double amp = kWavyAmplitudePt * ptToModelUnits / 2.0;
            includeRect(std::min(p0.x(), p1.x()) - amp, std::min(p0.y(), p1.y()) - amp,
                        std::max(p0.x(), p1.x()) + amp, std::max(p0.y(), p1.y()) + amp);
        } else if (bond.type == 2) {
            QPointF offset = computeDoubleBondOffset(p0, p1, m_drawingStyle.bondLength);
            if (bond.hasRingCenter) {
                const QPointF mid = (p0 + p1) * 0.5;
                const QPointF toRing(bond.ringCenterX - mid.x(), bond.ringCenterY - mid.y());
                if (toRing.x() * offset.x() + toRing.y() * offset.y() < 0.0) {
                    offset = -offset;
                }
            }
            includePoint(p0.x() + offset.x(), p0.y() + offset.y());
            includePoint(p1.x() + offset.x(), p1.y() + offset.y());
        } else if (bond.type == 3) {
            const QPointF offset = computeDoubleBondOffset(p0, p1, m_drawingStyle.bondLength);
            includePoint(p0.x() + offset.x(), p0.y() + offset.y());
            includePoint(p1.x() + offset.x(), p1.y() + offset.y());
            includePoint(p0.x() - offset.x(), p0.y() - offset.y());
            includePoint(p1.x() - offset.x(), p1.y() - offset.y());
        }
    }

    for (const RGroupPrim& rg : m_prims.rgroups) {
        if (rg.range.isEmpty()) continue;
        double minX = std::numeric_limits<double>::max();
        double minY = std::numeric_limits<double>::max();
        for (const RGroupMemberPrim& member : rg.members) {
            for (AtomId atomId : member.atomIds) {
                for (const AtomPrim& atom : m_prims.atoms) {
                    if (atom.id == atomId && !atom.isSgroup) {
                        minX = std::min(minX, atom.x);
                        minY = std::min(minY, atom.y);
                    }
                }
            }
        }
        if (minX != std::numeric_limits<double>::max()) {
            const QString label = QStringLiteral("R") + QString::number(rg.number)
                                + QStringLiteral(" (") + rg.range + QStringLiteral(")");
            const QSizeF lblSize = measureText(label);
            const double wModel = lblSize.width() * ptToModelUnits;
            const double hModel = lblSize.height() * ptToModelUnits;
            includeRect(minX, minY - hModel * 2.0, minX + wModel, minY);
        }
    }

    // Pad slightly for stroke cap width so edge-aligned bonds/rings are not shaved by 1px.
    // QPen defaults to square caps, whose corners reach width * sqrt(2)/2 from the line end.
    if (haveBounds && ptToModelUnits > 0.0) {
        const double strokePad = (m_drawingStyle.lineWidth * 0.7071 + 0.25) * ptToModelUnits;
        m_modelBounds = m_modelBounds.marginsAdded(QMarginsF(strokePad, strokePad, strokePad, strokePad));
    }

    // A single atom, or atoms that are exactly collinear (e.g. a flat
    // horizontal 2-atom molecule), legitimately produce a zero-width and/or
    // zero-height bounds -- real geometry, not an error. But a degenerate
    // (zero-area) rect still allocates a degenerate (often zero-pixel)
    // export canvas despite there being real, visible content (the bond
    // line itself, line width, atom labels already accounted for above).
    // Pad by half the document's own bond length so every export has a
    // sane minimum extent.
    if (haveBounds) {
        const double minPad = m_drawingStyle.bondLength / 2.0;
        if (m_modelBounds.width() < minPad) {
            double cx = m_modelBounds.center().x();
            m_modelBounds.setLeft(cx - minPad / 2.0);
            m_modelBounds.setRight(cx + minPad / 2.0);
        }
        if (m_modelBounds.height() < minPad) {
            double cy = m_modelBounds.center().y();
            m_modelBounds.setTop(cy - minPad / 2.0);
            m_modelBounds.setBottom(cy + minPad / 2.0);
        }
    }

    return true;
}

QRectF RenderScene::mmBounds() const {
    return QRectF(
        m_modelBounds.left() * m_modelToMmScale,
        m_modelBounds.top() * m_modelToMmScale,
        m_modelBounds.width() * m_modelToMmScale,
        m_modelBounds.height() * m_modelToMmScale
    );
}

QRectF RenderScene::pxBounds(double dpi) const {
    const double mmToPx = dpi / kMmPerInch;
    QRectF mm = mmBounds();
    return QRectF(
        mm.left() * mmToPx,
        mm.top() * mmToPx,
        mm.width() * mmToPx,
        mm.height() * mmToPx
    );
}

void RenderScene::clear() {
    m_prims = RenderPrimitives();
    m_modelBounds = QRectF();
    m_requestedFontFamily.clear();
    m_resolvedFontFamily.clear();
    m_fontSubstituted = false;
    m_fontWarnings.clear();
}

void RenderScene::paint(QPainter* painter) const {
    if (!painter || !painter->isActive()) {
        return;
    }
    
    // Save painter state
    painter->save();
    
    // Set up coordinate system
    // Model coordinates are directly used, with scale applied
    // The caller is responsible for any additional transformations
    
    // Point-valued widths (DrawingStyle::lineWidth, kArrowLineWidth,
    // kBracketLineWidth, and the few hardcoded pen widths below) are stroke
    // widths in real points, NOT model units. The caller (Exporter) has
    // already scaled this painter's CTM by model-unit-to-device-unit before
    // calling paint(), so a raw point value handed straight to QPen would be
    // multiplied by that same scale again, inflating a 0.6pt stroke to
    // several points. ptToModel converts a point value into the painter's
    // current logical (model-unit) space so the CTM's scaling brings it back
    // to the correct absolute device width: points -> device units (via the
    // device's own DPI) -> model units (dividing by the CTM's own scale).
    const double ctmScale = qAbs(painter->worldTransform().m11());
    const double deviceDpi = painter->device()->logicalDpiX();
    const double unfittedCtm = m_modelToMmScale * (deviceDpi / kMmPerInch);
    const double fitScale = (unfittedCtm > 1e-9 && ctmScale > 0.0 && ctmScale < unfittedCtm - 1e-6)
        ? (ctmScale / unfittedCtm)
        : 1.0;
    const double ptToModel = (ctmScale > 1e-9)
        ? ((deviceDpi / kPtsPerInch) / ctmScale) * fitScale
        : 1.0;

    // Paint in the correct order (matching QML layering):
    // 1. Bonds (behind atoms)
    // 2. Rings
    // 3. Atoms
    // 4. Brackets
    // 5. R-group labels
    // 6. S-groups
    // 7. Text annotations
    // 8. Images
    // 9. Reaction arrows
    // 10. Reaction pluses
    // 11. Multitail arrows
    
    paintBonds(painter, ptToModel);
    paintRings(painter, ptToModel);
    paintAtoms(painter, ptToModel);
    paintBrackets(painter, ptToModel);
    paintRGroups(painter);
    paintSGroups(painter, ptToModel);
    paintTexts(painter);
    paintImages(painter, ptToModel);
    paintRxnArrows(painter, ptToModel);
    paintRxnPluses(painter, ptToModel);
    paintMultitailArrows(painter, ptToModel);
    
    // Restore painter state
    painter->restore();
}

QColor RenderScene::primaryStrokeColor() const {
    if (m_drawingStyle.effectiveColorMode() == DrawingStyle::ColorMode::CustomForeground) {
        const QColor custom(m_drawingStyle.customForegroundHex);
        if (custom.isValid()) return custom;
    }
    return m_defaultForegroundColor.isValid() ? m_defaultForegroundColor : QColor(Qt::black);
}

QFont RenderScene::atomFont() const {
    return m_drawingStyle.atomFontBold ? m_boldFont : m_regularFont;
}

const QFontMetricsF& RenderScene::atomFontMetrics() const {
    return m_drawingStyle.atomFontBold ? m_boldFontMetrics : m_regularFontMetrics;
}

void RenderScene::paintAtoms(QPainter* painter, double ptToModel) const {
    if (m_prims.atoms.isEmpty()) return;

    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const DrawingStyle::ColorMode colorMode = m_drawingStyle.effectiveColorMode();
    const QColor fgColor = primaryStrokeColor();
    const QFont aFont = atomFont();
    const QFontMetricsF& aMetrics = atomFontMetrics();

    for (const AtomPrim& atom : m_prims.atoms) {
        if (atom.isSgroup) continue;

        const QPointF pos(atom.x, atom.y);
        const QString visLabel = effectiveAtomLabel(atom, m_drawingStyle);

        if (atom.isRGroup) {
            painter->save();
            const QColor badgeColor = (colorMode == DrawingStyle::ColorMode::CPK)
                ? QColor(QStringLiteral("#7B68EE")) : fgColor;
            painter->setBrush(Qt::white);
            painter->setPen(QPen(badgeColor, lineWidth));
            const double radius = kRGroupCircleRadius * 0.5;
            painter->drawEllipse(pos, radius, radius);
            painter->restore();
        }

        const QColor atomColor = (colorMode == DrawingStyle::ColorMode::CPK)
            ? (atom.isRGroup ? QColor(QStringLiteral("#7B68EE"))
                             : (!atom.color.isEmpty() ? QColor(atom.color) : fgColor))
            : fgColor;

        if (!visLabel.isEmpty()) {
            painter->save();
            painter->setPen(QPen(atomColor, lineWidth));
            drawAtomLabel(painter, aFont, pos, atom, visLabel);
            painter->restore();
        }

        const double halfLabelPt = visLabel.isEmpty() ? 0.0 : measureAtomLabel(atom, visLabel).width() / 2;
        const double superPt = -aMetrics.ascent() / 2;

        if (atom.charge != 0) {
            painter->save();
            painter->setPen(atomColor);
            const QString chargeStr = QString(std::abs(atom.charge), atom.charge > 0 ? '+' : '-');
            drawLabel(painter, aFont, pos, chargeStr, Qt::AlignLeft | Qt::AlignVCenter,
                      QPointF(halfLabelPt, superPt));
            painter->restore();
        }

        if (atom.isotope > 0) {
            painter->save();
            painter->setPen(atomColor);
            drawLabel(painter, aFont, pos, QString::number(atom.isotope), Qt::AlignRight | Qt::AlignVCenter,
                      QPointF(-halfLabelPt, superPt));
            painter->restore();
        }

        if (atom.aam > 0) {
            // Atom-map number, small and beside the atom.
            painter->save();
            painter->setPen((colorMode == DrawingStyle::ColorMode::CPK) ? QColor(QStringLiteral("#B7540A")) : fgColor);
            drawLabel(painter, m_mapFont, pos, QString::number(atom.aam),
                      Qt::AlignHCenter | Qt::AlignVCenter, mapNumberOffsetPt(atom));
            painter->restore();
        }
        paintStereoGroupLabel(painter, atom, colorMode);

        if (atom.radical > 0) {
            painter->save();
            painter->setPen(Qt::NoPen);
            painter->setBrush(atomColor);
            const double dotR = std::max(0.035, 1.5 * ptToModel);
            const double dotY = pos.y() - (aMetrics.height() * 0.5 + 2.0) * ptToModel - dotR;
            if (atom.radical == 102 || atom.radical == 1) {
                painter->drawEllipse(QPointF(pos.x(), dotY), dotR, dotR);
            } else if (atom.radical == 101 || atom.radical == 2) {
                const double sep = dotR * 2.2;
                painter->drawEllipse(QPointF(pos.x() - sep * 0.5, dotY), dotR, dotR);
                painter->drawEllipse(QPointF(pos.x() + sep * 0.5, dotY), dotR, dotR);
            } else {
                const double sep = dotR * 4.0;
                painter->drawEllipse(QPointF(pos.x() - sep * 0.5, dotY), dotR, dotR);
                painter->drawEllipse(QPointF(pos.x() + sep * 0.5, dotY), dotR, dotR);
            }
            painter->restore();
        }
    }
}

QPointF RenderScene::stereoLabelOffsetPt(const AtomPrim& atom) const {
    const QSizeF sz = m_mapFontMetrics.size(Qt::TextSingleLine, atom.stereoLabel);
    const double basePt = std::max(sz.width(), sz.height()) * 0.55 + atomFontMetrics().height() * 0.45 + 2.0;
    QPointF base = mapNumberOffsetPt(atom);
    const double len = std::hypot(base.x(), base.y());
    if (atom.aam > 0 && len > 1e-6) {
        // The map number takes the widest gap. Treat it as one more obstacle and put the
        // stereo group marker into the widest gap that is left, so it touches neither a bond
        // nor the number.
        QList<double> angles = bondAnglesAt(atom);
        angles.append(std::atan2(base.y(), base.x()));
        return widestGapDirection(angles) * basePt;
    }
    if (len > 1e-6) {
        return QPointF(base.x() / len * basePt, base.y() / len * basePt);
    }
    return QPointF(0.0, basePt);
}

void RenderScene::paintStereoGroupLabel(QPainter* painter, const AtomPrim& atom, DrawingStyle::ColorMode colorMode) const {
    if (!m_drawingStyle.showStereoLabels || (atom.stereoType != 2 && atom.stereoType != 3) || atom.stereoLabel.isEmpty()) return;
    painter->save();
    painter->setPen((colorMode == DrawingStyle::ColorMode::CPK) ? QColor(QStringLiteral("#005FB8")) : primaryStrokeColor());
    drawLabel(painter, m_mapFont, QPointF(atom.x, atom.y), atom.stereoLabel,
              Qt::AlignHCenter | Qt::AlignVCenter, stereoLabelOffsetPt(atom));
    painter->restore();
}

QList<double> RenderScene::bondAnglesAt(const AtomPrim& atom) const {
    QList<double> angles;
    for (const BondPrim& bond : m_prims.bonds) {
        const bool begins = bond.begin == atom.id && !bond.beginIsSgroup;
        const bool ends = bond.end == atom.id && !bond.endIsSgroup;
        if (!begins && !ends) continue;
        const AtomId other = begins ? bond.end : bond.begin;
        const bool otherIsSgroup = begins ? bond.endIsSgroup : bond.beginIsSgroup;
        for (const AtomPrim& a : m_prims.atoms) {
            if (a.id == other && a.isSgroup == otherIsSgroup) {
                angles.append(std::atan2(a.y - atom.y, a.x - atom.x));
                break;
            }
        }
    }
    return angles;
}

QPointF RenderScene::mapNumberOffsetPt(const AtomPrim& atom) const {
    // The number goes into the widest gap between the bonds, where it touches neither of them.
    const QPointF dir = widestGapDirection(bondAnglesAt(atom));
    const QSizeF number = m_mapFontMetrics.size(Qt::TextSingleLine, QString::number(atom.aam));
    const double gapPt = 2.0;

    // Half size of what is drawn at the atom itself, on the side the number goes to.
    const QString label = effectiveAtomLabel(atom, m_drawingStyle);
    const QFontMetricsF& aMetrics = atomFontMetrics();
    double halfW = label.isEmpty() ? 0.0 : measureAtomLabel(atom, label).width() / 2;
    double halfH = label.isEmpty() ? 0.0 : aMetrics.ascent() / 2;
    if (atom.charge != 0 && dir.x() > 0.0 && dir.y() < 0.3) {
        halfW += measureText(QString(std::abs(atom.charge), atom.charge > 0 ? '+' : '-'), m_drawingStyle.atomFontBold).width();
        halfH = aMetrics.ascent();
    }
    if (atom.isotope > 0 && dir.x() < 0.0 && dir.y() < 0.3) {
        halfW += measureText(QString::number(atom.isotope), m_drawingStyle.atomFontBold).width();
        halfH = aMetrics.ascent();
    }
    if (atom.radical > 0 && dir.y() < 0.0) halfH = aMetrics.height() / 2 + 6.0;
    if (atom.isRGroup && m_modelToMmScale > 0.0) {
        const double radiusPt = kRGroupCircleRadius * 0.5 * m_modelToMmScale * kPtsPerInch / kMmPerInch;
        halfW = std::max(halfW, radiusPt);
        halfH = std::max(halfH, radiusPt);
    }
    if (halfW <= 0.0 && halfH <= 0.0) {
        return dir * (gapPt + std::abs(dir.x()) * number.width() / 2 + std::abs(dir.y()) * number.height() / 2);
    }
    // Move out until the box of the number clears the box of the label.
    const double alongX = (halfW + number.width() / 2 + gapPt) / std::max(1e-6, std::abs(dir.x()));
    const double alongY = (halfH + m_mapFontMetrics.ascent() / 2 + gapPt) / std::max(1e-6, std::abs(dir.y()));
    return dir * std::min(alongX, alongY);
}

void RenderScene::paintBonds(QPainter* painter, double ptToModel) const {
    if (m_prims.bonds.isEmpty()) return;

    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const double bondLength = m_drawingStyle.bondLength;
    const QColor color = primaryStrokeColor();
    const double padPt = std::max(0.0, m_drawingStyle.marginWidthPt);
    const QFontMetricsF& aMetrics = atomFontMetrics();

    for (const BondPrim& bond : m_prims.bonds) {
        QPointF startPos, endPos;
        QString startLabel, endLabel;
        AtomPrim startAtomPrim, endAtomPrim;
        bool startFound = false, endFound = false;

        for (const AtomPrim& atom : m_prims.atoms) {
            if (atom.id == bond.begin && atom.isSgroup == bond.beginIsSgroup) {
                startPos = QPointF(atom.x, atom.y);
                startLabel = effectiveAtomLabel(atom, m_drawingStyle);
                startAtomPrim = atom;
                startFound = true;
            }
            if (atom.id == bond.end && atom.isSgroup == bond.endIsSgroup) {
                endPos = QPointF(atom.x, atom.y);
                endLabel = effectiveAtomLabel(atom, m_drawingStyle);
                endAtomPrim = atom;
                endFound = true;
            }
        }

        if (!startFound || !endFound) {
            for (const SgroupPrim& sg : m_prims.sgroups) {
                if (!startFound && bond.beginIsSgroup && sg.id == bond.begin) {
                    startPos = QPointF(sg.x, sg.y);
                    startFound = true;
                }
                if (!endFound && bond.endIsSgroup && sg.id == bond.end) {
                    endPos = QPointF(sg.x, sg.y);
                    endFound = true;
                }
            }
        }

        if (!startFound || !endFound) continue;

        const QPointF rawStart = startPos;
        const QPointF d = endPos - startPos;
        auto hidden = [&](const AtomPrim& atomPrim, const QString& label, double dirY) {
            if (label.isEmpty()) return 0.0;
            const double hw = (measureAtomLabel(atomPrim, label).width() / 2 + padPt) * ptToModel;
            double halfHPt = aMetrics.ascent() / 2;
            if (dirY > 0.0 && hasChemicalHydrogenSubscript(atomPrim, label)) {
                const double subBottomPt = (aMetrics.ascent() - aMetrics.descent()) * 0.5
                                         + aMetrics.ascent() * kSubscriptDropFactor;
                halfHPt = std::max(halfHPt, subBottomPt);
            }
            const double hh = (halfHPt + padPt) * ptToModel;
            const double tx = std::abs(d.x()) > 1e-9 ? hw / std::abs(d.x()) : 1e9;
            const double ty = std::abs(d.y()) > 1e-9 ? hh / std::abs(d.y()) : 1e9;
            return std::min(tx, ty);
        };
        const double t0 = hidden(startAtomPrim, startLabel, d.y());
        const double t1 = hidden(endAtomPrim, endLabel, -d.y());
        if (t0 + t1 >= 1.0) continue;
        endPos = startPos + d * (1.0 - t1);
        startPos = startPos + d * t0;

        painter->save();

        if (bond.stereo == 1) {
            const QPointF bd = endPos - startPos;
            const double len = std::hypot(bd.x(), bd.y());
            const double w = std::min(m_drawingStyle.boldWidthPt * ptToModel, 0.4 * len);
            const QPointF n = (len > 1e-9) ? QPointF(bd.y() / len * w, -bd.x() / len * w) : QPointF();
            QPolygonF wedge;
            wedge << startPos << (endPos + n) << (endPos - n);
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawPolygon(wedge);
        } else if (bond.stereo == 6) {
            const QPointF bd = endPos - startPos;
            const double len = std::hypot(bd.x(), bd.y());
            const double maxW = std::min(m_drawingStyle.boldWidthPt * ptToModel, 0.4 * len);
            const double spacingModel = std::max(0.5, m_drawingStyle.hashSpacingPt) * ptToModel;
            const int numHashes = spacingModel > 1e-9
                ? std::clamp(static_cast<int>(std::lround(len / spacingModel)), 2, 200)
                : 6;
            painter->setPen(QPen(color, lineWidth));
            for (int j = 1; j <= numHashes; ++j) {
                const double t = double(j) / numHashes;
                const QPointF c = startPos + bd * t;
                const double hw = t * maxW;
                const QPointF hn = (len > 1e-9) ? QPointF(bd.y() / len * hw, -bd.x() / len * hw) : QPointF();
                painter->drawLine(c + hn, c - hn);
            }
        } else if (bond.stereo == 3 || bond.stereo == 4) {
            const QPointF bd = endPos - startPos;
            const double len = std::hypot(bd.x(), bd.y());
            const int waves = ptToModel > 0.0
                ? std::clamp(static_cast<int>(len / (kWavySpacingPt * ptToModel)), 2, 200) : 2;
            const double amp = kWavyAmplitudePt * ptToModel;
            const QPointF n = (len > 1e-9) ? QPointF(bd.y() / len * amp, -bd.x() / len * amp) : QPointF();
            QPainterPath path(startPos);
            for (int j = 0; j < waves; ++j) {
                path.quadTo(startPos + bd * ((j + 0.5) / waves) + (j % 2 == 0 ? n : -n),
                            startPos + bd * (double(j + 1) / waves));
            }
            painter->setPen(QPen(color, lineWidth));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(path);
        } else {
            QPen pen(color, lineWidth);
            painter->setPen(pen);
            painter->drawLine(startPos, endPos);

            if (bond.type == 2) {
                QPointF offset = computeDoubleBondOffset(startPos, endPos, bondLength);
                if (bond.hasRingCenter) {
                    const QPointF mid = (startPos + endPos) * 0.5;
                    const QPointF toRing(bond.ringCenterX - mid.x(), bond.ringCenterY - mid.y());
                    if (toRing.x() * offset.x() + toRing.y() * offset.y() < 0.0) {
                        offset = -offset;
                    }
                }
                double innerT0 = std::max(t0, kDoubleBondShrink);
                double innerT1 = std::max(t1, kDoubleBondShrink);
                if (innerT0 + innerT1 >= 0.90) {
                    innerT0 = t0;
                    innerT1 = t1;
                }
                painter->drawLine(rawStart + d * innerT0 + offset,
                                  rawStart + d * (1.0 - innerT1) + offset);
            }
            if (bond.type == 3) {
                const QPointF offset1 = computeDoubleBondOffset(startPos, endPos, bondLength);
                const QPointF offset2 = -offset1;
                painter->drawLine(startPos + offset1, endPos + offset1);
                painter->drawLine(startPos + offset2, endPos + offset2);
            }
        }

        painter->restore();
    }
}

QPointF RenderScene::computeDoubleBondOffset(const QPointF& start, const QPointF& end, double bondLength) const {
    QPointF dir = end - start;
    const double length = std::hypot(dir.x(), dir.y());
    if (length < 0.001) return QPointF();
    dir /= length;
    const QPointF perp(-dir.y(), dir.x());
    const double spacingPct = std::clamp(m_drawingStyle.bondSpacingPct, 5.0, 40.0);
    const double refLen = (std::isfinite(bondLength) && bondLength > 0.0) ? bondLength : 1.5;
    return perp * ((spacingPct / 100.0) * refLen);
}

void RenderScene::paintRings(QPainter* painter, double ptToModel) const {
    if (m_prims.rings.isEmpty()) return;

    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const QColor color = primaryStrokeColor();

    for (const RingPrim& ring : m_prims.rings) {
        if (ring.hasBondType4) {
            painter->save();
            painter->setPen(QPen(color, lineWidth));
            painter->setBrush(Qt::NoBrush);
            const double r = ring.radius * 0.65;
            painter->drawEllipse(QPointF(ring.x, ring.y), r, r);
            painter->restore();
        }
    }
}

void RenderScene::paintSGroups(QPainter* painter, double ptToModel) const {
    if (m_prims.sgroups.isEmpty()) return;

    const DrawingStyle::ColorMode colorMode = m_drawingStyle.effectiveColorMode();
    const QColor fg = primaryStrokeColor();
    const QFont aFont = atomFont();

    for (const SgroupPrim& sg : m_prims.sgroups) {
        painter->save();

        QColor bgColor = QColor(200, 200, 200);
        QColor textColor = fg;
        if (colorMode == DrawingStyle::ColorMode::Monochrome) {
            bgColor = Qt::black;
            textColor = Qt::white;
        } else if (colorMode == DrawingStyle::ColorMode::CustomForeground) {
            bgColor = fg;
            textColor = Qt::white;
        }

        painter->setBrush(bgColor);
        painter->setPen(Qt::NoPen);

        const QSizeF labelSize = measureText(sg.label, m_drawingStyle.atomFontBold) * ptToModel;
        const double pillWidth = labelSize.width() + kSgroupPillRadius * 2;
        const double pillHeight = std::max(labelSize.height(), kSgroupPillRadius * 2);

        const QRectF pillRect(
            sg.x - pillWidth / 2,
            sg.y - pillHeight / 2,
            pillWidth,
            pillHeight
        );

        painter->drawRoundedRect(pillRect, kSgroupPillRadius, kSgroupPillRadius);

        painter->setPen(QPen(textColor, 0.5 * ptToModel));
        drawLabel(painter, aFont, QPointF(sg.x, sg.y), sg.label,
                  Qt::AlignHCenter | Qt::AlignVCenter);

        painter->restore();
    }
}

void RenderScene::paintTexts(QPainter* painter) const {
    if (m_prims.texts.isEmpty()) return;

    QImage pointDevice(1, 1, QImage::Format_ARGB32);
    pointDevice.setDotsPerMeterX(qRound(kPtsPerInch / 0.0254));
    pointDevice.setDotsPerMeterY(qRound(kPtsPerInch / 0.0254));

    const DrawingStyle::ColorMode colorMode = m_drawingStyle.effectiveColorMode();
    const QColor fg = primaryStrokeColor();

    for (const TextPrim& text : m_prims.texts) {
        painter->save();

        const QFont font = resolveTextPrimFont(text, m_drawingStyle);
        QColor penColor = fg;
        if (colorMode == DrawingStyle::ColorMode::CPK && !text.color.isEmpty()) {
            const QColor custom(text.color);
            if (custom.isValid()) penColor = custom;
        }
        painter->setPen(penColor);

        const QStringList lines = text.content.split(QLatin1Char('\n'));
        const QFontMetricsF ptFm(font, &pointDevice);
        double maxWidthPt = 0.0;
        for (const QString& line : lines) {
            const double widthPt = std::max(ptFm.horizontalAdvance(line),
                                            ptFm.size(Qt::TextSingleLine, line).width());
            maxWidthPt = std::max(maxWidthPt, widthPt);
        }
        const double lineStepPt = font.pointSizeF() * 1.25;
        Qt::Alignment hAlign = Qt::AlignLeft;
        double alignOffsetXPt = 0.0;
        if (text.align == QLatin1String("center")) {
            hAlign = Qt::AlignHCenter;
            alignOffsetXPt = maxWidthPt * 0.5;
        } else if (text.align == QLatin1String("right")) {
            hAlign = Qt::AlignRight;
            alignOffsetXPt = maxWidthPt;
        }
        for (int i = 0; i < lines.size(); ++i) {
            drawLabel(painter, font, QPointF(text.x, text.y), lines[i],
                      hAlign | Qt::AlignTop, QPointF(alignOffsetXPt, i * lineStepPt));
        }

        painter->restore();
    }
}

void RenderScene::paintImages(QPainter* painter, double ptToModel) const {
    if (m_prims.images.isEmpty()) return;

    for (const ImagePrim& image : m_prims.images) {
        const QRectF targetRect(image.x, image.y, image.w, image.h);
        QByteArray raw = image.bitmap;
        const int commaIdx = raw.indexOf(',');
        if (raw.startsWith("data:image/") && commaIdx >= 0) {
            raw = QByteArray::fromBase64(raw.mid(commaIdx + 1));
        } else if (!raw.isEmpty() && !raw.startsWith("\x89PNG") && !raw.startsWith("\xFF\xD8")) {
            const QByteArray maybeDecoded = QByteArray::fromBase64(raw);
            if (!maybeDecoded.isEmpty()) raw = maybeDecoded;
        }
        QImage decoded;
        if (!raw.isEmpty() && decoded.loadFromData(raw)) {
            painter->drawImage(targetRect, decoded);
        } else {
            painter->save();
            painter->setBrush(QColor(220, 220, 220));
            painter->setPen(QPen(Qt::gray, 0.5 * ptToModel));
            painter->drawRect(targetRect);
            painter->restore();
        }
    }
}

void RenderScene::paintRxnArrows(QPainter* painter, double ptToModel) const {
    if (m_prims.rxnArrows.isEmpty()) return;

    const double headLen = m_drawingStyle.arrowHeadLengthPt * ptToModel;
    const double headHalfW = m_drawingStyle.arrowHeadWidthPt * ptToModel;
    const double eqLen = headLen * 0.8;
    const double eqHalfW = headHalfW * 0.8;
    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const QColor fg = primaryStrokeColor();

    for (const RxnArrowPrim& arrow : m_prims.rxnArrows) {
        const QPointF p1(arrow.p1x, arrow.p1y);
        const QPointF p2(arrow.p2x, arrow.p2y);

        painter->save();
        painter->setPen(QPen(fg, lineWidth));
        painter->setBrush(fg);

        QString mode = arrow.mode;
        if (mode.isEmpty()) {
            switch (m_drawingStyle.arrowHeadStyle) {
                case DrawingStyle::ArrowHeadStyle::Open: mode = QStringLiteral("hollow-triangle"); break;
                case DrawingStyle::ArrowHeadStyle::Angled: mode = QStringLiteral("open-angle"); break;
                case DrawingStyle::ArrowHeadStyle::Filled:
                default: mode = QStringLiteral("filled-triangle"); break;
            }
        }
        const double shaftLen = std::hypot(p2.x() - p1.x(), p2.y() - p1.y());
        const bool curved = mode == QStringLiteral("curved-mechanism") && (arrow.hasCurvature || shaftLen > 1e-9);
        const QPointF ctrl = effectiveCurvedArrowControl(arrow);

        if (curved) {
            QPainterPath shaft(p1);
            shaft.quadTo(ctrl, p2);
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(shaft);
            painter->setBrush(fg);
        } else if (mode == QStringLiteral("curved-mechanism") || mode == QStringLiteral("open-angle")) {
            painter->drawLine(p1, p2);
        } else if (mode == QStringLiteral("hollow-triangle")) {
            const QLineF shaft = shortenedShaft(p1, p2, 0.0, headLen);
            if (!shaft.isNull()) painter->drawLine(shaft);
        } else {
            const QLineF shaft = isEquilibriumMode(mode)
                ? shortenedShaft(p1, p2, headLen * 0.6, headLen * 0.6)
                : shortenedShaft(p1, p2, 0.0, headLen * 0.9);
            if (!shaft.isNull()) painter->drawLine(shaft);
        }

        if (mode == QStringLiteral("curved-mechanism") || mode == QStringLiteral("open-angle")) {
            drawOpenArrowhead(painter, p2, curved ? ctrl : p1, headLen, headHalfW);
        } else if (mode == QStringLiteral("hollow-triangle")) {
            const QPolygonF head = arrowheadPolygon(p2, p1, headLen, headHalfW);
            if (head.size() == 3) {
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(fg, lineWidth));
                painter->drawPolygon(head);
                painter->setBrush(fg);
            }
        } else if (mode == QStringLiteral("equilibrium-FF")) {
            drawArrowhead(painter, p2, p1, eqLen, eqHalfW);
            drawArrowhead(painter, p1, p2, eqLen, eqHalfW);
        } else if (mode == QStringLiteral("equilibrium-FH")) {
            drawArrowhead(painter, p2, p1, headLen, headHalfW);
            drawOpenArrowhead(painter, p1, p2, eqLen, eqHalfW);
        } else {
            drawArrowhead(painter, p2, p1, headLen, headHalfW);
            if (mode == QStringLiteral("retrosynthetic")) {
                const QLineF bar = retroCrossbar(p1, p2, headHalfW * 1.1);
                if (!bar.isNull()) painter->drawLine(bar);
            }
        }

        const QPointF mid = (p1 + p2) / 2;
        auto drawText = [&](const QString& text, bool above) {
            if (text.isEmpty()) return;
            drawLabel(painter, m_regularFont, mid, text, Qt::AlignHCenter | Qt::AlignVCenter,
                      arrowTextOffsetPt(p1, p2, measureText(text), above));
        };
        drawText(arrow.conditionsAbove, true);
        drawText(arrow.conditionsBelow, false);

        painter->restore();
    }
}

void RenderScene::paintRxnPluses(QPainter* painter, double ptToModel) const {
    if (m_prims.rxnPluses.isEmpty()) return;

    const double halfSize = m_drawingStyle.rxnPlusSizePt * ptToModel;
    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const QColor fg = primaryStrokeColor();

    for (const RxnPlusPrim& plus : m_prims.rxnPluses) {
        const QPointF center(plus.x, plus.y);
        painter->save();
        painter->setPen(QPen(fg, lineWidth));
        painter->drawLine(center + QPointF(-halfSize, 0), center + QPointF(halfSize, 0));
        painter->drawLine(center + QPointF(0, -halfSize), center + QPointF(0, halfSize));
        painter->restore();
    }
}

void RenderScene::paintMultitailArrows(QPainter* painter, double ptToModel) const {
    if (m_prims.multitailArrows.isEmpty()) return;

    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const double headLen = m_drawingStyle.arrowHeadLengthPt * ptToModel;
    const double headHalfW = m_drawingStyle.arrowHeadWidthPt * ptToModel;
    const QColor fg = primaryStrokeColor();

    for (const MultitailArrowPrim& arrow : m_prims.multitailArrows) {
        const QPointF spineTop(arrow.headX, arrow.headY);
        const QPointF spineBot(arrow.headX, arrow.headY + arrow.height);

        painter->save();
        painter->setPen(QPen(fg, lineWidth));
        painter->setBrush(fg);

        painter->drawLine(spineTop, spineBot);
        for (const QPointF& tail : arrow.tails) {
            painter->drawLine(tail, QPointF(arrow.headX, tail.y()));
        }

        if (arrow.headOffsetX != 0.0 || arrow.headOffsetY != 0.0) {
            const QPointF headTip(arrow.headX + arrow.headOffsetX, arrow.headY + arrow.headOffsetY);
            painter->drawLine(spineTop, headTip);
            drawArrowhead(painter, headTip, spineTop, headLen, headHalfW);
        }

        painter->restore();
    }
}

void RenderScene::paintBrackets(QPainter* painter, double ptToModel) const {
    if (m_prims.brackets.isEmpty()) return;

    const double lineWidth = m_drawingStyle.lineWidth * ptToModel;
    const double padding = m_drawingStyle.bracketPaddingPt * ptToModel;
    const QColor fg = primaryStrokeColor();

    for (const BracketPrim& bracket : m_prims.brackets) {
        QRectF rect(bracket.minX, bracket.minY, bracket.maxX - bracket.minX, bracket.maxY - bracket.minY);
        rect = rect.marginsAdded(QMarginsF(padding, padding, padding, padding));
        const double arm = bracketLipArm(rect, m_drawingStyle.bracketLipRatio);

        painter->save();
        painter->setPen(QPen(fg, lineWidth));
        painter->setBrush(Qt::NoBrush);

        painter->drawLine(QPointF(rect.left() + arm, rect.top()), QPointF(rect.left(), rect.top()));
        painter->drawLine(QPointF(rect.left(), rect.top()), QPointF(rect.left(), rect.bottom()));
        painter->drawLine(QPointF(rect.left(), rect.bottom()), QPointF(rect.left() + arm, rect.bottom()));

        painter->drawLine(QPointF(rect.right() - arm, rect.top()), QPointF(rect.right(), rect.top()));
        painter->drawLine(QPointF(rect.right(), rect.top()), QPointF(rect.right(), rect.bottom()));
        painter->drawLine(QPointF(rect.right(), rect.bottom()), QPointF(rect.right() - arm, rect.bottom()));

        painter->restore();
    }
}

void RenderScene::paintRGroups(QPainter* painter) const {
    if (m_prims.rgroups.isEmpty()) return;
    const QColor fg = primaryStrokeColor();

    for (const RGroupPrim& rg : m_prims.rgroups) {
        double minX = std::numeric_limits<double>::max();
        double minY = std::numeric_limits<double>::max();
        for (const RGroupMemberPrim& member : rg.members) {
            for (AtomId atomId : member.atomIds) {
                for (const AtomPrim& atom : m_prims.atoms) {
                    if (atom.id == atomId && !atom.isSgroup) {
                        minX = std::min(minX, atom.x);
                        minY = std::min(minY, atom.y);
                    }
                }
            }
        }

        if (!rg.range.isEmpty() && minX != std::numeric_limits<double>::max()) {
            const QString label = QStringLiteral("R") + QString::number(rg.number)
                                + QStringLiteral(" (") + rg.range + QStringLiteral(")");
            painter->save();
            painter->setPen(fg);
            drawLabel(painter, m_regularFont, QPointF(minX, minY), label,
                      Qt::AlignLeft | Qt::AlignBottom, QPointF(0, -m_regularFontMetrics.height()));
            painter->restore();
        }
    }
}

void RenderScene::drawArrowhead(QPainter* painter, const QPointF& tip, const QPointF& from,
                                double headLen, double headHalfW) const {
    const QPolygonF triangle = arrowheadPolygon(tip, from, headLen, headHalfW);
    if (!triangle.isEmpty()) painter->drawPolygon(triangle);
}

void RenderScene::drawLabel(QPainter* painter, const QFont& font, const QPointF& modelPos,
                            const QString& text, Qt::Alignment align,
                            const QPointF& offsetPt) const {
    // Fonts are in points, so draw in device space instead of the scaled, y-flipped model space.
    // If the caller shrunk the CTM below 1:1 physical scale (e.g. PdfExporter fitFactor < 1 on
    // >5080 mm drawings), scale glyph size and point offsets by the same fitScale.
    const double ctmScale = qAbs(painter->worldTransform().m11());
    const double unfittedCtm = m_modelToMmScale * (painter->device()->logicalDpiX() / kMmPerInch);
    const double fitScale = (unfittedCtm > 1e-9 && ctmScale > 0.0 && ctmScale < unfittedCtm - 1e-6)
        ? (ctmScale / unfittedCtm)
        : 1.0;
    const double ptToDevice = painter->device()->logicalDpiY() / kPtsPerInch;
    const QPointF anchor = painter->worldTransform().map(modelPos) + offsetPt * (ptToDevice * fitScale);
    const QFontMetricsF fm(font, painter->device());

    double dx = 0.0;
    if (align & Qt::AlignHCenter) dx -= fm.horizontalAdvance(text) / 2;
    else if (align & Qt::AlignRight) dx -= fm.horizontalAdvance(text);

    double dy = 0.0;
    if (align & Qt::AlignVCenter) dy += (fm.ascent() - fm.descent()) / 2;
    else if (align & Qt::AlignTop) dy += fm.ascent();
    else if (align & Qt::AlignBottom) dy -= fm.descent();

    painter->save();
    painter->resetTransform();
    painter->translate(anchor);
    if (fitScale < 1.0) {
        painter->scale(fitScale, fitScale);
    }
    painter->setFont(font);
    painter->drawText(QPointF(dx, dy), text);
    painter->restore();
}

QSizeF RenderScene::measureText(const QString& text, bool bold) const {
    const QFontMetricsF& metrics = bold ? m_boldFontMetrics : m_regularFontMetrics;
    return metrics.size(Qt::TextSingleLine, text);
}

QSizeF RenderScene::measureAtomLabel(const AtomPrim& atom, const QString& text) const {
    if (!hasChemicalHydrogenSubscript(atom, text)) {
        return measureText(text, m_drawingStyle.atomFontBold);
    }
    const QFont base = atomFont();
    const QFontMetricsF& baseFm = atomFontMetrics();
    QFont subFont = base;
    subFont.setPointSizeF(std::max(4.0, base.pointSizeF() * kSubscriptScale));
    QImage pointDevice(1, 1, QImage::Format_ARGB32);
    pointDevice.setDotsPerMeterX(qRound(kPtsPerInch / 0.0254));
    pointDevice.setDotsPerMeterY(qRound(kPtsPerInch / 0.0254));
    const QFontMetricsF subFm(subFont, &pointDevice);

    double widthPt = 0.0;
    const QList<ChemicalLabelRun> runs = splitChemicalLabelRuns(text);
    for (const ChemicalLabelRun& run : runs) {
        widthPt += run.subscript ? subFm.horizontalAdvance(run.text)
                                 : baseFm.horizontalAdvance(run.text);
    }
    return QSizeF(widthPt, baseFm.height() * (1.0 + kSubscriptDropFactor * 0.6));
}

void RenderScene::drawAtomLabel(QPainter* painter, const QFont& font, const QPointF& modelPos,
                                const AtomPrim& atom, const QString& text) const {
    if (!hasChemicalHydrogenSubscript(atom, text)) {
        drawLabel(painter, font, modelPos, text, Qt::AlignHCenter | Qt::AlignVCenter);
        return;
    }

    const double ctmScale = qAbs(painter->worldTransform().m11());
    const double unfittedCtm = m_modelToMmScale * (painter->device()->logicalDpiX() / kMmPerInch);
    const double fitScale = (unfittedCtm > 1e-9 && ctmScale > 0.0 && ctmScale < unfittedCtm - 1e-6)
        ? (ctmScale / unfittedCtm)
        : 1.0;
    const QPointF anchor = painter->worldTransform().map(modelPos);
    const QFontMetricsF fm(font, painter->device());
    QFont subFont = font;
    subFont.setPointSizeF(std::max(4.0, font.pointSizeF() * kSubscriptScale));
    const QFontMetricsF subFm(subFont, painter->device());

    const QList<ChemicalLabelRun> runs = splitChemicalLabelRuns(text);
    double totalW = 0.0;
    for (const ChemicalLabelRun& run : runs) {
        totalW += run.subscript ? subFm.horizontalAdvance(run.text)
                                : fm.horizontalAdvance(run.text);
    }

    const double baseDy = (fm.ascent() - fm.descent()) * 0.5;
    const double subDy = baseDy + fm.ascent() * kSubscriptDropFactor;

    painter->save();
    painter->resetTransform();
    painter->translate(anchor);
    if (fitScale < 1.0) {
        painter->scale(fitScale, fitScale);
    }
    double curX = -totalW * 0.5;
    for (const ChemicalLabelRun& run : runs) {
        painter->setFont(run.subscript ? subFont : font);
        painter->drawText(QPointF(curX, run.subscript ? subDy : baseDy), run.text);
        curX += run.subscript ? subFm.horizontalAdvance(run.text)
                              : fm.horizontalAdvance(run.text);
    }
    painter->restore();
}
