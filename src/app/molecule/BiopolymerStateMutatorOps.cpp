// src/app/molecule/BiopolymerStateMutatorOps.cpp
#include "BiopolymerEditCommandWrapper.h"
#include "BiopolymerEditInternal.h"
#include "BiopolymerState.h"
#include "DocumentState.h"
#include "EditableMolecule.h"
#include "IndigoMonomerAdapter.h"

#include <QSet>

using namespace BiopolymerEditInternal;

std::pair<EditCommand, int> BiopolymerStateMutator::addChain(const QString& name, PolymerType type) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || !BiopolymerState::isPolymerTypeSupported(type)) {
        return {EditCommand{}, -1};
    }
    BiopolymerState beforeBio(m_document.biopolymerState());
    BiopolymerState candidateBio(m_document.biopolymerState());
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));
    const int newChainId = candidateBio.addChain(trimmed, type);
    if (newChainId < 0) return {EditCommand{}, -1};
    return {makeBioOnlyCommand(m_document, beforeBio, candidateBio), newChainId};
}

EditCommand BiopolymerStateMutator::removeChain(int chainId) {
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerChain* chain = liveBio.chain(chainId);
    if (!chain) return EditCommand{};
    if (!chain->residueIds.isEmpty()) {
        if (chainHasM6Features(liveBio, chainId)) {
            return EditCommand{};
        }
    }

    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));

    if (chain->residueIds.isEmpty()) {
        if (!candidateBio.removeChain(chainId)) return EditCommand{};
        return makeBioOnlyCommand(m_document, beforeBio, candidateBio);
    }

    EditableMolecule& mol = m_document.molecule();
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const EditableMolecule::IdCounters beforeMolCounters = mol.idCounters();

    QList<AtomId> atomsToRemove;
    for (int rid : chain->residueIds) {
        const BiopolymerResidue* r = candidateBio.residue(rid);
        if (r) atomsToRemove.append(r->ownedAtomIds);
    }
    for (AtomId aid : atomsToRemove) {
        mol.removeAtom(aid);
    }
    if (!candidateBio.removeChain(chainId)) {
        mol.restore(*beforeMol);
        mol.setIdCounters(beforeMolCounters);
        return EditCommand{};
    }

    auto afterMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*beforeMol);
    mol.setIdCounters(beforeMolCounters);
    snapTx.commit();
    return makeMolAndBioCommand(m_document, beforeMol, afterMol, beforeBio, candidateBio);
}

EditCommand BiopolymerStateMutator::renameChain(int chainId, const QString& newName) {
    const QString trimmed = newName.trimmed();
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerChain* chain = liveBio.chain(chainId);
    if (!chain || trimmed.isEmpty() || chain->name == trimmed) {
        return EditCommand{};
    }
    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));
    if (!candidateBio.renameChain(chainId, trimmed)) {
        return EditCommand{};
    }
    return makeBioOnlyCommand(m_document, beforeBio, candidateBio);
}

