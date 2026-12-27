// src/app/molecule/BiopolymerImportCommands.cpp
#include "BiopolymerImportCommands.h"
#include "BiopolymerImportSession.h"
#include "BiopolymerState.h"
#include "DocumentState.h"
#include "ProjectFile.h"
#include <QDebug>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QtConcurrent/QtConcurrent>

// ========== BiopolymerImportCommand ==========

BiopolymerImportCommand::~BiopolymerImportCommand() = default;

// ========== ImportAsNewDocumentCommand Implementation ==========

ImportAsNewDocumentCommand::ImportAsNewDocumentCommand(const QString& sourceText,
                                                       const QString& format,
                                                       const QString& sourceFormat)
    : sourceText(sourceText), format(format), sourceFormat(sourceFormat) {
}

ImportAsNewDocumentCommand::~ImportAsNewDocumentCommand() {
    if (owned) {
        delete previousBiopolymerState;
    }
}

void ImportAsNewDocumentCommand::perform(EditableMolecule& molecule, BiopolymerState& state) {
    capturePreviousState(molecule, state);

    BiopolymerImportSession session;
    session.setOptions(ImportOptions());
    session.setSourceText(sourceText);
    if (!format.trimmed().isEmpty()) {
        const ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) session.setFormat(fmt);
    }
    session.parse();
    if (!session.canCommit()) {
        return;
    }

    const EditableMolecule::IdCounters savedMolCounters = molecule.idCounters();
    const BiopolymerIdCounters floor = state.biopolymerIdCounters();
    molecule.loadFrom(QString(), false, false);
    molecule.setIdCounters(savedMolCounters);
    BiopolymerState nextState;
    nextState.clampIdCounters(floor);
    if (session.commitToState(nextState, molecule)) {
        state = std::move(nextState);
    } else {
        revert(molecule, state);
    }
}

void ImportAsNewDocumentCommand::revert(EditableMolecule& molecule, BiopolymerState& state) {
    if (previousMoleculeSnapshot) {
        molecule.restore(*previousMoleculeSnapshot);
    }
    if (previousBiopolymerState) {
        const BiopolymerIdCounters floor = state.biopolymerIdCounters();
        state = *previousBiopolymerState;
        state.clampIdCounters(floor);
    }
}

QString ImportAsNewDocumentCommand::description() const {
    return QStringLiteral("Import biopolymer as new document from %1")
        .arg(sourceFormat.isEmpty() ? QStringLiteral("text") : sourceFormat);
}

void ImportAsNewDocumentCommand::capturePreviousState(EditableMolecule& molecule, BiopolymerState& state) {
    if (owned) {
        delete previousBiopolymerState;
        previousBiopolymerState = nullptr;
        owned = false;
    }
    previousMoleculeSnapshot = std::make_shared<MoleculeSnapshot>(molecule.snapshot());
    previousBiopolymerState = new BiopolymerState(state);
    owned = true;
}

// ========== ReplaceDocumentCommand Implementation ==========

ReplaceDocumentCommand::ReplaceDocumentCommand(const QString& sourceText,
                                               const QString& format,
                                               const QString& sourceFormat)
    : sourceText(sourceText), format(format), sourceFormat(sourceFormat) {
}

ReplaceDocumentCommand::~ReplaceDocumentCommand() {
    if (owned) {
        delete previousBiopolymerState;
    }
}

void ReplaceDocumentCommand::perform(EditableMolecule& molecule, BiopolymerState& state) {
    capturePreviousState(molecule, state);

    BiopolymerImportSession session;
    session.setOptions(ImportOptions());
    session.setSourceText(sourceText);
    if (!format.trimmed().isEmpty()) {
        const ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) session.setFormat(fmt);
    }
    session.parse();
    if (!session.canCommit()) {
        return;
    }

    const EditableMolecule::IdCounters savedMolCounters = molecule.idCounters();
    const BiopolymerIdCounters floor = state.biopolymerIdCounters();
    molecule.loadFrom(QString(), false, false);
    molecule.setIdCounters(savedMolCounters);
    BiopolymerState nextState;
    nextState.clampIdCounters(floor);
    if (session.commitToState(nextState, molecule)) {
        state = std::move(nextState);
    } else {
        revert(molecule, state);
    }
}

