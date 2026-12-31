// src/app/molecule/DocumentStateFormula.cpp
#include "DocumentState.h"
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"
#include "TemplateLibrary.h"
#include "BondAngleSuggester.h"
#include "PlacementCleanup.h"
#include "indigo.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace {

constexpr double kFormulaMinCoord = -500.0;
constexpr double kFormulaMaxCoord = 500.0;

struct IncidentLink {
    AtomId neighborId = -1;
    int order = 1;
    EditableMolecule::Direction stereo = EditableMolecule::Direction::None;
    bool neighborWasSource = false;
};

struct TargetInspect {
    bool found = false;
    bool isSGroup = false;
    QList<AtomId> doomedAtoms;
    QList<IncidentLink> links;
    double anchorX = 0.0;
    double anchorY = 0.0;
    ChemicalFormulaParser::FormulaContext ctx;
};

TargetInspect inspectTarget(const EditableMolecule& mol, int targetId) {
    TargetInspect info;
    if (targetId < 0) return info;

    if (mol.atomIds().contains(targetId)) {
        info.found = true;
        info.doomedAtoms.append(targetId);
        mol.atomPos(targetId, info.anchorX, info.anchorY);
        for (BondId bid : mol.bondIds()) {
            AtomId a = -1, b = -1;
            if (!mol.bondEndpoints(bid, a, b)) continue;
            if (a != targetId && b != targetId) continue;
            const int ord = mol.bondOrder(bid);
            const EditableMolecule::Direction st = mol.bondStereoDirectionEnum(bid);
            IncidentLink lnk;
            lnk.neighborId = (a == targetId) ? b : a;
            lnk.order = ord;
            lnk.stereo = st;
            lnk.neighborWasSource = (b == targetId);
            info.links.append(lnk);
            info.ctx.incidentBondOrders.append(ord);
            info.ctx.incomingBondOrderSum += ord;
        }
        info.ctx.incomingBondCount = info.links.size();
        return info;
    }

    if (mol.sgroupIds().contains(targetId)) {
        const QList<AtomId> members = mol.sgroupMemberAtomIds(targetId);
        if (members.isEmpty()) return info;
        info.found = true;
        info.isSGroup = true;
        info.doomedAtoms = members;
        const QSet<AtomId> memberSet(members.cbegin(), members.cend());

        AtomId primaryInternalAttach = -1;
        for (BondId bid : mol.bondIds()) {
            AtomId a = -1, b = -1;
            if (!mol.bondEndpoints(bid, a, b)) continue;
            const bool aIn = memberSet.contains(a);
            const bool bIn = memberSet.contains(b);
            if (aIn == bIn) continue;
            const int ord = mol.bondOrder(bid);
            const EditableMolecule::Direction st = mol.bondStereoDirectionEnum(bid);
            IncidentLink lnk;
            lnk.neighborId = aIn ? b : a;
            lnk.order = ord;
            lnk.stereo = st;
            lnk.neighborWasSource = !aIn;
            info.links.append(lnk);
            info.ctx.incidentBondOrders.append(ord);
            info.ctx.incomingBondOrderSum += ord;
            if (primaryInternalAttach < 0) primaryInternalAttach = aIn ? a : b;
        }
        info.ctx.incomingBondCount = info.links.size();

        if (primaryInternalAttach >= 0 && mol.atomPos(primaryInternalAttach, info.anchorX, info.anchorY)) {
            return info;
        }
        double sx = 0.0, sy = 0.0;
        int cnt = 0;
        for (AtomId aid : members) {
            double x = 0.0, y = 0.0;
            if (mol.atomPos(aid, x, y)) { sx += x; sy += y; ++cnt; }
        }
        if (cnt > 0) { info.anchorX = sx / cnt; info.anchorY = sy / cnt; }
    }
    return info;
}

