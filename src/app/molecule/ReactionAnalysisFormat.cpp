// src/app/molecule/ReactionAnalysisFormat.cpp
#include "ReactionAnalysisInternal.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>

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

void populateBalanceSummary(ReactionAnalysisResult& result,
                            const QMap<QString, int>& rCounts,
                            const QMap<QString, int>& pCounts) {
    result.reactantFormula = ReactionAnalysis::formatHillFormula(rCounts);
    result.productFormula = ReactionAnalysis::formatHillFormula(pCounts);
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

    result.missingOnProductSide = ReactionAnalysis::formatHillFormula(result.missingProduct);
    result.missingOnReactantSide = ReactionAnalysis::formatHillFormula(result.missingReactant);
    result.balanced = result.missingProduct.isEmpty() && result.missingReactant.isEmpty() && (result.chargeDelta == 0);
    result.valid = true;

    const QString rChgStr = signedCharge(result.reactantCharge);
    const QString pChgStr = signedCharge(result.productCharge);

    if (result.balanced) {
        result.summary = QStringLiteral("Balanced (%1 \u00b7 Charge %2)")
                             .arg(result.reactantFormula, rChgStr);
        result.detail = QStringLiteral("Reactants: %1 (charge %2)\nProducts: %3 (charge %4)\nAll atoms and formal charges are conserved.")
                            .arg(result.reactantFormula, rChgStr, result.productFormula, pChgStr);
        return;
    }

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
    const QString elemDelta = formatElementDeltas(rCounts, pCounts);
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
                               .arg(rChgStr, pChgStr, signedCharge(result.chargeDelta)));
    }
    result.detail = detailLines.join(QLatin1Char('\n'));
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
        if (c.textId >= 0) {
            co.insert(QStringLiteral("textId"), c.textId);
        }
        comps.append(co);
    }
    obj.insert(QStringLiteral("components"), comps);
    return obj;
}
