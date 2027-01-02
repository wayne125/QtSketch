// src/app/molecule/DocumentStateFormulaText.cpp
#include "DocumentState.h"
#include "DocumentStateFormulaInternal.h"
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"
#include "TemplateLibrary.h"
#include "indigo.h"

#include <QHash>
#include <algorithm>
#include <cmath>
#include <vector>

namespace DocumentStateFormulaDetail {

TemplateGeom inspectMolfileGeometry(const QString& molfile, int attachIdx) {
    TemplateGeom g;
    ChemicalFormulaParser::detail::ScratchIndigoSession sess;
    const int m = indigoLoadMoleculeFromString(molfile.toUtf8().constData());
    if (m < 0 || indigoCountAtoms(m) <= 0) {
        if (m >= 0) indigoFree(m);
        return g;
    }

    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
    bool any = false;
    bool haveAttach = false;
    const int aIt = indigoIterateAtoms(m);
    if (aIt >= 0) {
        for (int a = indigoNext(aIt); a > 0; a = indigoNext(aIt)) {
            if (const float* xyz = indigoXYZ(a)) {
                if (!any) { minX = maxX = xyz[0]; minY = maxY = xyz[1]; any = true; }
                else {
                    minX = std::min<double>(minX, xyz[0]); maxX = std::max<double>(maxX, xyz[0]);
                    minY = std::min<double>(minY, xyz[1]); maxY = std::max<double>(maxY, xyz[1]);
                }
                if (indigoIndex(a) == attachIdx) {
                    g.attachX = xyz[0]; g.attachY = xyz[1]; haveAttach = true;
                }
            }
            indigoFree(a);
        }
        indigoFree(aIt);
    }

    std::vector<double> lengths;
    double sumX = 0.0, sumY = 0.0;
    bool anyAttachNbr = false;
    const int bIt = indigoIterateBonds(m);
    if (bIt >= 0) {
        for (int b = indigoNext(bIt); b > 0; b = indigoNext(bIt)) {
            const int s = indigoSource(b), d = indigoDestination(b);
            double sx = 0.0, sy = 0.0, dx = 0.0, dy = 0.0;
            bool haveS = false, haveD = false;
            if (s >= 0) { if (const float* sxyz = indigoXYZ(s)) { sx = sxyz[0]; sy = sxyz[1]; haveS = true; } }
            if (d >= 0) { if (const float* dxyz = indigoXYZ(d)) { dx = dxyz[0]; dy = dxyz[1]; haveD = true; } }
            if (haveS && haveD) {
                const double len = std::hypot(dx - sx, dy - sy);
                if (std::isfinite(len) && len > 1e-4) lengths.push_back(len);
                if (haveAttach) {
                    if (indigoIndex(s) == attachIdx) {
                        const double ang = std::atan2(dy - sy, dx - sx);
                        sumX += std::cos(ang); sumY += std::sin(ang); anyAttachNbr = true;
                    } else if (indigoIndex(d) == attachIdx) {
                        const double ang = std::atan2(sy - dy, sx - dx);
                        sumX += std::cos(ang); sumY += std::sin(ang); anyAttachNbr = true;
                    }
                }
            }
            if (s >= 0) indigoFree(s);
            if (d >= 0) indigoFree(d);
            indigoFree(b);
        }
        indigoFree(bIt);
    }
    indigoFree(m);

    if (!lengths.empty()) {
        std::sort(lengths.begin(), lengths.end());
        g.medianBondLen = lengths[lengths.size() / 2];
    }
    g.centerX = 0.5 * (minX + maxX);
    g.centerY = 0.5 * (minY + maxY);
    if (!haveAttach) { g.attachX = g.centerX; g.attachY = g.centerY; }
    if (anyAttachNbr && std::hypot(sumX, sumY) > 1e-6) {
        g.bulkAngle = std::atan2(sumY, sumX);
    }
    g.valid = any;
    return g;
}

bool canReconnectIncidentLinks(const TargetInspect& tInfo,
                               const ChemicalFormulaParser::FormulaResolution& res,
                               QString* errorOut) {
    if (!tInfo.found || tInfo.links.size() < 2) return true;
    auto slotFor = [&](int idx) -> int {
        if (res.kind == ChemicalFormulaParser::FormulaKind::SingleAtom) return 0;
        const QList<int>& att = res.group.attachAtomIndices;
        if (att.isEmpty()) return 0;
        return (idx < att.size()) ? att[idx] : att.first();
    };
    for (int i = 0; i < tInfo.links.size(); ++i) {
        const AtomId ni = tInfo.links[i].neighborId;
        if (ni < 0) continue;
        const int si = slotFor(i);
        for (int j = i + 1; j < tInfo.links.size(); ++j) {
            if (tInfo.links[j].neighborId == ni && slotFor(j) == si) {
                if (errorOut) {
                    *errorOut = QStringLiteral("Replacement collapses multiple external bonds onto the same atom pair.");
                }
                return false;
            }
        }
    }
    return true;
}

} // namespace DocumentStateFormulaDetail

