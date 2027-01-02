// src/app/molecule/BiopolymerWorkspace.h
#ifndef BIOPOLYMERWORKSPACE_H
#define BIOPOLYMERWORKSPACE_H

// UI-thread biopolymer workspace and QAbstractListModel projection over
// DocumentState (BiopolymerState + EditableMolecule).
//
// Provides:
// - Single-chain virtualized residue projection (BiopolymerResidueListModel)
//   preserving each chain's true PolymerType (no "A|GT" concatenation).
// - Bidirectional canvas <-> sequence selection sync gated by mapping validity.
// - Undoable 2D layout moves routed through DocumentState::executeCommand.
// - QML-callable transactional M3 editing, import preview/commit (tab-level
//   OpenAsNew via BiopolymerTabHost), and capability-guarded export helpers.
// - No 3D coordinates, quaternions, secondary-structure prediction, or raw
//   out-of-transaction molecule mutations.

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <functional>

#include "BiopolymerState.h"

class EditableMolecule;
class DocumentState;
class BiopolymerTabHost;

// ========== Selection Types ==========

enum class SelectionScope {
    Atom,
    Bond,
    Residue,
    Chain,
    MultipleResidues,
    Custom
};

struct BiopolymerSelectionEvent {
    SelectionScope scope = SelectionScope::Custom;
    QSet<AtomId> atomIds;
    QSet<BondId> bondIds;
    QSet<int> residueIds;
    QSet<int> chainIds;
    bool isProgrammatic = false;

    bool isEmpty() const;
    bool containsAtom(AtomId atomId) const;
    bool containsResidue(int residueId) const;
    bool containsChain(int chainId) const;
    QSet<AtomId> allAtoms() const;
    QSet<int> allResidues() const;
    QSet<int> allChains() const;

    bool operator==(const BiopolymerSelectionEvent& other) const;
    bool operator!=(const BiopolymerSelectionEvent& other) const;
};

// ========== Visibility Types ==========

struct BiopolymerVisibilityState {
    QMap<int, bool> chainVisible;
    QMap<int, bool> residueVisible;
    bool showSideChains = true;
    bool showBackbone = true;
    bool showLabels = true;

    bool isChainVisible(int chainId) const;
    bool isResidueVisible(int residueId) const;
    void setChainVisible(int chainId, bool visible);
    void setResidueVisible(int residueId, bool visible);
    void reset();
};

// ========== 2D Placement Strategies ==========

enum class PlacementStrategy {
    Snake,
    Circle,
    Custom,
    FromTemplate
};

struct LayoutParameters {
    PlacementStrategy strategy = PlacementStrategy::Snake;
    double bondLength = 1.5;
    double bondAngle = 120.0; // degrees
    double circleRadius = 10.0;
    double circleStartAngle = 0.0;
    double margin = 1.0;
    bool autoCenter = true;
};

struct ResiduePlacement {
    int residueId = -1;
    QPointF position; // 2D model position
    bool hasCustomPlacement = false;

    bool isValid() const { return residueId != -1; }
};

// ========== Synchronization Options ==========

struct WorkspaceSyncOptions {
    bool syncSelection = true;
    bool syncVisibility = true;
    bool syncLayout = true;
    bool autoCenter = true;
    bool maintainSelectionOnLayout = true;
    bool showSyncIndicators = false;
};

// ========== Workspace State ==========

struct BiopolymerWorkspaceState {
    BiopolymerSelectionEvent selection;
    BiopolymerVisibilityState visibility;
    LayoutParameters layoutParams;
    QMap<int, ResiduePlacement> residuePlacements;
    WorkspaceSyncOptions syncOptions;
    int activeChainId = -1;
    int anchorResidueId = -1;

    QMap<QString, QVariant> toJson() const;
    static BiopolymerWorkspaceState fromJson(const QMap<QString, QVariant>& json);
};

// ========== Synchronization Event Types ==========

enum class WorkspaceEventType {
    SelectionChanged,
    VisibilityChanged,
    LayoutChanged,
    DataChanged,
    SyncRequested,
    ResetRequested
};

struct WorkspaceEvent {
    WorkspaceEventType type = WorkspaceEventType::DataChanged;
    BiopolymerSelectionEvent selection;
    BiopolymerVisibilityState visibility;
    LayoutParameters layoutParams;
    QString source;
    quint64 timestamp = 0;
};

