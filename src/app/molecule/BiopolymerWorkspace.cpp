// src/app/molecule/BiopolymerWorkspace.cpp
#include "BiopolymerWorkspace.h"

#include "BiopolymerEditCommandWrapper.h"
#include "BiopolymerExportSession.h"
#include "BiopolymerImportCommands.h"
#include "BiopolymerImportSession.h"
#include "BiopolymerTabHost.h"
#include "BiopolymerVectorExport.h"
#include "DocumentState.h"
#include "EditableMolecule.h"
#include "IndigoMonomerAdapter.h"

#include <QFile>
#include <QSaveFile>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace {

constexpr double kPi = 3.14159265358979323846;

void translateResidueAtomsTo(EditableMolecule& mol, const QList<AtomId>& atomIds, double targetX, double targetY) {
    if (atomIds.isEmpty()) return;
    const AtomId centralAtom = atomIds.first();
    double origX = 0.0;
    double origY = 0.0;
    const bool hadOrig = mol.atomPos(centralAtom, origX, origY);
    const double dx = targetX - origX;
    const double dy = targetY - origY;
    mol.setAtomPos(centralAtom, targetX, targetY);
    if (hadOrig) {
        for (int i = 1; i < atomIds.size(); ++i) {
            double rx = 0.0;
            double ry = 0.0;
            if (mol.atomPos(atomIds[i], rx, ry)) {
                mol.setAtomPos(atomIds[i], rx + dx, ry + dy);
            }
        }
    }
}

QString directionLabelForType(PolymerType type) {
    if (type == PolymerType::Peptide) return QStringLiteral("N\u2192C");
    if (type == PolymerType::DNA || type == PolymerType::RNA) return QStringLiteral("5'\u21923'");
    return QString();
}

PolymerType parsePolymerTypeArg(const QString& s) {
    const QString up = s.trimmed().toUpper();
    if (up.isEmpty() || up == QLatin1String("AUTO") || up == QLatin1String("UNKNOWN")) return PolymerType::Unknown;
    if (up == QLatin1String("DNA")) return PolymerType::DNA;
    if (up == QLatin1String("RNA")) return PolymerType::RNA;
    if (up == QLatin1String("PEPTIDE") || up == QLatin1String("PROTEIN")) return PolymerType::Peptide;
    return PolymerType::Peptide;
}

QStringList splitSequenceSymbols(const QString& raw, PolymerType type) {
    QStringList out;
    const QString cleaned = raw.trimmed().toUpper();
    static const QRegularExpression kExplicitSep(QStringLiteral("[,\\-]+"));
    static const QRegularExpression kSeqSep(QStringLiteral("[\\s,\\-]+"));
    if (cleaned.contains(kExplicitSep)) {
        return cleaned.split(kSeqSep, Qt::SkipEmptyParts);
    }
    if (cleaned.contains(kSeqSep)) {
        const QStringList parts = cleaned.split(kSeqSep, Qt::SkipEmptyParts);
        const IndigoMonomerAdapter adapter;
        bool allKnown = true;
        bool anyMultiLetterSymbol = false;
        for (const QString& p : parts) {
            const bool known = adapter.isValidSymbol(p, type);
            if (!known) allKnown = false;
            if (known && p.size() > 1) anyMultiLetterSymbol = true;
        }
        // Grouped one-letter input ("ACGT ACGT") is split per character below. If any token is a
        // multi-letter symbol ("Ala Gyl"), the input is a token list: keep the tokens, so a typo is
        // reported by the caller instead of being read as a different one-letter sequence.
        if (allKnown || anyMultiLetterSymbol) return parts;
    }
    for (QChar ch : cleaned) {
        if (!ch.isSpace()) out.append(QString(ch));
    }
    return out;
}

QString terminalSummary(const TerminalGroup& t) {
    return t.name.isEmpty() ? QStringLiteral("\u2014") : t.name;
}

ExportFormat parseExportFormatArg(const QString& formatName) {
    const QString low = formatName.trimmed().toLower();
    if (low == QLatin1String("sequence")) return ExportFormat::Sequence;
    if (low == QLatin1String("fasta")) return ExportFormat::Fasta;
    if (low == QLatin1String("helm")) return ExportFormat::Helm;
    if (low == QLatin1String("idt")) return ExportFormat::Idt;
    if (low == QLatin1String("axolabs")) return ExportFormat::AxoLabs;
    return ExportFormat::Unknown;
}

ImportFormat parseImportFormatArg(const QString& formatName) {
    const QString low = formatName.trimmed().toLower();
    if (low.isEmpty() || low == QLatin1String("auto") || low == QLatin1String("auto-detect")) {
        return ImportFormat::Unknown;
    }
    return ImportFormatRegistry::formatByName(formatName);
}

QString severityString(ImportIssueSeverity s) {
    switch (s) {
    case ImportIssueSeverity::Error: return QStringLiteral("Error");
    case ImportIssueSeverity::Warning: return QStringLiteral("Warning");
    case ImportIssueSeverity::Info: return QStringLiteral("Info");
    }
    return QStringLiteral("Error");
}

} // namespace

// ========== BiopolymerSelectionEvent ==========

bool BiopolymerSelectionEvent::isEmpty() const {
    return atomIds.isEmpty() && bondIds.isEmpty() &&
           residueIds.isEmpty() && chainIds.isEmpty();
}

bool BiopolymerSelectionEvent::containsAtom(AtomId atomId) const { return atomIds.contains(atomId); }
bool BiopolymerSelectionEvent::containsResidue(int residueId) const { return residueIds.contains(residueId); }
bool BiopolymerSelectionEvent::containsChain(int chainId) const { return chainIds.contains(chainId); }
QSet<AtomId> BiopolymerSelectionEvent::allAtoms() const { return atomIds; }
QSet<int> BiopolymerSelectionEvent::allResidues() const { return residueIds; }
QSet<int> BiopolymerSelectionEvent::allChains() const { return chainIds; }

bool BiopolymerSelectionEvent::operator==(const BiopolymerSelectionEvent& other) const {
    return scope == other.scope &&
           atomIds == other.atomIds &&
           bondIds == other.bondIds &&
           residueIds == other.residueIds &&
           chainIds == other.chainIds &&
           isProgrammatic == other.isProgrammatic;
}

bool BiopolymerSelectionEvent::operator!=(const BiopolymerSelectionEvent& other) const {
    return !(*this == other);
}

// ========== BiopolymerVisibilityState ==========

bool BiopolymerVisibilityState::isChainVisible(int chainId) const {
    auto it = chainVisible.find(chainId);
    return (it != chainVisible.end()) ? it.value() : true;
}

bool BiopolymerVisibilityState::isResidueVisible(int residueId) const {
    auto it = residueVisible.find(residueId);
    return (it != residueVisible.end()) ? it.value() : true;
}

void BiopolymerVisibilityState::setChainVisible(int chainId, bool visible) { chainVisible[chainId] = visible; }
void BiopolymerVisibilityState::setResidueVisible(int residueId, bool visible) { residueVisible[residueId] = visible; }

void BiopolymerVisibilityState::reset() {
    chainVisible.clear();
    residueVisible.clear();
    showSideChains = true;
    showBackbone = true;
    showLabels = true;
}

// ========== BiopolymerWorkspaceState ==========

QMap<QString, QVariant> BiopolymerWorkspaceState::toJson() const {
    QMap<QString, QVariant> json;

    QMap<QString, QVariant> selectionJson;
    selectionJson["scope"] = static_cast<int>(selection.scope);
    selectionJson["isProgrammatic"] = selection.isProgrammatic;
    QList<QVariant> atomIdsList;
    for (AtomId id : selection.atomIds) atomIdsList.append(id);
    selectionJson["atomIds"] = atomIdsList;
    QList<QVariant> bondIdsList;
    for (BondId id : selection.bondIds) bondIdsList.append(id);
    selectionJson["bondIds"] = bondIdsList;
    QList<QVariant> residueIdsList;
    for (int id : selection.residueIds) residueIdsList.append(id);
    selectionJson["residueIds"] = residueIdsList;
    QList<QVariant> chainIdsList;
    for (int id : selection.chainIds) chainIdsList.append(id);
    selectionJson["chainIds"] = chainIdsList;
    json["selection"] = selectionJson;

    QMap<QString, QVariant> visibilityJson;
    QMap<QString, QVariant> chainVisibleJson;
    for (auto it = visibility.chainVisible.begin(); it != visibility.chainVisible.end(); ++it) {
        chainVisibleJson[QString::number(it.key())] = it.value();
    }
    visibilityJson["chainVisible"] = chainVisibleJson;
    QMap<QString, QVariant> residueVisibleJson;
    for (auto it = visibility.residueVisible.begin(); it != visibility.residueVisible.end(); ++it) {
        residueVisibleJson[QString::number(it.key())] = it.value();
    }
    visibilityJson["residueVisible"] = residueVisibleJson;
    visibilityJson["showSideChains"] = visibility.showSideChains;
    visibilityJson["showBackbone"] = visibility.showBackbone;
    visibilityJson["showLabels"] = visibility.showLabels;
    json["visibility"] = visibilityJson;

    QMap<QString, QVariant> layoutJson;
    layoutJson["strategy"] = static_cast<int>(layoutParams.strategy);
    layoutJson["bondLength"] = layoutParams.bondLength;
    layoutJson["bondAngle"] = layoutParams.bondAngle;
    layoutJson["circleRadius"] = layoutParams.circleRadius;
    layoutJson["circleStartAngle"] = layoutParams.circleStartAngle;
    layoutJson["margin"] = layoutParams.margin;
    layoutJson["autoCenter"] = layoutParams.autoCenter;
    json["layoutParams"] = layoutJson;

    QMap<QString, QVariant> syncJson;
    syncJson["syncSelection"] = syncOptions.syncSelection;
    syncJson["syncVisibility"] = syncOptions.syncVisibility;
    syncJson["syncLayout"] = syncOptions.syncLayout;
    syncJson["autoCenter"] = syncOptions.autoCenter;
    syncJson["maintainSelectionOnLayout"] = syncOptions.maintainSelectionOnLayout;
    syncJson["showSyncIndicators"] = syncOptions.showSyncIndicators;
    json["syncOptions"] = syncJson;

    QMap<QString, QVariant> placementsJson;
    for (auto it = residuePlacements.constBegin(); it != residuePlacements.constEnd(); ++it) {
        QMap<QString, QVariant> pObj;
        pObj["residueId"] = it.value().residueId;
        pObj["x"] = it.value().position.x();
        pObj["y"] = it.value().position.y();
        pObj["hasCustomPlacement"] = it.value().hasCustomPlacement;
        placementsJson[QString::number(it.key())] = pObj;
    }
    json["residuePlacements"] = placementsJson;
    json["activeChainId"] = activeChainId;
    json["anchorResidueId"] = anchorResidueId;
    return json;
}

