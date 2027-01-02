// src/app/molecule/ReactionAnalysis.cpp
#include "ReactionAnalysis.h"
#include "ReactionAnalysisInternal.h"
#include "ChemicalFormulaText.h"
#include "ElementData.h"
#include "app/IndigoLoad.h"
#include "indigo.h"

#include <QSet>
#include <algorithm>
#include <cmath>

namespace {

struct SessionGuard {
    unsigned long long sid = 0;
    SessionGuard() : sid(indigoAllocSessionId()) {
        indigoSetSessionId(sid);
    }
    ~SessionGuard() {
        indigoReleaseSessionId(sid);
    }
    SessionGuard(const SessionGuard&) = delete;
    SessionGuard& operator=(const SessionGuard&) = delete;
};

struct ArrowGeometry {
    double x1 = 0.0;
    double y1 = 0.0;
    double dx = 0.0;
    double dy = 0.0;
    double lenSq = 0.0;
    double len = 0.0;
    double catalystPerpThreshold = 0.0;
};

int classifyPoint(double cx, double cy, const ArrowGeometry& arrow) {
    if (arrow.lenSq > 1e-9) {
        const double t = ((cx - arrow.x1) * arrow.dx + (cy - arrow.y1) * arrow.dy) / arrow.lenSq;
        const double perp = std::abs((cx - arrow.x1) * (-arrow.dy) + (cy - arrow.y1) * arrow.dx) / arrow.len;
        if (t >= 0.0 && t <= 1.0 && perp > arrow.catalystPerpThreshold) return 2;
        if (t < 0.5) return 0;
        return 1;
    }
    return (cx <= arrow.x1) ? 0 : 1;
}

int classifyComponent(const EditableMolecule& mol,
                      const StructureInfo& s,
                      const ArrowGeometry& arrow) {
    int explicitRole = s.atomIds.isEmpty() ? -1 : mol.atomRxnRole(s.atomIds.first());
    if (explicitRole >= 0 && explicitRole <= 2) {
        for (AtomId aid : s.atomIds) {
            if (mol.atomRxnRole(aid) != explicitRole) {
                explicitRole = -1;
                break;
            }
        }
    }
    if (explicitRole >= 0 && explicitRole <= 2) {
        return explicitRole;
    }

    const QPointF center = StructureScope::visibleAtomCentroid(mol, s.atomIds);
    return classifyPoint(center.x(), center.y(), arrow);
}

double atomListJaccard(const QList<AtomId>& a, const QList<AtomId>& b) {
    if (a.isEmpty() || b.isEmpty()) return 0.0;
    QSet<AtomId> setA(a.begin(), a.end());
    QSet<AtomId> setB(b.begin(), b.end());
    int inter = 0;
    for (AtomId id : setA) {
        if (setB.contains(id)) ++inter;
    }
    const int uni = setA.size() + setB.size() - inter;
    return uni > 0 ? static_cast<double>(inter) / static_cast<double>(uni) : 0.0;
}

QString collectComponentAtoms(int sub, ReactionComponentInfo& info, bool retryAfterDearomatize) {
    info.counts.clear();
    info.netCharge = 0;
    const int it = indigoIterateAtoms(sub);
    if (it < 0) {
        return QStringLiteral("Cannot iterate atoms in reaction component.");
    }
    bool needDearom = false;
    QString err;
    int a = 0;
    while ((a = indigoNext(it)) > 0) {
        if (indigoIsRSite(a) > 0 || indigoIsPseudoatom(a) > 0) {
            indigoFree(a);
            if (info.roleCode != 2) {
                err = QStringLiteral("Cannot check reaction balance on R-groups or pseudoatoms.");
                break;
            }
            continue;
        }
        const int z = indigoAtomicNumber(a);
        if (z <= 0) {
            indigoFree(a);
            if (info.roleCode != 2) {
                err = QStringLiteral("Cannot check reaction balance: structure contains an atom with undefined atomic number.");
                break;
            }
            continue;
        }
        QString sym = ElementData::symbolForNumber(z);
        if (sym.isEmpty()) {
            const char* rawSym = indigoSymbol(a);
            if (rawSym) sym = QString::fromUtf8(rawSym);
        }
        const int implH = indigoCountImplicitHydrogens(a);
        if (implH < 0) {
            if (!retryAfterDearomatize) {
                indigoFree(a);
                needDearom = true;
                break;
            }
            if (info.roleCode != 2) {
                indigoFree(a);
                err = QStringLiteral("Cannot check reaction balance: structure has ambiguous hydrogen count or invalid valence.");
                break;
            }
            info.counts[sym] += 1;
            int chg = 0;
            if (indigoGetCharge(a, &chg) > 0) info.netCharge += chg;
            indigoFree(a);
            continue;
        }
        info.counts[sym] += 1;
        if (implH > 0) info.counts[QStringLiteral("H")] += implH;
        int chg = 0;
        if (indigoGetCharge(a, &chg) > 0) info.netCharge += chg;
        indigoFree(a);
    }
    indigoFree(it);
    if (needDearom) return QStringLiteral("__DEAROM__");
    return err;
}

} // namespace

