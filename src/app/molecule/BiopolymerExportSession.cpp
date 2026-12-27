// src/app/molecule/BiopolymerExportSession.cpp
#include "BiopolymerExportSession.h"
#include "BiopolymerConnectionExtended.h"
#include "BiopolymerState.h"
#include "BiopolymerWorkspace.h"
#include <QSet>
#include <cmath>

namespace {

bool isStandardR1TerminalName(const QString& name) {
    static const QSet<QString> kAllowed = {
        QString(),
        QStringLiteral("None"),
        QStringLiteral("NH2"),
        QStringLiteral("H"),
        QStringLiteral("COOH"),
        QStringLiteral("OH"),
        QStringLiteral("5'-OH"),
        QStringLiteral("5'-PO4"),
        QStringLiteral("5'-P"),
        QStringLiteral("3'-OH"),
        QStringLiteral("3'-PO4"),
        QStringLiteral("3'-P")
    };
    return kAllowed.contains(name.trimmed());
}

bool has5PrimePhos(const BiopolymerChain& chain) {
    const QString n = chain.phosphate5Prime.name.trimmed();
    return n == QLatin1String("5'-PO4") || n == QLatin1String("5'-P");
}

bool has3PrimePhos(const BiopolymerChain& chain) {
    const QString n = chain.phosphate3Prime.name.trimmed();
    return n == QLatin1String("3'-PO4") || n == QLatin1String("3'-P");
}

QStringList collectM6Blockers(const BiopolymerState& bio) {
    QStringList reasons;
    if (!bio.modifications().isEmpty()) {
        reasons.append(QStringLiteral("Post-R1 modifications (M6) are not supported for Release 1 export"));
    }
    if (!bio.terminals().isEmpty()) {
        reasons.append(QStringLiteral("Custom terminal records (M6) are not supported for Release 1 export"));
    }
    if (bio.hasBranchedTopology()) {
        reasons.append(QStringLiteral("Branched topology (M6) is not supported for Release 1 export"));
    }
    if (ExtendedConnectionManager(const_cast<BiopolymerState&>(bio)).extendedConnectionCount() > 0) {
        reasons.append(QStringLiteral("Extended connections (M6) are not supported for Release 1 export"));
    }
    for (const BiopolymerConnection& conn : bio.allConnections()) {
        const QString t = conn.type.trimmed().toLower();
        if (t != QLatin1String("peptide") && t != QLatin1String("phosphodiester")) {
            reasons.append(QStringLiteral("Non-backbone connection '%1' (M6) is not supported for Release 1 export").arg(conn.type));
            break;
        }
    }
    for (int cid : bio.chainIds()) {
        const BiopolymerChain* c = bio.chain(cid);
        if (!c) continue;
        if (!isStandardR1TerminalName(c->nTerminus.name) ||
            !isStandardR1TerminalName(c->cTerminus.name) ||
            !isStandardR1TerminalName(c->phosphate5Prime.name) ||
            !isStandardR1TerminalName(c->phosphate3Prime.name)) {
            reasons.append(QStringLiteral("Chain '%1' has non-standard terminal group (M6)").arg(c->name));
            break;
        }
    }
    return reasons;
}

} // namespace

// ========== BiopolymerExportSnapshot ==========

BiopolymerExportSnapshot BiopolymerExportSnapshot::capture(const BiopolymerState& state,
                                                           int documentId,
                                                           quint64 documentRevision,
                                                           const QString& documentName) {
    BiopolymerExportSnapshot snap;
    snap.documentId = documentId;
    snap.documentRevision = documentRevision;
    snap.documentName = documentName.isEmpty() ? QStringLiteral("Untitled") : documentName;
    snap.bioState = state;
    return snap;
}

// ========== Export Format Helpers ==========

QString exportFormatToString(ExportFormat format) {
    switch (format) {
        case ExportFormat::Sequence: return "sequence";
        case ExportFormat::Fasta: return "fasta";
        case ExportFormat::Helm: return "helm";
        case ExportFormat::Idt: return "idt";
        case ExportFormat::AxoLabs: return "axolabs";
        case ExportFormat::Unknown: return "unknown";
    }
    return "unknown";
}

ExportFormat exportFormatFromString(const QString& formatString) {
    QString lower = formatString.toLower();
    if (lower == "sequence" || lower == "seq") return ExportFormat::Sequence;
    if (lower == "fasta" || lower == "fa") return ExportFormat::Fasta;
    if (lower == "helm") return ExportFormat::Helm;
    if (lower == "idt") return ExportFormat::Idt;
    if (lower == "axolabs" || lower == "axo") return ExportFormat::AxoLabs;
    return ExportFormat::Unknown;
}

QList<ExportFormat> allExportFormats() {
    return {
        ExportFormat::Sequence,
        ExportFormat::Fasta,
        ExportFormat::Helm,
        ExportFormat::Idt,
        ExportFormat::AxoLabs
    };
}

// ========== ExportCapability Implementation ==========

bool ExportCapability::canExport() const {
    return isSupported && !requiresExplicitConversion;
}

bool ExportCapability::needsUserConfirmation() const {
    return isSupported && requiresExplicitConversion;
}

QString ExportCapability::diagnosticMessage() const {
    if (isSupported && !requiresExplicitConversion) {
        return QString("Export as %1 is fully supported").arg(exportFormatToString(format));
    }
    
    QStringList messages;
    for (const QString& reason : blockedReasons) {
        messages.append(QString("Blocked: %1").arg(reason));
    }
    for (const QString& change : changedFeatures) {
        messages.append(QString("Will be changed: %1").arg(change));
    }
    for (const QString& omitted : omittedFeatures) {
        messages.append(QString("Will be omitted: %1").arg(omitted));
    }
    
    if (messages.isEmpty()) {
        return "Export may require adjustments";
    }
    
    return messages.join("; ");
}

