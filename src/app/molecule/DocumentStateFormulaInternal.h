// src/app/molecule/DocumentStateFormulaInternal.h
#ifndef DOCUMENTSTATEFORMULAINTERNAL_H
#define DOCUMENTSTATEFORMULAINTERNAL_H

#include "ChemicalFormulaParser.h"
#include "EditableMolecule.h"

#include <QList>
#include <optional>

namespace DocumentStateFormulaDetail {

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

struct TemplateGeom {
    bool valid = false;
    double attachX = 0.0;
    double attachY = 0.0;
    double centerX = 0.0;
    double centerY = 0.0;
    double medianBondLen = 1.5;
    std::optional<double> bulkAngle;
};

TargetInspect inspectTarget(const EditableMolecule& mol, int targetId);
TemplateGeom inspectMolfileGeometry(const QString& molfile, int attachIdx);
std::optional<double> computeOutwardAngle(const EditableMolecule& mol, const TargetInspect& tInfo);
bool canReconnectIncidentLinks(const TargetInspect& tInfo,
                               const ChemicalFormulaParser::FormulaResolution& res,
                               QString* errorOut = nullptr);
bool reconnectIncidentLinks(EditableMolecule& mol,
                            const QList<IncidentLink>& links,
                            const QList<AtomId>& attachAtomIds);

} // namespace DocumentStateFormulaDetail

#endif // DOCUMENTSTATEFORMULAINTERNAL_H