BiopolymerWorkspaceState BiopolymerWorkspaceState::fromJson(const QMap<QString, QVariant>& json) {
    BiopolymerWorkspaceState state;

    const QMap<QString, QVariant> selectionJson = json.value("selection").toMap();
    state.selection.scope = static_cast<SelectionScope>(selectionJson.value("scope").toInt());
    state.selection.isProgrammatic = selectionJson.value("isProgrammatic").toBool();
    for (const QVariant& id : selectionJson.value("atomIds").toList()) state.selection.atomIds.insert(id.toInt());
    for (const QVariant& id : selectionJson.value("bondIds").toList()) state.selection.bondIds.insert(id.toInt());
    for (const QVariant& id : selectionJson.value("residueIds").toList()) state.selection.residueIds.insert(id.toInt());
    for (const QVariant& id : selectionJson.value("chainIds").toList()) state.selection.chainIds.insert(id.toInt());

    const QMap<QString, QVariant> visibilityJson = json.value("visibility").toMap();
    const QMap<QString, QVariant> chainVisibleJson = visibilityJson.value("chainVisible").toMap();
    for (auto it = chainVisibleJson.begin(); it != chainVisibleJson.end(); ++it) {
        state.visibility.chainVisible[it.key().toInt()] = it.value().toBool();
    }
    const QMap<QString, QVariant> residueVisibleJson = visibilityJson.value("residueVisible").toMap();
    for (auto it = residueVisibleJson.begin(); it != residueVisibleJson.end(); ++it) {
        state.visibility.residueVisible[it.key().toInt()] = it.value().toBool();
    }
    state.visibility.showSideChains = visibilityJson.value("showSideChains", true).toBool();
    state.visibility.showBackbone = visibilityJson.value("showBackbone", true).toBool();
    state.visibility.showLabels = visibilityJson.value("showLabels", true).toBool();

    const QMap<QString, QVariant> layoutJson = json.value("layoutParams").toMap();
    const int stratInt = layoutJson.value("strategy", static_cast<int>(PlacementStrategy::Snake)).toInt();
    if (stratInt == static_cast<int>(PlacementStrategy::Circle) ||
        stratInt == static_cast<int>(PlacementStrategy::Custom) ||
        stratInt == static_cast<int>(PlacementStrategy::FromTemplate)) {
        state.layoutParams.strategy = static_cast<PlacementStrategy>(stratInt);
    } else {
        state.layoutParams.strategy = PlacementStrategy::Snake;
    }
    if (layoutJson.contains("bondLength")) state.layoutParams.bondLength = layoutJson.value("bondLength").toDouble();
    if (layoutJson.contains("bondAngle")) state.layoutParams.bondAngle = layoutJson.value("bondAngle").toDouble();
    if (layoutJson.contains("circleRadius")) state.layoutParams.circleRadius = layoutJson.value("circleRadius").toDouble();
    if (layoutJson.contains("circleStartAngle")) state.layoutParams.circleStartAngle = layoutJson.value("circleStartAngle").toDouble();
    if (layoutJson.contains("margin")) state.layoutParams.margin = layoutJson.value("margin").toDouble();
    if (layoutJson.contains("autoCenter")) state.layoutParams.autoCenter = layoutJson.value("autoCenter").toBool();

    const QMap<QString, QVariant> syncJson = json.value("syncOptions").toMap();
    if (syncJson.contains("syncSelection")) state.syncOptions.syncSelection = syncJson.value("syncSelection").toBool();
    if (syncJson.contains("syncVisibility")) state.syncOptions.syncVisibility = syncJson.value("syncVisibility").toBool();
    if (syncJson.contains("syncLayout")) state.syncOptions.syncLayout = syncJson.value("syncLayout").toBool();
    if (syncJson.contains("autoCenter")) state.syncOptions.autoCenter = syncJson.value("autoCenter").toBool();
    if (syncJson.contains("maintainSelectionOnLayout")) state.syncOptions.maintainSelectionOnLayout = syncJson.value("maintainSelectionOnLayout").toBool();
    if (syncJson.contains("showSyncIndicators")) state.syncOptions.showSyncIndicators = syncJson.value("showSyncIndicators").toBool();

    const QMap<QString, QVariant> placementsJson = json.value("residuePlacements").toMap();
    for (auto it = placementsJson.constBegin(); it != placementsJson.constEnd(); ++it) {
        bool ok = false;
        const int resId = it.key().toInt(&ok);
        if (!ok) continue;
        const QMap<QString, QVariant> pObj = it.value().toMap();
        ResiduePlacement rp;
        rp.residueId = pObj.value("residueId", resId).toInt();
        rp.position = QPointF(pObj.value("x").toDouble(), pObj.value("y").toDouble());
        rp.hasCustomPlacement = pObj.value("hasCustomPlacement").toBool();
        state.residuePlacements.insert(resId, rp);
    }
    state.activeChainId = json.value("activeChainId", -1).toInt();
    state.anchorResidueId = json.value("anchorResidueId", -1).toInt();

    return state;
}

// ========== BiopolymerResidueListModel ==========

BiopolymerResidueListModel::BiopolymerResidueListModel(QObject* parent)
    : QAbstractListModel(parent) {}

int BiopolymerResidueListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant BiopolymerResidueListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
    const Row& r = m_rows[index.row()];
    switch (role) {
    case ResidueIdRole: return r.residueId;
    case ChainIdRole: return r.chainId;
    case PositionRole: return r.position;
    case SymbolRole: return r.symbol;
    case AliasRole: return r.alias;
    case MonomerClassRole: return r.monomerClass;
    case PolymerTypeRole: return r.polymerType;
    case IsValidRole: return r.isValid;
    case InvalidityReasonRole: return r.invalidityReason;
    case IsSelectedRole: return r.isSelected;
    case IsAnchorRole: return r.isAnchor;
    case AtomCountRole: return r.atomCount;
    default: return {};
    }
}

QHash<int, QByteArray> BiopolymerResidueListModel::roleNames() const {
    return {
        {ResidueIdRole, "residueId"},
        {ChainIdRole, "chainId"},
        {PositionRole, "position"},
        {SymbolRole, "symbol"},
        {AliasRole, "alias"},
        {MonomerClassRole, "monomerClass"},
        {PolymerTypeRole, "polymerType"},
        {IsValidRole, "isValid"},
        {InvalidityReasonRole, "invalidityReason"},
        {IsSelectedRole, "isSelected"},
        {IsAnchorRole, "isAnchor"},
        {AtomCountRole, "atomCount"}
    };
}

void BiopolymerResidueListModel::setRows(QList<Row> rows) {
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
}

void BiopolymerResidueListModel::updateSelection(const QSet<int>& selectedResidueIds, int anchorResidueId) {
    int firstChanged = -1;
    int lastChanged = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        const bool sel = selectedResidueIds.contains(m_rows[i].residueId);
        const bool anc = (m_rows[i].residueId == anchorResidueId);
        if (m_rows[i].isSelected != sel || m_rows[i].isAnchor != anc) {
            m_rows[i].isSelected = sel;
            m_rows[i].isAnchor = anc;
            if (firstChanged < 0) firstChanged = i;
            lastChanged = i;
        }
    }
    if (firstChanged >= 0) {
        emit dataChanged(index(firstChanged, 0), index(lastChanged, 0), {IsSelectedRole, IsAnchorRole});
    }
}

int BiopolymerResidueListModel::indexOfResidue(int residueId) const {
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].residueId == residueId) return i;
    }
    return -1;
}

int BiopolymerResidueListModel::residueIdAt(int row) const {
    return (row >= 0 && row < m_rows.size()) ? m_rows[row].residueId : -1;
}

// ========== BiopolymerWorkspace ==========

BiopolymerWorkspace::BiopolymerWorkspace(DocumentState& document, QObject* parent)
    : QObject(parent), m_document(document), m_residueModel(new BiopolymerResidueListModel(this)) {
    initialize();
}

BiopolymerWorkspace::~BiopolymerWorkspace() {
    unregisterAllCallbacks();
}

void BiopolymerWorkspace::setHostSyncCallback(std::function<void(const QString& resultTag)> cb) {
    m_hostSyncCallback = std::move(cb);
}

void BiopolymerWorkspace::setTabHost(BiopolymerTabHost* host) {
    m_tabHost = host;
}

void BiopolymerWorkspace::initialize() {
    m_layoutParams = LayoutParameters();
    m_syncOptions = WorkspaceSyncOptions();
    reset();
}

void BiopolymerWorkspace::reset() {
    m_selection = BiopolymerSelectionEvent();
    m_visibility = BiopolymerVisibilityState();
    m_residuePlacements.clear();
    m_activeChainId = -1;
    m_anchorResidueId = -1;
    ensureValidActiveChain();
    rebuildResidueModel(true);
    emit workspaceChanged();
    emit dataChanged();
    emit inspectorChanged();
}

void BiopolymerWorkspace::ensureValidActiveChain() {
    const QList<int> cids = m_document.biopolymerState().chainIds();
    if (cids.isEmpty()) {
        m_activeChainId = -1;
        return;
    }
    if (!cids.contains(m_activeChainId)) {
        m_activeChainId = cids.first();
    }
}