QVariantMap DocumentState::previewTypedFormula(const TemplateLibrary& lib,
                                               int targetId,
                                               const QString& rawFormula) const {
    const auto tInfo = DocumentStateFormulaDetail::inspectTarget(m_molecule, targetId);
    if (targetId >= 0 && !tInfo.found) {
        return QVariantMap{
            {QStringLiteral("valid"), false},
            {QStringLiteral("summary"), QString()},
            {QStringLiteral("formula"), QString()},
            {QStringLiteral("mw"), 0.0},
            {QStringLiteral("displayLabel"), QString()},
            {QStringLiteral("canContract"), false},
            {QStringLiteral("error"), QStringLiteral("Target atom or group no longer exists.")},
            {QStringLiteral("kind"), QStringLiteral("invalid")}
        };
    }
    const ChemicalFormulaParser::FormulaResolution res = tInfo.found
        ? ChemicalFormulaParser::resolveForTarget(rawFormula, tInfo.ctx, &lib)
        : ChemicalFormulaParser::resolveStandalone(rawFormula, &lib);

    QVariantMap out;
    bool valid2D = res.isValid();
    QString err2D = res.error;
    if (tInfo.found && valid2D) {
        QString collapseErr;
        if (!DocumentStateFormulaDetail::canReconnectIncidentLinks(tInfo, res, &collapseErr)) {
            valid2D = false;
            err2D = collapseErr;
        }
    }
    out[QStringLiteral("valid")] = valid2D;
    out[QStringLiteral("summary")] = valid2D ? res.summaryLabel : QString();
    out[QStringLiteral("formula")] = valid2D ? res.molecularFormula : QString();
    out[QStringLiteral("mw")] = valid2D ? res.molecularWeight : 0.0;
    out[QStringLiteral("summary2D")] = valid2D ? res.summaryLabel : QString();
    out[QStringLiteral("formula2D")] = valid2D ? res.molecularFormula : QString();
    out[QStringLiteral("mw2D")] = valid2D ? res.molecularWeight : 0.0;
    out[QStringLiteral("textSummary")] = QString();
    out[QStringLiteral("textFormula")] = QString();
    out[QStringLiteral("textMw")] = 0.0;
    out[QStringLiteral("displayLabel")] = valid2D ? res.group.displayLabel : QString();
    out[QStringLiteral("canContract")] = (valid2D && res.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup);
    out[QStringLiteral("canPlace2D")] = valid2D;
    out[QStringLiteral("canPlaceText")] = false;
    out[QStringLiteral("preferText")] = false;
    out[QStringLiteral("formattedDisplay")] = QString();
    out[QStringLiteral("error")] = err2D;
    if (!valid2D) {
        out[QStringLiteral("kind")] = QStringLiteral("invalid");
    } else if (res.kind == ChemicalFormulaParser::FormulaKind::SingleAtom) {
        out[QStringLiteral("kind")] = QStringLiteral("atom");
    } else if (res.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup) {
        out[QStringLiteral("kind")] = QStringLiteral("group");
    } else if (res.kind == ChemicalFormulaParser::FormulaKind::StandaloneMolecule) {
        out[QStringLiteral("kind")] = QStringLiteral("molecule");
    } else {
        out[QStringLiteral("kind")] = QStringLiteral("invalid");
    }

    if (!tInfo.found) {
        const ChemicalFormulaParser::TextFormulaIdentity textId =
            ChemicalFormulaParser::identifyTextFormula(rawFormula, &lib, /*strictTextAnnotationMode=*/false);
        if (textId.valid) {
            const QString textSummary = !textId.title.isEmpty()
                ? QStringLiteral("%1 (%2)").arg(textId.title, textId.formattedDisplay)
                : QStringLiteral("Formula: %1 (%2)").arg(textId.formattedDisplay, textId.hillFormula);
            out[QStringLiteral("canPlaceText")] = true;
            out[QStringLiteral("formattedDisplay")] = textId.formattedDisplay;
            out[QStringLiteral("preferText")] = (!valid2D || textId.preferTextMode);
            out[QStringLiteral("textSummary")] = textSummary;
            out[QStringLiteral("textFormula")] = textId.hillFormula;
            out[QStringLiteral("textMw")] = textId.molecularWeight;
            if (!valid2D) {
                out[QStringLiteral("valid")] = true;
                out[QStringLiteral("formula")] = textId.hillFormula;
                out[QStringLiteral("mw")] = textId.molecularWeight;
                out[QStringLiteral("displayLabel")] = textId.formattedDisplay;
                out[QStringLiteral("summary")] = textSummary;
                out[QStringLiteral("kind")] = QStringLiteral("formula_text");
                out[QStringLiteral("error")] = QString();
            }
        }
    }
    return out;
}

