// src/app/molecule/ReactionAnalysis.cpp
#include "ReactionAnalysis.h"
#include "ElementData.h"
#include "app/IndigoLoad.h"
#include "indigo.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace ReactionAnalysisDetail {

QString signedCharge(int c) {
    return c > 0 ? QStringLiteral("+%1").arg(c) : QString::number(c);
}

QString roleName(int roleCode) {
    if (roleCode == 1) return QStringLiteral("Product");
    if (roleCode == 2) return QStringLiteral("Catalyst");
    return QStringLiteral("Reactant");
}

int roleSortRank(int roleCode) {
    // Order rows: Reactants (0), Catalysts (1), Products (2)
    if (roleCode == 2) return 1;
    if (roleCode == 1) return 2;
    return 0;
}

QString sanitizeSdsLines(const QString& molfile) {
    static const QRegularExpression sdsLine(
        QStringLiteral("^M  SDS.*$\\n?"),
        QRegularExpression::MultilineOption);
    QString out = molfile;
    out.remove(sdsLine);
    return out;
}

QString firstNonEmptyLine(const QString& text) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty()) return trimmed;
    }
    return QString();
}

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

int classifyComponent(const EditableMolecule& mol,
                      const StructureInfo& s,
                      double ax1, double ay1,
                      double adx, double ady,
                      double alenSq, double alen,
                      double catalystPerpThreshold) {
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

    double sx = 0.0, sy = 0.0;
    int n = 0;
    for (AtomId aid : s.atomIds) {
        double px = 0.0, py = 0.0;
        if (mol.atomPos(aid, px, py)) {
            sx += px;
            sy += py;
            ++n;
        }
    }
    const double cx = n > 0 ? sx / n : 0.0;
    const double cy = n > 0 ? sy / n : 0.0;
    if (alenSq > 1e-9) {
        const double t = ((cx - ax1) * adx + (cy - ay1) * ady) / alenSq;
        const double perp = std::abs((cx - ax1) * (-ady) + (cy - ay1) * adx) / alen;
        if (t >= 0.0 && t <= 1.0 && perp > catalystPerpThreshold) return 2;
        if (t < 0.5) return 0;
        return 1;
    }
    return (cx <= ax1) ? 0 : 1;
}

QJsonObject countsToJson(const QMap<QString, int>& counts) {
    QJsonObject obj;
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
        obj.insert(it.key(), it.value());
    }
    return obj;
}

QString formatElementDeltas(const QMap<QString, int>& rCounts, const QMap<QString, int>& pCounts) {
    QSet<QString> allKeys;
    for (auto it = rCounts.constBegin(); it != rCounts.constEnd(); ++it) allKeys.insert(it.key());
    for (auto it = pCounts.constBegin(); it != pCounts.constEnd(); ++it) allKeys.insert(it.key());
    QStringList sorted = allKeys.values();
    std::sort(sorted.begin(), sorted.end());
    QStringList lines;
    for (const QString& el : sorted) {
        const int rc = rCounts.value(el, 0);
        const int pc = pCounts.value(el, 0);
        if (rc != pc) {
            const int diff = pc - rc;
            lines.append(QStringLiteral("%1: %2 \u2192 %3 (%4%5)")
                             .arg(el)
                             .arg(rc)
                             .arg(pc)
                             .arg(diff > 0 ? QStringLiteral("+") : QString())
                             .arg(diff));
        }
    }
    return lines.join(QStringLiteral(", "));
}

} // namespace ReactionAnalysisDetail

QString ReactionAnalysis::formatHillFormula(const QMap<QString, int>& counts) {
    auto appendElem = [](QString& out, const QString& sym, int n) {
        if (n <= 0) return;
        out += sym;
        if (n > 1) out += QString::number(n);
    };

    QString out;
    const bool hasCarbon = counts.value(QStringLiteral("C"), 0) > 0;
    if (hasCarbon) {
        appendElem(out, QStringLiteral("C"), counts.value(QStringLiteral("C"), 0));
        appendElem(out, QStringLiteral("H"), counts.value(QStringLiteral("H"), 0));
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
            if (it.key() == QLatin1String("C") || it.key() == QLatin1String("H")) continue;
            appendElem(out, it.key(), it.value());
        }
    } else {
        for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
            appendElem(out, it.key(), it.value());
        }
    }
    return out;
}

