// src/app/molecule/BiopolymerEditCommandWrapper.cpp
#include "BiopolymerEditCommandWrapper.h"
#include "BiopolymerEditInternal.h"
#include "BiopolymerConnectionExtended.h"
#include "BiopolymerEditCommands.h"
#include "BiopolymerState.h"
#include "DocumentState.h"
#include "EditableMolecule.h"
#include "IndigoMonomerAdapter.h"

#include <QSet>
#include <memory>

namespace BiopolymerEditInternal {

bool atomExistsInMolecule(const EditableMolecule& mol, AtomId aid) {
    double x = 0.0, y = 0.0;
    return mol.atomPos(aid, x, y);
}

bool chainHasM6Features(const BiopolymerState& state, int chainId, QString* outReason) {
    if (state.hasChainModifications(chainId)) {
        if (outReason) *outReason = QStringLiteral("Chain %1 has M6 modifications and cannot be edited in Release 1").arg(chainId);
        return true;
    }
    if (!state.terminalsForChain(chainId).isEmpty()) {
        if (outReason) *outReason = QStringLiteral("Chain %1 has M6 extended terminals and cannot be edited in Release 1").arg(chainId);
        return true;
    }
    ExtendedConnectionManager connMgr(const_cast<BiopolymerState&>(state));
    if (connMgr.hasChainDisulfides(chainId) ||
        !connMgr.interchainConnectionsForChain(chainId).isEmpty() ||
        connMgr.hasChainBranches(chainId)) {
        if (outReason) *outReason = QStringLiteral("Chain %1 has M6 extended connections and cannot be edited in Release 1").arg(chainId);
        return true;
    }
    const BiopolymerChain* chain = state.chain(chainId);
    if (chain) {
        QSet<int> chainResSet(chain->residueIds.begin(), chain->residueIds.end());
        for (const BiopolymerConnection& conn : state.allConnections()) {
            if (!chainResSet.contains(conn.fromResidueId) && !chainResSet.contains(conn.toResidueId)) continue;
            const QString t = conn.type.trimmed().toLower();
            if (t != QLatin1String("peptide") && t != QLatin1String("phosphodiester")) {
                if (outReason) {
                    *outReason = QStringLiteral("Chain %1 has non-backbone connection '%2' (M6) and cannot be edited in Release 1")
                                     .arg(chainId).arg(conn.type);
                }
                return true;
            }
        }
        for (int rid : chain->residueIds) {
            if (connMgr.isInCyclization(rid)) {
                if (outReason) *outReason = QStringLiteral("Chain %1 participates in an M6 cyclization and cannot be edited in Release 1").arg(chainId);
                return true;
            }
        }
    }
    return false;
}

BiopolymerIdCounters effectiveIdFloor(const DocumentState& doc) {
    return BiopolymerIdCounters::maxOf(doc.biopolymerIdHighWater(),
                                       doc.biopolymerState().biopolymerIdCounters());
}

EditCommand makeBioOnlyCommand(DocumentState& doc,
                               const BiopolymerState& beforeBio,
                               const BiopolymerState& afterBio) {
    auto beforeSnap = std::make_shared<BiopolymerState>(beforeBio);
    auto afterSnap = std::make_shared<BiopolymerState>(afterBio);
    DocumentState* docPtr = &doc;
    EditCommand cmd;
    cmd.affectsChemistry = false;
    cmd.biopolymerAuthoritative = true;
    cmd.estimatedBytes = beforeSnap->estimatedBytes() + afterSnap->estimatedBytes();
    cmd.execute = [docPtr, afterSnap]() {
        docPtr->setBiopolymerStateAuthoritative(*afterSnap);
    };
    cmd.invert = [docPtr, beforeSnap]() {
        docPtr->setBiopolymerStateAuthoritative(*beforeSnap);
    };
    return cmd;
}

EditCommand makeMolAndBioCommand(DocumentState& doc,
                                 const std::shared_ptr<MoleculeSnapshot>& beforeMol,
                                 const std::shared_ptr<MoleculeSnapshot>& afterMol,
                                 const BiopolymerState& beforeBio,
                                 const BiopolymerState& afterBio) {
    auto beforeBioSnap = std::make_shared<BiopolymerState>(beforeBio);
    auto afterBioSnap = std::make_shared<BiopolymerState>(afterBio);
    DocumentState* docPtr = &doc;
    EditCommand cmd;
    cmd.affectsChemistry = true;
    cmd.biopolymerAuthoritative = true;
    (void)doc.molecule().takePendingSnapshotBytes();
    cmd.estimatedBytes = beforeBioSnap->estimatedBytes() + afterBioSnap->estimatedBytes() +
                         (beforeMol ? beforeMol->estimatedUnsharedBytes() : 0) +
                         (afterMol ? afterMol->estimatedUnsharedBytes() : 0);
    if (beforeMol) beforeMol->collectSharedPayloads(cmd.retainedPayloads);
    if (afterMol) afterMol->collectSharedPayloads(cmd.retainedPayloads);
    cmd.execute = [docPtr, afterMol, afterBioSnap]() {
        docPtr->molecule().restore(*afterMol);
        docPtr->setBiopolymerStateAuthoritative(*afterBioSnap);
    };
    cmd.invert = [docPtr, beforeMol, beforeBioSnap]() {
        docPtr->molecule().restore(*beforeMol);
        docPtr->setBiopolymerStateAuthoritative(*beforeBioSnap);
    };
    return cmd;
}

double safeBondLength(const DocumentState& doc) {
    const double bl = doc.drawingStyle().bondLength;
    return (bl > 1e-3) ? bl : 1.5;
}

bool validateChainEditableForR1(const BiopolymerState& state, int chainId, QString* outReason) {
    const BiopolymerChain* chain = state.chain(chainId);
    if (!chain) {
        if (outReason) *outReason = QStringLiteral("Chain %1 does not exist").arg(chainId);
        return false;
    }
    if (!chain->isValid) {
        if (outReason) *outReason = QStringLiteral("Chain %1 is invalidated and cannot be edited").arg(chainId);
        return false;
    }
    if (!BiopolymerState::isPolymerTypeSupported(chain->polymerType)) {
        if (outReason) *outReason = QStringLiteral("Unsupported polymer type on chain %1").arg(chainId);
        return false;
    }
    if (chainHasM6Features(state, chainId, outReason)) {
        return false;
    }
    for (int rid : chain->residueIds) {
        const BiopolymerResidue* r = state.residue(rid);
        if (!r || !r->isValid) {
            if (outReason) *outReason = QStringLiteral("Residue %1 in chain %2 is invalidated").arg(rid).arg(chainId);
            return false;
        }
    }
    return true;
}

std::pair<EditCommand, int> insertAtPositionInternal(DocumentState& doc,
                                                     int chainId,
                                                     int insertPos1Based,
                                                     const QString& symbol,
                                                     double x,
                                                     double y,
                                                     bool useExplicitPos) {
    const BiopolymerState& liveBio = doc.biopolymerState();
    QString err;
    if (!validateChainEditableForR1(liveBio, chainId, &err)) {
        return {EditCommand{}, -1};
    }
    const BiopolymerChain* chain = liveBio.chain(chainId);
    const PolymerType type = chain->polymerType;
    const int L = chain->residueIds.size();

    const IndigoMonomerAdapter adapter;
    const MonomerTemplate* tpl = adapter.templateForSymbol(symbol, type);
    if (!tpl || tpl->ambiguous || tpl->smiles.isEmpty()) {
        return {EditCommand{}, -1};
    }

    EditableMolecule& mol = doc.molecule();
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const EditableMolecule::IdCounters beforeMolCounters = mol.idCounters();
    BiopolymerState beforeBio(liveBio);
    BiopolymerState candidateBio(liveBio);
    candidateBio.clampIdCounters(effectiveIdFloor(doc));

    if (insertPos1Based < 1 || insertPos1Based > L + 1) {
        return {EditCommand{}, -1};
    }

    ChainExpansionResult exp;
    if (L == 0) {
        ChainExpansionOptions opts;
        opts.chainName = chain->name;
        opts.existingChainId = chainId;
        opts.centerX = useExplicitPos ? x : 0.0;
        opts.centerY = useExplicitPos ? y : 0.0;
        opts.bondLength = safeBondLength(doc);
        const QString p5 = chain->phosphate5Prime.name.trimmed();
        const QString p3 = chain->phosphate3Prime.name.trimmed();
        opts.has5PrimePhosphate = (p5 == QLatin1String("5'-PO4") || p5 == QLatin1String("5'-P"));
        opts.has3PrimePhosphate = (p3 == QLatin1String("3'-PO4") || p3 == QLatin1String("3'-P"));
        exp = adapter.expandChain(mol, candidateBio, type, {symbol}, opts);
    } else {
        exp = adapter.insertResidueInChain(mol, candidateBio, chainId, insertPos1Based, symbol, safeBondLength(doc));
        if (exp.success && useExplicitPos && !exp.createdAtomIds.isEmpty()) {
            double sumX = 0.0, sumY = 0.0;
            int count = 0;
            for (AtomId aid : exp.createdAtomIds) {
                double ax = 0.0, ay = 0.0;
                if (mol.atomPos(aid, ax, ay)) {
                    sumX += ax;
                    sumY += ay;
                    ++count;
                }
            }
            if (count > 0) {
                const double dx = x - (sumX / static_cast<double>(count));
                const double dy = y - (sumY / static_cast<double>(count));
                for (AtomId aid : exp.createdAtomIds) {
                    double ax = 0.0, ay = 0.0;
                    if (mol.atomPos(aid, ax, ay)) {
                        mol.setAtomPos(aid, ax + dx, ay + dy);
                    }
                }
            }
        }
    }

    if (!exp.success || exp.residueIds.isEmpty()) {
        mol.restore(*beforeMol);
        mol.setIdCounters(beforeMolCounters);
        return {EditCommand{}, -1};
    }

    auto afterMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*beforeMol);
    mol.setIdCounters(beforeMolCounters);