QString ExportCapability::changeSummary() const {
    QStringList changes;
    for (const QString& change : changedFeatures) {
        changes.append(change);
    }
    for (const QString& omitted : omittedFeatures) {
        changes.append(QString("%1 (omitted)").arg(omitted));
    }
    
    if (changes.isEmpty()) {
        return "No changes required";
    }
    
    return changes.join(", ");
}

bool ExportCapability::allMappingsValid() const {
    return !hasInvalidMappings;
}

bool ExportCapability::formatSupportsMultipleChains(ExportFormat format) {
    switch (format) {
        case ExportFormat::Sequence: return false;  // Single chain only
        case ExportFormat::Fasta: return true;
        case ExportFormat::Helm: return true;
        case ExportFormat::Idt: return false;  // Typically single chain
        case ExportFormat::AxoLabs: return false;  // Typically single chain
        case ExportFormat::Unknown: return false;
    }
    return false;
}

bool ExportCapability::formatRequiresConversion(ExportFormat format, const BiopolymerState& state) {
    // Check if format requires conversion based on state
    if (state.chainIds().isEmpty()) {
        return false;
    }
    
    // Sequence format requires conversion if multiple chains
    if (format == ExportFormat::Sequence && state.chainIds().size() > 1) {
        return true;
    }
    
    // Check for unsupported modifications
    if (state.hasUnsupportedModifications()) {
        // Some formats may not support modifications
        switch (format) {
            case ExportFormat::Sequence:
            case ExportFormat::Fasta:
                return true;  // Plain sequence can't represent modifications
            case ExportFormat::Helm:
            case ExportFormat::Idt:
            case ExportFormat::AxoLabs:
                return false;  // These formats may support modifications
            case ExportFormat::Unknown:
                return true;
        }
    }
    
    // Check for unsupported connections
    if (state.hasUnsupportedConnections()) {
        // HELM can represent connections, others may not
        switch (format) {
            case ExportFormat::Sequence:
            case ExportFormat::Fasta:
            case ExportFormat::Idt:
            case ExportFormat::AxoLabs:
                return true;
            case ExportFormat::Helm:
                return false;
            case ExportFormat::Unknown:
                return true;
        }
    }
    
    // Check for terminal phosphates that Sequence and FASTA cannot represent losslessly
    if (format == ExportFormat::Sequence || format == ExportFormat::Fasta) {
        for (int chainId : state.chainIds()) {
            const BiopolymerChain* chain = state.chain(chainId);
            if (chain && (chain->polymerType == PolymerType::DNA || chain->polymerType == PolymerType::RNA) &&
                (has5PrimePhos(*chain) || has3PrimePhos(*chain))) {
                return true;
            }
        }
    }

    return false;
}

// ========== ExportResult Implementation ==========

bool ExportResult::isSuccess() const {
    return success && !outputText.isEmpty();
}

bool ExportResult::isFailure() const {
    return !success || outputText.isEmpty();
}

QString ExportResult::formattedOutput() const {
    if (!isSuccess()) {
        return errorMessage;
    }
    
    QString result = outputText;
    
    if (!warnings.isEmpty()) {
        result += "\n\n// Warnings:\n";
        for (const QString& warning : warnings) {
            result += QString("// - %1\n").arg(warning);
        }
    }
    
    return result;
}

// ========== ExportOptions Implementation ==========

QMap<QString, QVariant> ExportOptions::toJson() const {
    QMap<QString, QVariant> json;
    json["format"] = exportFormatToString(format);
    json["fastaTitle"] = fastaTitle;
    json["fastaIncludeDescription"] = fastaIncludeDescription;
    json["fastaLineWrap"] = fastaLineWrap;
    json["sequenceSingleChainOnly"] = sequenceSingleChainOnly;
    json["sequenceWarnOnModifications"] = sequenceWarnOnModifications;
    json["helmIncludePolymerSection"] = helmIncludePolymerSection;
    json["helmIncludeAnnotationSection"] = helmIncludeAnnotationSection;
    json["includeChainNames"] = includeChainNames;
    json["includeResidueNumbers"] = includeResidueNumbers;
    json["includeTerminalGroups"] = includeTerminalGroups;
    json["forceSimplification"] = forceSimplification;
    return json;
}

ExportOptions ExportOptions::fromJson(const QMap<QString, QVariant>& json) {
    ExportOptions options;
    options.format = exportFormatFromString(json.value("format", "fasta").toString());
    options.fastaTitle = json.value("fastaTitle", "Biopolymer").toString();
    options.fastaIncludeDescription = json.value("fastaIncludeDescription", true).toBool();
    options.fastaLineWrap = json.value("fastaLineWrap", 60).toInt();
    options.sequenceSingleChainOnly = json.value("sequenceSingleChainOnly", true).toBool();
    options.sequenceWarnOnModifications = json.value("sequenceWarnOnModifications", true).toBool();
    options.helmIncludePolymerSection = json.value("helmIncludePolymerSection", true).toBool();
    options.helmIncludeAnnotationSection = json.value("helmIncludeAnnotationSection", true).toBool();
    options.includeChainNames = json.value("includeChainNames", true).toBool();
    options.includeResidueNumbers = json.value("includeResidueNumbers", false).toBool();
    options.includeTerminalGroups = json.value("includeTerminalGroups", true).toBool();
    options.forceSimplification = json.value("forceSimplification", false).toBool();
    return options;
}

// ========== ExportDiagnostic Implementation ==========

bool ExportDiagnostic::isError() const {
    return severity == "Error";
}

bool ExportDiagnostic::isWarning() const {
    return severity == "Warning";
}

QString ExportDiagnostic::formattedMessage() const {
    if (chainId >= 0 && residueId >= 0) {
        return QString("[%1] %2: %3 - %4").arg(category, severity, message, feature);
    } else if (chainId >= 0) {
        return QString("[%1] %2: %3").arg(category, severity, message);
    }
    return QString("[%1] %2: %3").arg(category, severity, message);
}

// ========== ExportValidation Implementation ==========

bool ExportValidation::hasErrors() const {
    for (const ExportDiagnostic& diag : diagnostics) {
        if (diag.isError()) {
            return true;
        }
    }
    return false;
}