void BiopolymerWorkspace::rebuildResidueModel(bool forceReset) {
    ensureValidActiveChain();
    const BiopolymerState& bio = m_document.biopolymerState();
    const BiopolymerChain* chain = (m_activeChainId >= 0) ? bio.chain(m_activeChainId) : nullptr;
    if (!chain) {
        if (forceReset || !m_residueModel->rows().isEmpty()) {
            m_residueModel->setRows({});
        }
        return;
    }
    const QString typeStr = BiopolymerState::polymerTypeToString(chain->polymerType);
    QList<BiopolymerResidueListModel::Row> rows;
    rows.reserve(chain->residueIds.size());
    for (int i = 0; i < chain->residueIds.size(); ++i) {
        const BiopolymerResidue* res = bio.residue(chain->residueIds[i]);
        if (!res) continue;
        BiopolymerResidueListModel::Row row;
        row.residueId = res->id;
        row.chainId = chain->id;
        row.position = i + 1;
        row.symbol = res->identity.symbol;
        row.alias = res->identity.alias.isEmpty() ? res->identity.symbol : res->identity.alias;
        row.monomerClass = res->identity.monomerClass;
        row.polymerType = typeStr;
        row.isValid = chain->isValid && res->isValid;
        row.invalidityReason = !res->isValid ? res->invalidityReason : chain->invalidityReason;
        row.isSelected = m_selection.residueIds.contains(res->id);
        row.isAnchor = (res->id == m_anchorResidueId);
        row.atomCount = res->ownedAtomIds.size();
        rows.append(std::move(row));
    }

    if (!forceReset && rows.size() == m_residueModel->rows().size()) {
        bool sameStructure = true;
        const auto& cur = m_residueModel->rows();
        for (int i = 0; i < rows.size(); ++i) {
            if (cur[i].residueId != rows[i].residueId ||
                cur[i].chainId != rows[i].chainId ||
                cur[i].position != rows[i].position ||
                cur[i].symbol != rows[i].symbol ||
                cur[i].alias != rows[i].alias ||
                cur[i].monomerClass != rows[i].monomerClass ||
                cur[i].isValid != rows[i].isValid ||
                cur[i].polymerType != rows[i].polymerType ||
                cur[i].atomCount != rows[i].atomCount ||
                cur[i].invalidityReason != rows[i].invalidityReason) {
                sameStructure = false;
                break;
            }
        }
        if (sameStructure) {
            m_residueModel->updateSelection(m_selection.residueIds, m_anchorResidueId);
            return;
        }
    }
    m_residueModel->setRows(std::move(rows));
}

void BiopolymerWorkspace::notifyHost(const QString& resultTag) {
    if (!m_hostSyncCallback || m_inHostSync) return;
    m_inHostSync = true;
    m_hostSyncCallback(resultTag);
    m_inHostSync = false;
}

void BiopolymerWorkspace::refreshAfterWorkspaceEdit(int preferredChainId, int focusPos1Based) {
    if (preferredChainId >= 0) m_activeChainId = preferredChainId;
    ensureValidActiveChain();

    m_selection = BiopolymerSelectionEvent();
    m_anchorResidueId = -1;
    if (focusPos1Based >= 1 && m_activeChainId >= 0) {
        const QList<int> rids = m_document.biopolymerState().residueIdsInChain(m_activeChainId);
        if (!rids.isEmpty()) {
            const int idx = std::clamp(focusPos1Based - 1, 0, static_cast<int>(rids.size()) - 1);
            const int rid = rids[idx];
            m_anchorResidueId = rid;
            m_selection.scope = SelectionScope::Residue;
            m_selection.residueIds.insert(rid);
            if (canSynchronize()) {
                m_selection.atomIds = residueIdsToAtomIds({rid});
            }
        }
    }
    if (canSynchronize() && m_syncEnabled && m_syncOptions.syncSelection) {
        syncSelectionToChemistry();
    }
    rebuildResidueModel(true);
    notifyHost(QString());
    emit workspaceChanged();
    emit selectionChanged(m_selection);
    emit inspectorChanged();
    emit dataChanged();
}

QPair<int, int> BiopolymerWorkspace::selectedRangeInActiveChain() const {
    const QList<int> rids = m_document.biopolymerState().residueIdsInChain(m_activeChainId);
    int minIdx = -1;
    int maxIdx = -1;
    for (int i = 0; i < rids.size(); ++i) {
        if (m_selection.residueIds.contains(rids[i])) {
            if (minIdx < 0) minIdx = i;
            maxIdx = i;
        }
    }
    if (minIdx < 0) return {-1, -1};
    return {minIdx + 1, maxIdx + 1};
}

bool BiopolymerWorkspace::contiguousSelectedRangeInActiveChain(int& outStart1Based, int& outEnd1Based, QString* outError) const {
    outStart1Based = -1;
    outEnd1Based = -1;
    if (m_selection.residueIds.isEmpty()) {
        if (outError) *outError = QStringLiteral("Select one or more residues");
        return false;
    }
    const QList<int> rids = m_document.biopolymerState().residueIdsInChain(m_activeChainId);
    int minIdx = -1;
    int maxIdx = -1;
    int countInActive = 0;
    for (int i = 0; i < rids.size(); ++i) {
        if (m_selection.residueIds.contains(rids[i])) {
            if (minIdx < 0) minIdx = i;
            maxIdx = i;
            ++countInActive;
        }
    }
    if (countInActive <= 0) {
        if (outError) *outError = QStringLiteral("Select one or more residues in the active chain");
        return false;
    }
    if (countInActive != m_selection.residueIds.size() || countInActive != (maxIdx - minIdx + 1)) {
        if (outError) *outError = QStringLiteral("Selection has gaps; select a contiguous residue range");
        return false;
    }
    outStart1Based = minIdx + 1;
    outEnd1Based = maxIdx + 1;
    return true;
}

// ========== QML Projection Getters ==========

bool BiopolymerWorkspace::hasBiopolymerData() const {
    return m_document.hasBiopolymerData();
}

bool BiopolymerWorkspace::isFullyValid() const {
    return m_document.biopolymerState().isFullyValid();
}

bool BiopolymerWorkspace::activeChainValid() const {
    if (m_activeChainId < 0) return false;
    const BiopolymerState& bio = m_document.biopolymerState();
    const BiopolymerChain* chain = bio.chain(m_activeChainId);
    if (!chain || !chain->isValid) return false;
    return bio.validateChain(m_activeChainId).isValid;
}

bool BiopolymerWorkspace::canSynchronize() const {
    return hasBiopolymerData() && activeChainValid();
}

QString BiopolymerWorkspace::statusState() const {
    if (!hasBiopolymerData()) return QStringLiteral("empty");
    if (!isFullyValid()) return activeChainValid() ? QStringLiteral("warning") : QStringLiteral("error");
    return QStringLiteral("valid");
}

QString BiopolymerWorkspace::statusText() const {
    if (!hasBiopolymerData()) return QStringLiteral("No biopolymer loaded");
    const auto issues = m_document.biopolymerState().allValidationIssues();
    if (issues.isEmpty()) return QStringLiteral("Mapped & synced");
    if (!activeChainValid()) return QStringLiteral("Mapping invalidated \u2014 sync paused");
    return QStringLiteral("%1 issue(s) in other chain(s)").arg(issues.size());
}

QVariantList BiopolymerWorkspace::chains() const {
    QVariantList out;
    const BiopolymerState& bio = m_document.biopolymerState();
    for (int cid : bio.chainIds()) {
        const BiopolymerChain* c = bio.chain(cid);
        if (!c) continue;
        QVariantMap m;
        m["chainId"] = c->id;
        m["name"] = c->name;
        m["polymerType"] = BiopolymerState::polymerTypeToString(c->polymerType);
        m["directionLabel"] = directionLabelForType(c->polymerType);
        m["residueCount"] = c->residueIds.size();
        m["isValid"] = c->isValid && bio.validateChain(cid).isValid;
        m["invalidityReason"] = c->invalidityReason;
        if (c->polymerType == PolymerType::Peptide) {
            m["startTerminal"] = terminalSummary(c->nTerminus);
            m["endTerminal"] = terminalSummary(c->cTerminus);
        } else {
            m["startTerminal"] = terminalSummary(c->phosphate5Prime);
            m["endTerminal"] = terminalSummary(c->phosphate3Prime);
        }
        out.append(m);
    }
    return out;
}

void BiopolymerWorkspace::setActiveChainId(int chainId) {
    if (m_activeChainId == chainId) return;
    if (chainId >= 0 && !m_document.biopolymerState().chain(chainId)) return;
    m_activeChainId = chainId;
    m_selection = BiopolymerSelectionEvent();
    m_anchorResidueId = -1;
    if (m_syncEnabled && m_syncOptions.syncSelection && canSynchronize()) {
        syncSelectionToChemistry();
        notifyHost(QStringLiteral("selectionOnly"));
    }
    rebuildResidueModel(true);
    emit workspaceChanged();
    emit selectionChanged(m_selection);
    emit inspectorChanged();
}

QString BiopolymerWorkspace::activeChainName() const {
    const BiopolymerChain* c = m_document.biopolymerState().chain(m_activeChainId);
    return c ? c->name : QString();
}

QString BiopolymerWorkspace::activePolymerType() const {
    const BiopolymerChain* c = m_document.biopolymerState().chain(m_activeChainId);
    return c ? BiopolymerState::polymerTypeToString(c->polymerType) : QString();
}

QString BiopolymerWorkspace::activeDirectionLabel() const {
    const BiopolymerChain* c = m_document.biopolymerState().chain(m_activeChainId);
    return c ? directionLabelForType(c->polymerType) : QString();
}

int BiopolymerWorkspace::activeResidueCount() const {
    const BiopolymerChain* c = m_document.biopolymerState().chain(m_activeChainId);
    return c ? static_cast<int>(c->residueIds.size()) : 0;
}

QVariantList BiopolymerWorkspace::validMonomerSymbols() const {
    QVariantList out;
    const BiopolymerChain* c = m_document.biopolymerState().chain(m_activeChainId);
    if (!c) return out;
    const IndigoMonomerAdapter adapter;
    for (const MonomerTemplate& tpl : adapter.templates(c->polymerType)) {
        if (!tpl.ambiguous) out.append(tpl.symbol);
    }
    return out;
}

QVariantList BiopolymerWorkspace::selectedResidueIds() const {
    QVariantList out;
    for (int rid : m_selection.residueIds) out.append(rid);
    return out;
}