    snapTx.commit();
    return {makeMolAndBioCommand(doc, beforeMol, afterMol, beforeBio, candidateBio), exp.residueIds.first()};
}

} // namespace BiopolymerEditInternal

using namespace BiopolymerEditInternal;

// ========== BiopolymerEditCommandWrapper ==========

EditCommand BiopolymerEditCommandWrapper::wrap(BiopolymerEditCommand* cmd, DocumentState& doc) {
    std::shared_ptr<BiopolymerEditCommand> owned(cmd);
    if (!owned || !owned->isValid() || owned->isQuarantinedForRelease1()) {
        return EditCommand{};
    }
    auto wrapper = std::make_shared<BiopolymerEditCommandWrapper>(owned.get(), doc);
    // Keep `owned` alive across the wrapper's lifetime (wrapper constructed from raw ptr).
    EditCommand editCmd;
    editCmd.affectsChemistry = true;
    editCmd.biopolymerAuthoritative = true;
    editCmd.execute = [wrapper, owned]() {
        wrapper->execute();
    };
    editCmd.invert = [wrapper, owned]() {
        wrapper->unexecute();
    };
    return editCmd;
}

BiopolymerEditCommandWrapper::BiopolymerEditCommandWrapper(
        BiopolymerEditCommand* command, DocumentState& document)
    : m_command(command, [](BiopolymerEditCommand*) {}), m_document(document) {
    Q_ASSERT(command != nullptr);
}

