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

QHash<BondId, int> resolveKekuleIncidentOrders(const EditableMolecule& mol,
                                               const QList<BondId>& incidentBids) {
    QHash<BondId, int> out;
    bool hasAromatic = false;
    for (BondId bid : incidentBids) {
        if (mol.bondOrder(bid) == 4) { hasAromatic = true; break; }
    }
    if (!hasAromatic) return out;

    // Snapshot all atom/bond metadata before ScratchIndigoSession switches the
    // thread-local Indigo session so no EditableMolecule getter runs under the
    // scratch session ID.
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
            double sx = 0.0, sy = 0.0;
            bool haveS = false;
            if (s >= 0) {
                if (const float* sxyz = indigoXYZ(s)) { sx = sxyz[0]; sy = sxyz[1]; haveS = true; }
            }
            double dx = 0.0, dy = 0.0;
            bool haveD = false;
            if (d >= 0) {
                if (const float* dxyz = indigoXYZ(d)) { dx = dxyz[0]; dy = dxyz[1]; haveD = true; }
            }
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
    out[QStringLiteral("valid")] = res.isValid();
    out[QStringLiteral("summary")] = res.summaryLabel;
    out[QStringLiteral("formula")] = res.molecularFormula;
    out[QStringLiteral("mw")] = res.molecularWeight;
    out[QStringLiteral("displayLabel")] = res.group.displayLabel;
    out[QStringLiteral("canContract")] = (res.kind == ChemicalFormulaParser::FormulaKind::SubstituentGroup);
    out[QStringLiteral("canPlace2D")] = res.isValid();
    out[QStringLiteral("canPlaceText")] = false;
    out[QStringLiteral("preferText")] = false;
    out[QStringLiteral("formattedDisplay")] = QString();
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

    if (!tInfo.found) {
        const ChemicalFormulaParser::TextFormulaIdentity textId =
            ChemicalFormulaParser::identifyTextFormula(rawFormula, &lib, /*strictTextAnnotationMode=*/false);
        if (textId.valid) {
            out[QStringLiteral("canPlaceText")] = true;
            out[QStringLiteral("formattedDisplay")] = textId.formattedDisplay;
            out[QStringLiteral("preferText")] = (!res.isValid() || textId.preferTextMode);
            if (!res.isValid()) {
                out[QStringLiteral("valid")] = true;
                out[QStringLiteral("formula")] = textId.hillFormula;
                out[QStringLiteral("mw")] = textId.molecularWeight;
                out[QStringLiteral("displayLabel")] = textId.formattedDisplay;
                out[QStringLiteral("summary")] = !textId.title.isEmpty()
                    ? QStringLiteral("%1 (%2)").arg(textId.title, textId.formattedDisplay)
                    : QStringLiteral("Formula: %1 (%2)").arg(textId.formattedDisplay, textId.hillFormula);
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
            const double px = tInfo.found ? tInfo.anchorX : std::clamp(cx, kPlaceMinX, kPlaceMaxX);
            const double py = tInfo.found ? tInfo.anchorY : std::clamp(cy, kPlaceMinY, kPlaceMaxY);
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

QVariantMap DocumentState::identifyFormulaText(const TemplateLibrary& lib,
                                               const QString& rawText,
                                               bool strictTextAnnotation) const {
    const QString trimmed = rawText.trimmed();
    if (trimmed.isEmpty()) {
        return QVariantMap{{QStringLiteral("valid"), false}};
    }

    static QHash<QString, QVariantMap> s_cache;
    const QString cacheKey = (strictTextAnnotation ? QStringLiteral("S:") : QStringLiteral("L:")) + trimmed;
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

    ChemicalFormulaParser::FormulaResolution res = ChemicalFormulaParser::resolveStandalone(id.rawNormalized, &lib);
    QString molfile;
    bool isSingleAtom = false;
    ChemicalFormulaParser::SingleAtomSpec singleSpec;

    if (res.isValid()) {
        if (res.kind == ChemicalFormulaParser::FormulaKind::SingleAtom) {
            isSingleAtom = true;
            singleSpec = res.singleAtom;
        } else {
            molfile = res.group.molfile;
            if (molfile.isEmpty() && !res.group.fgTemplateName.isEmpty()) {
                const int h = lib.functionalGroup(res.group.fgTemplateName);
                if (h >= 0) molfile = lib.molfileText(h);
            }
        }
    } else if (!id.smiles2D.isEmpty()) {
        ChemicalFormulaParser::detail::SynthesizedGroup syn;
        if (ChemicalFormulaParser::detail::synthesizeGroupMolfile(id.smiles2D, {}, id.rawNormalized, false, {}, syn)) {
            molfile = syn.molfile;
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