void ReplaceDocumentCommand::revert(EditableMolecule& molecule, BiopolymerState& state) {
    if (previousMoleculeSnapshot) {
        molecule.restore(*previousMoleculeSnapshot);
    }
    if (previousBiopolymerState) {
        const BiopolymerIdCounters floor = state.biopolymerIdCounters();
        state = *previousBiopolymerState;
        state.clampIdCounters(floor);
    }
}

QString ReplaceDocumentCommand::description() const {
    return QStringLiteral("Replace document with imported biopolymer from %1")
        .arg(sourceFormat.isEmpty() ? QStringLiteral("text") : sourceFormat);
}

void ReplaceDocumentCommand::capturePreviousState(EditableMolecule& molecule, BiopolymerState& state) {
    if (owned) {
        delete previousBiopolymerState;
        previousBiopolymerState = nullptr;
        owned = false;
    }
    previousMoleculeSnapshot = std::make_shared<MoleculeSnapshot>(molecule.snapshot());
    previousBiopolymerState = new BiopolymerState(state);
    owned = true;
}

// ========== BiopolymerImportManager Implementation ==========

BiopolymerImportManager::BiopolymerImportManager() = default;

ParseResult BiopolymerImportManager::validateInput(const QString& text, const QString& format) {
    BiopolymerImportSession session;
    session.setSourceText(text);
    if (!format.isEmpty()) {
        const ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) session.setFormat(fmt);
    }
    return session.parse();
}

bool BiopolymerImportManager::canImport(const QString& text, const QString& format) {
    const ParseResult result = validateInput(text, format);
    return result.success && result.canAttemptCommit();
}

QList<QString> BiopolymerImportManager::supportedFormats() {
    QList<QString> formats;
    for (ImportFormat fmt : ImportFormatRegistry::allFormats()) {
        formats.append(ImportFormatRegistry::formatName(fmt));
    }
    return formats;
}

QString BiopolymerImportManager::detectFormat(const QString& text) {
    BiopolymerImportSession session;
    session.setSourceText(text);
    return ImportFormatRegistry::formatName(session.detectFormat().format);
}

BiopolymerImportManager::ImportResult BiopolymerImportManager::importFromText(
    EditableMolecule& molecule, BiopolymerState& bioState,
    const QString& text, const QString& format, ImportMode mode) {
    return importFromText(molecule, bioState, text, ImportOptions(), format, mode);
}

BiopolymerImportManager::ImportResult BiopolymerImportManager::importFromText(
    EditableMolecule& molecule, BiopolymerState& bioState,
    const QString& text, const ImportOptions& options,
    const QString& format, ImportMode mode) {
    BiopolymerImportSession session;
    session.setOptions(options);
    session.setSourceText(text);
    if (!format.trimmed().isEmpty()) {
        const ImportFormat fmt = ImportFormatRegistry::formatByName(format);
        if (fmt != ImportFormat::Unknown) session.setFormat(fmt);
    }
    session.parse();
    return doImport(molecule, bioState, session, mode);
}

BiopolymerImportCommand* BiopolymerImportManager::createImportCommand(
    const QString& sourceText, const QString& format, ImportMode mode) {
    switch (mode) {
        case ImportMode::Replace:
            return new ReplaceDocumentCommand(sourceText, format,
                                              format.isEmpty() ? QStringLiteral("text") : format);
        case ImportMode::OpenAsNew:
        default:
            return new ImportAsNewDocumentCommand(sourceText, format,
                                                  format.isEmpty() ? QStringLiteral("text") : format);
    }
}

BiopolymerImportSession* BiopolymerImportManager::startImportSession(
    const QString& text, const ImportOptions& options) {
    abortImportSession(m_currentSession);
    m_currentSession = new BiopolymerImportSession(text, options);
    return m_currentSession;
}

BiopolymerImportSession* BiopolymerImportManager::continueImportSession(BiopolymerImportSession* session) {
    return session;
}

BiopolymerImportManager::ImportResult BiopolymerImportManager::commitImportSession(
    BiopolymerImportSession* session, EditableMolecule& molecule,
    BiopolymerState& bioState, ImportMode mode) {
    if (!session) {
        return ImportResult{false, QStringLiteral("No active import session"), 0, 0, 0, 0, {}, {}};
    }
    const ImportResult result = doImport(molecule, bioState, *session, mode);
    abortImportSession(session);
    return result;
}