BiopolymerEditCommandWrapper::~BiopolymerEditCommandWrapper() = default;

void BiopolymerEditCommandWrapper::execute() {
    m_command->execute(m_document.molecule(), m_document.biopolymerState());
}

void BiopolymerEditCommandWrapper::unexecute() {
    m_command->invert(m_document.molecule(), m_document.biopolymerState());
}

bool BiopolymerEditCommandWrapper::canUndo() const {
    return m_command && m_command->isValid() && !m_command->isQuarantinedForRelease1();
}

QString BiopolymerEditCommandWrapper::description() const {
    return m_command ? m_command->description() : QString();
}

bool BiopolymerEditCommandWrapper::isSignificant() const {
    return true;
}

void BiopolymerEditCommandWrapper::setSignificant(bool significant) {
    Q_UNUSED(significant);
}

BiopolymerEditCommand* BiopolymerEditCommandWrapper::command() const {
    return m_command.get();
}

BiopolymerEditCommand* BiopolymerEditCommandWrapper::takeCommand() {
    return m_command.get();
}

// ========== BiopolymerEditToken ==========

bool BiopolymerEditToken::matches(const DocumentState& doc) const {
    return valid &&
           editRevision == doc.editRevision() &&
           chemistryRevision == doc.chemistryRevision() &&
           idHighWater == doc.biopolymerIdHighWater();
}