bool ExportValidation::hasWarnings() const {
    for (const ExportDiagnostic& diag : diagnostics) {
        if (diag.isWarning()) {
            return true;
        }
    }
    return false;
}

bool ExportValidation::hasBlockers() const {
    return hasErrors();
}

QList<QString> ExportValidation::errorMessages() const {
    QList<QString> errors;
    for (const ExportDiagnostic& diag : diagnostics) {
        if (diag.isError()) {
            errors.append(diag.message);
        }
    }
    return errors;
}

QList<QString> ExportValidation::warningMessages() const {
    QList<QString> warnings;
    for (const ExportDiagnostic& diag : diagnostics) {
        if (diag.isWarning()) {
            warnings.append(diag.message);
        }
    }
    return warnings;
}

void ExportValidation::merge(const ExportValidation& other) {
    if (!other.isValid) {
        isValid = false;
    }
    diagnostics.append(other.diagnostics);
}

// ========== BiopolymerExportSession Implementation ==========

BiopolymerExportSession::BiopolymerExportSession(BiopolymerExportSnapshot snapshot)
    : m_snapshot(std::move(snapshot)) {
    if (m_snapshot.documentName.isEmpty()) {
        m_snapshot.documentName = QStringLiteral("Untitled");
    }
}

BiopolymerExportSession::BiopolymerExportSession(const BiopolymerState& state,
                                                 const BiopolymerWorkspace& workspace)
    : m_snapshot(BiopolymerExportSnapshot::capture(state, -1, 0, QStringLiteral("Untitled"))) {
    Q_UNUSED(workspace);
}

BiopolymerExportSession::BiopolymerExportSession(const BiopolymerState& state,
                                                 const BiopolymerWorkspace* workspace)
    : m_snapshot(BiopolymerExportSnapshot::capture(state, -1, 0, QStringLiteral("Untitled"))) {
    Q_UNUSED(workspace);
}

void BiopolymerExportSession::initialize(int documentId, quint64 documentRevision, 
                                        const QString& documentName) {
    m_snapshot.documentId = documentId;
    m_snapshot.documentRevision = documentRevision;
    m_snapshot.documentName = documentName.isEmpty() ? QStringLiteral("Untitled") : documentName;
}

// ========== Capability Assessment ==========

ExportCapability BiopolymerExportSession::assessCapability(ExportFormat format) const {
    const BiopolymerState& bio = m_snapshot.bioState;
    ExportCapability capability;
    capability.format = format;
    capability.documentId = m_snapshot.documentId;
    capability.documentRevision = m_snapshot.documentRevision;
    capability.documentName = m_snapshot.documentName;
    
    // Basic state assessment
    capability.chainCount = bio.chainIds().size();
    capability.totalResidueCount = bio.allResidueIds().size();
    capability.hasValidMappings = bio.hasValidMappings();
    capability.hasInvalidMappings = bio.hasInvalidMappings() || (capability.chainCount > 0 && !bio.isFullyValid());
    capability.hasUnsupportedModifications = bio.hasUnsupportedModifications() || !bio.modifications().isEmpty();
    capability.hasUnsupportedConnections = bio.hasUnsupportedConnections() ||
        ExtendedConnectionManager(const_cast<BiopolymerState&>(bio)).extendedConnectionCount() > 0;
    capability.hasMultipleChains = capability.chainCount > 1;
    capability.hasTerminalGroups = bio.hasTerminalGroups();
    capability.hasBranchedTopology = bio.hasBranchedTopology();
    
    // Collect polymer types
    bool has5Phos = false;
    bool has3Phos = false;
    for (int chainId : bio.chainIds()) {
        const BiopolymerChain* chain = bio.chain(chainId);
        if (chain) {
            capability.polymerTypes.insert(chain->polymerType);
            if (chain->polymerType == PolymerType::DNA || chain->polymerType == PolymerType::RNA) {
                if (has5PrimePhos(*chain)) has5Phos = true;
                if (has3PrimePhos(*chain)) has3Phos = true;
            }
        }
    }

    if (capability.chainCount == 0 || capability.totalResidueCount == 0) {
        capability.blockedReasons.append(QStringLiteral("No biopolymer chains or residues to export"));
    }
    if (capability.hasInvalidMappings) {
        capability.blockedReasons.append(QStringLiteral("Invalid residue-to-atom mappings"));
    }
    for (const QString& reason : collectM6Blockers(bio)) {
        if (!capability.blockedReasons.contains(reason)) {
            capability.blockedReasons.append(reason);
        }
    }

    auto finalizeStatus = [](ExportCapability& cap) {
        if (!cap.blockedReasons.isEmpty()) {
            cap.isSupported = false;
            cap.statusMessage = QStringLiteral("Unsupported");
        } else if (cap.requiresExplicitConversion) {
            cap.isSupported = true;
            cap.statusMessage = QStringLiteral("ConversionRequired");
        } else {
            cap.isSupported = true;
            cap.statusMessage = QStringLiteral("Success");
        }
    };
    
    // Check format-specific support
    switch (format) {
        case ExportFormat::Sequence: {
            if (capability.hasMultipleChains) {
                capability.blockedReasons.append(QStringLiteral("Multiple chains - plain sequence only supports single chain"));
            }
            if (has5Phos) {
                capability.requiresExplicitConversion = true;
                capability.omittedFeatures.append(QStringLiteral("5'-PO4 terminal phosphate"));
            }
            if (has3Phos) {
                capability.requiresExplicitConversion = true;
                capability.omittedFeatures.append(QStringLiteral("3'-PO4 terminal phosphate"));
            }
            finalizeStatus(capability);
            break;
        }
        
        case ExportFormat::Fasta: {
            if (has5Phos) {
                capability.requiresExplicitConversion = true;
                capability.omittedFeatures.append(QStringLiteral("5'-PO4 terminal phosphate"));
            }
            if (has3Phos) {
                capability.requiresExplicitConversion = true;
                capability.omittedFeatures.append(QStringLiteral("3'-PO4 terminal phosphate"));
            }
            finalizeStatus(capability);
            break;
        }
        
        case ExportFormat::Helm: {
            finalizeStatus(capability);
            break;
        }
        
        case ExportFormat::Idt: {
            if (capability.hasMultipleChains) {
                capability.blockedReasons.append(QStringLiteral("Multiple chains - IDT format only supports a single chain"));
            }
            bool hasOnlyNucleotides = !capability.polymerTypes.isEmpty();
            for (PolymerType type : capability.polymerTypes) {
                if (type != PolymerType::DNA && type != PolymerType::RNA) {
                    hasOnlyNucleotides = false;
                    break;
                }
            }
            if (!hasOnlyNucleotides && capability.chainCount > 0) {
                capability.blockedReasons.append(QStringLiteral("IDT format only supports DNA/RNA"));
            }
            finalizeStatus(capability);
            break;
        }
        
        case ExportFormat::AxoLabs: {
            if (capability.hasMultipleChains) {
                capability.blockedReasons.append(QStringLiteral("Multiple chains - AxoLabs format only supports a single chain"));
            }
            bool hasOnlyNucleotides = !capability.polymerTypes.isEmpty();
            for (PolymerType type : capability.polymerTypes) {
                if (type != PolymerType::DNA && type != PolymerType::RNA) {
                    hasOnlyNucleotides = false;
                    break;
                }
            }
            if (!hasOnlyNucleotides && capability.chainCount > 0) {
                capability.blockedReasons.append(QStringLiteral("AxoLabs format only supports DNA/RNA"));
            }
            finalizeStatus(capability);
            break;
        }
        
        case ExportFormat::Unknown: {
            capability.isSupported = false;
            capability.statusMessage = QStringLiteral("Unsupported");
            capability.blockedReasons.append(QStringLiteral("Unknown export format"));
            break;
        }
    }
    
    return capability;
}

