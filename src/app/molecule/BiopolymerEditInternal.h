// src/app/molecule/BiopolymerEditInternal.h
#ifndef BIOPOLYMEREDITINTERNAL_H
#define BIOPOLYMEREDITINTERNAL_H

#include "BiopolymerState.h"
#include "EditCommand.h"
#include <QList>
#include <QString>
#include <memory>
#include <utility>

class DocumentState;
class EditableMolecule;

namespace BiopolymerEditInternal {

bool atomExistsInMolecule(const EditableMolecule& mol, AtomId aid);
bool chainHasM6Features(const BiopolymerState& state, int chainId, QString* outReason = nullptr);
BiopolymerIdCounters effectiveIdFloor(const DocumentState& doc);
EditCommand makeBioOnlyCommand(DocumentState& doc,
                               const BiopolymerState& beforeBio,
                               const BiopolymerState& afterBio);
EditCommand makeMolAndBioCommand(DocumentState& doc,
                                 const std::shared_ptr<MoleculeSnapshot>& beforeMol,
                                 const std::shared_ptr<MoleculeSnapshot>& afterMol,
                                 const BiopolymerState& beforeBio,
                                 const BiopolymerState& afterBio);
bool validateChainEditableForR1(const BiopolymerState& state, int chainId, QString* outReason = nullptr);
std::pair<EditCommand, int> insertAtPositionInternal(DocumentState& doc,
                                                     int chainId,
                                                     int insertPos1Based,
                                                     const QString& symbol,
                                                     double x = 0.0,
                                                     double y = 0.0,
                                                     bool useExplicitPos = false);

} // namespace BiopolymerEditInternal

#endif // BIOPOLYMEREDITINTERNAL_H