int BiopolymerWorkspace::anchorPosition1Based() const {
    if (m_anchorResidueId < 0 || m_activeChainId < 0) return -1;
    const int idx = m_residueModel->indexOfResidue(m_anchorResidueId);
    return (idx >= 0) ? (idx + 1) : -1;
}

QVariantMap BiopolymerWorkspace::inspectorData() const {
    QVariantMap m;
    const BiopolymerState& bio = m_document.biopolymerState();
    const BiopolymerChain* c = bio.chain(m_activeChainId);
    m["hasSelection"] = !m_selection.residueIds.isEmpty();
    m["selectedCount"] = m_selection.residueIds.size();
    if (!c || m_selection.residueIds.isEmpty()) {
        if (c) {
            m["chainName"] = c->name;
            m["polymerType"] = BiopolymerState::polymerTypeToString(c->polymerType);
            m["directionLabel"] = directionLabelForType(c->polymerType);
            m["isValid"] = c->isValid;
            m["invalidityReason"] = c->invalidityReason;
        }
        return m;
    }

    const auto range = selectedRangeInActiveChain();
    m["rangeStart"] = range.first;
    m["rangeEnd"] = range.second;
    {
        int cs = -1, ce = -1;
        m["isContiguous"] = contiguousSelectedRangeInActiveChain(cs, ce);
    }
    m["chainName"] = c->name;
    m["polymerType"] = BiopolymerState::polymerTypeToString(c->polymerType);
    m["directionLabel"] = directionLabelForType(c->polymerType);

    if (m_selection.residueIds.size() == 1) {
        const int rid = *m_selection.residueIds.constBegin();
        const BiopolymerResidue* r = bio.residue(rid);
        if (r) {
            m["residueId"] = r->id;
            m["symbol"] = r->identity.symbol;
            m["alias"] = r->identity.alias;
            m["monomerClass"] = r->identity.monomerClass;
            m["position"] = range.first;
            m["atomCount"] = r->ownedAtomIds.size();
            m["stereochemistry"] = r->identity.stereochemistry;
            m["isValid"] = c->isValid && r->isValid;
            m["invalidityReason"] = !r->isValid ? r->invalidityReason : c->invalidityReason;
        }
    } else {
        QString seq;
        const QList<int> rids = bio.residueIdsInChain(m_activeChainId);
        int atoms = 0;
        bool allValid = c->isValid;
        for (int i = range.first - 1; i >= 0 && i < range.second && i < rids.size(); ++i) {
            if (!m_selection.residueIds.contains(rids[i])) continue;
            if (const BiopolymerResidue* r = bio.residue(rids[i])) {
                seq += r->identity.symbol;
                atoms += r->ownedAtomIds.size();
                if (!r->isValid) allValid = false;
            }
        }
        m["symbol"] = seq;
        m["atomCount"] = atoms;
        m["isValid"] = allValid;
    }
    return m;
}

qulonglong BiopolymerWorkspace::exportEditRevision() const {
    return static_cast<qulonglong>(m_document.editRevision());
}

QVariantList BiopolymerWorkspace::validationIssues() const {
    QVariantList out;
    const BiopolymerState& bio = m_document.biopolymerState();
    for (int cid : bio.chainIds()) {
        const BiopolymerChain* c = bio.chain(cid);
        if (!c) continue;
        if (!c->isValid) {
            QVariantMap item;
            item["chainId"] = cid;
            item["residueId"] = -1;
            item["position"] = -1;
            item["message"] = QStringLiteral("Chain %1: %2").arg(c->name, c->invalidityReason.isEmpty() ? QStringLiteral("Invalidated") : c->invalidityReason);
            out.append(item);
        }
        for (int i = 0; i < c->residueIds.size(); ++i) {
            const BiopolymerResidue* r = bio.residue(c->residueIds[i]);
            if (r && !r->isValid) {
                QVariantMap item;
                item["chainId"] = cid;
                item["residueId"] = r->id;
                item["position"] = i + 1;
                item["message"] = QStringLiteral("%1 %2%3: %4")
                                      .arg(c->name, r->identity.symbol).arg(i + 1)
                                      .arg(r->invalidityReason.isEmpty() ? QStringLiteral("Invalidated") : r->invalidityReason);
                out.append(item);
            }
        }
    }
    QHash<AtomId, int> seenOwners;
    for (int rid : bio.allResidueIds()) {
        const BiopolymerResidue* r = bio.residue(rid);
        if (!r) continue;
        for (AtomId aid : r->ownedAtomIds) {
            if (seenOwners.contains(aid) && seenOwners.value(aid) != rid) {
                QVariantMap item;
                item["chainId"] = r->chainId;
                item["residueId"] = rid;
                item["position"] = -1;
                item["message"] = QStringLiteral("Atom %1 owned by multiple residues (%2 and %3)")
                                      .arg(aid).arg(seenOwners.value(aid)).arg(rid);
                out.append(item);
            } else {
                seenOwners.insert(aid, rid);
            }
        }
    }
    return out;
}

// ========== QML Actions ==========

void BiopolymerWorkspace::selectPosition(int pos1Based, bool shiftHeld, bool ctrlHeld) {
    const QList<int> rids = m_document.biopolymerState().residueIdsInChain(m_activeChainId);
    if (pos1Based < 1 || pos1Based > rids.size()) return;
    selectResidueById(rids[pos1Based - 1], shiftHeld, ctrlHeld);
}

void BiopolymerWorkspace::selectResidueById(int residueId, bool shiftHeld, bool ctrlHeld) {
    const BiopolymerState& bio = m_document.biopolymerState();
    const BiopolymerResidue* res = bio.residue(residueId);
    if (!res) return;
    const QList<int> rids = bio.residueIdsInChain(res->chainId);
    const int targetIdx = rids.indexOf(residueId);
    if (targetIdx < 0) return;

    const bool switchedChain = (res->chainId != m_activeChainId);
    if (switchedChain) {
        m_activeChainId = res->chainId;
        m_anchorResidueId = -1;
        m_selection = BiopolymerSelectionEvent();
        rebuildResidueModel(true);
    }

    BiopolymerSelectionEvent next;
    if (shiftHeld && m_anchorResidueId >= 0) {
        const int anchorIdx = rids.indexOf(m_anchorResidueId);
        if (anchorIdx >= 0) {
            const int lo = std::min(anchorIdx, targetIdx);
            const int hi = std::max(anchorIdx, targetIdx);
            for (int i = lo; i <= hi; ++i) next.residueIds.insert(rids[i]);
        } else {
            next.residueIds.insert(residueId);
            m_anchorResidueId = residueId;
        }
    } else if (ctrlHeld) {
        next.residueIds = m_selection.residueIds;
        if (next.residueIds.contains(residueId)) next.residueIds.remove(residueId);
        else next.residueIds.insert(residueId);
        m_anchorResidueId = residueId;
    } else {
        next.residueIds.insert(residueId);
        m_anchorResidueId = residueId;
    }

    next.scope = (next.residueIds.size() == 1)
                     ? SelectionScope::Residue
                     : (next.residueIds.size() > 1 ? SelectionScope::MultipleResidues : SelectionScope::Custom);
    next.atomIds = canSynchronize() ? residueIdsToAtomIds(next.residueIds) : QSet<AtomId>{};

    m_selection = next;
    if (canSynchronize() && m_syncEnabled && m_syncOptions.syncSelection) {
        syncSelectionToChemistry();
        notifyHost(QStringLiteral("selectionOnly"));
    }
    m_residueModel->updateSelection(m_selection.residueIds, m_anchorResidueId);
    if (switchedChain) emit workspaceChanged();
    emit selectionChanged(m_selection);
    emit inspectorChanged();
    emitSelectionChanged(m_selection);
}

void BiopolymerWorkspace::selectActiveChain() {
    if (m_activeChainId < 0) return;
    selectChain(m_activeChainId);
}

void BiopolymerWorkspace::clearWorkspaceSelection() {
    clearSelection();
}

int BiopolymerWorkspace::goToPosition(int pos1Based) {
    const QList<int> rids = m_document.biopolymerState().residueIdsInChain(m_activeChainId);
    if (pos1Based < 1 || pos1Based > rids.size()) return -1;
    selectPosition(pos1Based, false, false);
    return pos1Based - 1;
}

QVariantMap BiopolymerWorkspace::createChainWithSequence(const QString& name,
                                                         const QString& polymerTypeStr,
                                                         const QString& sequenceText) {
    QVariantMap res;
    const QString trimmedName = name.trimmed().isEmpty() ? QStringLiteral("Chain") : name.trimmed();
    const PolymerType type = parsePolymerTypeArg(polymerTypeStr);
    const QStringList symbols = splitSequenceSymbols(sequenceText, type);
    if (symbols.isEmpty()) {
        res["ok"] = false;
        res["error"] = QStringLiteral("Enter at least one monomer symbol");
        return res;
    }

    const IndigoMonomerAdapter adapter;
    for (const QString& sym : symbols) {
        const MonomerTemplate* tpl = adapter.templateForSymbol(sym, type);
        if (!tpl || tpl->ambiguous || tpl->smiles.isEmpty()) {
            res["ok"] = false;
            res["error"] = QStringLiteral("Invalid or ambiguous monomer '%1' for %2")
                               .arg(sym, BiopolymerState::polymerTypeToString(type));
            return res;
        }
    }

    m_document.commitPendingLiveTransform();
    EditableMolecule& mol = m_document.molecule();
    EditableMolecule::PendingSnapshotTransaction snapTx(mol);
    auto beforeMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const EditableMolecule::IdCounters beforeMolCounters = mol.idCounters();
    auto beforeBio = std::make_shared<BiopolymerState>(m_document.biopolymerState());

    BiopolymerState candidateBio(m_document.biopolymerState());
    candidateBio.clampIdCounters(BiopolymerIdCounters::maxOf(
        m_document.biopolymerIdHighWater(), m_document.biopolymerState().biopolymerIdCounters()));

    ChainExpansionOptions opts;
    opts.chainName = trimmedName;
    opts.bondLength = (m_document.drawingStyle().bondLength > 1e-3) ? m_document.drawingStyle().bondLength : 1.5;
    opts.centerX = m_document.biopolymerState().chainCount() * 25.0;
    const ChainExpansionResult exp = adapter.expandChain(mol, candidateBio, type, symbols, opts);
    if (!exp.success) {
        mol.restore(*beforeMol);
        mol.setIdCounters(beforeMolCounters);
        res["ok"] = false;
        res["error"] = exp.errorMessage;
        return res;
    }

    auto afterMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    auto afterBio = std::make_shared<BiopolymerState>(candidateBio);
    mol.restore(*beforeMol);
    mol.setIdCounters(beforeMolCounters);

    EditCommand cmd;
    cmd.affectsChemistry = true;
    cmd.biopolymerAuthoritative = true;
    // Molecule snapshot bytes are added from the pending count in executeCommand.
    cmd.estimatedBytes = 256 + beforeBio->estimatedBytes() + afterBio->estimatedBytes();
    DocumentState* docPtr = &m_document;
    cmd.execute = [docPtr, afterMol, afterBio]() {
        docPtr->molecule().restore(*afterMol);
        docPtr->setBiopolymerStateAuthoritative(*afterBio);
    };
    cmd.invert = [docPtr, beforeMol, beforeBio]() {
        docPtr->molecule().restore(*beforeMol);
        docPtr->setBiopolymerStateAuthoritative(*beforeBio);
    };
    snapTx.commit();
    m_document.executeCommand(std::move(cmd));

    refreshAfterWorkspaceEdit(exp.chainId, 1);
    res["ok"] = true;
    res["chainId"] = exp.chainId;
    res["focusPos"] = 1;
    return res;
}