QMap<ExportFormat, ExportCapability> BiopolymerExportSession::assessAllCapabilities() const {
    QMap<ExportFormat, ExportCapability> capabilities;
    for (ExportFormat format : allExportFormats()) {
        capabilities[format] = assessCapability(format);
    }
    return capabilities;
}

QList<ExportFormat> BiopolymerExportSession::supportedFormats() const {
    QList<ExportFormat> formats;
    for (ExportFormat format : allExportFormats()) {
        if (isFormatSupported(format)) {
            formats.append(format);
        }
    }
    return formats;
}

bool BiopolymerExportSession::isFormatSupported(ExportFormat format) const {
    ExportCapability capability = assessCapability(format);
    return capability.isSupported;
}

// ========== Validation ==========

ExportValidation BiopolymerExportSession::validateForExport(ExportFormat format) const {
    ExportValidation validation;
    validation.format = format;
    validation.isValid = true;
    
    // Check mappings
    if (m_snapshot.bioState.hasInvalidMappings()) {
        validation.isValid = false;
        validation.diagnostics.append({
            "Mapping", "Error", 
            "Document contains invalid residue-to-atom mappings",
            -1, -1, "mapping"
        });
    }
    
    // Check chain count for single-chain formats
    if ((format == ExportFormat::Sequence || format == ExportFormat::Idt || format == ExportFormat::AxoLabs) &&
        m_snapshot.bioState.chainIds().size() > 1) {
        validation.isValid = false;
        validation.diagnostics.append({
            "Format", "Error",
            QString("%1 format only supports single chain, document has %2 chains")
                .arg(formatDisplayName(format)).arg(m_snapshot.bioState.chainIds().size()),
            -1, -1, "chainCount"
        });
    }
    
    // Check for unsupported modifications
    if (m_snapshot.bioState.hasUnsupportedModifications()) {
        validation.diagnostics.append({
            "Chemistry", "Warning",
            "Document contains unsupported modifications",
            -1, -1, "modifications"
        });
    }
    
    // Check for unsupported connections
    if (m_snapshot.bioState.hasUnsupportedConnections()) {
        validation.diagnostics.append({
            "Topology", "Warning",
            "Document contains unsupported connections",
            -1, -1, "connections"
        });
    }
    
    // Check for terminal groups (may be a warning for some formats)
    if (m_snapshot.bioState.hasTerminalGroups()) {
        validation.diagnostics.append({
            "Chemistry", "Info",
            "Document contains terminal groups",
            -1, -1, "terminalGroups"
        });
    }
    
    // Format-specific validation
    if (format == ExportFormat::Idt || format == ExportFormat::AxoLabs) {
        for (int chainId : m_snapshot.bioState.chainIds()) {
            const BiopolymerChain* chain = m_snapshot.bioState.chain(chainId);
            if (chain && chain->polymerType != PolymerType::DNA &&
                chain->polymerType != PolymerType::RNA) {
                validation.isValid = false;
                validation.diagnostics.append({
                    "Format", "Error",
                    QString("%1 format only supports DNA/RNA, chain %2 is %3")
                        .arg(formatDisplayName(format))
                        .arg(chainId)
                        .arg(BiopolymerState::polymerTypeToString(chain->polymerType)),
                    chainId, -1, "polymerType"
                });
            }
        }
    }

    // Align validation with execution capability policy (including M6/terminal blockers)
    const ExportCapability cap = assessCapability(format);
    if (!cap.isSupported) {
        validation.isValid = false;
        for (const QString& reason : cap.blockedReasons) {
            bool alreadyPresent = false;
            for (const ExportDiagnostic& d : validation.diagnostics) {
                if (d.severity == QLatin1String("Error") && d.message == reason) {
                    alreadyPresent = true;
                    break;
                }
            }
            if (!alreadyPresent) {
                validation.diagnostics.append({
                    "Capability", "Error", reason, -1, -1, "capability"
                });
            }
        }
    }
    if (cap.requiresExplicitConversion) {
        for (const QString& feat : cap.omittedFeatures) {
            validation.diagnostics.append({
                "Conversion", "Warning",
                QStringLiteral("Export requires explicit conversion (omits %1)").arg(feat),
                -1, -1, "conversion"
            });
        }
    }
    
    return validation;
}