ReactionAnalysisResult ReactionAnalysis::analyze(const EditableMolecule& mol,
                                                 double bondLength,
                                                 const QHash<int, QString>& linkedNamesByStructIdx) {
    QList<ReactionNameLink> links;
    if (!linkedNamesByStructIdx.isEmpty()) {
        const double safeBL = (std::isfinite(bondLength) && bondLength > 0.0) ? bondLength : 1.5;
        const QList<StructureInfo> legacyStructs = StructureScope::structures(mol, safeBL);
        for (auto it = linkedNamesByStructIdx.constBegin(); it != linkedNamesByStructIdx.constEnd(); ++it) {
            if (it.key() >= 0 && it.key() < legacyStructs.size() && !it.value().trimmed().isEmpty()) {
                links.append({legacyStructs[it.key()].atomIds, it.value()});
            }
        }
    }
    return analyzeWithLinks(mol, bondLength, links);
}

ReactionAnalysisResult ReactionAnalysis::analyzeWithLinks(const EditableMolecule& mol,
                                                          double bondLength,
                                                          const QList<ReactionNameLink>& nameLinks,
                                                          const QSet<TextId>& excludedCaptionTextIds) {
    ReactionAnalysisResult result;
    if (!mol.isValid() || (mol.atomCount() == 0 && mol.textAnnotationIds().isEmpty() && mol.rxnArrowIds().isEmpty())) {
        result.error = QStringLiteral("The canvas is empty.");
        return result;
    }

    QList<RxnArrowId> arrowIds = mol.rxnArrowIds();
    if (arrowIds.isEmpty()) {
        result.error = QStringLiteral("No reaction arrow on canvas. Draw a reaction arrow between reactants and products first.");
        return result;
    }
    std::sort(arrowIds.begin(), arrowIds.end());
    RxnArrowId chosenArrowId = -1;
    int reactionArrowCount = 0;
    for (RxnArrowId aid : arrowIds) {
        if (mol.rxnArrowMode(aid) != QStringLiteral("curved-mechanism")) {
            if (chosenArrowId < 0) chosenArrowId = aid;
            ++reactionArrowCount;
        }
    }
    if (chosenArrowId < 0) {
        result.error = QStringLiteral("No reaction arrow on canvas. Draw a reaction arrow between reactants and products first.");
        return result;
    }
    if (reactionArrowCount > 1) {
        result.error = QStringLiteral("Multiple reaction arrows on canvas. Reaction balance and stoichiometry support a single reaction step at a time.");
        return result;
    }

    double ax1 = 0.0, ay1 = 0.0, ax2 = 0.0, ay2 = 0.0;
    mol.rxnArrowEndpoints(chosenArrowId, ax1, ay1, ax2, ay2);
    const double safeBL = (std::isfinite(bondLength) && bondLength > 0.0) ? bondLength : 1.5;
    const double effBL = StructureScope::effectiveBondLength(mol, safeBL);
    ArrowGeometry arrow;
    arrow.x1 = ax1;
    arrow.y1 = ay1;
    arrow.dx = ax2 - ax1;
    arrow.dy = ay2 - ay1;
    arrow.lenSq = arrow.dx * arrow.dx + arrow.dy * arrow.dy;
    arrow.len = std::sqrt(arrow.lenSq);
    arrow.catalystPerpThreshold = 0.4 * effBL;

    // Classify connected components first so opposite-charge ions are never merged across
    // a reaction arrow or across conflicting explicit atomRxnRole assignments.
    const QList<StructureInfo> rawComps = StructureScope::rawComponents(mol);

    struct TaggedComponent {
        int origIdx = -1;
        int orderKey = 0;
        ReactionComponentInfo info;
    };
    QList<TaggedComponent> formulaTextTagged;
    int nextOrderKey = 0;

    // Identify standalone chemical formula text annotations (excluding linked structure captions)
    // and reaction arrow conditions as chemical components.
    QList<TextId> textIds = mol.textAnnotationIds();
    std::sort(textIds.begin(), textIds.end());
    for (TextId tid : textIds) {
        if (excludedCaptionTextIds.contains(tid)) continue;
        double tx = 0.0, ty = 0.0;
        QString content;
        bool bold = false, italic = false;
        if (!mol.textAnnotationContent(tid, tx, ty, content, bold, italic)) continue;
        const QString trimmed = content.trimmed();
        if (trimmed.isEmpty()) continue;

        const QStringList lines = trimmed.split(QLatin1Char('\n'));
        int maxLineLen = 0;
        for (const QString& ln : lines) {
            maxLineLen = std::max(maxLineLen, static_cast<int>(ln.size()));
        }
        const double approxW = std::max(0.5, 0.35 * effBL * std::min<int>(maxLineLen, 32));
        const double approxH = 0.6 * effBL * std::max<int>(1, static_cast<int>(lines.size()));
        const int rcAnchor = classifyPoint(tx, ty, arrow);
        const int rcMid = classifyPoint(tx + 0.5 * approxW, ty, arrow);
        const int rc = (rcAnchor == 2 || rcMid == 2) ? 2 : rcMid;

        const ChemicalFormulaParser::TextFormulaIdentity singleId =
            ChemicalFormulaParser::identifyTextFormula(trimmed, nullptr, /*strictTextAnnotationMode=*/true);
        if (singleId.valid) {
            TaggedComponent tc;
            tc.origIdx = -1;
            tc.orderKey = 100000 + nextOrderKey++;
            tc.info.roleCode = rc;
            tc.info.role = ReactionAnalysisDetail::roleName(rc);
            tc.info.textId = tid;
            tc.info.name = !singleId.formattedDisplay.isEmpty() ? singleId.formattedDisplay : singleId.rawNormalized;
            tc.info.formula = singleId.hillFormula;
            tc.info.mw = singleId.molecularWeight;
            tc.info.netCharge = singleId.netCharge;
            tc.info.counts = singleId.counts;
            tc.info.bbox = QRectF(tx, ty, approxW, approxH);
            formulaTextTagged.append(tc);
        } else if (rc == 2) {
            const QList<ChemicalFormulaParser::TextFormulaIdentity> condIds =
                ChemicalFormulaParser::extractConditionFormulas(trimmed, nullptr);
            for (const auto& cid : condIds) {
                TaggedComponent tc;
                tc.origIdx = -1;
                tc.orderKey = 100000 + nextOrderKey++;
                tc.info.roleCode = 2;
                tc.info.role = ReactionAnalysisDetail::roleName(2);
                tc.info.textId = -1;
                tc.info.name = !cid.formattedDisplay.isEmpty() ? cid.formattedDisplay : cid.rawNormalized;
                tc.info.formula = cid.hillFormula;
                tc.info.mw = cid.molecularWeight;
                tc.info.netCharge = cid.netCharge;
                tc.info.counts = cid.counts;
                tc.info.bbox = QRectF(tx, ty, approxW, approxH);
                formulaTextTagged.append(tc);
            }
        }
    }

    // Parse chemical formulas from primary reaction arrow conditions above/below as catalysts/reagents.
    {
        const QString condAbove = mol.rxnArrowConditionsAbove(chosenArrowId);
        const QString condBelow = mol.rxnArrowConditionsBelow(chosenArrowId);
        auto appendArrowConditions = [&](const QString& condStr) {
            const QList<ChemicalFormulaParser::TextFormulaIdentity> condIds =
                ChemicalFormulaParser::extractConditionFormulas(condStr, nullptr);
            for (const auto& cid : condIds) {
                TaggedComponent tc;
                tc.origIdx = -1;
                tc.orderKey = 200000 + nextOrderKey++;
                tc.info.roleCode = 2;
                tc.info.role = ReactionAnalysisDetail::roleName(2);
                tc.info.textId = -1;
                tc.info.name = !cid.formattedDisplay.isEmpty() ? cid.formattedDisplay : cid.rawNormalized;
                tc.info.formula = cid.hillFormula;
                tc.info.mw = cid.molecularWeight;
                tc.info.netCharge = cid.netCharge;
                tc.info.counts = cid.counts;
                formulaTextTagged.append(tc);
            }
        };
        appendArrowConditions(condAbove);
        appendArrowConditions(condBelow);
    }

    if (rawComps.isEmpty() && formulaTextTagged.isEmpty()) {
        result.error = QStringLiteral("No chemical structures on canvas.");
        return result;
    }

    QSet<AtomId> roleAtomSets[3];
    for (const StructureInfo& rcInfo : rawComps) {
        const int rc = classifyComponent(mol, rcInfo, arrow);
        if (rc != 2) {
            for (AtomId aid : rcInfo.atomIds) {
                if (mol.hasAtomQueryList(aid)) {
                    result.error = QStringLiteral("Cannot check reaction balance on query atom lists, R-groups, or pseudoatoms.");
                    return result;
                }
            }
        }
        const int bucket = std::clamp(rc, 0, 2);
        for (AtomId aid : rcInfo.atomIds) roleAtomSets[bucket].insert(aid);
    }

    QList<StructureInfo> structs;
    QList<TaggedComponent> tagged;
    for (int rc : {0, 2, 1}) {
        if (roleAtomSets[rc].isEmpty()) continue;
        const QList<StructureInfo> merged = StructureScope::structuresForAtoms(mol, roleAtomSets[rc], safeBL);
        for (const StructureInfo& s : merged) {
            TaggedComponent tc;
            tc.origIdx = structs.size();
            tc.orderKey = tc.origIdx;
            tc.info.roleCode = rc;
            tc.info.role = ReactionAnalysisDetail::roleName(rc);
            tc.info.atomIds = s.atomIds;
            tc.info.bbox = s.bbox;
            structs.append(s);
            tagged.append(tc);
        }
    }

    double minX = std::min(ax1, ax2);
    double maxX = std::max(ax1, ax2);
    double minY = std::min(ay1, ay2);
    double maxY = std::max(ay1, ay2);
    for (const StructureInfo& s : structs) {
        if (!s.atomIds.isEmpty() &&
            std::isfinite(s.bbox.left()) && std::isfinite(s.bbox.right()) &&
            std::isfinite(s.bbox.top()) && std::isfinite(s.bbox.bottom()) &&
            s.bbox.width() >= 0.0 && s.bbox.height() >= 0.0) {
            minX = std::min(minX, s.bbox.left());
            maxX = std::max(maxX, s.bbox.right());
            minY = std::min(minY, s.bbox.top());
            maxY = std::max(maxY, s.bbox.bottom());
        }
    }
    for (const TaggedComponent& ftc : formulaTextTagged) {
        const QRectF& b = ftc.info.bbox;
        if (b.isValid() && std::isfinite(b.left()) && std::isfinite(b.right()) &&
            std::isfinite(b.top()) && std::isfinite(b.bottom())) {
            minX = std::min(minX, b.left());
            maxX = std::max(maxX, b.right());
            minY = std::min(minY, b.top());
            maxY = std::max(maxY, b.bottom());
        }
    }
    result.reactionBBox = QRectF(QPointF(minX, minY), QPointF(maxX, maxY));

    // Pre-extract component molfiles before constructing SessionGuard because
    // StructureScope::structureMolfile calls mol.activateSession(), which would
    // otherwise switch the thread-local Indigo session away from guard.sid.
    QList<QString> sanitizedMolfiles;
    sanitizedMolfiles.reserve(tagged.size());
    for (const TaggedComponent& tc : tagged) {
        const StructureInfo& s = structs[tc.origIdx];
        const StringResult mf = StructureScope::structureMolfile(mol, s.atomIds, false, nullptr, nullptr);
        if (!mf.success) {
            result.error = QStringLiteral("Failed to extract reaction component for analysis.");
            return result;
        }
        sanitizedMolfiles.append(ReactionAnalysisDetail::sanitizeSdsLines(mf.value));
    }

    if (!tagged.isEmpty()) {
        SessionGuard guard;
        for (int ti = 0; ti < tagged.size(); ++ti) {
            TaggedComponent& tc = tagged[ti];
            const QByteArray utf8 = sanitizedMolfiles[ti].toUtf8();
            int sub = loadMoleculeTolerant(utf8.constData());
            if (sub < 0) {
                result.error = QStringLiteral("Failed to parse reaction component: %1")
                                   .arg(QString::fromUtf8(indigoGetLastError()));
                return result;
            }

            // Expand abbreviations/pseudoatoms (e.g. Ph, Boc, Ac, OTs) unconditionally so they
            // contribute their real atoms, formula, and molecular weight.
            indigoExpandAbbreviations(sub);

            QString atomErr = collectComponentAtoms(sub, tc.info, false);
            if (atomErr == QLatin1String("__DEAROM__")) {
                indigoDearomatize(sub);
                atomErr = collectComponentAtoms(sub, tc.info, true);
            }
            if (!atomErr.isEmpty()) {
                indigoFree(sub);
                result.error = atomErr;
                return result;
            }

            const double mwVal = indigoMolecularWeight(sub);
            tc.info.mw = (!std::isfinite(mwVal) || mwVal < 0.0) ? 0.0 : mwVal;
            tc.info.formula = formatHillFormula(tc.info.counts);
            indigoFree(sub);
        }
    }

    for (const TaggedComponent& ftc : formulaTextTagged) {
        tagged.append(ftc);
    }

    std::sort(tagged.begin(), tagged.end(), [](const TaggedComponent& a, const TaggedComponent& b) {
        const int ra = ReactionAnalysisDetail::roleSortRank(a.info.roleCode);
        const int rb = ReactionAnalysisDetail::roleSortRank(b.info.roleCode);
        if (ra != rb) return ra < rb;
        return a.orderKey < b.orderKey;
    });

    int rSeq = 0, pSeq = 0, cSeq = 0;
    QMap<QString, int> rCounts;
    QMap<QString, int> pCounts;

    for (int i = 0; i < tagged.size(); ++i) {
        ReactionComponentInfo& info = tagged[i].info;
        info.index = i;
        QString linked;
        if (!info.atomIds.isEmpty()) {
            double bestScore = 0.0;
            QString bestLinked;
            for (const ReactionNameLink& nl : nameLinks) {
                const double score = atomListJaccard(nl.atomIds, info.atomIds);
                if (score >= 0.5 && score > bestScore) {
                    bestScore = score;
                    bestLinked = nl.name;
                }
            }
            linked = ReactionAnalysisDetail::firstNonEmptyLine(bestLinked);
        }

        if (info.roleCode == 0) {
            ++rSeq;
            if (info.name.isEmpty()) {
                info.name = linked.isEmpty() ? QStringLiteral("Reactant %1").arg(rSeq) : linked;
            }
            ++result.reactantCount;
            result.reactantCharge += info.netCharge;
            for (auto it = info.counts.constBegin(); it != info.counts.constEnd(); ++it) {
                rCounts[it.key()] += it.value();
            }
        } else if (info.roleCode == 1) {
            ++pSeq;
            if (info.name.isEmpty()) {
                info.name = linked.isEmpty() ? QStringLiteral("Product %1").arg(pSeq) : linked;
            }
            ++result.productCount;
            result.productCharge += info.netCharge;
            for (auto it = info.counts.constBegin(); it != info.counts.constEnd(); ++it) {
                pCounts[it.key()] += it.value();
            }
        } else {
            ++cSeq;
            if (info.name.isEmpty()) {
                info.name = linked.isEmpty() ? QStringLiteral("Catalyst %1").arg(cSeq) : linked;
            }
            ++result.catalystCount;
        }
        result.components.append(info);
    }

    if (result.reactantCount == 0) {
        result.error = QStringLiteral("No reactant structures found before the reaction arrow.");
        return result;
    }
    if (result.productCount == 0) {
        result.error = QStringLiteral("No product structures found after the reaction arrow.");
        return result;
    }

    ReactionAnalysisDetail::populateBalanceSummary(result, rCounts, pCounts);
    return result;
}