bool BiopolymerWorkspace::renameActiveChain(const QString& newName) {
    if (m_activeChainId < 0) return false;
    const quint64 beforeRev = m_document.editRevision();
    m_document.renameBiopolymerChain(m_activeChainId, newName);
    if (m_document.editRevision() == beforeRev) return false;
    notifyHost(QString());
    emit workspaceChanged();
    return true;
}

bool BiopolymerWorkspace::removeActiveChain() {
    if (m_activeChainId < 0) return false;
    const quint64 beforeRev = m_document.editRevision();
    m_document.removeBiopolymerChain(m_activeChainId);
    if (m_document.editRevision() == beforeRev) return false;
    m_activeChainId = -1;
    refreshAfterWorkspaceEdit(-1, 1);
    return true;
}

QVariantMap BiopolymerWorkspace::insertResidueAt(int insertPos1Based, const QString& symbol) {
    QVariantMap res;
    m_document.commitPendingLiveTransform();
    if (m_activeChainId < 0) {
        res["ok"] = false;
        res["error"] = QStringLiteral("No active chain");
        return res;
    }
    BiopolymerStateMutator mut(m_document);
    const BiopolymerEditPreview preview = mut.previewInsertResidue(m_activeChainId, insertPos1Based, symbol);
    if (!preview.valid) {
        res["ok"] = false;
        res["error"] = preview.errorMessage;
        return res;
    }
    auto [cmd, newRid] = mut.commitInsertResidue(preview.token, m_activeChainId, insertPos1Based, symbol);
    if (!cmd.execute || !cmd.invert || newRid < 0) {
        res["ok"] = false;
        res["error"] = QStringLiteral("Failed to insert residue '%1'").arg(symbol);
        return res;
    }
    m_document.executeCommand(std::move(cmd));
    refreshAfterWorkspaceEdit(m_activeChainId, insertPos1Based);
    res["ok"] = true;
    res["residueId"] = newRid;
    res["focusPos"] = insertPos1Based;
    return res;
}

QVariantMap BiopolymerWorkspace::replaceSelectedRange(const QString& newSequenceText) {
    QVariantMap res;
    m_document.commitPendingLiveTransform();
    if (m_activeChainId < 0) {
        res["ok"] = false;
        res["error"] = QStringLiteral("No active chain");
        return res;
    }
    int startPos = -1, endPos = -1;
    QString rangeErr;
    if (!contiguousSelectedRangeInActiveChain(startPos, endPos, &rangeErr)) {
        res["ok"] = false;
        res["error"] = rangeErr.isEmpty() ? QStringLiteral("Select a contiguous residue range to replace") : rangeErr;
        return res;
    }
    const BiopolymerChain* chain = m_document.biopolymerState().chain(m_activeChainId);
    const QStringList symbols = splitSequenceSymbols(newSequenceText, chain->polymerType);
    BiopolymerStateMutator mut(m_document);
    const BiopolymerEditPreview preview = mut.previewReplaceResidueRange(m_activeChainId, startPos, endPos, symbols);
    if (!preview.valid) {
        res["ok"] = false;
        res["error"] = preview.errorMessage;
        return res;
    }
    auto [cmd, newRids] = mut.commitReplaceResidueRange(preview.token, m_activeChainId, startPos, endPos, symbols);
    if (!cmd.execute || !cmd.invert || newRids.isEmpty()) {
        res["ok"] = false;
        res["error"] = QStringLiteral("Failed to replace selected residue range");
        return res;
    }
    m_document.executeCommand(std::move(cmd));
    refreshAfterWorkspaceEdit(m_activeChainId, startPos);
    res["ok"] = true;
    res["focusPos"] = startPos;
    return res;
}

QVariantMap BiopolymerWorkspace::deleteSelectedRange() {
    QVariantMap res;
    m_document.commitPendingLiveTransform();
    if (m_activeChainId < 0) {
        res["ok"] = false;
        res["error"] = QStringLiteral("No active chain");
        return res;
    }
    int startPos = -1, endPos = -1;
    QString rangeErr;
    if (!contiguousSelectedRangeInActiveChain(startPos, endPos, &rangeErr)) {
        res["ok"] = false;
        res["error"] = rangeErr.isEmpty() ? QStringLiteral("Select a contiguous residue range to delete") : rangeErr;
        return res;
    }
    BiopolymerStateMutator mut(m_document);
    const BiopolymerEditPreview preview = mut.previewDeleteResidueRange(m_activeChainId, startPos, endPos);
    if (!preview.valid) {
        res["ok"] = false;
        res["error"] = preview.errorMessage;
        return res;
    }
    EditCommand cmd = mut.commitDeleteResidueRange(preview.token, m_activeChainId, startPos, endPos);
    if (!cmd.execute || !cmd.invert) {
        res["ok"] = false;
        res["error"] = QStringLiteral("Failed to delete selected residue range");
        return res;
    }
    const int targetCid = m_activeChainId;
    m_document.executeCommand(std::move(cmd));
    const int survivingCount = m_document.biopolymerState().residueIdsInChain(targetCid).size();
    const int focusPos = (survivingCount <= 0) ? -1 : std::clamp(startPos, 1, survivingCount);
    refreshAfterWorkspaceEdit((survivingCount > 0) ? targetCid : -1, focusPos);
    res["ok"] = true;
    res["focusPos"] = focusPos;
    return res;
}

QVariantMap BiopolymerWorkspace::previewImportDraft(const QString& text,
                                                    const QString& formatName,
                                                    const QString& fallbackPolymerType) {
    QVariantMap out;
    ImportOptions opts;
    opts.defaultPolymerType = parsePolymerTypeArg(fallbackPolymerType);
    opts.autoResolveAmbiguous = false;

    BiopolymerImportSession session(text, opts);
    const ImportFormat requested = parseImportFormatArg(formatName);
    if (requested != ImportFormat::Unknown) session.setFormat(requested);
    const ParseResult pr = session.parse();
    const ImportPreview preview = session.generatePreview();

    out["detectedFormat"] = ImportFormatRegistry::formatName(session.format());
    out["chainCount"] = preview.chainCount;
    out["residueCount"] = preview.residueCount;
    out["estimatedAtomCount"] = preview.estimatedAtomCount;
    out["canCommit"] = pr.success && session.canCommit();
    out["commitBlocked"] = preview.commitBlocked || !session.canCommit();

    QVariantList chainsOut;
    for (const PreviewChain& pc : preview.chains) {
        QVariantMap cm;
        cm["name"] = pc.name;
        cm["polymerType"] = BiopolymerState::polymerTypeToString(pc.polymerType);
        cm["residueCount"] = pc.residueCount;
        cm["hasErrors"] = pc.hasErrors;
        cm["hasWarnings"] = pc.hasWarnings;
        chainsOut.append(cm);
    }
    out["chains"] = chainsOut;

    QVariantList issuesOut;
    for (const ImportIssue& iss : session.allIssues()) {
        QVariantMap im;
        im["severity"] = severityString(iss.severity);
        im["code"] = iss.code;
        im["message"] = iss.message;
        im["line"] = iss.location.line;
        im["column"] = iss.location.column;
        im["recordIndex"] = iss.location.recordIndex;
        im["recordId"] = iss.location.recordId;
        im["suggestion"] = iss.suggestion;
        im["blocksCommit"] = iss.blocksCommit();
        issuesOut.append(im);
    }
    out["issues"] = issuesOut;
    return out;
}

QVariantMap BiopolymerWorkspace::commitImport(const QString& text,
                                              const QString& formatName,
                                              const QString& fallbackPolymerType,
                                              const QString& mode) {
    QVariantMap out;
    ImportOptions opts;
    opts.defaultPolymerType = parsePolymerTypeArg(fallbackPolymerType);
    opts.autoResolveAmbiguous = false;

    BiopolymerImportSession session(text, opts);
    const ImportFormat requested = parseImportFormatArg(formatName);
    if (requested != ImportFormat::Unknown) session.setFormat(requested);
    const ParseResult pr = session.parse();
    if (!pr.success || !session.canCommit()) {
        out["ok"] = false;
        const auto blocking = session.blockingIssues();
        out["error"] = !blocking.isEmpty() ? blocking.first().toString() : pr.errorMessage;
        return out;
    }

    const bool openAsNew = (mode.trimmed().toLower() == QLatin1String("open_as_new"));
    if (openAsNew) {
        if (!m_tabHost) {
            out["ok"] = false;
            out["error"] = QStringLiteral("Tab host unavailable; cannot open import in a new tab");
            return out;
        }
        BiopolymerImportManager mgr;
        const auto result = mgr.importWithTabHost(*m_tabHost, session, BiopolymerImportManager::ImportMode::OpenAsNew);
        out["ok"] = result.success;
        out["error"] = result.errorMessage;
        out["newTabId"] = m_tabHost->activeTabId();
        return out;
    }

    QString err;
    if (!m_document.importBiopolymerReplace(session, &err)) {
        out["ok"] = false;
        out["error"] = err;
        return out;
    }
    const QList<int> cids = m_document.biopolymerChainIds();
    refreshAfterWorkspaceEdit(cids.isEmpty() ? -1 : cids.first(), cids.isEmpty() ? -1 : 1);
    out["ok"] = true;
    out["chainCount"] = cids.size();
    return out;
}