std::pair<EditCommand, int> BiopolymerStateMutator::addResidue(int chainId,
                                                               const QString& symbol,
                                                               const QList<AtomId>& atomIds) {
    if (!atomIds.isEmpty()) {
        const BiopolymerState& liveBio = m_document.biopolymerState();
        if (!validateChainEditableForR1(liveBio, chainId)) return {EditCommand{}, -1};
        const BiopolymerChain* chain = liveBio.chain(chainId);
        const IndigoMonomerAdapter adapter;
        const MonomerTemplate* tpl = adapter.templateForSymbol(symbol, chain->polymerType);
        if (!tpl || tpl->ambiguous) return {EditCommand{}, -1};

        QSet<AtomId> seen;
        for (AtomId aid : atomIds) {
            if (!atomExistsInMolecule(m_document.molecule(), aid) || seen.contains(aid)) {
                return {EditCommand{}, -1};
            }
            if (liveBio.residueOwningAtom(aid) >= 0) return {EditCommand{}, -1};
            seen.insert(aid);
        }
        if (!adapter.validateResidueAtomsForTemplate(m_document.molecule(), chain->polymerType, tpl->symbol, atomIds)) {
            return {EditCommand{}, -1};
        }
        BiopolymerState beforeBio(liveBio);
        BiopolymerState candidateBio(liveBio);
        candidateBio.clampIdCounters(effectiveIdFloor(m_document));
        MonomerIdentity id;
        id.symbol = tpl->symbol;
        id.alias = tpl->alias;
        id.monomerClass = tpl->monomerClass;
        id.stereochemistry = tpl->stereochemistry;
        id.attachmentPoints = tpl->attachmentPoints;
        const int rid = candidateBio.addResidue(chainId, id);
        if (rid < 0) return {EditCommand{}, -1};
        candidateBio.setResidueAtoms(rid, atomIds);
        if (!chain->residueIds.isEmpty()) {
            const int prevRid = chain->residueIds.last();
            const QList<AtomId> prevAtoms = liveBio.atomsOwnedByResidue(prevRid);
            const QSet<AtomId> prevSet(prevAtoms.begin(), prevAtoms.end());
            BondId foundBond = -1;
            int bondCount = 0;
            for (BondId bid : m_document.molecule().bondIds()) {
                AtomId a = -1, b = -1;
                if (!m_document.molecule().bondEndpoints(bid, a, b)) continue;
                const bool prevToNew = prevSet.contains(a) && seen.contains(b);
                const bool newToPrev = prevSet.contains(b) && seen.contains(a);
                if (prevToNew || newToPrev) {
                    if (m_document.molecule().bondOrder(bid) == 1) {
                        foundBond = bid;
                        ++bondCount;
                    } else {
                        bondCount = 2; // reject non-single junction
                        break;
                    }
                }
            }
            if (bondCount != 1 || foundBond < 0) return {EditCommand{}, -1};
            candidateBio.setResidueConnection(
                prevRid, rid, foundBond,
                chain->polymerType == PolymerType::Peptide ? QStringLiteral("peptide")
                                                           : QStringLiteral("phosphodiester"));
        }
        if (!adapter.validateChainExpansion(m_document.molecule(), candidateBio, chainId)) {
            return {EditCommand{}, -1};
        }
        return {makeBioOnlyCommand(m_document, beforeBio, candidateBio), rid};
    }

    const BiopolymerChain* chain = m_document.biopolymerState().chain(chainId);
    if (!chain) return {EditCommand{}, -1};
    return insertAtPositionInternal(m_document, chainId, chain->residueIds.size() + 1, symbol, 0.0, 0.0, false);
}

std::pair<EditCommand, int> BiopolymerStateMutator::insertResidueBefore(int chainId,
                                                                        int beforeResidueId,
                                                                        const QString& symbol,
                                                                        const QList<AtomId>& atomIds) {
    if (!atomIds.isEmpty()) return {EditCommand{}, -1};
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerChain* chain = liveBio.chain(chainId);
    if (!chain) return {EditCommand{}, -1};
    const int idx = chain->residueIds.indexOf(beforeResidueId);
    if (idx < 0) return {EditCommand{}, -1};
    return insertAtPositionInternal(m_document, chainId, idx + 1, symbol, 0.0, 0.0, false);
}

std::pair<EditCommand, int> BiopolymerStateMutator::insertResidueAfter(int chainId,
                                                                       int afterResidueId,
                                                                       const QString& symbol,
                                                                       const QList<AtomId>& atomIds) {
    if (!atomIds.isEmpty()) return {EditCommand{}, -1};
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerChain* chain = liveBio.chain(chainId);
    if (!chain) return {EditCommand{}, -1};
    const int idx = chain->residueIds.indexOf(afterResidueId);
    if (idx < 0) return {EditCommand{}, -1};
    return insertAtPositionInternal(m_document, chainId, idx + 2, symbol, 0.0, 0.0, false);
}

EditCommand BiopolymerStateMutator::replaceResidue(int residueId, const QString& newSymbol) {
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerResidue* res = liveBio.residue(residueId);
    if (!res) return EditCommand{};
    const BiopolymerChain* chain = liveBio.chain(res->chainId);
    if (!chain) return EditCommand{};
    const int idx = chain->residueIds.indexOf(residueId);
    if (idx < 0) return EditCommand{};
    return replaceResidueRange(res->chainId, idx + 1, idx + 1, {newSymbol}).first;
}