// ========== BiopolymerStateMutator ==========

BiopolymerStateMutator::BiopolymerStateMutator(DocumentState& doc)
    : m_document(doc) {
}

BiopolymerStateMutator::~BiopolymerStateMutator() = default;

BiopolymerEditToken BiopolymerStateMutator::captureToken() const {
    BiopolymerEditToken tok;
    tok.valid = true;
    tok.editRevision = m_document.editRevision();
    tok.chemistryRevision = m_document.chemistryRevision();
    tok.idHighWater = m_document.biopolymerIdHighWater();
    return tok;
}

BiopolymerEditPreview BiopolymerStateMutator::previewInsertResidue(int chainId,
                                                                   int insertPosition1Based,
                                                                   const QString& symbol) const {
    BiopolymerEditPreview preview;
    preview.token = captureToken();
    preview.chainId = chainId;
    const BiopolymerState& state = m_document.biopolymerState();
    if (!validateChainEditableForR1(state, chainId, &preview.errorMessage)) {
        return preview;
    }
    const BiopolymerChain* chain = state.chain(chainId);
    const int L = chain->residueIds.size();
    const int minPos = 1;
    const int maxPos = L + 1;
    if (insertPosition1Based < minPos || insertPosition1Based > maxPos) {
        preview.errorMessage = QStringLiteral("Insert position %1 out of range [%2..%3]")
                                   .arg(insertPosition1Based).arg(minPos).arg(maxPos);
        return preview;
    }
    const IndigoMonomerAdapter adapter;
    const MonomerTemplate* tpl = adapter.templateForSymbol(symbol, chain->polymerType);
    if (!tpl || tpl->ambiguous || tpl->smiles.isEmpty()) {
        preview.errorMessage = QStringLiteral("Invalid or ambiguous monomer '%1'").arg(symbol);
        return preview;
    }
    preview.valid = true;
    preview.netResidueDelta = 1;
    preview.summary = QStringLiteral("Insert %1 into chain %2 at position %3")
                          .arg(tpl->symbol, chain->name).arg(insertPosition1Based);
    return preview;
}

BiopolymerEditPreview BiopolymerStateMutator::previewReplaceResidueRange(int chainId,
                                                                         int startPosition1Based,
                                                                         int endPosition1Based,
                                                                         const QStringList& newSymbols) const {
    BiopolymerEditPreview preview;
    preview.token = captureToken();
    preview.chainId = chainId;
    const BiopolymerState& state = m_document.biopolymerState();
    if (!validateChainEditableForR1(state, chainId, &preview.errorMessage)) {
        return preview;
    }
    const BiopolymerChain* chain = state.chain(chainId);
    const int L = chain->residueIds.size();
    if (L <= 0 || startPosition1Based < 1 || endPosition1Based < startPosition1Based || endPosition1Based > L) {
        preview.errorMessage = QStringLiteral("Replace range [%1..%2] out of bounds [1..%3]")
                                   .arg(startPosition1Based).arg(endPosition1Based).arg(L);
        return preview;
    }
    if (newSymbols.isEmpty()) {
        preview.errorMessage = QStringLiteral("Replacement sequence cannot be empty");
        return preview;
    }
    const IndigoMonomerAdapter adapter;
    for (const QString& sym : newSymbols) {
        const MonomerTemplate* tpl = adapter.templateForSymbol(sym, chain->polymerType);
        if (!tpl || tpl->ambiguous || tpl->smiles.isEmpty()) {
            preview.errorMessage = QStringLiteral("Invalid or ambiguous replacement monomer '%1'").arg(sym);
            return preview;
        }
    }
    for (int i = startPosition1Based - 1; i < endPosition1Based; ++i) {
        preview.affectedResidueIds.append(chain->residueIds[i]);
    }
    preview.valid = true;
    preview.netResidueDelta = static_cast<int>(newSymbols.size()) - (endPosition1Based - startPosition1Based + 1);
    preview.summary = QStringLiteral("Replace residues %1-%2 in chain %3 with %4 residue(s)")
                          .arg(startPosition1Based).arg(endPosition1Based).arg(chain->name).arg(newSymbols.size());
    return preview;
}

