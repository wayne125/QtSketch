// src/app/molecule/DocumentStateFormula.cpp
#include "DocumentState.h"
#include "DocumentStateFormulaInternal.h"
#include "ChemicalFormulaParser.h"
#include "ChemicalFormulaTables.h"
#include "TemplateLibrary.h"
#include "BondAngleSuggester.h"
#include "indigo.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <vector>

namespace DocumentStateFormulaDetail {
namespace {

QHash<BondId, int> resolveKekuleIncidentOrders(const EditableMolecule& mol,
                                               const QList<BondId>& incidentBids) {
    QHash<BondId, int> out;
    bool hasAromatic = false;
    for (BondId bid : incidentBids) {
        if (mol.bondOrder(bid) == 4) { hasAromatic = true; break; }
    }
    if (!hasAromatic) return out;

    struct SnapAtom {
        AtomId id = -1;
        QByteArray symbol;
        int charge = 0;
        int isotope = 0;
        int explicitValence = -1;
    };
    struct SnapBond {
        BondId id = -1;
        AtomId a = -1;
        AtomId b = -1;
        int order = 1;
    };

    const QList<AtomId> atomIds = mol.atomIds();
    std::vector<SnapAtom> snapAtoms;
    snapAtoms.reserve(static_cast<size_t>(atomIds.size()));
    for (AtomId aid : atomIds) {
        const QString sym = mol.atomSymbol(aid);
        snapAtoms.push_back(SnapAtom{
            aid,
            sym.isEmpty() ? QByteArray("C") : sym.toUtf8(),
            mol.atomCharge(aid),
            mol.atomIsotope(aid),
            mol.atomExplicitValence(aid)
        });
    }

    const QList<BondId> bondIds = mol.bondIds();
    std::vector<SnapBond> snapBonds;
    snapBonds.reserve(static_cast<size_t>(bondIds.size()));
    for (BondId bid : bondIds) {
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        snapBonds.push_back(SnapBond{bid, a, b, mol.bondOrder(bid)});
    }

    ChemicalFormulaParser::detail::ScratchIndigoSession sess;
    const int tmp = indigoCreateMolecule();
    if (tmp < 0) return out;

    QHash<AtomId, int> atomHandles;
    for (const SnapAtom& sa : snapAtoms) {
        const int ah = indigoAddAtom(tmp, sa.symbol.constData());
        if (ah < 0) continue;
        if (sa.charge != 0) indigoSetCharge(ah, sa.charge);
        if (sa.isotope > 0) indigoSetIsotope(ah, sa.isotope);
        if (sa.explicitValence >= 0) indigoSetExplicitValence(ah, sa.explicitValence);
        atomHandles.insert(sa.id, ah);
    }

    QHash<BondId, int> bondHandles;
    for (const SnapBond& sb : snapBonds) {
        const int ah = atomHandles.value(sb.a, -1);
        const int bh = atomHandles.value(sb.b, -1);
        if (ah < 0 || bh < 0) continue;
        const int h = indigoAddBond(ah, bh, sb.order);
        if (h >= 0) bondHandles.insert(sb.id, h);
    }

    indigoDearomatize(tmp);
    for (BondId bid : incidentBids) {
        const int h = bondHandles.value(bid, -1);
        if (h >= 0) {
            const int ord = indigoBondOrder(h);
            if (ord >= 1 && ord <= 3) out.insert(bid, ord);
        }
    }

    for (auto it = bondHandles.constBegin(); it != bondHandles.constEnd(); ++it) indigoFree(it.value());
    for (auto it = atomHandles.constBegin(); it != atomHandles.constEnd(); ++it) indigoFree(it.value());
    indigoFree(tmp);
    return out;
}

int valenceOrderForBond(BondId bid, int rawOrder, const QHash<BondId, int>& kekule, bool& usedFallbackDouble) {
    if (rawOrder != 4) return rawOrder;
    const int k = kekule.value(bid, 0);
    if (k >= 1 && k <= 3) return k;
    if (!usedFallbackDouble) {
        usedFallbackDouble = true;
        return 2;
    }
    return 1;
}

void populateIncidentLinks(const EditableMolecule& mol,
                           const QSet<AtomId>& targetAtoms,
                           TargetInspect& info,
                           AtomId* outPrimaryInternal = nullptr) {
    QList<BondId> incidentBids;
    for (BondId bid : mol.bondIds()) {
        AtomId a = -1, b = -1;
        if (mol.bondEndpoints(bid, a, b) && targetAtoms.contains(a) != targetAtoms.contains(b)) {
            incidentBids.append(bid);
        }
    }
    const QHash<BondId, int> kekule = resolveKekuleIncidentOrders(mol, incidentBids);
    bool usedFallbackDouble = false;
    for (BondId bid : incidentBids) {
        AtomId a = -1, b = -1;
        if (!mol.bondEndpoints(bid, a, b)) continue;
        const bool aIn = targetAtoms.contains(a);
        const int ord = mol.bondOrder(bid);
        const int valOrd = valenceOrderForBond(bid, ord, kekule, usedFallbackDouble);
        IncidentLink lnk;
        lnk.neighborId = aIn ? b : a;
        lnk.order = ord;
        lnk.stereo = mol.bondStereoDirectionEnum(bid);
        lnk.neighborWasSource = !aIn;
        info.links.append(lnk);
        info.ctx.incidentBondOrders.append(valOrd);
        info.ctx.incomingBondOrderSum += valOrd;
        if (outPrimaryInternal && *outPrimaryInternal < 0) *outPrimaryInternal = aIn ? a : b;
    }
    info.ctx.incomingBondCount = info.links.size();
}

} // namespace

TargetInspect inspectTarget(const EditableMolecule& mol, int targetId) {
    TargetInspect info;
    if (targetId < 0) return info;

    if (mol.atomIds().contains(targetId)) {
        info.found = true;
        info.doomedAtoms.append(targetId);
        mol.atomPos(targetId, info.anchorX, info.anchorY);
        populateIncidentLinks(mol, {targetId}, info);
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
        populateIncidentLinks(mol, memberSet, info, &primaryInternalAttach);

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
        return ang.has_value() ? ang
                               : BondAngleSuggester::suggestFallbackAngle(tInfo.doomedAtoms.first(), atomsById, bondsList);
    }
    return std::nullopt;
}

bool reconnectIncidentLinks(EditableMolecule& mol,
                            const QList<IncidentLink>& links,
                            const QList<AtomId>& attachAtomIds) {
    if (links.isEmpty()) return true;
    if (attachAtomIds.isEmpty()) return false;
    for (int i = 0; i < links.size(); ++i) {
        const IncidentLink& lnk = links[i];
        const AtomId targetAttach = (i < attachAtomIds.size()) ? attachAtomIds[i] : attachAtomIds.first();
        if (targetAttach < 0 || lnk.neighborId < 0 || targetAttach == lnk.neighborId) return false;
        const BondId newBid = lnk.neighborWasSource
            ? mol.addBond(lnk.neighborId, targetAttach, lnk.order)
            : mol.addBond(targetAttach, lnk.neighborId, lnk.order);
        if (newBid < 0) return false;
        if (lnk.stereo != EditableMolecule::Direction::None) {
            mol.setBondStereo(newBid, lnk.stereo);
        }
    }
    return true;
}

void remapLinksForReplacedAtoms(QList<DocumentState::AnnotationLink>& links,
                                const QList<AtomId>& doomedAtoms,
                                const QList<AtomId>& createdAtoms) {
    if (links.isEmpty() || doomedAtoms.isEmpty() || createdAtoms.isEmpty()) return;
    const QSet<AtomId> doomedSet(doomedAtoms.cbegin(), doomedAtoms.cend());
    for (auto& link : links) {
        bool hit = false;
        QList<AtomId> next;
        next.reserve(link.lastAtomIds.size() + createdAtoms.size());
        for (AtomId id : link.lastAtomIds) {
            if (doomedSet.contains(id)) hit = true;
            else next.append(id);
        }
        if (!hit) continue;
        for (AtomId id : createdAtoms) next.append(id);
        std::sort(next.begin(), next.end());
        next.erase(std::unique(next.begin(), next.end()), next.end());
        link.lastAtomIds = next;
    }
}

} // namespace DocumentStateFormulaDetail