std::pair<EditCommand, QList<int>> BiopolymerStateMutator::replaceResidueRange(
    int chainId,
    int startPosition1Based,
    int endPosition1Based,
    const QStringList& newSymbols) {
    const BiopolymerState& liveBio = m_document.biopolymerState();
    if (!validateChainEditableForR1(liveBio, chainId)) {
        return {EditCommand{}, {}};
    }

    EditableMolecule& mol = m_document.molecule();
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const EditableMolecule::IdCounters beforeMolCounters = mol.idCounters();
    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));

    const IndigoMonomerAdapter adapter;
    const ChainExpansionResult exp = adapter.replaceResidueRangeInChain(
        mol, candidateBio, chainId, startPosition1Based, endPosition1Based, newSymbols, safeBondLength(m_document));
    if (!exp.success) {
        mol.restore(*beforeMol);
        mol.setIdCounters(beforeMolCounters);
        return {EditCommand{}, {}};
    }

    auto afterMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*beforeMol);
    mol.setIdCounters(beforeMolCounters);
    snapTx.commit();
    return {makeMolAndBioCommand(m_document, beforeMol, afterMol, beforeBio, candidateBio), exp.residueIds};
}

EditCommand BiopolymerStateMutator::deleteResidue(int residueId) {
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerResidue* res = liveBio.residue(residueId);
    if (!res) return EditCommand{};
    const BiopolymerChain* chain = liveBio.chain(res->chainId);
    if (!chain) return EditCommand{};
    const int idx = chain->residueIds.indexOf(residueId);
    if (idx < 0) return EditCommand{};
    return deleteResidueRange(res->chainId, idx + 1, idx + 1);
}

EditCommand BiopolymerStateMutator::deleteResidueRange(int chainId, int startPosition, int endPosition) {
    const BiopolymerState& liveBio = m_document.biopolymerState();
    if (!validateChainEditableForR1(liveBio, chainId)) {
        return EditCommand{};
    }

    EditableMolecule& mol = m_document.molecule();
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const EditableMolecule::IdCounters beforeMolCounters = mol.idCounters();
    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));

    const IndigoMonomerAdapter adapter;
    const ChainExpansionResult exp = adapter.deleteResidueRangeInChain(
        mol, candidateBio, chainId, startPosition, endPosition, safeBondLength(m_document));
    if (!exp.success) {
        mol.restore(*beforeMol);
        mol.setIdCounters(beforeMolCounters);
        return EditCommand{};
    }

    auto afterMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*beforeMol);
    mol.setIdCounters(beforeMolCounters);
    snapTx.commit();
    return makeMolAndBioCommand(m_document, beforeMol, afterMol, beforeBio, candidateBio);
}

EditCommand BiopolymerStateMutator::connectResidues(int fromResidueId,
                                                    int toResidueId,
                                                    BondId bondId,
                                                    const QString& type) {
    if (fromResidueId < 0 || toResidueId < 0 || fromResidueId == toResidueId || bondId < 0) {
        return EditCommand{};
    }
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerResidue* fromRes = liveBio.residue(fromResidueId);
    const BiopolymerResidue* toRes = liveBio.residue(toResidueId);
    if (!fromRes || !toRes || !fromRes->isValid || !toRes->isValid) return EditCommand{};
    if (!validateChainEditableForR1(liveBio, fromRes->chainId) ||
        !validateChainEditableForR1(liveBio, toRes->chainId)) {
        return EditCommand{};
    }
    const QString normType = type.trimmed().toLower();
    if (normType != QLatin1String("peptide") && normType != QLatin1String("phosphodiester")) {
        return EditCommand{};
    }
    if (fromRes->chainId != toRes->chainId) return EditCommand{};
    const BiopolymerChain* ch = liveBio.chain(fromRes->chainId);
    if (!ch) return EditCommand{};
    const int fromIdx = ch->residueIds.indexOf(fromResidueId);
    const int toIdx = ch->residueIds.indexOf(toResidueId);
    if (fromIdx < 0 || toIdx < 0 || toIdx != fromIdx + 1) return EditCommand{};
    AtomId ea = -1, eb = -1;
    if (!m_document.molecule().bondEndpoints(bondId, ea, eb)) return EditCommand{};
    const bool connects = (fromRes->ownedAtomIds.contains(ea) && toRes->ownedAtomIds.contains(eb)) ||
                          (fromRes->ownedAtomIds.contains(eb) && toRes->ownedAtomIds.contains(ea));
    if (!connects) return EditCommand{};

    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));
    candidateBio.setResidueConnection(fromResidueId, toResidueId, bondId, type);
    return makeBioOnlyCommand(m_document, beforeBio, candidateBio);
}