bool BiopolymerExportSession::validateAllMappings() const {
    return m_snapshot.bioState.hasValidMappings() && !m_snapshot.bioState.hasInvalidMappings();
}

bool BiopolymerExportSession::validateNoUnsupportedModifications() const {
    return !m_snapshot.bioState.hasUnsupportedModifications();
}

bool BiopolymerExportSession::validateChainCount(ExportFormat format) const {
    if (format == ExportFormat::Sequence || format == ExportFormat::Idt || format == ExportFormat::AxoLabs) {
        return m_snapshot.bioState.chainIds().size() <= 1;
    }
    return true;
}

// ========== Export Generation ==========

ExportResult BiopolymerExportSession::generateExport(ExportFormat format, 
                                                   const ExportOptions& options) const {
    ExportResult result;
    result.format = format;
    result.documentId = m_snapshot.documentId;
    result.documentRevision = m_snapshot.documentRevision;
    result.chainCount = m_snapshot.bioState.chainIds().size();
    result.residueCount = m_snapshot.bioState.allResidueIds().size();
    result.mappingsValid = validateAllMappings();

    const ExportCapability cap = assessCapability(format);
    if (!cap.isSupported) {
        result.success = false;
        result.errorMessage = cap.blockedReasons.join(QStringLiteral("; "));
        result.validationIssues = cap.blockedReasons;
        m_lastResult = result;
        return result;
    }
    if (cap.requiresExplicitConversion && !options.forceSimplification) {
        result.success = false;
        result.errorMessage = QStringLiteral("Lossy simplification requires explicit confirmation");
        result.validationIssues = cap.omittedFeatures;
        m_lastResult = result;
        return result;
    }
    
    switch (format) {
        case ExportFormat::Sequence:
            result = generateSequenceExport(options);
            break;
        case ExportFormat::Fasta:
            result = generateFastaExport(options);
            break;
        case ExportFormat::Helm:
            result = generateHelmExport(options);
            break;
        case ExportFormat::Idt:
            result = generateIdtExport(options);
            break;
        case ExportFormat::AxoLabs:
            result = generateAxoLabsExport(options);
            break;
        case ExportFormat::Unknown:
            result.success = false;
            result.errorMessage = "Unknown export format";
            break;
    }
    
    m_lastResult = result;
    return result;
}

ExportResult BiopolymerExportSession::generateSequenceExport(const ExportOptions& options) const {
    ExportResult result;
    result.format = ExportFormat::Sequence;
    result.documentId = m_snapshot.documentId;
    result.documentRevision = m_snapshot.documentRevision;

    const ExportCapability cap = assessCapability(ExportFormat::Sequence);
    if (!cap.isSupported) {
        result.success = false;
        result.errorMessage = cap.blockedReasons.join(QStringLiteral("; "));
        result.validationIssues = cap.blockedReasons;
        return result;
    }
    if (cap.requiresExplicitConversion && !options.forceSimplification) {
        result.success = false;
        result.errorMessage = QStringLiteral("Lossy simplification requires explicit confirmation");
        result.validationIssues = cap.omittedFeatures;
        return result;
    }
    
    int chainId = m_snapshot.bioState.chainIds().first();
    QString sequence = buildSequenceString(chainId, options.includeResidueNumbers);
    result.success = true;
    result.mappingsValid = true;
    result.outputText = sequence;
    result.residueCount = m_snapshot.bioState.chainResidueCount(chainId);
    result.chainCount = 1;
    if (!cap.omittedFeatures.isEmpty()) {
        result.warnings.append(QStringLiteral("Omitted for plain sequence: %1").arg(cap.omittedFeatures.join(QStringLiteral(", "))));
    }
    return result;
}

ExportResult BiopolymerExportSession::generateFastaExport(const ExportOptions& options) const {
    ExportResult result;
    result.format = ExportFormat::Fasta;
    result.documentId = m_snapshot.documentId;
    result.documentRevision = m_snapshot.documentRevision;

    const ExportCapability cap = assessCapability(ExportFormat::Fasta);
    if (!cap.isSupported) {
        result.success = false;
        result.errorMessage = cap.blockedReasons.join(QStringLiteral("; "));
        result.validationIssues = cap.blockedReasons;
        return result;
    }
    if (cap.requiresExplicitConversion && !options.forceSimplification) {
        result.success = false;
        result.errorMessage = QStringLiteral("Lossy simplification requires explicit confirmation");
        result.validationIssues = cap.omittedFeatures;
        return result;
    }
    
    // Build FASTA for all chains
    QString fastaTitle = options.fastaTitle;
    if (fastaTitle.isEmpty()) {
        fastaTitle = m_snapshot.documentName;
    }
    
    result.outputText = buildFastaForAllChains(fastaTitle, options.fastaLineWrap);
    result.success = true;
    result.mappingsValid = true;
    result.residueCount = m_snapshot.bioState.allResidueIds().size();
    result.chainCount = m_snapshot.bioState.chainIds().size();
    if (!cap.omittedFeatures.isEmpty()) {
        result.warnings.append(QStringLiteral("Omitted for FASTA: %1").arg(cap.omittedFeatures.join(QStringLiteral(", "))));
    }
    return result;
}

ExportResult BiopolymerExportSession::generateHelmExport(const ExportOptions& options) const {
    Q_UNUSED(options);
    ExportResult result;
    result.format = ExportFormat::Helm;
    result.documentId = m_snapshot.documentId;
    result.documentRevision = m_snapshot.documentRevision;

    const ExportCapability cap = assessCapability(ExportFormat::Helm);
    if (!cap.isSupported) {
        result.success = false;
        result.errorMessage = cap.blockedReasons.join(QStringLiteral("; "));
        result.validationIssues = cap.blockedReasons;
        return result;
    }
    
    result.outputText = buildHelmNotation();
    result.success = !result.outputText.isEmpty();
    result.mappingsValid = true;
    result.residueCount = m_snapshot.bioState.allResidueIds().size();
    result.chainCount = m_snapshot.bioState.chainIds().size();
    return result;
}