QVariantMap BiopolymerWorkspace::assessExport(const QString& formatName) {
    QVariantMap out;
    const ExportFormat fmt = parseExportFormatArg(formatName);
    BiopolymerExportSession sess(m_document.biopolymerState());
    sess.initialize(0, m_document.chemistryRevision(), m_document.molecule().name());
    const ExportCapability cap = sess.assessCapability(fmt);
    out["format"] = exportFormatToString(fmt);
    out["isSupported"] = cap.isSupported;
    out["canExport"] = cap.canExport();
    out["requiresConfirmation"] = cap.needsUserConfirmation();
    out["status"] = cap.statusMessage;
    out["blockedReasons"] = QVariantList(cap.blockedReasons.begin(), cap.blockedReasons.end());
    out["changedFeatures"] = QVariantList(cap.changedFeatures.begin(), cap.changedFeatures.end());
    out["omittedFeatures"] = QVariantList(cap.omittedFeatures.begin(), cap.omittedFeatures.end());
    out["documentRevision"] = static_cast<qulonglong>(m_document.chemistryRevision());
    return out;
}

QVariantMap BiopolymerWorkspace::runExport(const QString& formatName, bool forceSimplification) {
    QVariantMap out;
    const ExportFormat fmt = parseExportFormatArg(formatName);
    BiopolymerExportSession sess(m_document.biopolymerState());
    sess.initialize(0, m_document.chemistryRevision(), m_document.molecule().name());
    ExportOptions opts;
    opts.format = fmt;
    opts.forceSimplification = forceSimplification;

    const ExportCapability cap = sess.assessCapability(fmt);
    if (!cap.isSupported) {
        out["ok"] = false;
        out["status"] = cap.statusMessage;
        out["error"] = cap.blockedReasons.join(QStringLiteral("; "));
        return out;
    }
    if (cap.needsUserConfirmation() && !forceSimplification) {
        out["ok"] = false;
        out["status"] = QStringLiteral("ConversionRequired");
        out["error"] = QStringLiteral("Confirm lossy simplification before exporting");
        return out;
    }
    const ExportResult er = sess.generateExport(fmt, opts);
    out["ok"] = er.isSuccess();
    out["outputText"] = er.outputText;
    out["error"] = er.errorMessage;
    out["documentRevision"] = static_cast<qulonglong>(m_document.chemistryRevision());
    out["editRevision"] = static_cast<qulonglong>(m_document.editRevision());
    out["status"] = er.isSuccess() ? QStringLiteral("Success") : QStringLiteral("Unsupported");
    return out;
}

QVariantMap BiopolymerWorkspace::previewVectorSvg(bool includeNumbering,
                                                  bool includeDirection,
                                                  bool includeLegends,
                                                  bool monochrome) {
    QVariantMap out;
    VectorExportOptions opts = BiopolymerVectorExport::defaultOptions(VectorExportFormat::Svg);
    opts.includeNumbering = includeNumbering;
    opts.includeDirection = includeDirection;
    opts.includeLegends = includeLegends;
    opts.monochrome = monochrome;

    BiopolymerVectorExport exporter(m_document.biopolymerState());
    exporter.initialize(0, m_document.chemistryRevision(), m_document.molecule().name());
    const VectorExportResult vr = exporter.generateSvg(opts);
    out["ok"] = vr.isSuccess();
    out["outputText"] = vr.outputData;
    out["error"] = vr.errorMessage;
    out["width"] = vr.width;
    out["height"] = vr.height;
    out["documentRevision"] = static_cast<qulonglong>(m_document.chemistryRevision());
    out["editRevision"] = static_cast<qulonglong>(m_document.editRevision());
    return out;
}

QVariantMap BiopolymerWorkspace::exportVectorToFile(const QUrl& fileUrl,
                                                    const QString& formatName,
                                                    bool includeNumbering,
                                                    bool includeDirection,
                                                    bool includeLegends,
                                                    bool monochrome) {
    QVariantMap out;
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (path.isEmpty()) {
        out["ok"] = false;
        out["error"] = QStringLiteral("Empty export file path");
        return out;
    }
    const VectorExportFormat fmt = vectorExportFormatFromString(formatName);
    VectorExportOptions opts = BiopolymerVectorExport::defaultOptions(fmt);
    opts.includeNumbering = includeNumbering;
    opts.includeDirection = includeDirection;
    opts.includeLegends = includeLegends;
    opts.monochrome = monochrome;

    BiopolymerVectorExport exporter(m_document.biopolymerState());
    exporter.initialize(0, m_document.chemistryRevision(), m_document.molecule().name());
    const VectorExportResult vr = (fmt == VectorExportFormat::Pdf)
        ? exporter.generatePdf(opts)
        : exporter.generateSvg(opts);
    if (!vr.isSuccess()) {
        out["ok"] = false;
        out["error"] = vr.errorMessage;
        return out;
    }
    const QByteArray bytes = vr.toByteArray();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        out["ok"] = false;
        out["error"] = QStringLiteral("Could not open '%1' for writing: %2").arg(path, file.errorString());
        return out;
    }
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        out["ok"] = false;
        out["error"] = QStringLiteral("Failed to write complete output to '%1'").arg(path);
        return out;
    }
    if (!file.commit()) {
        out["ok"] = false;
        out["error"] = QStringLiteral("Failed to commit output to '%1': %2").arg(path, file.errorString());
        return out;
    }
    out["ok"] = true;
    out["byteCount"] = bytes.size();
    out["documentRevision"] = static_cast<qulonglong>(m_document.chemistryRevision());
    return out;
}

// ========== Synchronization Control ==========

void BiopolymerWorkspace::setSynchronizationEnabled(bool enabled) { m_syncEnabled = enabled; }
bool BiopolymerWorkspace::isSynchronizationEnabled() const { return m_syncEnabled; }
void BiopolymerWorkspace::setSyncOptions(const WorkspaceSyncOptions& options) { m_syncOptions = options; }
WorkspaceSyncOptions BiopolymerWorkspace::syncOptions() const { return m_syncOptions; }

void BiopolymerWorkspace::synchronize() {
    if (!m_syncEnabled) return;
    if (m_syncOptions.syncSelection) syncSelection();
    if (m_syncOptions.syncVisibility) syncVisibility();
    if (m_syncOptions.syncLayout) applyLayout();
    emit synchronizationComplete();
}

// ========== Selection Management ==========

void BiopolymerWorkspace::setSelection(const BiopolymerSelectionEvent& selection) {
    m_selection = selection;
    if (m_selection.residueIds.size() == 1) {
        m_anchorResidueId = *m_selection.residueIds.constBegin();
    }
    if (m_syncEnabled && m_syncOptions.syncSelection && canSynchronize()) {
        syncSelectionToChemistry();
        notifyHost(QStringLiteral("selectionOnly"));
    }
    m_residueModel->updateSelection(m_selection.residueIds, m_anchorResidueId);
    emit selectionChanged(m_selection);
    emit inspectorChanged();
    emitSelectionChanged(m_selection);
    notifyEvent(WorkspaceEvent{WorkspaceEventType::SelectionChanged, m_selection, m_visibility, m_layoutParams, "BiopolymerWorkspace"});
}

BiopolymerSelectionEvent BiopolymerWorkspace::selection() const { return m_selection; }

void BiopolymerWorkspace::selectResidue(int residueId) {
    BiopolymerSelectionEvent selection;
    selection.scope = SelectionScope::Residue;
    selection.residueIds.insert(residueId);
    selection.atomIds = residueIdsToAtomIds({residueId});
    setSelection(selection);
}

void BiopolymerWorkspace::selectResidues(const QSet<int>& residueIds) {
    BiopolymerSelectionEvent selection;
    selection.scope = SelectionScope::MultipleResidues;
    selection.residueIds = residueIds;
    selection.atomIds = residueIdsToAtomIds(residueIds);
    setSelection(selection);
}

void BiopolymerWorkspace::selectChain(int chainId) {
    BiopolymerSelectionEvent selection;
    selection.scope = SelectionScope::Chain;
    selection.chainIds.insert(chainId);
    for (int rid : m_document.biopolymerState().residueIdsInChain(chainId)) {
        selection.residueIds.insert(rid);
    }
    selection.atomIds = residueIdsToAtomIds(selection.residueIds);
    setSelection(selection);
}

void BiopolymerWorkspace::selectAll() {
    BiopolymerSelectionEvent selection;
    selection.scope = SelectionScope::MultipleResidues;
    for (int rid : m_document.biopolymerState().allResidueIds()) {
        selection.residueIds.insert(rid);
    }
    selection.atomIds = residueIdsToAtomIds(selection.residueIds);
    setSelection(selection);
}

void BiopolymerWorkspace::clearSelection() {
    BiopolymerSelectionEvent selection;
    setSelection(selection);
}

void BiopolymerWorkspace::selectResiduesFromAtoms(const QSet<AtomId>& atomIds) {
    selectResidues(atomIdsToResidueIds(atomIds));
}

QSet<AtomId> BiopolymerWorkspace::selectAtomsFromResidues(const QSet<int>& residueIds) const {
    return residueIdsToAtomIds(residueIds);
}

// ========== Selection Synchronization ==========