QJsonObject ReactionAnalysisResult::toJson() const {
    QJsonObject obj;
    obj.insert(QStringLiteral("valid"), valid);
    obj.insert(QStringLiteral("error"), error);
    obj.insert(QStringLiteral("balanced"), balanced);
    obj.insert(QStringLiteral("reactantCount"), reactantCount);
    obj.insert(QStringLiteral("productCount"), productCount);
    obj.insert(QStringLiteral("catalystCount"), catalystCount);
    obj.insert(QStringLiteral("reactantFormula"), reactantFormula);
    obj.insert(QStringLiteral("productFormula"), productFormula);
    obj.insert(QStringLiteral("reactantCharge"), reactantCharge);
    obj.insert(QStringLiteral("productCharge"), productCharge);
    obj.insert(QStringLiteral("chargeDelta"), chargeDelta);
    obj.insert(QStringLiteral("missingProduct"), ReactionAnalysisDetail::countsToJson(missingProduct));
    obj.insert(QStringLiteral("missingReactant"), ReactionAnalysisDetail::countsToJson(missingReactant));
    obj.insert(QStringLiteral("missingOnProductSide"), missingOnProductSide);
    obj.insert(QStringLiteral("missingOnReactantSide"), missingOnReactantSide);
    obj.insert(QStringLiteral("summary"), summary);
    obj.insert(QStringLiteral("detail"), detail);

    QJsonObject bboxObj;
    bboxObj.insert(QStringLiteral("left"), reactionBBox.left());
    bboxObj.insert(QStringLiteral("top"), reactionBBox.top());
    bboxObj.insert(QStringLiteral("right"), reactionBBox.right());
    bboxObj.insert(QStringLiteral("bottom"), reactionBBox.bottom());
    bboxObj.insert(QStringLiteral("centerX"), reactionBBox.center().x());
    bboxObj.insert(QStringLiteral("centerY"), reactionBBox.center().y());
    obj.insert(QStringLiteral("bbox"), bboxObj);

    QJsonArray comps;
    for (const ReactionComponentInfo& c : components) {
        QJsonObject co;
        co.insert(QStringLiteral("index"), c.index);
        co.insert(QStringLiteral("roleCode"), c.roleCode);
        co.insert(QStringLiteral("role"), c.role);
        co.insert(QStringLiteral("name"), c.name);
        co.insert(QStringLiteral("formula"), c.formula);
        co.insert(QStringLiteral("mw"), c.mw);
        co.insert(QStringLiteral("netCharge"), c.netCharge);
        co.insert(QStringLiteral("counts"), ReactionAnalysisDetail::countsToJson(c.counts));
        QJsonArray aids;
        for (AtomId aid : c.atomIds) aids.append(aid);
        co.insert(QStringLiteral("atomIds"), aids);
        comps.append(co);
    }
    obj.insert(QStringLiteral("components"), comps);
    return obj;
}