QVariantList DocumentState::suggestTypedFormulas(const TemplateLibrary& lib,
                                                 int targetId,
                                                 const QString& prefix) const {
    const auto tInfo = DocumentStateFormulaDetail::inspectTarget(m_molecule, targetId);
    const auto items = ChemicalFormulaParser::suggest(prefix, tInfo.ctx, &lib, 7);
    QVariantList out;
    out.reserve(items.size());
    for (const auto& s : items) {
        out.append(QVariantMap{
            {QStringLiteral("token"), s.token},
            {QStringLiteral("title"), s.title},
            {QStringLiteral("category"), s.category}
        });
    }
    return out;
}

QVariantMap DocumentState::identifyFormulaText(const TemplateLibrary& lib,
                                               const QString& rawText,
                                               bool strictTextAnnotation) const {
    const QString trimmed = rawText.trimmed();
    if (trimmed.isEmpty()) {
        return QVariantMap{{QStringLiteral("valid"), false}};
    }

    static QHash<QString, QVariantMap> s_cache;
    const QString cacheKey = QStringLiteral("%1:%2:%3")
                                 .arg(strictTextAnnotation ? QLatin1Char('S') : QLatin1Char('L'))
                                 .arg(lib.reloadEpoch())
                                 .arg(trimmed);
    const auto it = s_cache.constFind(cacheKey);
    if (it != s_cache.constEnd()) return it.value();

    const ChemicalFormulaParser::TextFormulaIdentity id =
        ChemicalFormulaParser::identifyTextFormula(trimmed, &lib, strictTextAnnotation);

    QVariantMap out;
    out[QStringLiteral("valid")] = id.valid;
    if (id.valid) {
        out[QStringLiteral("rawNormalized")] = id.rawNormalized;
        out[QStringLiteral("formattedDisplay")] = id.formattedDisplay;
        out[QStringLiteral("hillFormula")] = id.hillFormula;
        out[QStringLiteral("title")] = id.title;
        out[QStringLiteral("netCharge")] = id.netCharge;
        out[QStringLiteral("totalAtoms")] = id.totalAtoms;
        out[QStringLiteral("heavyAtoms")] = id.heavyAtoms;
        out[QStringLiteral("mw")] = id.molecularWeight;
        out[QStringLiteral("exactMass")] = id.monoisotopicMass;
        out[QStringLiteral("canExpand2D")] = id.canExpand2D;
        out[QStringLiteral("preferText")] = id.preferTextMode;
    }

    if (s_cache.size() >= 512) s_cache.clear();
    s_cache.insert(cacheKey, out);
    return out;
}

TextId DocumentState::applyTypedFormulaAsText(const TemplateLibrary& lib,
                                              const QString& rawFormula,
                                              double cx,
                                              double cy,
                                              bool autoFormat,
                                              QString* errorOut) {
    if (!std::isfinite(cx) || !std::isfinite(cy)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid placement coordinates.");
        return -1;
    }
    const ChemicalFormulaParser::TextFormulaIdentity id =
        ChemicalFormulaParser::identifyTextFormula(rawFormula, &lib, /*strictTextAnnotationMode=*/false);
    if (!id.valid) {
        if (errorOut) *errorOut = QStringLiteral("Unrecognized chemical formula: \"%1\".").arg(rawFormula.trimmed());
        return -1;
    }
    TextAnnotation ann;
    ann.x = std::clamp(cx, kPlaceMinX, kPlaceMaxX);
    ann.y = std::clamp(cy, kPlaceMinY, kPlaceMaxY);
    ann.content = (autoFormat && !id.formattedDisplay.isEmpty()) ? id.formattedDisplay : id.rawNormalized;
    ann.bold = m_drawingStyle.captionFontBold;
    return addText(ann);
}