void BiopolymerWorkspace::syncSelectionToChemistry() {
    if (!m_syncEnabled || !m_syncOptions.syncSelection) return;
    DocumentState& doc = m_document;
    SelectionState& selection = doc.selection();
    selection.clear();
    for (AtomId atomId : m_selection.atomIds) {
        selection.atoms.insert(atomId);
    }
    for (BondId bondId : doc.molecule().bondIds()) {
        AtomId a1 = -1, a2 = -1;
        if (doc.molecule().bondEndpoints(bondId, a1, a2)) {
            if (m_selection.atomIds.contains(a1) && m_selection.atomIds.contains(a2)) {
                selection.bonds.insert(bondId);
            }
        }
    }
}

void BiopolymerWorkspace::syncSelectionFromChemistry() {
    if (!m_syncEnabled || !m_syncOptions.syncSelection) return;
    const SelectionState& selection = m_document.selection();

    BiopolymerSelectionEvent event;
    QSet<AtomId> mappedCandidateAtoms;
    for (AtomId atomId : selection.atoms) {
        event.atomIds.insert(atomId);
        mappedCandidateAtoms.insert(atomId);
    }
    for (BondId bondId : selection.bonds) {
        event.bondIds.insert(bondId);
        AtomId a1 = -1, a2 = -1;
        if (m_document.molecule().bondEndpoints(bondId, a1, a2)) {
            mappedCandidateAtoms.insert(a1);
            mappedCandidateAtoms.insert(a2);
        }
    }
    event.residueIds = atomIdsToResidueIds(mappedCandidateAtoms);
    if (event.residueIds.size() == 1) event.scope = SelectionScope::Residue;
    else if (event.residueIds.size() > 1) event.scope = SelectionScope::MultipleResidues;
    else if (event.atomIds.size() == 1) event.scope = SelectionScope::Atom;
    else if (event.bondIds.size() == 1) event.scope = SelectionScope::Bond;

    // Auto-switch active chain if canvas selection hits exactly one chain.
    bool switchedChain = false;
    if (!event.residueIds.isEmpty()) {
        QSet<int> hitChains;
        for (int rid : event.residueIds) {
            if (const BiopolymerResidue* r = m_document.biopolymerState().residue(rid)) {
                hitChains.insert(r->chainId);
            }
        }
        if (hitChains.size() == 1) {
            const int targetCid = *hitChains.constBegin();
            if (targetCid != m_activeChainId) {
                m_activeChainId = targetCid;
                rebuildResidueModel(true);
                switchedChain = true;
            }
        }
    }

    if (event != m_selection) {
        m_selection = event;
        if (m_selection.residueIds.size() == 1) {
            m_anchorResidueId = *m_selection.residueIds.constBegin();
        } else if (m_selection.residueIds.isEmpty()) {
            m_anchorResidueId = -1;
        }
        m_residueModel->updateSelection(m_selection.residueIds, m_anchorResidueId);
        if (switchedChain) emit workspaceChanged();
        emit selectionChanged(m_selection);
        emit inspectorChanged();
        emitSelectionChanged(m_selection);
    } else if (switchedChain) {
        emit workspaceChanged();
    }
}

void BiopolymerWorkspace::syncSelection() {
    syncSelectionFromChemistry();
    if (canSynchronize()) syncSelectionToChemistry();
}

// ========== Visibility Management ==========

void BiopolymerWorkspace::setVisibility(const BiopolymerVisibilityState& visibility) {
    m_visibility = visibility;
    if (m_syncEnabled && m_syncOptions.syncVisibility) syncVisibilityToChemistry();
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
    notifyEvent(WorkspaceEvent{WorkspaceEventType::VisibilityChanged, m_selection, m_visibility, m_layoutParams, "BiopolymerWorkspace"});
}

BiopolymerVisibilityState BiopolymerWorkspace::visibility() const { return m_visibility; }