BiopolymerEditPreview BiopolymerStateMutator::previewDeleteResidueRange(int chainId,
                                                                        int startPosition1Based,
                                                                        int endPosition1Based) const {
    BiopolymerEditPreview preview;
    preview.token = captureToken();
    preview.chainId = chainId;
    const BiopolymerState& state = m_document.biopolymerState();
    if (!validateChainEditableForR1(state, chainId, &preview.errorMessage)) {
        return preview;
    }
    const BiopolymerChain* chain = state.chain(chainId);
    const int L = chain->residueIds.size();
    if (L <= 0 || startPosition1Based < 1 || endPosition1Based < startPosition1Based || endPosition1Based > L) {
        preview.errorMessage = QStringLiteral("Delete range [%1..%2] out of bounds [1..%3]")
                                   .arg(startPosition1Based).arg(endPosition1Based).arg(L);
        return preview;
    }
    for (int i = startPosition1Based - 1; i < endPosition1Based; ++i) {
        preview.affectedResidueIds.append(chain->residueIds[i]);
    }
    preview.valid = true;
    preview.netResidueDelta = -(endPosition1Based - startPosition1Based + 1);
    preview.summary = QStringLiteral("Delete residues %1-%2 from chain %3")
                          .arg(startPosition1Based).arg(endPosition1Based).arg(chain->name);
    return preview;
}

BiopolymerEditPreview BiopolymerStateMutator::previewRemoveChain(int chainId) const {
    BiopolymerEditPreview preview;
    preview.token = captureToken();
    preview.chainId = chainId;
    const BiopolymerState& state = m_document.biopolymerState();
    const BiopolymerChain* chain = state.chain(chainId);
    if (!chain) {
        preview.errorMessage = QStringLiteral("Chain %1 does not exist").arg(chainId);
        return preview;
    }
    if (!chain->residueIds.isEmpty()) {
        if (chainHasM6Features(state, chainId, &preview.errorMessage)) {
            return preview;
        }
    }
    preview.affectedResidueIds = chain->residueIds;
    preview.valid = true;
    preview.netResidueDelta = -static_cast<int>(chain->residueIds.size());
    preview.summary = QStringLiteral("Remove chain %1").arg(chain->name);
    return preview;
}

std::pair<EditCommand, int> BiopolymerStateMutator::commitInsertResidue(const BiopolymerEditToken& token,
                                                                        int chainId,
                                                                        int insertPosition1Based,
                                                                        const QString& symbol) {
    if (!token.matches(m_document)) return {EditCommand{}, -1};
    return insertAtPositionInternal(m_document, chainId, insertPosition1Based, symbol, 0.0, 0.0, false);
}

std::pair<EditCommand, QList<int>> BiopolymerStateMutator::commitReplaceResidueRange(
    const BiopolymerEditToken& token,
    int chainId,
    int startPosition1Based,
    int endPosition1Based,
    const QStringList& newSymbols) {
    if (!token.matches(m_document)) return {EditCommand{}, {}};
    return replaceResidueRange(chainId, startPosition1Based, endPosition1Based, newSymbols);
}

EditCommand BiopolymerStateMutator::commitDeleteResidueRange(const BiopolymerEditToken& token,
                                                             int chainId,
                                                             int startPosition1Based,
                                                             int endPosition1Based) {
    if (!token.matches(m_document)) return EditCommand{};
    return deleteResidueRange(chainId, startPosition1Based, endPosition1Based);
}

EditCommand BiopolymerStateMutator::commitRemoveChain(const BiopolymerEditToken& token, int chainId) {
    if (!token.matches(m_document)) return EditCommand{};
    return removeChain(chainId);
}