struct TemplateGeom {
    bool valid = false;
    double attachX = 0.0;
    double attachY = 0.0;
    double centerX = 0.0;
    double centerY = 0.0;
    double medianBondLen = 1.5;
    std::optional<double> bulkAngle;
};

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
            const float* xyz = indigoXYZ(a);
            if (xyz) {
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
            const float* sxyz = (s >= 0) ? indigoXYZ(s) : nullptr;
            const float* dxyz = (d >= 0) ? indigoXYZ(d) : nullptr;
            if (sxyz && dxyz) {
                const double len = std::hypot(dxyz[0] - sxyz[0], dxyz[1] - sxyz[1]);
                if (std::isfinite(len) && len > 1e-4) lengths.push_back(len);
                if (haveAttach) {
                    if (indigoIndex(s) == attachIdx) {
                        const double ang = std::atan2(dxyz[1] - sxyz[1], dxyz[0] - sxyz[0]);
                        sumX += std::cos(ang); sumY += std::sin(ang); anyAttachNbr = true;
                    } else if (indigoIndex(d) == attachIdx) {
                        const double ang = std::atan2(sxyz[1] - dxyz[1], sxyz[0] - dxyz[0]);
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

std::optional<double> computeOutwardAngle(const EditableMolecule& mol, const TargetInspect& tInfo) {
    if (tInfo.links.size() == 1) {
        double nx = 0.0, ny = 0.0;
        if (mol.atomPos(tInfo.links.first().neighborId, nx, ny)) {
            const double dx = tInfo.anchorX - nx;
            const double dy = tInfo.anchorY - ny;
            if (std::hypot(dx, dy) > 1e-6) return std::atan2(dy, dx);
        }
        return std::nullopt;
    }
    if (tInfo.links.size() >= 2 && !tInfo.isSGroup && !tInfo.doomedAtoms.isEmpty()) {
        QVariantMap atomsById;
        for (AtomId id : mol.atomIds()) {
            double x = 0.0, y = 0.0;
            if (!mol.atomPos(id, x, y)) continue;
            atomsById[QString::number(id)] = QVariantMap{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}};
        }
        QVariantList bondsList;
        for (BondId bid : mol.bondIds()) {
            AtomId a = -1, b = -1;
            if (mol.bondEndpoints(bid, a, b)) {
                bondsList.append(QVariantMap{{QStringLiteral("begin"), a}, {QStringLiteral("end"), b}});
            }
        }
        const auto ang = BondAngleSuggester::suggestAngle(tInfo.doomedAtoms.first(), atomsById, bondsList);
        return ang.has_value() ? ang : BondAngleSuggester::suggestFallbackAngle(tInfo.doomedAtoms.first(), atomsById, bondsList);
    }
    return std::nullopt;
}

void reconnectIncidentLinks(EditableMolecule& mol,
                            const QList<IncidentLink>& links,
                            const QList<AtomId>& attachAtomIds) {
    if (attachAtomIds.isEmpty()) return;
    for (int i = 0; i < links.size(); ++i) {
        const IncidentLink& lnk = links[i];
        const AtomId targetAttach = (i < attachAtomIds.size()) ? attachAtomIds[i] : attachAtomIds.first();
        if (targetAttach < 0 || lnk.neighborId < 0 || targetAttach == lnk.neighborId) continue;
        const BondId newBid = lnk.neighborWasSource
            ? mol.addBond(lnk.neighborId, targetAttach, lnk.order)
            : mol.addBond(targetAttach, lnk.neighborId, lnk.order);
        if (newBid >= 0 && lnk.stereo != EditableMolecule::Direction::None) {
            mol.setBondStereo(newBid, lnk.stereo);
        }
    }
}

} // namespace

QVariantMap DocumentState::previewTypedFormula(const TemplateLibrary& lib,
                                               int targetId,
                                               const QString& rawFormula) const {
    const TargetInspect tInfo = inspectTarget(m_molecule, targetId);
    const ChemicalFormulaParser::FormulaResolution res = tInfo.found
        ? ChemicalFormulaParser::resolveForTarget(rawFormula, tInfo.ctx, &lib)
        : ChemicalFormulaParser::resolveStandalone(rawFormula, &lib);

    QVariantMap out;
    out[QStringLiteral("valid")] = res.isValid();
    out[QStringLiteral("summary")] = res.summaryLabel;
    out[QStringLiteral("formula")] = res.molecularFormula;
    out[QStringLiteral("mw")] = res.molecularWeight;
    out[QStringLiteral("displayLabel")] = res.group.displayLabel;
    out[QStringLiteral("canContract")] = (res.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup);
    out[QStringLiteral("error")] = res.error;
    if (res.kind == ChemicalFormulaParser::FormulaKind::SingleAtom) {
        out[QStringLiteral("kind")] = QStringLiteral("atom");
    } else if (res.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup) {
        out[QStringLiteral("kind")] = QStringLiteral("group");
    } else if (res.kind == ChemicalFormulaParser::FormulaKind::StandaloneMolecule) {
        out[QStringLiteral("kind")] = QStringLiteral("molecule");
    } else {
        out[QStringLiteral("kind")] = QStringLiteral("invalid");
    }
    return out;
}

QVariantList DocumentState::suggestTypedFormulas(const TemplateLibrary& lib,
                                                 int targetId,
                                                 const QString& prefix) const {
    const TargetInspect tInfo = inspectTarget(m_molecule, targetId);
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

bool DocumentState::applyTypedFormula(const TemplateLibrary& lib,
                                      int targetId,
                                      const QString& rawFormula,
                                      double cx,
                                      double cy,
                                      bool expandFullStructure,
                                      QString* errorOut) {
    const TargetInspect tInfo = inspectTarget(m_molecule, targetId);
    const ChemicalFormulaParser::FormulaResolution res = tInfo.found
        ? ChemicalFormulaParser::resolveForTarget(rawFormula, tInfo.ctx, &lib)
        : ChemicalFormulaParser::resolveStandalone(rawFormula, &lib);

    if (!res.isValid()) {
        if (errorOut) *errorOut = res.error;
        return false;
    }

    EditableMolecule& mol = m_molecule;
    const double docBondLen = m_drawingStyle.bondLength;

    if (res.kind == ChemicalFormulaParser::FormulaKind::SingleAtom) {
        const auto sp = res.singleAtom;
        EditableMolecule::PendingSnapshotTransaction snapTx(mol);
        auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
        EditCommand cmd;
        if (tInfo.found && !tInfo.isSGroup) {
            const AtomId aid = tInfo.doomedAtoms.first();
            cmd.execute = [&mol, aid, sp]() {
                mol.setAtomLabel(aid, sp.symbol);
                mol.setAtomCharge(aid, sp.charge);
                mol.setAtomIsotope(aid, sp.isotope);
                mol.setAtomExplicitValence(aid, sp.explicitValence);
            };
        } else {
            const double px = tInfo.found ? tInfo.anchorX : std::max(kFormulaMinCoord, std::min(kFormulaMaxCoord, cx));
            const double py = tInfo.found ? tInfo.anchorY : std::max(kFormulaMinCoord, std::min(kFormulaMaxCoord, cy));
            cmd.execute = [&mol, tInfo, sp, px, py]() {
                for (AtomId d : tInfo.doomedAtoms) mol.removeAtom(d);
                const AtomId aid = mol.addAtom(sp.symbol, px, py);
                if (aid >= 0) {
                    mol.setAtomCharge(aid, sp.charge);
                    mol.setAtomIsotope(aid, sp.isotope);
                    mol.setAtomExplicitValence(aid, sp.explicitValence);
                    reconnectIncidentLinks(mol, tInfo.links, {aid});
                }
            };
        }
        cmd.invert = [&mol, before]() { mol.restore(*before); };
        snapTx.commit();
        executeCommand(std::move(cmd));
        return true;
    }

    QString groupMolfile = res.group.molfile;
    if (groupMolfile.isEmpty() && !res.group.fgTemplateName.isEmpty()) {
        const int h = lib.functionalGroup(res.group.fgTemplateName);
        if (h >= 0) groupMolfile = lib.molfileText(h);
    }
    if (groupMolfile.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Missing template geometry for typed formula.");
        return false;
    }

    const int primaryAttach = res.group.attachAtomIndices.isEmpty() ? 0 : res.group.attachAtomIndices.first();
    const TemplateGeom geom = inspectMolfileGeometry(groupMolfile, primaryAttach);
    if (!geom.valid) {
        if (errorOut) *errorOut = QStringLiteral("Invalid 2D geometry for typed formula.");
        return false;
    }

    const double scale = (geom.medianBondLen > 1e-4) ? (docBondLen / geom.medianBondLen) : 1.0;
    const double destX = tInfo.found ? tInfo.anchorX : std::max(kFormulaMinCoord, std::min(kFormulaMaxCoord, cx));
    const double destY = tInfo.found ? tInfo.anchorY : std::max(kFormulaMinCoord, std::min(kFormulaMaxCoord, cy));
    const std::optional<double> outAng = tInfo.found ? computeOutwardAngle(mol, tInfo) : std::nullopt;
    const bool useRot = tInfo.found && outAng.has_value() && geom.bulkAngle.has_value();
    const double rot = useRot ? (*outAng - *geom.bulkAngle) : 0.0;
    const double cosR = std::cos(rot), sinR = std::sin(rot);
    const double refX = tInfo.found ? geom.attachX : geom.centerX;
    const double refY = tInfo.found ? geom.attachY : geom.centerY;
    const QList<int> attachSrcIndices = res.group.attachAtomIndices;
    const QString displayLabel = res.group.displayLabel;
    const bool isSub = (res.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup);

    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto before = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    EditCommand cmd;
    cmd.execute = [&mol, tInfo, groupMolfile, attachSrcIndices, displayLabel, isSub, expandFullStructure,
                   refX, refY, destX, destY, scale, cosR, sinR, useRot]() {
        for (AtomId d : tInfo.doomedAtoms) mol.removeAtom(d);
        const EditableMolecule::InsertResult ins = mol.insertStructure(
            groupMolfile,
            [refX, refY, destX, destY, scale, cosR, sinR, useRot](double x, double y) {
                const double sx = (x - refX) * scale;
                const double sy = (y - refY) * scale;
                if (useRot) {
                    return QPointF(sx * cosR - sy * sinR + destX, sx * sinR + sy * cosR + destY);
                }
                return QPointF(sx + destX, sy + destY);
            });

        if (tInfo.found && !tInfo.links.isEmpty()) {
            QList<AtomId> mappedAttach;
            for (int srcIdx : attachSrcIndices) {
                const AtomId aid = ins.sourceIndexToNewAtomId.value(srcIdx, -1);
                if (aid >= 0) mappedAttach.append(aid);
            }
            if (mappedAttach.isEmpty() && !ins.createdAtoms.isEmpty()) {
                mappedAttach.append(ins.createdAtoms.first());
            }
            reconnectIncidentLinks(mol, tInfo.links, mappedAttach);
        }

        if (isSub) {
            for (SGroupId sg : ins.createdSGroups) {
                mol.setSGroupExpanded(sg, expandFullStructure);
                if (!displayLabel.isEmpty()) mol.setSGroupLabel(sg, displayLabel);
            }
        }
    };
    cmd.invert = [&mol, before]() { mol.restore(*before); };
    snapTx.commit();
    executeCommand(std::move(cmd));
    return true;
}