bool DocumentState::expandFormulaTextTo2D(const TemplateLibrary& lib,
                                          TextId textId,
                                          QString* errorOut) {
    using namespace DocumentStateFormulaDetail;
    commitPendingLiveTransform();

    TextAnnotation oldAnn;
    if (!m_molecule.textAnnotation(textId, oldAnn)) {
        if (errorOut) *errorOut = QStringLiteral("Text annotation no longer exists.");
        return false;
    }
    const ChemicalFormulaParser::TextFormulaIdentity id =
        ChemicalFormulaParser::identifyTextFormula(oldAnn.content, &lib, /*strictTextAnnotationMode=*/false);
    if (!id.valid || !id.canExpand2D) {
        if (errorOut) *errorOut = QStringLiteral("No 2D structure expansion available for \"%1\".").arg(oldAnn.content);
        return false;
    }

    QString molfile;
    bool isSingleAtom = false;
    ChemicalFormulaParser::SingleAtomSpec singleSpec;

    if (!id.smiles2D.isEmpty()) {
        ChemicalFormulaParser::detail::SynthesizedGroup syn;
        if (ChemicalFormulaParser::detail::synthesizeGroupMolfile(
                id.smiles2D, {}, id.rawNormalized, false, {}, syn)) {
            molfile = syn.molfile;
        }
    }
    if (molfile.isEmpty()) {
        const ChemicalFormulaParser::FormulaResolution res =
            ChemicalFormulaParser::resolveStandalone(id.rawNormalized, &lib);
        if (res.kind == ChemicalFormulaParser::FormulaKind::SingleAtom) {
            if (ChemicalFormulaParser::detail::resolveExactSingleAtomFromComposition(
                    id.rawNormalized, id.counts, id.netCharge, singleSpec)) {
                isSingleAtom = true;
            }
        } else if (res.kind == ChemicalFormulaParser::FormulaKind::StandaloneMolecule) {
            molfile = res.group.molfile;
        }
    }

    if (!isSingleAtom && molfile.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Could not synthesize 2D structure for \"%1\".").arg(oldAnn.content);
        return false;
    }

    EditableMolecule& mol = m_molecule;
    const double docBondLen = m_drawingStyle.bondLength;
    const double destX = std::clamp(oldAnn.x, kPlaceMinX, kPlaceMaxX);
    const double destY = std::clamp(oldAnn.y, kPlaceMinY, kPlaceMaxY);

    if (isSingleAtom) {
        EditableMolecule::PendingSnapshotTransaction snapTx(mol);
        auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
        EditCommand cmd;
        cmd.execute = [this, &mol, textId, singleSpec, destX, destY]() {
            mol.removeTextAnnotation(textId);
            const AtomId aid = mol.addAtom(singleSpec.symbol, destX, destY);
            if (aid >= 0) {
                mol.setAtomCharge(aid, singleSpec.charge);
                mol.setAtomIsotope(aid, singleSpec.isotope);
                mol.setAtomRadical(aid, singleSpec.radical);
                mol.setAtomExplicitValence(aid, singleSpec.explicitValence);
                m_selection.clear();
                m_selection.atoms.insert(aid);
            }
        };
        cmd.invert = [&mol, before]() { mol.restore(*before); };
        snapTx.commit();
        executeCommand(std::move(cmd));
        return true;
    }

    const TemplateGeom geom = inspectMolfileGeometry(molfile, 0);
    if (!geom.valid) {
        if (errorOut) *errorOut = QStringLiteral("Invalid 2D geometry for \"%1\".").arg(oldAnn.content);
        return false;
    }
    const double scale = (geom.medianBondLen > 1e-4) ? (docBondLen / geom.medianBondLen) : 1.0;
    const double refX = geom.centerX;
    const double refY = geom.centerY;

    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    EditCommand cmd;
    cmd.execute = [this, &mol, textId, molfile, refX, refY, destX, destY, scale]() {
        mol.removeTextAnnotation(textId);
        const EditableMolecule::InsertResult ins = mol.insertStructure(
            molfile,
            [refX, refY, destX, destY, scale](double x, double y) {
                return QPointF((x - refX) * scale + destX, (y - refY) * scale + destY);
            });
        m_selection.clear();
        for (AtomId aid : ins.createdAtoms) m_selection.atoms.insert(aid);
        for (BondId bid : ins.createdBonds) m_selection.bonds.insert(bid);
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    snapTx.commit();
    executeCommand(std::move(cmd));
    return true;
}