void BiopolymerWorkspace::setChainVisible(int chainId, bool visible) {
    m_visibility.setChainVisible(chainId, visible);
    if (m_syncEnabled && m_syncOptions.syncVisibility) syncVisibilityToChemistry();
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::setResidueVisible(int residueId, bool visible) {
    m_visibility.setResidueVisible(residueId, visible);
    if (m_syncEnabled && m_syncOptions.syncVisibility) syncVisibilityToChemistry();
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::setAllChainsVisible(bool visible) {
    for (int chainId : m_document.biopolymerState().chainIds()) m_visibility.setChainVisible(chainId, visible);
    if (m_syncEnabled && m_syncOptions.syncVisibility) syncVisibilityToChemistry();
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::setAllResiduesVisible(bool visible) {
    for (int residueId : m_document.biopolymerState().allResidueIds()) m_visibility.setResidueVisible(residueId, visible);
    if (m_syncEnabled && m_syncOptions.syncVisibility) syncVisibilityToChemistry();
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::toggleSideChains() {
    m_visibility.showSideChains = !m_visibility.showSideChains;
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::toggleBackbone() {
    m_visibility.showBackbone = !m_visibility.showBackbone;
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::toggleLabels() {
    m_visibility.showLabels = !m_visibility.showLabels;
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
}

void BiopolymerWorkspace::syncVisibilityToChemistry() {}
void BiopolymerWorkspace::syncVisibilityFromChemistry() {}
void BiopolymerWorkspace::syncVisibility() {
    syncVisibilityFromChemistry();
    syncVisibilityToChemistry();
}

// ========== 2D Layout Management (Undoable via DocumentState::executeCommand) ==========

void BiopolymerWorkspace::setLayoutParameters(const LayoutParameters& params) { m_layoutParams = params; }
LayoutParameters BiopolymerWorkspace::layoutParameters() const { return m_layoutParams; }
void BiopolymerWorkspace::setPlacementStrategy(PlacementStrategy strategy) { m_layoutParams.strategy = strategy; }
PlacementStrategy BiopolymerWorkspace::placementStrategy() const { return m_layoutParams.strategy; }

bool BiopolymerWorkspace::commitLayoutMoves(const QList<QPair<QList<AtomId>, QPointF>>& moves) {
    if (moves.isEmpty()) return false;
    m_document.commitPendingLiveTransform();
    EditableMolecule& mol = m_document.molecule();
    auto beforeMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    const EditableMolecule::IdCounters beforeCounters = mol.idCounters();

    for (const auto& mv : moves) {
        translateResidueAtomsTo(mol, mv.first, mv.second.x(), mv.second.y());
    }
    auto afterMol = std::make_shared<MoleculeSnapshot>(mol.snapshot());
    mol.restore(*beforeMol);
    mol.setIdCounters(beforeCounters);

    EditCommand cmd;
    cmd.affectsChemistry = true;
    cmd.biopolymerAuthoritative = false;
    DocumentState* docPtr = &m_document;
    cmd.execute = [docPtr, afterMol]() { docPtr->molecule().restore(*afterMol); };
    cmd.invert = [docPtr, beforeMol]() { docPtr->molecule().restore(*beforeMol); };
    m_document.executeCommand(std::move(cmd));
    return true;
}

void BiopolymerWorkspace::applyLayout() {
    QList<QPair<QList<AtomId>, QPointF>> moves;
    for (int chainId : m_document.biopolymerState().chainIds()) {
        appendLayoutMovesForChain(chainId, moves);
    }
    if (commitLayoutMoves(moves)) {
        notifyHost(QString());
    }
    emit layoutChanged();
}

void BiopolymerWorkspace::appendLayoutMovesForChain(int chainId,
                                                    QList<QPair<QList<AtomId>, QPointF>>& moves) const {
    switch (m_layoutParams.strategy) {
    case PlacementStrategy::Circle:
        appendCircleLayoutMoves(chainId, moves);
        break;
    case PlacementStrategy::Custom:
        break;
    case PlacementStrategy::Snake:
    case PlacementStrategy::FromTemplate:
        appendSnakeLayoutMoves(chainId, moves);
        break;
    }
}

void BiopolymerWorkspace::applyLayoutToChain(int chainId) {
    QList<QPair<QList<AtomId>, QPointF>> moves;
    appendLayoutMovesForChain(chainId, moves);
    if (commitLayoutMoves(moves)) {
        notifyHost(QString());
    }
    emit layoutChanged();
}

void BiopolymerWorkspace::layoutResidue(int residueId) {
    const BiopolymerResidue* residue = m_document.biopolymerState().residue(residueId);
    if (!residue) return;
    auto it = m_residuePlacements.find(residueId);
    if (it != m_residuePlacements.end() && it->hasCustomPlacement) {
        const QList<AtomId> atomIds = m_document.biopolymerState().atomsOwnedByResidue(residueId);
        if (!atomIds.isEmpty()) {
            commitLayoutMoves({{atomIds, it.value().position}});
            notifyHost(QString());
            emit layoutChanged();
        }
        return;
    }
    applyLayoutToChain(residue->chainId);
}

void BiopolymerWorkspace::layoutResidueRange(int chainId, int startPosition, int endPosition) {
    Q_UNUSED(startPosition);
    Q_UNUSED(endPosition);
    if (!m_document.biopolymerState().chain(chainId)) return;
    applyLayoutToChain(chainId);
}

void BiopolymerWorkspace::setResiduePlacement(int residueId, const ResiduePlacement& placement) {
    m_residuePlacements[residueId] = placement;
}

ResiduePlacement BiopolymerWorkspace::residuePlacement(int residueId) const {
    auto it = m_residuePlacements.find(residueId);
    return (it != m_residuePlacements.end()) ? it.value() : ResiduePlacement();
}

void BiopolymerWorkspace::resetResiduePlacement(int residueId) { m_residuePlacements.remove(residueId); }

void BiopolymerWorkspace::setResiduePosition(int residueId, double x, double y) {
    ResiduePlacement placement = residuePlacement(residueId);
    placement.residueId = residueId;
    placement.position = QPointF(x, y);
    placement.hasCustomPlacement = true;
    m_residuePlacements[residueId] = placement;
}

void BiopolymerWorkspace::applySnakeLayout() {
    m_layoutParams.strategy = PlacementStrategy::Snake;
    applyLayout();
}

void BiopolymerWorkspace::applyCircleLayout() {
    m_layoutParams.strategy = PlacementStrategy::Circle;
    applyLayout();
}

void BiopolymerWorkspace::applyCustomLayout(const QList<ResiduePlacement>& placements) {
    m_layoutParams.strategy = PlacementStrategy::Custom;
    for (const ResiduePlacement& p : placements) m_residuePlacements[p.residueId] = p;
    emit layoutChanged();
}

void BiopolymerWorkspace::applyTemplateLayout() {
    m_layoutParams.strategy = PlacementStrategy::FromTemplate;
    applyLayout();
}

void BiopolymerWorkspace::appendSnakeLayoutMoves(int chainId,
                                                 QList<QPair<QList<AtomId>, QPointF>>& moves) const {
    const BiopolymerState& bioState = m_document.biopolymerState();
    const BiopolymerChain* chain = bioState.chain(chainId);
    if (!chain) return;

    const int chainIdx = std::max(0, static_cast<int>(bioState.chainIds().indexOf(chainId)));
    const double originX = 0.0;
    const double originY = static_cast<double>(chainIdx) * std::max(12.0, m_layoutParams.bondLength * 8.0);

    double x = originX;
    double y = originY;
    const double halfDeflection = ((180.0 - m_layoutParams.bondAngle) * 0.5) * kPi / 180.0;
    int stepIdx = 0;
    for (int residueId : chain->residueIds) {
        const QList<AtomId> atomIds = bioState.atomsOwnedByResidue(residueId);
        if (!atomIds.isEmpty()) moves.append({atomIds, QPointF(x, y)});
        const double angle = (stepIdx % 2 == 0) ? halfDeflection : -halfDeflection;
        x += m_layoutParams.bondLength * std::cos(angle);
        y += m_layoutParams.bondLength * std::sin(angle);
        ++stepIdx;
    }
}

void BiopolymerWorkspace::applySnakeLayoutToChain(int chainId) {
    QList<QPair<QList<AtomId>, QPointF>> moves;
    appendSnakeLayoutMoves(chainId, moves);
    if (commitLayoutMoves(moves)) {
        notifyHost(QString());
    }
}

void BiopolymerWorkspace::appendCircleLayoutMoves(int chainId,
                                                  QList<QPair<QList<AtomId>, QPointF>>& moves) const {
    const BiopolymerState& bioState = m_document.biopolymerState();
    const BiopolymerChain* chain = bioState.chain(chainId);
    if (!chain) return;

    const int chainIdx = std::max(0, static_cast<int>(bioState.chainIds().indexOf(chainId)));
    const double originX = static_cast<double>(chainIdx) * std::max(16.0, m_layoutParams.circleRadius * 2.5 + 8.0);
    const double originY = 0.0;

    double currentAngle = m_layoutParams.circleStartAngle * kPi / 180.0;
    const int residueCount = static_cast<int>(chain->residueIds.size());
    const double angleIncrement = 2.0 * kPi / std::max(1, residueCount);
    for (int residueId : chain->residueIds) {
        const QList<AtomId> atomIds = bioState.atomsOwnedByResidue(residueId);
        if (!atomIds.isEmpty()) {
            moves.append({atomIds, QPointF(originX + m_layoutParams.circleRadius * std::cos(currentAngle),
                                           originY + m_layoutParams.circleRadius * std::sin(currentAngle))});
        }
        currentAngle += angleIncrement;
    }
}

void BiopolymerWorkspace::applyCircleLayoutToChain(int chainId) {
    QList<QPair<QList<AtomId>, QPointF>> moves;
    appendCircleLayoutMoves(chainId, moves);
    if (commitLayoutMoves(moves)) {
        notifyHost(QString());
    }
}

// ========== Workspace State ==========

BiopolymerWorkspaceState BiopolymerWorkspace::state() const {
    BiopolymerWorkspaceState st;
    st.selection = m_selection;
    st.visibility = m_visibility;
    st.layoutParams = m_layoutParams;
    st.residuePlacements = m_residuePlacements;
    st.syncOptions = m_syncOptions;
    st.activeChainId = m_activeChainId;
    st.anchorResidueId = m_anchorResidueId;
    return st;
}

void BiopolymerWorkspace::restoreState(const BiopolymerWorkspaceState& st) {
    m_selection = st.selection;
    m_visibility = st.visibility;
    m_layoutParams = st.layoutParams;
    m_residuePlacements = st.residuePlacements;
    m_syncOptions = st.syncOptions;
    const BiopolymerState& bio = m_document.biopolymerState();
    if (st.activeChainId >= 0 && bio.chain(st.activeChainId)) {
        m_activeChainId = st.activeChainId;
    } else {
        m_activeChainId = -1;
        ensureValidActiveChain();
    }
    if (st.anchorResidueId >= 0) {
        const BiopolymerResidue* anchor = bio.residue(st.anchorResidueId);
        m_anchorResidueId = (anchor && anchor->chainId == m_activeChainId) ? st.anchorResidueId : -1;
    } else {
        m_anchorResidueId = -1;
    }
    rebuildResidueModel(true);
    emit workspaceChanged();
    emit dataChanged();
    emit selectionChanged(m_selection);
    emit inspectorChanged();
    emitSelectionChanged(m_selection);
    emit visibilityChanged(m_visibility);
    emitVisibilityChanged(m_visibility);
    emit layoutChanged();
}

QMap<QString, QVariant> BiopolymerWorkspace::toJson() const { return state().toJson(); }
void BiopolymerWorkspace::fromJson(const QMap<QString, QVariant>& json) { restoreState(BiopolymerWorkspaceState::fromJson(json)); }

// ========== Event Handling ==========

void BiopolymerWorkspace::registerEventCallback(const WorkspaceEventCallback& callback) { m_eventCallbacks.append(callback); }
void BiopolymerWorkspace::registerSelectionChangedCallback(const SelectionChangedCallback& callback) { m_selectionCallbacks.append(callback); }
void BiopolymerWorkspace::registerVisibilityChangedCallback(const VisibilityChangedCallback& callback) { m_visibilityCallbacks.append(callback); }
void BiopolymerWorkspace::unregisterAllCallbacks() {
    m_eventCallbacks.clear();
    m_selectionCallbacks.clear();
    m_visibilityCallbacks.clear();
}

void BiopolymerWorkspace::emitSelectionChanged(const BiopolymerSelectionEvent& selection) {
    for (const auto& cb : m_selectionCallbacks) cb(selection);
}

void BiopolymerWorkspace::emitVisibilityChanged(const BiopolymerVisibilityState& visibility) {
    for (const auto& cb : m_visibilityCallbacks) cb(visibility);
}

void BiopolymerWorkspace::notifyEvent(const WorkspaceEvent& event) {
    for (const auto& cb : m_eventCallbacks) cb(event);
}

// ========== Utility Methods ==========

DocumentState& BiopolymerWorkspace::document() { return m_document; }
const DocumentState& BiopolymerWorkspace::document() const { return m_document; }
BiopolymerState& BiopolymerWorkspace::biopolymerState() { return m_document.biopolymerState(); }
const BiopolymerState& BiopolymerWorkspace::biopolymerState() const { return m_document.biopolymerState(); }
EditableMolecule& BiopolymerWorkspace::molecule() { return m_document.molecule(); }
const EditableMolecule& BiopolymerWorkspace::molecule() const { return m_document.molecule(); }

QRectF BiopolymerWorkspace::selectionBoundingBox() const {
    if (m_selection.atomIds.isEmpty()) return {};
    const EditableMolecule& mol = m_document.molecule();
    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    for (AtomId aid : m_selection.atomIds) {
        double x = 0.0, y = 0.0;
        if (mol.atomPos(aid, x, y)) {
            minX = std::min(minX, x);
            minY = std::min(minY, y);
            maxX = std::max(maxX, x);
            maxY = std::max(maxY, y);
        }
    }
    return (minX <= maxX && minY <= maxY) ? QRectF(minX, minY, maxX - minX, maxY - minY) : QRectF();
}

QRectF BiopolymerWorkspace::biopolymerBoundingBox() const {
    const EditableMolecule& mol = m_document.molecule();
    const BiopolymerState& bio = m_document.biopolymerState();
    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    for (int rid : bio.allResidueIds()) {
        for (AtomId aid : bio.atomsOwnedByResidue(rid)) {
            double x = 0.0, y = 0.0;
            if (mol.atomPos(aid, x, y)) {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }
    return (minX <= maxX && minY <= maxY) ? QRectF(minX, minY, maxX - minX, maxY - minY) : QRectF();
}

void BiopolymerWorkspace::centerOnSelection() {
    if (selectionBoundingBox().isValid()) emit layoutChanged();
}

void BiopolymerWorkspace::centerOnBiopolymer() {
    if (biopolymerBoundingBox().isValid()) emit layoutChanged();
}

QSet<AtomId> BiopolymerWorkspace::residueIdsToAtomIds(const QSet<int>& residueIds) const {
    QSet<AtomId> atomIds;
    const BiopolymerState& bio = m_document.biopolymerState();
    for (int rid : residueIds) {
        for (AtomId aid : bio.atomsOwnedByResidue(rid)) atomIds.insert(aid);
    }
    return atomIds;
}

QSet<int> BiopolymerWorkspace::atomIdsToResidueIds(const QSet<AtomId>& atomIds) const {
    QSet<int> residueIds;
    const BiopolymerState& bio = m_document.biopolymerState();
    for (AtomId aid : atomIds) {
        const int rid = bio.residueOwningAtom(aid);
        if (rid != -1) residueIds.insert(rid);
    }
    return residueIds;
}

// ========== Document Change Handling ==========

void BiopolymerWorkspace::onDocumentChanged() {
    if (m_inHostSync) return;
    ensureValidActiveChain();
    rebuildResidueModel(false);
    if (!hasBiopolymerData()) {
        const bool hadSelection = !m_selection.residueIds.isEmpty() ||
                                  !m_selection.atomIds.isEmpty() ||
                                  !m_selection.bondIds.isEmpty() ||
                                  !m_selection.chainIds.isEmpty() ||
                                  m_anchorResidueId >= 0;
        if (hadSelection) {
            m_selection = BiopolymerSelectionEvent();
            m_anchorResidueId = -1;
            emit selectionChanged(m_selection);
            emitSelectionChanged(m_selection);
        }
    } else if (m_syncEnabled && m_syncOptions.syncSelection) {
        syncSelectionFromChemistry();
    }
    emit workspaceChanged();
    emit dataChanged();
    emit inspectorChanged();
}