BiopolymerImportManager::ImportResult BiopolymerImportManager::importWithTabHost(
    BiopolymerTabHost& host, BiopolymerImportSession& session, ImportMode mode) {
    ImportResult result;
    if (!session.isParsed()) session.parse();
    if (!session.canCommit()) {
        result.errorMessage = QStringLiteral("Cannot commit due to validation errors");
        for (const auto& issue : session.blockingIssues()) result.validationIssues.append(issue.toString());
        for (const auto& issue : session.warnings()) result.warnings.append(issue.toString());
        return result;
    }

    if (mode == ImportMode::Replace) {
        DocumentState* doc = host.documentStateForTab(host.activeTabId());
        if (!doc) {
            result.errorMessage = QStringLiteral("No active document tab");
            return result;
        }
        QString err;
        if (!doc->importBiopolymerReplace(session, &err)) {
            result.errorMessage = err;
            return result;
        }
        result.success = true;
        result.chainCount = doc->biopolymerState().chainCount();
        result.residueCount = doc->biopolymerState().totalResidueCount();
        result.atomCount = doc->molecule().atomCount();
        result.bondCount = doc->molecule().bondCount();
        return result;
    }

    // OpenAsNew: create a fresh tab; drop it and restore previous tab on any failure.
    const int tabId = host.createFreshTab();
    if (tabId < 0) {
        result.errorMessage = QStringLiteral("Failed to create new tab for import");
        return result;
    }
    DocumentState* freshDoc = host.documentStateForTab(tabId);
    if (!freshDoc) {
        host.dropFreshTab(tabId);
        result.errorMessage = QStringLiteral("New tab has no DocumentState");
        return result;
    }

    if (!session.commitToState(freshDoc->biopolymerState(), freshDoc->molecule())) {
        host.dropFreshTab(tabId);
        result.errorMessage = QStringLiteral("Failed to commit biopolymer import into new tab");
        return result;
    }
    freshDoc->syncAndClampBiopolymerHighWater();
    freshDoc->clearHistory();
    freshDoc->markContentReplaced();
    freshDoc->markDirty();
    host.activateTab(tabId);

    result.success = true;
    result.chainCount = freshDoc->biopolymerState().chainCount();
    result.residueCount = freshDoc->biopolymerState().totalResidueCount();
    result.atomCount = freshDoc->molecule().atomCount();
    result.bondCount = freshDoc->molecule().bondCount();
    return result;
}

void BiopolymerImportManager::abortImportSession(BiopolymerImportSession* session) {
    if (session == m_currentSession) {
        m_currentSession = nullptr;
    }
    delete session;
}

BiopolymerImportManager::BatchImportResult BiopolymerImportManager::batchImport(
    const QList<QString>& texts, EditableMolecule& molecule,
    BiopolymerState& bioState, ImportMode mode) {
    BatchImportResult result;
    for (const QString& text : texts) {
        const ImportResult importResult = importFromText(molecule, bioState, text, QString(), mode);
        result.results.append(importResult);
        if (importResult.success) result.successCount++;
        else result.failureCount++;
    }
    return result;
}

BiopolymerImportManager::ImportResult BiopolymerImportManager::doImport(
    EditableMolecule& molecule, BiopolymerState& bioState,
    BiopolymerImportSession& session, ImportMode mode) {
    ImportResult result;
    if (!session.isParsed()) {
        session.parse();
    }
    if (!session.canCommit()) {
        result.errorMessage = QStringLiteral("Cannot commit due to validation errors");
        for (const auto& issue : session.blockingIssues()) result.validationIssues.append(issue.toString());
        for (const auto& issue : session.warnings()) result.warnings.append(issue.toString());
        return result;
    }

    auto previousMoleculeSnapshot = std::make_shared<MoleculeSnapshot>(molecule.snapshot());
    auto previousBiopolymerState = new BiopolymerState(bioState);
    const EditableMolecule::IdCounters savedMolCounters = molecule.idCounters();
    const BiopolymerIdCounters floor = bioState.biopolymerIdCounters();

    try {
        BiopolymerState candidateBio;
        if (mode == ImportMode::OpenAsNew || mode == ImportMode::Replace) {
            molecule.loadFrom(QString(), false, false);
            molecule.setIdCounters(savedMolCounters);
            candidateBio.clampIdCounters(floor);
        } else {
            candidateBio = bioState;
        }

        if (!session.commitToState(candidateBio, molecule)) {
            restorePreviousState(molecule, bioState, previousMoleculeSnapshot, previousBiopolymerState);
            delete previousBiopolymerState;
            result.errorMessage = QStringLiteral("Failed to commit import");
            return result;
        }
        bioState = std::move(candidateBio);
        result.success = true;
        result.chainCount = bioState.chainCount();
        result.residueCount = bioState.totalResidueCount();
        result.atomCount = molecule.atomCount();
        result.bondCount = molecule.bondCount();
    } catch (...) {
        restorePreviousState(molecule, bioState, previousMoleculeSnapshot, previousBiopolymerState);
        delete previousBiopolymerState;
        result.errorMessage = QStringLiteral("Exception during import");
        return result;
    }

    delete previousBiopolymerState;
    return result;
}