// ========== Virtualized Single-Chain Residue List Model ==========

class BiopolymerResidueListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        ResidueIdRole = Qt::UserRole + 1,
        ChainIdRole,
        PositionRole,
        SymbolRole,
        AliasRole,
        MonomerClassRole,
        PolymerTypeRole,
        IsValidRole,
        InvalidityReasonRole,
        IsSelectedRole,
        IsAnchorRole,
        AtomCountRole
    };

    struct Row {
        int residueId = -1;
        int chainId = -1;
        int position = 0;
        QString symbol;
        QString alias;
        QString monomerClass;
        QString polymerType;
        bool isValid = true;
        QString invalidityReason;
        bool isSelected = false;
        bool isAnchor = false;
        int atomCount = 0;
    };

    explicit BiopolymerResidueListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setRows(QList<Row> rows);
    void updateSelection(const QSet<int>& selectedResidueIds, int anchorResidueId);
    int indexOfResidue(int residueId) const;
    int residueIdAt(int row) const;
    const QList<Row>& rows() const { return m_rows; }

private:
    QList<Row> m_rows;
};

// ========== Main Workspace Class ==========

using WorkspaceEventCallback = std::function<void(const WorkspaceEvent&)>;
using SelectionChangedCallback = std::function<void(const BiopolymerSelectionEvent&)>;
using VisibilityChangedCallback = std::function<void(const BiopolymerVisibilityState&)>;

class BiopolymerWorkspace : public QObject {
    Q_OBJECT

