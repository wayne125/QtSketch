// src/app/render/ChemImageDepictionInternal.h
#pragma once

#include <QImage>
#include <QSize>

class EditableMolecule;

namespace chem_image_depiction {

QImage renderMoleculeToCard(EditableMolecule& mol,
                            bool isFunctionalGroup,
                            const QSize& targetSize,
                            bool darkMode);

} // namespace chem_image_depiction