void BiopolymerImportManager::restorePreviousState(
    EditableMolecule& molecule,
    BiopolymerState& bioState,
    const std::shared_ptr<MoleculeSnapshot>& previousMoleculeSnapshot,
    BiopolymerState* previousBiopolymerState) const {
    if (previousMoleculeSnapshot) {
        molecule.restore(*previousMoleculeSnapshot);
    }
    if (previousBiopolymerState) {
        const BiopolymerIdCounters floor = bioState.biopolymerIdCounters();
        bioState = *previousBiopolymerState;
        bioState.clampIdCounters(floor);
    }
}

// ========== BiopolymerAsyncImportCoordinator Implementation ==========

BiopolymerAsyncImportCoordinator::BiopolymerAsyncImportCoordinator(QObject* parent)
    : QObject(parent) {
}

void BiopolymerAsyncImportCoordinator::cancel() {
    if (m_activeCancel) {
        m_activeCancel->store(true, std::memory_order_release);
    }
    m_activeRequestId = 0;
}

BiopolymerImportRequestToken BiopolymerAsyncImportCoordinator::submit(
    BiopolymerTabHost& host,
    const BiopolymerImportSession& session,
    BiopolymerImportManager::ImportMode mode) {
    // Cancel any prior in-flight import request.
    if (m_activeCancel) {
        m_activeCancel->store(true, std::memory_order_release);
    }

    BiopolymerImportRequestToken token;
    token.requestId = m_nextRequestId++;
    token.docId = host.activeTabId();
    DocumentState* activeDoc = host.documentStateForTab(token.docId);
    token.docRev = activeDoc ? activeDoc->editRevision() : 0;
    token.draftRev = session.draftRevision();
    token.mode = mode;

    m_currentDraftRev = token.draftRev;
    m_activeRequestId = token.requestId;
    m_activeCancel = std::make_shared<std::atomic<bool>>(false);
    ++m_inFlightCount;

    const BiopolymerImportSession sessionSnapshot = session;
    const BiopolymerIdCounters idFloor = activeDoc
                                             ? activeDoc->biopolymerIdHighWater()
                                             : BiopolymerIdCounters{};
    const auto cancelFlag = m_activeCancel;
    QPointer<BiopolymerAsyncImportCoordinator> self(this);
    BiopolymerTabHost* hostPtr = &host;
    const std::weak_ptr<const std::atomic<bool>> hostAlive = host.lifetimeToken();

    (void)QtConcurrent::run([self, hostPtr, hostAlive, token, sessionSnapshot, idFloor, cancelFlag]() {
        bool workerOk = false;
        QString workerError;
        QJsonObject payload;

        if (!cancelFlag->load(std::memory_order_acquire)) {
            BiopolymerImportSession workerSession = sessionSnapshot;
            if (!workerSession.isParsed()) {
                const ParseResult pr = workerSession.parse();
                if (!pr.success && !workerSession.canCommit()) {
                    const auto blocking = workerSession.blockingIssues();
                    workerError = !blocking.isEmpty() ? blocking.first().toString() : pr.errorMessage;
                }
            } else if (workerSession.options().autoResolveAmbiguous &&
                       !workerSession.ambiguousSymbols().isEmpty()) {
                workerSession.autoResolveAllAmbiguous();
            }

            if (workerError.isEmpty() && !workerSession.canCommit()) {
                const auto blocking = workerSession.blockingIssues();
                workerError = !blocking.isEmpty()
                                  ? blocking.first().toString()
                                  : QStringLiteral("Import draft has blocking validation errors");
            } else if (workerError.isEmpty() && !cancelFlag->load(std::memory_order_acquire)) {
                EditableMolecule scratchMol;
                BiopolymerState scratchBio;
                scratchBio.clampIdCounters(idFloor);
                if (workerSession.commitToState(scratchBio, scratchMol)) {
                    if (!cancelFlag->load(std::memory_order_acquire)) {
                        payload = ProjectFile::toJsonWithBiopolymer(
                            scratchMol, DrawingStyle::defaults(), PageSettings::defaults(), scratchBio);
                        workerOk = !payload.isEmpty();
                        if (!workerOk) workerError = QStringLiteral("Failed to serialize expanded biopolymer");
                    }
                } else {
                    workerError = QStringLiteral("Failed to expand biopolymer sequence");
                }
            }
        }

        if (!self) return;
        QMetaObject::invokeMethod(
            self,
            [self, hostPtr, hostAlive, token, cancelFlag, workerOk, workerError, payload]() {
                if (!self) return;
                self->m_inFlightCount = std::max(0, self->m_inFlightCount - 1);

                const bool cancelledOrSuperseded =
                    cancelFlag->load(std::memory_order_acquire) ||
                    token.requestId != self->m_activeRequestId ||
                    token.draftRev != self->m_currentDraftRev;
                if (cancelledOrSuperseded) {
                    emit self->importCompleted(token.requestId, false, true, QStringLiteral("Import cancelled or superseded"), -1);
                    return;
                }

                self->m_activeRequestId = 0;

                if (!workerOk) {
                    emit self->importCompleted(token.requestId, false, false, workerError, -1);
                    return;
                }

                const auto aliveLock = hostAlive.lock();
                if (!aliveLock || !aliveLock->load(std::memory_order_acquire)) {
                    emit self->importCompleted(token.requestId, false, true, QStringLiteral("Tab host destroyed"), -1);
                    return;
                }

                if (token.mode == BiopolymerImportManager::ImportMode::Replace) {
                    DocumentState* doc = hostPtr->documentStateForTab(token.docId);
                    if (!doc || doc->editRevision() != token.docRev) {
                        emit self->importCompleted(token.requestId, false, true, QStringLiteral("Target document changed or closed"), -1);
                        return;
                    }

                    QString replaceErr;
                    if (!doc->applyBiopolymerPayloadReplace(payload, &replaceErr)) {
                        emit self->importCompleted(token.requestId, false, false,
                                                   replaceErr.isEmpty() ? QStringLiteral("Failed to apply biopolymer replacement") : replaceErr,
                                                   -1);
                        return;
                    }
                    emit self->importCompleted(token.requestId, true, false, QString(), token.docId);
                    return;
                }

                // OpenAsNew mode: open into a fresh tab, keeping existing dirty tabs intact.
                const int tabId = hostPtr->createFreshTab();
                DocumentState* freshDoc = (tabId >= 0) ? hostPtr->documentStateForTab(tabId) : nullptr;
                if (!freshDoc) {
                    if (tabId >= 0) hostPtr->dropFreshTab(tabId);
                    emit self->importCompleted(token.requestId, false, false, QStringLiteral("Failed to create new tab"), -1);
                    return;
                }

                DrawingStyle style = freshDoc->drawingStyle();
                PageSettings page = freshDoc->pageSettings();
                if (!ProjectFile::fromJsonWithBiopolymer(payload, freshDoc->molecule(), style, page, freshDoc->biopolymerState())) {
                    hostPtr->dropFreshTab(tabId);
                    emit self->importCompleted(token.requestId, false, false, QStringLiteral("Failed to load expanded biopolymer into new tab"), -1);
                    return;
                }
                freshDoc->syncAndClampBiopolymerHighWater();
                freshDoc->clearHistory();
                freshDoc->markContentReplaced();
                freshDoc->markDirty();
                hostPtr->activateTab(tabId);
                emit self->importCompleted(token.requestId, true, false, QString(), tabId);
            },
            Qt::QueuedConnection);
    });

    return token;
}