bool DocumentState::applyTypedFormula(const TemplateLibrary& lib,
                                      int targetId,
                                      const QString& rawFormula,
                                      double cx,
                                      double cy,
                                      bool expandFullStructure,
                                      QString* errorOut) {
    using namespace DocumentStateFormulaDetail;
    commitPendingLiveTransform();

    const TargetInspect tInfo = inspectTarget(m_molecule, targetId);
    if (targetId >= 0 && !tInfo.found) {
        if (errorOut) *errorOut = QStringLiteral("Target atom or group no longer exists.");
        return false;
    }
    if (!tInfo.found && (!std::isfinite(cx) || !std::isfinite(cy))) {
        if (errorOut) *errorOut = QStringLiteral("Invalid placement coordinates.");
        return false;
    }
    const ChemicalFormulaParser::FormulaResolution res = tInfo.found
        ? ChemicalFormulaParser::resolveForTarget(rawFormula, tInfo.ctx, &lib)
        : ChemicalFormulaParser::resolveStandalone(rawFormula, &lib);

    if (!res.isValid()) {
        if (errorOut) *errorOut = res.error;
        return false;
    }
    QString reconnectErr;
    if (!canReconnectIncidentLinks(tInfo, res, &reconnectErr)) {
        if (errorOut) *errorOut = reconnectErr;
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
            const bool clearAttach = (tInfo.ctx.incomingBondCount <= 1);
            cmd.execute = [&mol, aid, sp, clearAttach]() {
                if (clearAttach && mol.atomAttachmentOrder(aid) > 0) {
                    mol.setAtomAttachmentOrder(aid, 0);
                }
                mol.setAtomLabel(aid, sp.symbol);
                mol.setAtomCharge(aid, sp.charge);
                mol.setAtomIsotope(aid, sp.isotope);
                mol.setAtomRadical(aid, sp.radical);
                mol.setAtomExplicitValence(aid, sp.explicitValence);
            };
        } else {
            const double px = tInfo.found ? tInfo.anchorX : std::clamp(cx, kPlaceMinX, kPlaceMaxX);
            const double py = tInfo.found ? tInfo.anchorY : std::clamp(cy, kPlaceMinY, kPlaceMaxY);
            const QList<AnnotationLink> beforeLinks = m_annotationLinks;
            cmd.execute = [this, &mol, tInfo, sp, px, py, before, beforeLinks]() {
                m_annotationLinks = beforeLinks;
                for (AtomId d : tInfo.doomedAtoms) mol.removeAtom(d);
                const AtomId aid = mol.addAtom(sp.symbol, px, py);
                if (aid < 0) {
                    mol.restore(*before);
                    m_annotationLinks = beforeLinks;
                    return;
                }
                mol.setAtomCharge(aid, sp.charge);
                mol.setAtomIsotope(aid, sp.isotope);
                mol.setAtomRadical(aid, sp.radical);
                mol.setAtomExplicitValence(aid, sp.explicitValence);
                if (!reconnectIncidentLinks(mol, tInfo.links, {aid})) {
                    mol.restore(*before);
                    m_annotationLinks = beforeLinks;
                    return;
                }
                remapLinksForReplacedAtoms(m_annotationLinks, tInfo.doomedAtoms, {aid});
            };
            cmd.invert = [this, &mol, before, beforeLinks]() {
                mol.restore(*before);
                m_annotationLinks = beforeLinks;
            };
            snapTx.commit();
            executeCommand(std::move(cmd));
            return true;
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
    const double destX = tInfo.found ? tInfo.anchorX : std::clamp(cx, kPlaceMinX, kPlaceMaxX);
    const double destY = tInfo.found ? tInfo.anchorY : std::clamp(cy, kPlaceMinY, kPlaceMaxY);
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
    const QList<AnnotationLink> beforeLinks = m_annotationLinks;
    EditCommand cmd;
    cmd.execute = [this, &mol, tInfo, groupMolfile, attachSrcIndices, displayLabel, isSub, expandFullStructure,
                   refX, refY, destX, destY, scale, cosR, sinR, useRot, before, beforeLinks]() {
        m_annotationLinks = beforeLinks;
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
            if (!reconnectIncidentLinks(mol, tInfo.links, mappedAttach)) {
                mol.restore(*before);
                m_annotationLinks = beforeLinks;
                return;
            }
        }

        if (isSub) {
            for (SGroupId sg : ins.createdSGroups) {
                mol.setSGroupExpanded(sg, expandFullStructure);
                if (!displayLabel.isEmpty()) mol.setSGroupLabel(sg, displayLabel);
            }
        }
        remapLinksForReplacedAtoms(m_annotationLinks, tInfo.doomedAtoms, ins.createdAtoms);
    };
    cmd.invert = [this, &mol, before, beforeLinks]() {
        mol.restore(*before);
        m_annotationLinks = beforeLinks;
    };
    snapTx.commit();
    executeCommand(std::move(cmd));
    return true;
}