ExportResult BiopolymerExportSession::generateIdtExport(const ExportOptions& options) const {
    Q_UNUSED(options);
    ExportResult result;
    result.format = ExportFormat::Idt;
    result.documentId = m_snapshot.documentId;
    result.documentRevision = m_snapshot.documentRevision;

    const ExportCapability cap = assessCapability(ExportFormat::Idt);
    if (!cap.isSupported) {
        result.success = false;
        result.errorMessage = cap.blockedReasons.join(QStringLiteral("; "));
        result.validationIssues = cap.blockedReasons;
        return result;
    }
    
    result.outputText = buildIdtSequence();
    result.success = !result.outputText.isEmpty();
    result.mappingsValid = true;
    result.residueCount = m_snapshot.bioState.allResidueIds().size();
    result.chainCount = m_snapshot.bioState.chainIds().size();
    return result;
}

ExportResult BiopolymerExportSession::generateAxoLabsExport(const ExportOptions& options) const {
    Q_UNUSED(options);
    ExportResult result;
    result.format = ExportFormat::AxoLabs;
    result.documentId = m_snapshot.documentId;
    result.documentRevision = m_snapshot.documentRevision;

    const ExportCapability cap = assessCapability(ExportFormat::AxoLabs);
    if (!cap.isSupported) {
        result.success = false;
        result.errorMessage = cap.blockedReasons.join(QStringLiteral("; "));
        result.validationIssues = cap.blockedReasons;
        return result;
    }
    
    result.outputText = buildAxoLabsFormat();
    result.success = !result.outputText.isEmpty();
    result.mappingsValid = true;
    result.residueCount = m_snapshot.bioState.allResidueIds().size();
    result.chainCount = m_snapshot.bioState.chainIds().size();
    return result;
}

// ========== Format-Specific Builders ==========

QString BiopolymerExportSession::buildSequenceString(int chainId, bool includeNumbers) const {
    const BiopolymerChain* chain = m_snapshot.bioState.chain(chainId);
    if (!chain) return "";
    
    QStringList symbols;
    for (int residueId : chain->residueIds) {
        const BiopolymerResidue* residue = m_snapshot.bioState.residue(residueId);
        if (residue) {
            QString symbol = residue->identity.symbol;
            if (includeNumbers) {
                symbol += QString("%1").arg(residue->sequencePosition);
            }
            symbols.append(symbol);
        }
    }
    
    return symbols.join("");
}

QMap<int, QString> BiopolymerExportSession::buildAllSequenceStrings(bool includeNumbers) const {
    QMap<int, QString> sequences;
    for (int chainId : m_snapshot.bioState.chainIds()) {
        sequences[chainId] = buildSequenceString(chainId, includeNumbers);
    }
    return sequences;
}

QString BiopolymerExportSession::buildFastaRecord(int chainId, const QString& title, int lineWrap) const {
    const BiopolymerChain* chain = m_snapshot.bioState.chain(chainId);
    if (!chain) return "";
    
    QString sequence = buildSequenceString(chainId, false);
    QString chainName = chain->name;
    
    // Build header
    QString header = ">";
    if (!title.isEmpty()) {
        header += title;
        if (!chainName.isEmpty() && title != chainName) {
            header += QString(" | Chain: %1").arg(chainName);
        }
    } else if (!chainName.isEmpty()) {
        header += chainName;
    } else {
        header += QString("Chain_%1").arg(chainId);
    }
    
    // Wrap sequence
    QStringList lines;
    lines.append(header);
    const int step = lineWrap > 0 ? lineWrap : 80;

    for (int i = 0; i < sequence.size(); i += step) {
        int end = qMin(i + step, static_cast<int>(sequence.size()));
        lines.append(sequence.mid(i, end - i));
    }
    
    return lines.join("\n");
}

QString BiopolymerExportSession::buildFastaForAllChains(const QString& baseTitle, int lineWrap) const {
    QStringList records;
    for (int chainId : m_snapshot.bioState.chainIds()) {
        if (m_snapshot.bioState.chain(chainId)) {
            records.append(buildFastaRecord(chainId, baseTitle, lineWrap));
        }
    }
    return records.join("\n");
}