ReactionAnalysisResult ReactionAnalysis::analyze(const EditableMolecule& mol,
                                                 double bondLength,
                                                 const QHash<int, QString>& linkedNamesByStructIdx) {
    ReactionAnalysisResult result;
    if (!mol.isValid() || mol.atomCount() == 0) {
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
    const double adx = ax2 - ax1;
    const double ady = ay2 - ay1;
    const double alenSq = adx * adx + ady * ady;
    const double alen = std::sqrt(alenSq);

    const double safeBL = (std::isfinite(bondLength) && bondLength > 0.0) ? bondLength : 1.5;
    const double effBL = StructureScope::effectiveBondLength(mol, safeBL);
    const double catalystPerpThreshold = 0.4 * effBL;

    const QList<StructureInfo> structs = StructureScope::structures(mol, safeBL);
    if (structs.isEmpty()) {
        result.error = QStringLiteral("No chemical structures on canvas.");
        return result;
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
    result.reactionBBox = QRectF(QPointF(minX, minY), QPointF(maxX, maxY));

    struct TaggedComponent {
        int origIdx = 0;
        ReactionComponentInfo info;
    };
    QList<TaggedComponent> tagged;
    tagged.reserve(structs.size());

    for (int i = 0; i < structs.size(); ++i) {
        const StructureInfo& s = structs[i];
        const int rc = ReactionAnalysisDetail::classifyComponent(
            mol, s, ax1, ay1, adx, ady, alenSq, alen, catalystPerpThreshold);
        if (rc != 2) {
            for (AtomId aid : s.atomIds) {
                if (mol.hasAtomQueryList(aid)) {
                    result.error = QStringLiteral("Cannot check reaction balance on query atom lists, R-groups, or pseudoatoms.");
                    return result;
                }
            }
        }
        TaggedComponent tc;
        tc.origIdx = i;
        tc.info.roleCode = rc;
        tc.info.role = ReactionAnalysisDetail::roleName(rc);
        tc.info.atomIds = s.atomIds;
        tc.info.bbox = s.bbox;
        tagged.append(tc);
    }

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

    {
        ReactionAnalysisDetail::SessionGuard guard;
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

            auto collectAtoms = [&](bool retryAfterDearomatize) -> QString {
                tc.info.counts.clear();
                tc.info.netCharge = 0;
                const int it = indigoIterateAtoms(sub);
                if (it < 0) {
                    return QStringLiteral("Cannot iterate atoms in reaction component.");
                }
                bool needDearom = false;
                QString err;
                int a;
                while ((a = indigoNext(it)) > 0) {
                    if (indigoIsRSite(a) > 0 || indigoIsPseudoatom(a) > 0) {
                        indigoFree(a);
                        if (tc.info.roleCode != 2) {
                            err = QStringLiteral("Cannot check reaction balance on R-groups or pseudoatoms.");
                            break;
                        }
                        continue;
                    }
                    const int z = indigoAtomicNumber(a);
                    if (z <= 0) {
                        indigoFree(a);
                        if (tc.info.roleCode != 2) {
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
                        if (tc.info.roleCode != 2) {
                            indigoFree(a);
                            err = QStringLiteral("Cannot check reaction balance: structure has ambiguous hydrogen count or invalid valence.");
                            break;
                        }
                        tc.info.counts[sym] += 1;
                        int chg = 0;
                        if (indigoGetCharge(a, &chg) > 0) {
                            tc.info.netCharge += chg;
                        }
                        indigoFree(a);
                        continue;
                    }
                    tc.info.counts[sym] += 1;
                    if (implH > 0) {
                        tc.info.counts[QStringLiteral("H")] += implH;
                    }
                    int chg = 0;
                    if (indigoGetCharge(a, &chg) > 0) {
                        tc.info.netCharge += chg;
                    }
                    indigoFree(a);
                }
                indigoFree(it);
                if (needDearom) {
                    return QStringLiteral("__DEAROM__");
                }
                return err;
            };

            QString atomErr = collectAtoms(false);
            if (atomErr == QLatin1String("__DEAROM__")) {
                indigoDearomatize(sub);
                atomErr = collectAtoms(true);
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

    std::sort(tagged.begin(), tagged.end(), [](const TaggedComponent& a, const TaggedComponent& b) {
        const int ra = ReactionAnalysisDetail::roleSortRank(a.info.roleCode);
        const int rb = ReactionAnalysisDetail::roleSortRank(b.info.roleCode);
        if (ra != rb) return ra < rb;
        return a.origIdx < b.origIdx;
    });

    int rSeq = 0, pSeq = 0, cSeq = 0;
    QMap<QString, int> rCounts;
    QMap<QString, int> pCounts;

    for (int i = 0; i < tagged.size(); ++i) {
        ReactionComponentInfo& info = tagged[i].info;
        info.index = i;
        const int origIdx = tagged[i].origIdx;
        const QString linked = ReactionAnalysisDetail::firstNonEmptyLine(linkedNamesByStructIdx.value(origIdx));

        if (info.roleCode == 0) {
            ++rSeq;
            info.name = linked.isEmpty() ? QStringLiteral("Reactant %1").arg(rSeq) : linked;
            ++result.reactantCount;
            result.reactantCharge += info.netCharge;
            for (auto it = info.counts.constBegin(); it != info.counts.constEnd(); ++it) {
                rCounts[it.key()] += it.value();
            }
        } else if (info.roleCode == 1) {
            ++pSeq;
            info.name = linked.isEmpty() ? QStringLiteral("Product %1").arg(pSeq) : linked;
            ++result.productCount;
            result.productCharge += info.netCharge;
            for (auto it = info.counts.constBegin(); it != info.counts.constEnd(); ++it) {
                pCounts[it.key()] += it.value();
            }
        } else {
            ++cSeq;
            info.name = linked.isEmpty() ? QStringLiteral("Catalyst %1").arg(cSeq) : linked;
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

    result.reactantFormula = formatHillFormula(rCounts);
    result.productFormula = formatHillFormula(pCounts);
    result.chargeDelta = result.productCharge - result.reactantCharge;

    QSet<QString> allElements;
    for (auto it = rCounts.constBegin(); it != rCounts.constEnd(); ++it) allElements.insert(it.key());
    for (auto it = pCounts.constBegin(); it != pCounts.constEnd(); ++it) allElements.insert(it.key());

    for (const QString& el : allElements) {
        const int rc = rCounts.value(el, 0);
        const int pc = pCounts.value(el, 0);
        if (rc > pc) result.missingProduct.insert(el, rc - pc);
        else if (pc > rc) result.missingReactant.insert(el, pc - rc);
    }

    result.missingOnProductSide = formatHillFormula(result.missingProduct);
    result.missingOnReactantSide = formatHillFormula(result.missingReactant);
    result.balanced = result.missingProduct.isEmpty() && result.missingReactant.isEmpty() && (result.chargeDelta == 0);
    result.valid = true;

    const QString rChgStr = ReactionAnalysisDetail::signedCharge(result.reactantCharge);
    const QString pChgStr = ReactionAnalysisDetail::signedCharge(result.productCharge);

    if (result.balanced) {
        result.summary = QStringLiteral("Balanced (%1 \u00b7 Charge %2)")
                             .arg(result.reactantFormula, rChgStr);
        result.detail = QStringLiteral("Reactants: %1 (charge %2)\nProducts: %3 (charge %4)\nAll atoms and formal charges are conserved.")
                            .arg(result.reactantFormula, rChgStr, result.productFormula, pChgStr);
    } else {
        QStringList parts;
        if (!result.missingOnProductSide.isEmpty()) {
            parts.append(QStringLiteral("missing on product side: %1").arg(result.missingOnProductSide));
        }
        if (!result.missingOnReactantSide.isEmpty()) {
            parts.append(QStringLiteral("missing on reactant side: %1").arg(result.missingOnReactantSide));
        }
        if (result.chargeDelta != 0) {
            parts.append(QStringLiteral("charge delta: %1 \u2192 %2").arg(rChgStr, pChgStr));
        }
        result.summary = QStringLiteral("Unbalanced (%1)").arg(parts.join(QStringLiteral("; ")));

        QStringList detailLines;
        detailLines.append(QStringLiteral("Reactants: %1 (charge %2)").arg(result.reactantFormula, rChgStr));
        detailLines.append(QStringLiteral("Products: %1 (charge %2)").arg(result.productFormula, pChgStr));
        const QString elemDelta = ReactionAnalysisDetail::formatElementDeltas(rCounts, pCounts);
        if (!elemDelta.isEmpty()) {
            detailLines.append(QStringLiteral("Atom deltas: %1").arg(elemDelta));
        }
        if (!result.missingOnProductSide.isEmpty()) {
            detailLines.append(QStringLiteral("Missing on product side: %1").arg(result.missingOnProductSide));
        }
        if (!result.missingOnReactantSide.isEmpty()) {
            detailLines.append(QStringLiteral("Missing on reactant side: %1").arg(result.missingOnReactantSide));
        }
        if (result.chargeDelta != 0) {
            detailLines.append(QStringLiteral("Charge mismatch: %1 \u2192 %2 (delta %3)")
                                   .arg(rChgStr, pChgStr, ReactionAnalysisDetail::signedCharge(result.chargeDelta)));
        }
        result.detail = detailLines.join(QLatin1Char('\n'));
    }

    return result;
}