    Q_PROPERTY(BiopolymerResidueListModel* residueModel READ residueModel CONSTANT)
    Q_PROPERTY(bool hasBiopolymer READ hasBiopolymerData NOTIFY workspaceChanged)
    Q_PROPERTY(bool isFullyValid READ isFullyValid NOTIFY workspaceChanged)
    Q_PROPERTY(bool activeChainValid READ activeChainValid NOTIFY workspaceChanged)
    Q_PROPERTY(bool canSynchronize READ canSynchronize NOTIFY workspaceChanged)
    Q_PROPERTY(QString statusState READ statusState NOTIFY workspaceChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY workspaceChanged)
    Q_PROPERTY(QVariantList chains READ chains NOTIFY workspaceChanged)
    Q_PROPERTY(int activeChainId READ activeChainId WRITE setActiveChainId NOTIFY workspaceChanged)
    Q_PROPERTY(QString activeChainName READ activeChainName NOTIFY workspaceChanged)
    Q_PROPERTY(QString activePolymerType READ activePolymerType NOTIFY workspaceChanged)
    Q_PROPERTY(QString activeDirectionLabel READ activeDirectionLabel NOTIFY workspaceChanged)
    Q_PROPERTY(int activeResidueCount READ activeResidueCount NOTIFY workspaceChanged)
    Q_PROPERTY(QVariantList validMonomerSymbols READ validMonomerSymbols NOTIFY workspaceChanged)
    Q_PROPERTY(QVariantList selectedResidueIds READ selectedResidueIds NOTIFY selectionChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(int anchorPosition1Based READ anchorPosition1Based NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap inspectorData READ inspectorData NOTIFY inspectorChanged)
    Q_PROPERTY(QVariantList validationIssues READ validationIssues NOTIFY workspaceChanged)
    Q_PROPERTY(qulonglong exportEditRevision READ exportEditRevision NOTIFY workspaceChanged)

public:
    explicit BiopolymerWorkspace(DocumentState& document, QObject* parent = nullptr);
    ~BiopolymerWorkspace() override;

    // ========== Host Wiring ==========

    void setHostSyncCallback(std::function<void(const QString& resultTag)> cb);
    void setTabHost(BiopolymerTabHost* host);
    BiopolymerTabHost* tabHost() const { return m_tabHost; }

    // ========== Initialization ==========

    void initialize();
    void reset();

    // ========== QML Projection Getters ==========

    BiopolymerResidueListModel* residueModel() const { return m_residueModel; }
    bool hasBiopolymerData() const;
    bool isFullyValid() const;
    bool activeChainValid() const;
    bool canSynchronize() const;
    QString statusState() const;
    QString statusText() const;
    QVariantList chains() const;
    int activeChainId() const { return m_activeChainId; }
    void setActiveChainId(int chainId);
    QString activeChainName() const;
    QString activePolymerType() const;
    QString activeDirectionLabel() const;
    int activeResidueCount() const;
    QVariantList validMonomerSymbols() const;
    QVariantList selectedResidueIds() const;
    int selectedCount() const { return m_selection.residueIds.size(); }
    int anchorPosition1Based() const;
    QVariantMap inspectorData() const;
    QVariantList validationIssues() const;
    qulonglong exportEditRevision() const;

    // ========== QML Actions ==========

    Q_INVOKABLE void selectPosition(int pos1Based, bool shiftHeld = false, bool ctrlHeld = false);
    Q_INVOKABLE void selectResidueById(int residueId, bool shiftHeld = false, bool ctrlHeld = false);
    Q_INVOKABLE void selectActiveChain();
    Q_INVOKABLE void clearWorkspaceSelection();
    Q_INVOKABLE int goToPosition(int pos1Based);

    Q_INVOKABLE QVariantMap createChainWithSequence(const QString& name,
                                                    const QString& polymerTypeStr,
                                                    const QString& sequenceText);
    Q_INVOKABLE bool renameActiveChain(const QString& newName);
    Q_INVOKABLE bool removeActiveChain();

    Q_INVOKABLE QVariantMap insertResidueAt(int insertPos1Based, const QString& symbol);
    Q_INVOKABLE QVariantMap replaceSelectedRange(const QString& newSequenceText);
    Q_INVOKABLE QVariantMap deleteSelectedRange();

    Q_INVOKABLE QVariantMap previewImportDraft(const QString& text,
                                               const QString& formatName,
                                               const QString& fallbackPolymerType);
    Q_INVOKABLE QVariantMap commitImport(const QString& text,
                                         const QString& formatName,
                                         const QString& fallbackPolymerType,
                                         const QString& mode);

    Q_INVOKABLE QVariantMap assessExport(const QString& formatName);
    Q_INVOKABLE QVariantMap runExport(const QString& formatName, bool forceSimplification = false);
    Q_INVOKABLE QVariantMap previewVectorSvg(bool includeNumbering = true,
                                             bool includeDirection = true,
                                             bool includeLegends = true,
                                             bool monochrome = false);
    Q_INVOKABLE QVariantMap exportVectorToFile(const QUrl& fileUrl,
                                               const QString& formatName,
                                               bool includeNumbering = true,
                                               bool includeDirection = true,
                                               bool includeLegends = true,
                                               bool monochrome = false);

    // ========== Synchronization Control ==========

    void setSynchronizationEnabled(bool enabled);
    bool isSynchronizationEnabled() const;
    void setSyncOptions(const WorkspaceSyncOptions& options);
    WorkspaceSyncOptions syncOptions() const;
    void synchronize();

    // ========== Selection Management ==========

    void setSelection(const BiopolymerSelectionEvent& selection);
    BiopolymerSelectionEvent selection() const;
    void selectResidue(int residueId);
    void selectResidues(const QSet<int>& residueIds);
    void selectChain(int chainId);
    void selectAll();
    void clearSelection();
    void selectResiduesFromAtoms(const QSet<AtomId>& atomIds);
    QSet<AtomId> selectAtomsFromResidues(const QSet<int>& residueIds) const;

    // ========== Selection Synchronization ==========

    void syncSelectionToChemistry();
    void syncSelectionFromChemistry();
    void syncSelection();

    // ========== Visibility Management ==========

    void setVisibility(const BiopolymerVisibilityState& visibility);
    BiopolymerVisibilityState visibility() const;
    void setChainVisible(int chainId, bool visible);
    void setResidueVisible(int residueId, bool visible);
    void setAllChainsVisible(bool visible);
    void setAllResiduesVisible(bool visible);
    void toggleSideChains();
    void toggleBackbone();
    void toggleLabels();
    void syncVisibilityToChemistry();
    void syncVisibilityFromChemistry();
    void syncVisibility();

    // ========== 2D Layout Management ==========

    void setLayoutParameters(const LayoutParameters& params);
    LayoutParameters layoutParameters() const;
    void setPlacementStrategy(PlacementStrategy strategy);
    PlacementStrategy placementStrategy() const;
    void applyLayout();
    void applyLayoutToChain(int chainId);
    void layoutResidue(int residueId);
    void layoutResidueRange(int chainId, int startPosition, int endPosition);

    void setResiduePlacement(int residueId, const ResiduePlacement& placement);
    ResiduePlacement residuePlacement(int residueId) const;
    void resetResiduePlacement(int residueId);
    void setResiduePosition(int residueId, double x, double y);

    void applySnakeLayout();
    void applyCircleLayout();
    void applyCustomLayout(const QList<ResiduePlacement>& placements);
    void applyTemplateLayout();

    // ========== Workspace State ==========

    BiopolymerWorkspaceState state() const;
    void restoreState(const BiopolymerWorkspaceState& state);
    QMap<QString, QVariant> toJson() const;
    void fromJson(const QMap<QString, QVariant>& json);

    // ========== Event Handling ==========

    void registerEventCallback(const WorkspaceEventCallback& callback);
    void registerSelectionChangedCallback(const SelectionChangedCallback& callback);
    void registerVisibilityChangedCallback(const VisibilityChangedCallback& callback);
    void unregisterAllCallbacks();

    // ========== Utility Methods ==========

    DocumentState& document();
    const DocumentState& document() const;
    BiopolymerState& biopolymerState();
    const BiopolymerState& biopolymerState() const;
    EditableMolecule& molecule();
    const EditableMolecule& molecule() const;

    QRectF selectionBoundingBox() const;
    QRectF biopolymerBoundingBox() const;
    void centerOnSelection();
    void centerOnBiopolymer();

public slots:
    void onDocumentChanged();

signals:
    void workspaceChanged();
    void selectionChanged(const BiopolymerSelectionEvent& selection);
    void inspectorChanged();
    void visibilityChanged(const BiopolymerVisibilityState& visibility);
    void layoutChanged();
    void dataChanged();
    void synchronizationComplete();

private:
    DocumentState& m_document;
    BiopolymerResidueListModel* m_residueModel = nullptr;
    BiopolymerSelectionEvent m_selection;
    BiopolymerVisibilityState m_visibility;
    LayoutParameters m_layoutParams;
    QMap<int, ResiduePlacement> m_residuePlacements;
    WorkspaceSyncOptions m_syncOptions;
    bool m_syncEnabled = true;

    int m_activeChainId = -1;
    int m_anchorResidueId = -1;
    bool m_inHostSync = false;
    std::function<void(const QString& resultTag)> m_hostSyncCallback;
    BiopolymerTabHost* m_tabHost = nullptr;

    QList<WorkspaceEventCallback> m_eventCallbacks;
    QList<SelectionChangedCallback> m_selectionCallbacks;
    QList<VisibilityChangedCallback> m_visibilityCallbacks;

    void ensureValidActiveChain();
    void rebuildResidueModel(bool forceReset = true);
    void notifyHost(const QString& resultTag);
    void refreshAfterWorkspaceEdit(int preferredChainId = -1, int focusPos1Based = -1);
    QPair<int, int> selectedRangeInActiveChain() const;
    bool contiguousSelectedRangeInActiveChain(int& outStart1Based, int& outEnd1Based, QString* outError = nullptr) const;

    QSet<AtomId> residueIdsToAtomIds(const QSet<int>& residueIds) const;
    QSet<int> atomIdsToResidueIds(const QSet<AtomId>& atomIds) const;

    void appendSnakeLayoutMoves(int chainId, QList<QPair<QList<AtomId>, QPointF>>& moves) const;
    void appendCircleLayoutMoves(int chainId, QList<QPair<QList<AtomId>, QPointF>>& moves) const;
    void appendLayoutMovesForChain(int chainId, QList<QPair<QList<AtomId>, QPointF>>& moves) const;
    void applySnakeLayoutToChain(int chainId);
    void applyCircleLayoutToChain(int chainId);
    bool commitLayoutMoves(const QList<QPair<QList<AtomId>, QPointF>>& moves);

    void emitSelectionChanged(const BiopolymerSelectionEvent& selection);
    void emitVisibilityChanged(const BiopolymerVisibilityState& visibility);
    void notifyEvent(const WorkspaceEvent& event);
};

#endif // BIOPOLYMERWORKSPACE_H