QString BiopolymerExportSession::buildHelmNotation() const {
    const BiopolymerState& bio = m_snapshot.bioState;
    QStringList polymerSections;
    QHash<int, QString> helmPolymerIds;
    int peptideIdx = 1;
    int rnaIdx = 1;
    int chemIdx = 1;

    for (int chainId : bio.chainIds()) {
        const BiopolymerChain* chain = bio.chain(chainId);
        if (!chain) continue;

        QString helmId;
        if (chain->polymerType == PolymerType::Peptide) {
            helmId = QStringLiteral("PEPTIDE%1").arg(peptideIdx++);
        } else if (chain->polymerType == PolymerType::DNA || chain->polymerType == PolymerType::RNA) {
            helmId = QStringLiteral("RNA%1").arg(rnaIdx++);
        } else {
            helmId = QStringLiteral("CHEM%1").arg(chemIdx++);
        }
        helmPolymerIds.insert(chainId, helmId);

        QStringList residueSymbols;
        if (chain->polymerType == PolymerType::DNA || chain->polymerType == PolymerType::RNA) {
            if (has5PrimePhos(*chain)) {
                residueSymbols.append(QStringLiteral("P"));
            }
            const QString sugar = (chain->polymerType == PolymerType::DNA)
                ? QStringLiteral("[dR]")
                : QStringLiteral("R");
            const bool trailing3P = has3PrimePhos(*chain);
            const qsizetype count = chain->residueIds.size();
            for (qsizetype i = 0; i < count; ++i) {
                const BiopolymerResidue* residue = bio.residue(chain->residueIds[i]);
                if (!residue) continue;
                const QString base = residue->identity.symbol.isEmpty()
                    ? residue->identity.alias.toUpper()
                    : residue->identity.symbol.toUpper();
                const bool needP = (i < count - 1) || trailing3P;
                residueSymbols.append(needP
                    ? QStringLiteral("%1(%2)P").arg(sugar, base)
                    : QStringLiteral("%1(%2)").arg(sugar, base));
            }
        } else {
            for (int residueId : chain->residueIds) {
                const BiopolymerResidue* residue = bio.residue(residueId);
                if (!residue) continue;
                QString sym = residue->identity.symbol.isEmpty() ? residue->identity.alias : residue->identity.symbol;
                if (sym.size() > 1 && !sym.startsWith('[')) {
                    sym = QStringLiteral("[%1]").arg(sym);
                }
                residueSymbols.append(sym);
            }
        }

        if (!residueSymbols.isEmpty()) {
            polymerSections.append(QStringLiteral("%1{%2}").arg(helmId, residueSymbols.join('.')));
        }
    }

    if (polymerSections.isEmpty()) {
        return QString();
    }

    QStringList connectionSections;
    for (const BiopolymerConnection& conn : bio.allConnections()) {
        const QString connType = conn.type.trimmed().toLower();
        if (connType == QLatin1String("peptide") || connType == QLatin1String("phosphodiester")) {
            continue;
        }
        const BiopolymerResidue* fromResidue = bio.residue(conn.fromResidueId);
        const BiopolymerResidue* toResidue = bio.residue(conn.toResidueId);
        if (!fromResidue || !toResidue) continue;
        const QString fromHelmId = helmPolymerIds.value(fromResidue->chainId);
        const QString toHelmId = helmPolymerIds.value(toResidue->chainId);
        if (fromHelmId.isEmpty() || toHelmId.isEmpty()) continue;

        connectionSections.append(QStringLiteral("%1,%2,%3:R3-%4:R3")
            .arg(fromHelmId, toHelmId)
            .arg(fromResidue->sequencePosition)
            .arg(toResidue->sequencePosition));
    }

    return QStringLiteral("%1$%2$$$V2.0")
        .arg(polymerSections.join('|'), connectionSections.join('|'));
}

QString BiopolymerExportSession::buildIdtSequence() const {
    const BiopolymerState& bio = m_snapshot.bioState;
    if (bio.chainIds().isEmpty()) return QString();

    const BiopolymerChain* chain = bio.chain(bio.chainIds().first());
    if (!chain) return QString();

    QString out;
    if (has5PrimePhos(*chain)) out += QStringLiteral("/5Phos/");
    for (int residueId : chain->residueIds) {
        const BiopolymerResidue* residue = bio.residue(residueId);
        if (!residue) continue;
        const QString sym = residue->identity.symbol.toUpper();
        if (chain->polymerType == PolymerType::RNA) {
            out += QLatin1Char('r') + sym;
        } else {
            out += sym;
        }
    }
    if (has3PrimePhos(*chain)) out += QStringLiteral("/3Phos/");
    return out;
}

QString BiopolymerExportSession::buildAxoLabsFormat() const {
    const BiopolymerState& bio = m_snapshot.bioState;
    if (bio.chainIds().isEmpty()) return QString();

    const BiopolymerChain* chain = bio.chain(bio.chainIds().first());
    if (!chain) return QString();

    QString out = QStringLiteral("5'-");
    if (has5PrimePhos(*chain)) out += QLatin1Char('p');
    for (int residueId : chain->residueIds) {
        const BiopolymerResidue* residue = bio.residue(residueId);
        if (!residue) continue;
        const QString sym = residue->identity.symbol.toUpper();
        if (chain->polymerType == PolymerType::DNA) {
            out += QLatin1Char('d') + sym;
        } else {
            out += sym;
        }
    }
    if (has3PrimePhos(*chain)) out += QLatin1Char('p');
    out += QStringLiteral("-3'");
    return out;
}

// ========== Utility Methods ==========

int BiopolymerExportSession::documentId() const {
    return m_snapshot.documentId;
}

quint64 BiopolymerExportSession::documentRevision() const {
    return m_snapshot.documentRevision;
}

QString BiopolymerExportSession::documentName() const {
    return m_snapshot.documentName;
}

const BiopolymerState& BiopolymerExportSession::state() const {
    return m_snapshot.bioState;
}

const BiopolymerWorkspace* BiopolymerExportSession::workspacePtr() const {
    return nullptr;
}

bool BiopolymerExportSession::hasWorkspace() const {
    return false;
}

int BiopolymerExportSession::chainCount() const {
    return m_snapshot.bioState.chainIds().size();
}

int BiopolymerExportSession::totalResidueCount() const {
    return m_snapshot.bioState.allResidueIds().size();
}

QList<PolymerType> BiopolymerExportSession::polymerTypes() const {
    QList<PolymerType> types;
    for (int chainId : m_snapshot.bioState.chainIds()) {
        const BiopolymerChain* chain = m_snapshot.bioState.chain(chainId);
        if (chain) {
            if (!types.contains(chain->polymerType)) {
                types.append(chain->polymerType);
            }
        }
    }
    return types;
}

bool BiopolymerExportSession::hasValidMappings() const {
    return m_snapshot.bioState.hasValidMappings();
}

bool BiopolymerExportSession::hasInvalidMappings() const {
    return m_snapshot.bioState.hasInvalidMappings();
}

bool BiopolymerExportSession::hasMultipleChains() const {
    return m_snapshot.bioState.chainIds().size() > 1;
}

bool BiopolymerExportSession::supportsPolymerType(PolymerType type) const {
    return type == PolymerType::Peptide || 
           type == PolymerType::DNA || 
           type == PolymerType::RNA ||
           type == PolymerType::Unknown;
}