EditCommand BiopolymerStateMutator::setResidueAtoms(int residueId, const QList<AtomId>& atomIds) {
    if (atomIds.isEmpty()) return EditCommand{};
    const BiopolymerState& liveBio = m_document.biopolymerState();
    const BiopolymerResidue* res = liveBio.residue(residueId);
    if (!res) return EditCommand{};
    if (!validateChainEditableForR1(liveBio, res->chainId)) return EditCommand{};
    const BiopolymerChain* chain = liveBio.chain(res->chainId);
    if (!chain) return EditCommand{};

    QSet<AtomId> seen;
    for (AtomId aid : atomIds) {
        if (!atomExistsInMolecule(m_document.molecule(), aid) || seen.contains(aid)) {
            return EditCommand{};
        }
        const int owner = liveBio.residueOwningAtom(aid);
        if (owner >= 0 && owner != residueId) {
            return EditCommand{};
        }
        seen.insert(aid);
    }

    const IndigoMonomerAdapter adapter;
    if (!adapter.validateResidueAtomsForTemplate(m_document.molecule(), chain->polymerType, res->identity.symbol, atomIds)) {
        return EditCommand{};
    }

    for (const BiopolymerConnection& conn : liveBio.allConnections()) {
        if (conn.fromResidueId != residueId && conn.toResidueId != residueId) continue;
        if (conn.bondId < 0) continue;
        AtomId ea = -1, eb = -1;
        if (!m_document.molecule().bondEndpoints(conn.bondId, ea, eb)) {
            return EditCommand{};
        }
        const auto ownsAtom = [&](int rid, AtomId aid) -> bool {
            if (rid == residueId) return seen.contains(aid);
            const BiopolymerResidue* other = liveBio.residue(rid);
            return other && other->ownedAtomIds.contains(aid);
        };
        const bool connects = (ownsAtom(conn.fromResidueId, ea) && ownsAtom(conn.toResidueId, eb)) ||
                              (ownsAtom(conn.fromResidueId, eb) && ownsAtom(conn.toResidueId, ea));
        if (!connects) return EditCommand{};
    }

    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(m_document));
    candidateBio.setResidueAtoms(residueId, atomIds);
    if (!adapter.validateChainExpansion(m_document.molecule(), candidateBio, res->chainId)) {
        return EditCommand{};
    }
    return makeBioOnlyCommand(m_document, beforeBio, candidateBio);
}

std::pair<EditCommand, int> BiopolymerStateMutator::buildResidueFromTemplate(int chainId,
                                                                             const QString& symbol,
                                                                             double x,
                                                                             double y) {
    const BiopolymerChain* chain = m_document.biopolymerState().chain(chainId);
    if (!chain) return {EditCommand{}, -1};
    return insertAtPositionInternal(m_document, chainId, chain->residueIds.size() + 1, symbol, x, y, true);
}

BiopolymerStateMutator::ResidueState BiopolymerStateMutator::captureResidueState(int residueId) const {
    ResidueState state{};
    state.residueId = -1;
    state.chainId = -1;
    state.position = -1;
    const BiopolymerResidue* res = m_document.biopolymerState().residue(residueId);
    if (!res) return state;
    state.residueId = res->id;
    state.symbol = res->identity.symbol;
    state.chainId = res->chainId;
    state.position = res->sequencePosition;
    state.atomIds = res->ownedAtomIds;
    return state;
}

BiopolymerStateMutator::ChainState BiopolymerStateMutator::captureChainState(int chainId) const {
    ChainState state{};
    state.chainId = -1;
    state.type = PolymerType::Unknown;
    const BiopolymerChain* chain = m_document.biopolymerState().chain(chainId);
    if (!chain) return state;
    state.chainId = chain->id;
    state.name = chain->name;
    state.type = chain->polymerType;
    state.residueIds = chain->residueIds;
    for (int rid : chain->residueIds) {
        const BiopolymerResidue* res = m_document.biopolymerState().residue(rid);
        if (res) state.atomIds.append(res->ownedAtomIds);
    }
    return state;
}