bool BiopolymerExportSession::allResiduesStandard(int chainId) const {
    const BiopolymerChain* chain = m_snapshot.bioState.chain(chainId);
    if (!chain) return false;
    
    for (int residueId : chain->residueIds) {
        const BiopolymerResidue* residue = m_snapshot.bioState.residue(residueId);
        if (residue && (residue->identity.symbol.isEmpty() || residue->identity.ambiguous)) {
            return false;
        }
    }
    return true;
}

QList<QString> BiopolymerExportSession::unsupportedModifications() const {
    QList<QString> modifications;
    
    for (int residueId : m_snapshot.bioState.allResidueIds()) {
        const BiopolymerResidue* residue = m_snapshot.bioState.residue(residueId);
        if (residue) {
            QList<BiopolymerModification> mods = m_snapshot.bioState.modificationsForResidue(residueId);
            for (const BiopolymerModification& mod : mods) {
                // Since BiopolymerModification doesn't have isSupported, report all
                modifications.append(QString("%1 at position %2")
                    .arg(mod.name).arg(residue->sequencePosition));
            }
        }
    }
    
    return modifications;
}

QList<QString> BiopolymerExportSession::unsupportedConnections() const {
    QList<QString> connections;
    
    for (const BiopolymerConnection& conn : m_snapshot.bioState.allConnections()) {
        // For now, check if connection type is unsupported
        // BiopolymerConnection has no isSupported field, so we check the type
        const BiopolymerResidue* fromResidue = m_snapshot.bioState.residue(conn.fromResidueId);
        const BiopolymerResidue* toResidue = m_snapshot.bioState.residue(conn.toResidueId);
        
        if (fromResidue && toResidue) {
            // Check if this is an unsupported connection type
            // For now, consider non-standard bond types as unsupported
            if (conn.type != "peptide" && conn.type != "phosphodiester" && conn.type != "disulfide") {
                connections.append(QString("Connection from %1:%2 to %3:%4 (type: %5)")
                    .arg(fromResidue->chainId).arg(conn.fromResidueId)
                    .arg(toResidue->chainId).arg(conn.toResidueId)
                    .arg(conn.type));
            }
        }
    }
    
    return connections;
}

void BiopolymerExportSession::reset() {
    m_lastResult = ExportResult();
}

void BiopolymerExportSession::clearDrafts() {
    // Clear any draft data
    reset();
}

ExportResult BiopolymerExportSession::lastResult() const {
    return m_lastResult;
}

// ========== Static Helpers ==========

bool BiopolymerExportSession::formatSupportsPolymerType(ExportFormat format, PolymerType polymerType) {
    switch (format) {
        case ExportFormat::Sequence:
        case ExportFormat::Fasta:
            return polymerType == PolymerType::Peptide || 
                   polymerType == PolymerType::DNA || 
                   polymerType == PolymerType::RNA;
        case ExportFormat::Helm:
            return true;  // HELM supports all polymer types
        case ExportFormat::Idt:
            return polymerType == PolymerType::DNA || polymerType == PolymerType::RNA;
        case ExportFormat::AxoLabs:
            return polymerType == PolymerType::DNA || polymerType == PolymerType::RNA;
        case ExportFormat::Unknown:
            return false;
    }
    return false;
}

QString BiopolymerExportSession::formatFileExtension(ExportFormat format) {
    switch (format) {
        case ExportFormat::Sequence: return "seq";
        case ExportFormat::Fasta: return "fasta";
        case ExportFormat::Helm: return "helm";
        case ExportFormat::Idt: return "txt";
        case ExportFormat::AxoLabs: return "txt";
        case ExportFormat::Unknown: return "txt";
    }
    return "txt";
}

QString BiopolymerExportSession::formatMimeType(ExportFormat format) {
    switch (format) {
        case ExportFormat::Sequence: return "text/plain";
        case ExportFormat::Fasta: return "text/plain";
        case ExportFormat::Helm: return "chemical/x-helm";
        case ExportFormat::Idt: return "text/plain";
        case ExportFormat::AxoLabs: return "text/plain";
        case ExportFormat::Unknown: return "text/plain";
    }
    return "text/plain";
}

QString BiopolymerExportSession::formatDisplayName(ExportFormat format) {
    switch (format) {
        case ExportFormat::Sequence: return "Sequence";
        case ExportFormat::Fasta: return "FASTA";
        case ExportFormat::Helm: return "HELM";
        case ExportFormat::Idt: return "IDT";
        case ExportFormat::AxoLabs: return "AxoLabs";
        case ExportFormat::Unknown: return "Unknown";
    }
    return "Unknown";
}

QString BiopolymerExportSession::formatDescription(ExportFormat format) {
    switch (format) {
        case ExportFormat::Sequence:
            return "Plain sequence text (single chain only)";
        case ExportFormat::Fasta:
            return "FASTA format (supports multiple chains)";
        case ExportFormat::Helm:
            return "HELM notation (Hierarchical Editing Language for Macromolecules)";
        case ExportFormat::Idt:
            return "IDT format (Integrated DNA Technologies)";
        case ExportFormat::AxoLabs:
            return "AxoLabs format";
        case ExportFormat::Unknown:
            return "Unknown format";
    }
    return "Unknown format";
}

bool BiopolymerExportSession::formatIsTextBased(ExportFormat format) {
    return true;  // All current formats are text-based
}

ExportOptions BiopolymerExportSession::defaultOptions(ExportFormat format) {
    ExportOptions options;
    options.format = format;
    
    switch (format) {
        case ExportFormat::Sequence:
            options.sequenceSingleChainOnly = true;
            options.sequenceWarnOnModifications = true;
            break;
        case ExportFormat::Fasta:
            options.fastaTitle = "Biopolymer";
            options.fastaIncludeDescription = true;
            options.fastaLineWrap = 60;
            break;
        case ExportFormat::Helm:
            options.helmIncludePolymerSection = true;
            options.helmIncludeAnnotationSection = true;
            break;
        case ExportFormat::Idt:
        case ExportFormat::AxoLabs:
            break;
        case ExportFormat::Unknown:
            break;
    }
    
    return options;
}
