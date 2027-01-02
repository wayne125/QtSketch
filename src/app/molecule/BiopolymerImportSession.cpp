// src/app/molecule/BiopolymerImportSession.cpp
#include "BiopolymerImportSession.h"
#include "IndigoMonomerAdapter.h"
#include <QRegularExpression>
#include <QTextStream>
#include <algorithm>

namespace {

QString chainNameForIndex(int index) {
    QString name;
    int n = std::max(0, index);
    do {
        name.prepend(QLatin1Char('A' + (n % 26)));
        n = (n / 26) - 1;
    } while (n >= 0);
    return name;
}

bool isPureRnaAlphabet(const QString& seq, bool& sawU) {
    sawU = false;
    bool sawAny = false;
    for (QChar ch : seq) {
        const QChar u = ch.toUpper();
        if (u.isSpace() || u == QLatin1Char('-') || u == QLatin1Char('_')) continue;
        sawAny = true;
        if (u == QLatin1Char('U')) sawU = true;
        if (u != QLatin1Char('A') && u != QLatin1Char('C') && u != QLatin1Char('G') &&
            u != QLatin1Char('U') && u != QLatin1Char('N')) {
            return false;
        }
    }
    return sawAny;
}

bool isPureDnaAlphabet(const QString& seq) {
    bool sawAny = false;
    for (QChar ch : seq) {
        const QChar u = ch.toUpper();
        if (u.isSpace() || u == QLatin1Char('-') || u == QLatin1Char('_')) continue;
        sawAny = true;
        if (u != QLatin1Char('A') && u != QLatin1Char('C') && u != QLatin1Char('G') &&
            u != QLatin1Char('T') && u != QLatin1Char('N')) {
            return false;
        }
    }
    return sawAny;
}

PolymerType inferChainPolymerType(const QString& seq, PolymerType defaultType) {
    bool sawU = false;
    const bool pureRna = isPureRnaAlphabet(seq, sawU);
    const bool pureDna = isPureDnaAlphabet(seq);
    if (defaultType == PolymerType::RNA && pureRna) return PolymerType::RNA;
    if (defaultType == PolymerType::DNA) {
        if (pureRna && sawU) return PolymerType::RNA;
        if (pureDna) return PolymerType::DNA;
    }
    if (pureRna && sawU) return PolymerType::RNA;
    if (defaultType == PolymerType::Unknown && pureDna) return PolymerType::DNA;
    return (defaultType == PolymerType::Unknown) ? PolymerType::Peptide : defaultType;
}

bool isValidMonomerForChainType(const QString& symbol, PolymerType polyType) {
    return BiopolymerImportSession::isValidMonomerForType(symbol, polyType);
}

QString normalizeHelmPeptideToken(const QString& rawToken) {
    QString t = rawToken.trimmed();
    if (t.startsWith(QLatin1Char('[')) && t.endsWith(QLatin1Char(']')) && t.size() > 2) {
        t = t.mid(1, t.size() - 2).trimmed();
    }
    static const IndigoMonomerAdapter adapter;
    const MonomerTemplate* tpl = adapter.templateForSymbol(t, PolymerType::Peptide);
    if (tpl && !tpl->ambiguous) return tpl->symbol;
    return QString();
}

void lineAndColAt(const QString& text, int offset, int& outLine, int& outCol) {
    int line = 1;
    int col = 1;
    const int limit = std::min(offset, static_cast<int>(text.size()));
    for (int i = 0; i < limit; ++i) {
        if (text[i] == QLatin1Char('\n')) {
            ++line;
            col = 1;
        } else if (text[i] != QLatin1Char('\r')) {
            ++col;
        }
    }
    outLine = line;
    outCol = col;
}

struct LineColCursor {
    const QString& text;
    int offset = 0;
    int line = 1;
    int col = 1;
    void at(int target, int& outLine, int& outCol) {
        const int limit = std::min(target, static_cast<int>(text.size()));
        if (limit < offset) {
            offset = 0;
            line = 1;
            col = 1;
        }
        for (; offset < limit; ++offset) {
            if (text[offset] == QLatin1Char('\n')) {
                ++line;
                col = 1;
            } else if (text[offset] != QLatin1Char('\r')) {
                ++col;
            }
        }
        outLine = line;
        outCol = col;
    }
};

bool isSequenceChunkValid(const QString& chunk) {
    bool sawSymbol = false;
    for (QChar c : chunk) {
        if (c.isSpace() || c == QLatin1Char('-') || c == QLatin1Char('_')) continue;
        sawSymbol = true;
        const QString sym(1, c.toUpper());
        if (!BiopolymerImportSession::isValidAminoAcid(sym) &&
            !BiopolymerImportSession::isValidNucleotide(sym) &&
            !BiopolymerImportSession::isAmbiguousSymbol(sym)) {
            return false;
        }
    }
    return sawSymbol;
}

} // namespace

// ========== SourceLocation Implementation ==========

QString SourceLocation::toString() const {
    QStringList parts;
    if (line >= 1) {
        parts << QString("line %1").arg(line);
        if (column >= 1) {
            parts << QString("col %1").arg(column);
        }
    }
    if (!recordId.isEmpty()) {
        parts << QString("record '%1'").arg(recordId);
    }
    if (recordIndex >= 0) {
        parts << QString("record #%1").arg(recordIndex);
    }
    return parts.join(", ");
}

// ========== ImportIssue Implementation ==========

QString ImportIssue::toString() const {
    QStringList parts;
    
    // Severity prefix
    switch (severity) {
        case ImportIssueSeverity::Error:
            parts << "ERROR";
            break;
        case ImportIssueSeverity::Warning:
            parts << "WARNING";
            break;
        case ImportIssueSeverity::Info:
            parts << "INFO";
            break;
    }
    
    // Code
    if (!code.isEmpty()) {
        parts << QString("[%1]").arg(code);
    }
    
    // Location
    if (location.isValid()) {
        parts << location.toString();
    }
    
    // Message
    parts << message;
    
    // Suggestion
    if (!suggestion.isEmpty()) {
        parts << QString("Suggestion: %1").arg(suggestion);
    }
    
    return parts.join(" ");
}

// ========== ParseResult Implementation ==========

bool ParseResult::canAttemptCommit() const {
    if (!success) {
        return false;
    }
    return !hasUnsupportedChemistry;
}

QList<ImportIssue> ParseResult::blockingIssues() const {
    QList<ImportIssue> blocking;
    for (const auto& issue : issues) {
        if (issue.blocksCommit()) {
            blocking.append(issue);
        }
    }
    return blocking;
}

QList<ImportIssue> ParseResult::warnings() const {
    QList<ImportIssue> result;
    for (const auto& issue : issues) {
        if (issue.severity == ImportIssueSeverity::Warning || 
            issue.severity == ImportIssueSeverity::Info) {
            result.append(issue);
        }
    }
    return result;
}

// ========== BiopolymerImportSession Implementation ==========

BiopolymerImportSession::BiopolymerImportSession() {
    // Initialize with default options
    m_options = ImportOptions();
}

BiopolymerImportSession::BiopolymerImportSession(const QString& sourceText, 
                                                   const ImportOptions& options)
    : m_sourceText(sourceText), m_options(options) {
    // Auto-detect format
    m_format = detectFormatInternal().format;
    
    // Parse the source
    parse();
}

BiopolymerImportSession::~BiopolymerImportSession() {
}

// ========== Source Management ==========

void BiopolymerImportSession::clearParseState() {
    m_isParsed = false;
    m_parseSuccess = false;
    m_parsedChains.clear();
    m_issues.clear();
    m_unsupportedFeatures.clear();
}

void BiopolymerImportSession::setSourceText(const QString& text) {
    const bool hadState = m_isParsed || !m_parsedChains.isEmpty() || !m_issues.isEmpty() || !m_unsupportedFeatures.isEmpty();
    if (m_sourceText != text || hadState) {
        m_sourceText = text;
        ++m_draftRevision;
    }
    clearParseState();

    // Auto-detect format
    if (!m_formatExplicit) {
        m_format = detectFormatInternal().format;
    }
}

QString BiopolymerImportSession::sourceText() const {
    return m_sourceText;
}

void BiopolymerImportSession::clearSource() {
    m_sourceText.clear();
    reset();
}

// ========== Format Detection ==========

FormatDetection BiopolymerImportSession::detectFormat() const {
    return detectFormatInternal();
}

ImportFormat BiopolymerImportSession::format() const {
    return m_format;
}

void BiopolymerImportSession::setFormat(ImportFormat format) {
    if (m_format != format || !m_formatExplicit) {
        clearParseState();
        ++m_draftRevision;
    }
    m_format = format;
    m_formatExplicit = true;
}

FormatDetection BiopolymerImportSession::detectFormatInternal() const {
    if (m_sourceText.isEmpty()) {
        return {ImportFormat::Unknown, 0.0, "Empty input"};
    }
    
    QString text = m_sourceText.trimmed();
    
    // Check for FASTA format (starts with '>')
    if (text.startsWith('>')) {
        return {ImportFormat::FASTA, 0.9, "Starts with FASTA header"};
    }
    
    // Check for FASTA multi-record (contains '>' in middle)
    int fastaCount = text.count('>');
    if (fastaCount > 1) {
        return {ImportFormat::FASTA, 0.85, QString("Contains %1 FASTA headers").arg(fastaCount)};
    }
    
    // Check for HELM (require explicit HELM notation syntax, not plain peptide prefixes like "DNAC")
    static const QRegularExpression kHelmDetect(
        QStringLiteral("^(?:PEPTIDE|RNA|DNA|CHEM)\\d*\\{"),
        QRegularExpression::CaseInsensitiveOption);
    if (text.contains(QStringLiteral("$$$$")) || kHelmDetect.match(text).hasMatch()) {
        return {ImportFormat::HELM, 0.8, "HELM notation pattern"};
    }
    
    // Check for IDT format (specific markers, not plain peptide substrings like "MIDT")
    if (text.contains(QStringLiteral("/5Phos/"), Qt::CaseInsensitive) ||
        text.contains(QStringLiteral("/3Phos/"), Qt::CaseInsensitive) ||
        text.contains(QStringLiteral("IDT:"), Qt::CaseInsensitive) ||
        text.contains(QStringLiteral("Scale:"), Qt::CaseInsensitive) ||
        text.contains(QStringLiteral("Purification:"), Qt::CaseInsensitive)) {
        return {ImportFormat::IDT, 0.75, "IDT format pattern"};
    }

    // Check for unphosphorylated IDT RNA r-prefixed strand (e.g. "rArC", "rArCrGrU")
    {
        bool isIdtRna = true;
        int pairCount = 0;
        for (int i = 0; i < text.size(); ) {
            if (text[i].isSpace()) {
                ++i;
                continue;
            }
            if (text[i] == QLatin1Char('r') && i + 1 < text.size()) {
                const QChar b = text[i + 1];
                if (b == QLatin1Char('A') || b == QLatin1Char('C') ||
                    b == QLatin1Char('G') || b == QLatin1Char('U')) {
                    ++pairCount;
                    i += 2;
                    continue;
                }
            }
            isIdtRna = false;
            break;
        }
        if (isIdtRna && pairCount > 0) {
            return {ImportFormat::IDT, 0.75, "IDT RNA r-prefixed strand"};
        }
    }

    // Check for AxoLabs format
    if (text.contains(QStringLiteral("AxoLabs:"), Qt::CaseInsensitive) ||
        (text.startsWith(QStringLiteral("5'-")) && text.endsWith(QStringLiteral("-3'")))) {
        return {ImportFormat::AxoLabs, 0.75, "AxoLabs format pattern"};
    }
    
    // Check for simple format (comma-separated chains)
    if (text.contains(',')) {
        const QStringList parts = text.split(',');
        bool allValid = true;
        int nonEmptyCount = 0;
        for (const QString& part : parts) {
            const QString trimmed = part.trimmed();
            if (trimmed.isEmpty()) continue;
            ++nonEmptyCount;
            if (!isSequenceChunkValid(trimmed)) {
                allValid = false;
                break;
            }
        }
        if (allValid && nonEmptyCount > 1) {
            return {ImportFormat::Simple, 0.7, "Comma-separated chains"};
        }
    }
    
    // Default to Sequence format
    // Check if it looks like a sequence (only valid monomer symbols)
    bool looksLikeSequence = true;
    for (QChar c : text) {
        if (c.isSpace() || c == '-' || c == '_') continue;
        QString symbol(1, c.toUpper());
        if (!isValidAminoAcid(symbol) && !isValidNucleotide(symbol) && 
            !isAmbiguousSymbol(symbol)) {
            looksLikeSequence = false;
            break;
        }
    }
    
    if (looksLikeSequence) {
        return {ImportFormat::Sequence, 0.6, "Looks like a biopolymer sequence"};
    }
    
    return {ImportFormat::Unknown, 0.0, "Unknown format"};
}

// ========== Parsing ==========

ParseResult BiopolymerImportSession::parse() {
    const bool hadState = m_isParsed || !m_parsedChains.isEmpty() || !m_issues.isEmpty() || !m_unsupportedFeatures.isEmpty();
    clearParseState();
    if (hadState) ++m_draftRevision;
    if (m_sourceText.isEmpty()) {
        return ParseResult{false, "Empty source text", {}, 
                          {{ImportIssueSeverity::Error, "EMPTY_SOURCE", 
                            "Source text is empty", {}, "Provide input text"}}, {},
                          false, false};
    }
    
    // Use explicit format if set
    if (m_formatExplicit && m_format != ImportFormat::Unknown) {
        return parseAs(m_format);
    }
    
    // Auto-detect and parse
    FormatDetection detection = detectFormatInternal();
    m_format = detection.format;
    m_isParsed = true;
    
    switch (m_format) {
        case ImportFormat::FASTA:
            return parseFastaInternal(m_sourceText);
        case ImportFormat::Sequence:
            return parseSequenceInternal(m_sourceText);
        case ImportFormat::Simple:
            return parseSimpleInternal(m_sourceText);
        case ImportFormat::HELM:
            return parseHelmInternal(m_sourceText);
        case ImportFormat::IDT:
            return parseIdtInternal(m_sourceText);
        case ImportFormat::AxoLabs:
            return parseAxoLabsInternal(m_sourceText);
        default: {
            ParseResult result = parseFastaInternal(m_sourceText);
            if (result.success) {
                m_format = ImportFormat::FASTA;
                return result;
            }
            clearParseState();
            m_isParsed = true;
            result = parseSequenceInternal(m_sourceText);
            if (result.success) {
                m_format = ImportFormat::Sequence;
                return result;
            }
            clearParseState();
            m_isParsed = true;
            result = parseSimpleInternal(m_sourceText);
            if (result.success) {
                m_format = ImportFormat::Simple;
                return result;
            }
            clearParseState();
            m_isParsed = true;
            m_issues = {{ImportIssueSeverity::Error, "PARSE_FAILED",
                         "Failed to parse input", {}, "Check input format"}};
            return ParseResult{false, "Could not parse input in any known format",
                              {}, m_issues, {}, false, false};
        }
    }
}

ParseResult BiopolymerImportSession::parseAs(ImportFormat format) {
    const bool hadState = m_isParsed || !m_parsedChains.isEmpty() || !m_issues.isEmpty() || !m_unsupportedFeatures.isEmpty() || m_format != format;
    clearParseState();
    m_format = format;
    m_formatExplicit = true;
    m_isParsed = true;
    if (hadState) ++m_draftRevision;
    
    switch (format) {
        case ImportFormat::FASTA:
            return parseFastaInternal(m_sourceText);
        case ImportFormat::Sequence:
            return parseSequenceInternal(m_sourceText);
        case ImportFormat::Simple:
            return parseSimpleInternal(m_sourceText);
        case ImportFormat::HELM:
            return parseHelmInternal(m_sourceText);
        case ImportFormat::IDT:
            return parseIdtInternal(m_sourceText);
        case ImportFormat::AxoLabs:
            return parseAxoLabsInternal(m_sourceText);
        default:
            m_issues = {{ImportIssueSeverity::Error, "UNSUPPORTED_FORMAT",
                         QString("Format not supported: %1").arg(ImportFormatRegistry::formatName(format)),
                         {}, QString("Use FASTA, Sequence, Simple, HELM, IDT, or AxoLabs format")}};
            return ParseResult{false, QString("Format '%1' not yet implemented").arg(ImportFormatRegistry::formatName(format)),
                              {}, m_issues, {}, false, false};
    }
}

ParseResult BiopolymerImportSession::reparse() {
    return parse();
}

bool BiopolymerImportSession::isParsed() const {
    return m_isParsed;
}

// ========== FASTA Parsing ==========

ParseResult BiopolymerImportSession::parseFastaInternal(const QString& text) {
    ParseResult result;
    result.success = true;
    
    QStringList lines = text.split('\n');
    
    int currentLine = 0;
    int recordIndex = 0;
    ParsedChain* currentChain = nullptr;
    
    auto finalizeFastaChain = [&](ParsedChain* chainPtr) {
        if (chainPtr->monomers.size() > 1 && chainPtr->monomers.last().symbol == QLatin1String("*")) {
            QString prefixSymbols;
            for (int i = 0; i < chainPtr->monomers.size() - 1; ++i) {
                prefixSymbols.append(chainPtr->monomers[i].symbol);
            }
            if (inferChainPolymerType(prefixSymbols, m_options.defaultPolymerType) == PolymerType::Peptide) {
                const ParsedMonomer stop = chainPtr->monomers.takeLast();
                result.issues.append({
                    ImportIssueSeverity::Warning, QStringLiteral("STOP_CODON_TRIMMED"),
                    QStringLiteral("Trimmed trailing translation stop codon '*'"),
                    stop.location,
                    QStringLiteral("Verify the C-terminal residue after stop codon removal")
                });
            }
        }
        QString rawSymbols;
        for (const ParsedMonomer& m : chainPtr->monomers) rawSymbols.append(m.symbol);
        chainPtr->polymerType = inferChainPolymerType(rawSymbols, m_options.defaultPolymerType);
        chainPtr->polymerTypeStr = BiopolymerState::polymerTypeToString(chainPtr->polymerType);
        for (ParsedMonomer& m : chainPtr->monomers) {
            if (isValidMonomerForType(m.symbol, chainPtr->polymerType)) {
                m.isAmbiguous = false;
                m.isSupported = true;
            } else if (isAmbiguousSymbolForType(m.symbol, chainPtr->polymerType)) {
                result.hasAmbiguousSymbols = true;
                const QString resolved = m_options.autoResolveAmbiguous
                                             ? resolveAmbiguousSymbol(m.originalSymbol, chainPtr->polymerType)
                                             : QString();
                if (!resolved.isEmpty()) {
                    m.resolvedSymbol = resolved;
                    m.symbol = resolved;
                    m.isAmbiguous = false;
                    m.isSupported = true;
                    result.issues.append({
                        ImportIssueSeverity::Warning, "AMBIGUOUS_SYMBOL",
                        QString("Ambiguous symbol '%1' auto-resolved to '%2'").arg(m.originalSymbol, resolved),
                        m.location,
                        QString("Review auto-resolved residue before exporting")
                    });
                } else {
                    m.isAmbiguous = true;
                    m.isSupported = false;
                    result.success = false;
                    result.issues.append({
                        ImportIssueSeverity::Error, "AMBIGUOUS_SYMBOL",
                        QString("Ambiguous symbol '%1'").arg(m.symbol),
                        m.location,
                        QString("Resolve to a specific monomer or enable auto-resolve")
                    });
                }
            } else {
                m.isAmbiguous = false;
                m.isSupported = false;
                result.hasUnsupportedChemistry = true;
                result.success = false;
                result.issues.append({
                    ImportIssueSeverity::Error, "UNSUPPORTED_SYMBOL",
                    QString("Unsupported symbol '%1' for %2").arg(m.symbol, BiopolymerState::polymerTypeToString(chainPtr->polymerType)),
                    m.location,
                    QString("Use canonical monomers for this polymer type")
                });
                m_unsupportedFeatures.insert(QString("SYMBOL_%1").arg(m.symbol));
            }
        }
        const QList<ImportIssue> chainIssues = validateChain(*chainPtr, chainPtr->recordIndex);
        result.issues.append(chainIssues);
        for (const auto& issue : chainIssues) {
            if (issue.blocksCommit()) result.success = false;
        }
        m_parsedChains.append(*chainPtr);
        delete chainPtr;
    };

    for (const QString& line : lines) {
        currentLine++;
        
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) {
            continue;
        }
        
        // FASTA header line (starts with '>')
        if (trimmed.startsWith('>')) {
            if (currentChain) {
                finalizeFastaChain(currentChain);
                currentChain = nullptr;
            }
            
            // Parse header
            QString header = trimmed.mid(1).trimmed();
            
            // Split header: first word is ID, rest is description
            QStringList headerParts = header.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
            QString recordId = headerParts.isEmpty() ? QString("record_%1").arg(recordIndex) : headerParts[0];
            QString description = headerParts.size() > 1 ? header.split(' ').mid(1).join(' ') : "";
            
            currentChain = new ParsedChain();
            currentChain->name = recordId;
            currentChain->originalName = recordId;
            currentChain->recordIndex = recordIndex;
            currentChain->recordId = recordId;
            currentChain->description = description;
            currentChain->headerLocation = SourceLocation{currentLine, 1, recordIndex, recordId};
            currentChain->polymerType = m_options.defaultPolymerType;
            currentChain->polymerTypeStr = BiopolymerState::polymerTypeToString(m_options.defaultPolymerType);
            
            recordIndex++;
        } else {
            // Sequence line
            if (!currentChain) {
                result.issues.append({
                    ImportIssueSeverity::Error, "MISSING_HEADER",
                    "Sequence line without header",
                    SourceLocation{currentLine, 1, 0, ""},
                    "Add a FASTA header starting with '>'"
                });
                result.success = false;
                continue;
            }
            
            if (currentChain->bodyLocation.line < 0) {
                currentChain->bodyLocation = SourceLocation{currentLine, 1, currentChain->recordIndex, currentChain->recordId};
            }
            
            int column = 0;
            for (QChar rawCh : line) {
                if (rawCh == QLatin1Char('\r')) continue;
                ++column;
                if (rawCh.isSpace() || rawCh == QLatin1Char('-') || rawCh == QLatin1Char('_') ||
                    rawCh == QLatin1Char('.') || rawCh == QLatin1Char(',')) {
                    continue;
                }
                const QString symbol(1, rawCh.toUpper());
                ParsedMonomer monomer;
                monomer.symbol = symbol;
                monomer.originalSymbol = symbol;
                monomer.position = currentChain->monomers.size() + 1;
                monomer.location = SourceLocation{currentLine, column, currentChain->recordIndex, currentChain->recordId};
                currentChain->monomers.append(monomer);
            }
        }
    }
    
    // Finalize last chain
    if (currentChain) {
        finalizeFastaChain(currentChain);
        currentChain = nullptr;
    }
    
    // Check for unsupported features
    result.unsupportedFeatures = m_unsupportedFeatures;
    if (m_options.detectUnsupportedFeatures) {
        detectUnsupportedFeaturesInChains(result);
    }
    
    result.chains = m_parsedChains;
    m_parseSuccess = result.success;
    m_issues = result.issues;
    m_unsupportedFeatures = result.unsupportedFeatures;
    
    return result;
}

void BiopolymerImportSession::detectUnsupportedFeaturesInChains(ParseResult& result) const {
    for (const ParsedChain& chain : m_parsedChains) {
        bool hasPeptideOnly = false;
        bool hasUracil = false;

        for (const ParsedMonomer& monomer : chain.monomers) {
            if (monomer.symbol == QLatin1String("U")) {
                hasUracil = true;
            } else if (isValidAminoAcid(monomer.symbol) && !isValidNucleotide(monomer.symbol)) {
                hasPeptideOnly = true;
            }
        }

        if (hasPeptideOnly && hasUracil && chain.polymerType != PolymerType::Peptide) {
            result.unsupportedFeatures.insert("MIXED_POLYMER_TYPES");
            result.issues.append({
                ImportIssueSeverity::Warning, "MIXED_POLYMER_TYPES",
                QString("Chain '%1' contains both peptide and nucleotide symbols").arg(chain.name),
                chain.headerLocation,
                "Separate into different chains"
            });
        }
    }
}

// ========== Sequence Parsing ==========

ParseResult BiopolymerImportSession::parseSequenceInternal(const QString& text) {
    ParseResult result;
    result.success = true;
    
    QString sequence = normalizeSequence(text);
    
    if (sequence.isEmpty()) {
        result.success = false;
        result.errorMessage = "Empty sequence";
        result.issues.append({
            ImportIssueSeverity::Error, "EMPTY_SEQUENCE",
            "Sequence is empty",
            SourceLocation{1, 1, 0, ""},
            "Provide a valid biopolymer sequence"
        });
        return result;
    }
    
    bool trimTrailingStop = false;
    QString effectiveSeq = sequence;
    if (sequence.size() > 1 && sequence.endsWith(QLatin1Char('*'))) {
        const QString prefix = sequence.left(sequence.size() - 1);
        if (inferChainPolymerType(prefix, m_options.defaultPolymerType) == PolymerType::Peptide) {
            trimTrailingStop = true;
            effectiveSeq = prefix;
        }
    }
    ParsedChain chain;
    chain.name = "A";
    chain.originalName = "A";
    chain.polymerType = inferChainPolymerType(effectiveSeq, m_options.defaultPolymerType);
    chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);
    chain.headerLocation = SourceLocation{1, 1, 0, ""};
    chain.bodyLocation = SourceLocation{1, 1, 0, ""};
    chain.recordIndex = 0;
    chain.recordId = "sequence";
    
    const QStringList lines = text.split(QLatin1Char('\n'));
    int lineNum = 0;
    int seenSymbols = 0;
    for (const QString& line : lines) {
        ++lineNum;
        int col = 0;
        for (QChar rawCh : line) {
            if (rawCh == QLatin1Char('\r')) continue;
            ++col;
            if (rawCh.isSpace() || rawCh == QLatin1Char('-') || rawCh == QLatin1Char('_') ||
                rawCh == QLatin1Char('.') || rawCh == QLatin1Char(',')) continue;
            ++seenSymbols;
            const QString symbol(1, rawCh.toUpper());
            if (trimTrailingStop && seenSymbols == sequence.size() && symbol == QLatin1String("*")) {
                result.issues.append({
                    ImportIssueSeverity::Warning, QStringLiteral("STOP_CODON_TRIMMED"),
                    QStringLiteral("Trimmed trailing translation stop codon '*'"),
                    SourceLocation{lineNum, col, 0, QStringLiteral("sequence")},
                    QStringLiteral("Verify the C-terminal residue after stop codon removal")
                });
                continue;
            }

            ParsedMonomer monomer;
            monomer.symbol = symbol;
            monomer.originalSymbol = symbol;
            monomer.position = chain.monomers.size() + 1;
            monomer.location = SourceLocation{lineNum, col, 0, QStringLiteral("sequence")};

            if (isValidMonomerForType(symbol, chain.polymerType)) {
                monomer.isSupported = true;
            } else if (isAmbiguousSymbolForType(symbol, chain.polymerType)) {
                result.hasAmbiguousSymbols = true;
                const QString resolved = m_options.autoResolveAmbiguous
                                             ? resolveAmbiguousSymbol(monomer.originalSymbol, chain.polymerType)
                                             : QString();
                if (!resolved.isEmpty()) {
                    monomer.resolvedSymbol = resolved;
                    monomer.symbol = resolved;
                    monomer.isAmbiguous = false;
                    monomer.isSupported = true;
                    result.issues.append({
                        ImportIssueSeverity::Warning, "AMBIGUOUS_SYMBOL",
                        QString("Ambiguous symbol '%1' auto-resolved to '%2'").arg(monomer.originalSymbol, resolved),
                        monomer.location,
                        "Review auto-resolved residue before exporting"
                    });
                } else {
                    monomer.isAmbiguous = true;
                    monomer.isSupported = false;
                    result.success = false;
                    result.issues.append({
                        ImportIssueSeverity::Error, "AMBIGUOUS_SYMBOL",
                        QString("Ambiguous symbol '%1'").arg(symbol),
                        monomer.location,
                        "Resolve to a specific monomer or enable auto-resolve"
                    });
                }
            } else {
                monomer.isSupported = false;
                result.hasUnsupportedChemistry = true;
                result.issues.append({
                    ImportIssueSeverity::Error, "UNSUPPORTED_SYMBOL",
                    QString("Unsupported symbol '%1' for %2").arg(symbol, BiopolymerState::polymerTypeToString(chain.polymerType)),
                    monomer.location,
                    "Use standard amino acid or nucleotide symbols"
                });
                result.success = false;
                m_unsupportedFeatures.insert(QString("SYMBOL_%1").arg(symbol));
            }
            chain.monomers.append(monomer);
        }
    }
    
    // Validate the chain
    QList<ImportIssue> chainIssues = validateChain(chain, 0);
    result.issues.append(chainIssues);
    
    for (const auto& issue : chainIssues) {
        if (issue.blocksCommit()) {
            result.success = false;
        }
    }
    
    m_parsedChains.append(chain);
    result.unsupportedFeatures = m_unsupportedFeatures;
    result.chains = m_parsedChains;
    m_parseSuccess = result.success;
    m_issues = result.issues;
    m_unsupportedFeatures = result.unsupportedFeatures;
    
    return result;
}

// ========== Simple Format Parsing ==========

ParseResult BiopolymerImportSession::parseSimpleInternal(const QString& text) {
    ParseResult result;
    result.success = true;
    
    // Split by comma to get chains
    QStringList chainTexts = text.split(',', Qt::SkipEmptyParts);
    
    if (chainTexts.isEmpty()) {
        result.success = false;
        result.errorMessage = "No chains found";
        result.issues.append({
            ImportIssueSeverity::Error, "NO_CHAINS",
            "No chains found in input",
            SourceLocation{1, 1, 0, ""},
            "Provide at least one chain"
        });
        return result;
    }
    
    for (int i = 0; i < chainTexts.size(); i++) {
        QString chainText = chainTexts[i].trimmed();
        QString sequence = normalizeSequence(chainText);
        
        ParsedChain chain;
        chain.name = chainNameForIndex(i);
        chain.originalName = chain.name;
        chain.polymerType = inferChainPolymerType(sequence, m_options.defaultPolymerType);
        chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);
        chain.headerLocation = SourceLocation{1, 1, i, chain.name};
        chain.bodyLocation = SourceLocation{1, 1, i, chain.name};
        chain.recordIndex = i;
        chain.recordId = chain.name;
        int column = 1;
        
        for (QChar c : sequence) {
            QString symbol(1, c.toUpper());
            
            ParsedMonomer monomer;
            monomer.symbol = symbol;
            monomer.originalSymbol = symbol;
            monomer.position = chain.monomers.size() + 1;
            monomer.location = SourceLocation{1, column, i, chain.name};
            
            if (isValidMonomerForType(symbol, chain.polymerType)) {
                monomer.isSupported = true;
            } else if (isAmbiguousSymbolForType(symbol, chain.polymerType)) {
                result.hasAmbiguousSymbols = true;
                const QString resolved = m_options.autoResolveAmbiguous
                                             ? resolveAmbiguousSymbol(monomer.originalSymbol, chain.polymerType)
                                             : QString();
                if (!resolved.isEmpty()) {
                    monomer.resolvedSymbol = resolved;
                    monomer.symbol = resolved;
                    monomer.isAmbiguous = false;
                    monomer.isSupported = true;
                    result.issues.append({
                        ImportIssueSeverity::Warning, "AMBIGUOUS_SYMBOL",
                        QString("Ambiguous symbol '%1' auto-resolved to '%2' in chain '%3'").arg(monomer.originalSymbol, resolved, chain.name),
                        monomer.location,
                        "Review auto-resolved residue before exporting"
                    });
                } else {
                    monomer.isAmbiguous = true;
                    monomer.isSupported = false;
                    result.success = false;
                    result.issues.append({
                        ImportIssueSeverity::Error, "AMBIGUOUS_SYMBOL",
                        QString("Ambiguous symbol '%1' in chain '%2'").arg(symbol, chain.name),
                        monomer.location,
                        "Resolve to a specific monomer or enable auto-resolve"
                    });
                }
            } else if (symbol == "-" || symbol == "_") {
                column++;
                continue;
            } else {
                monomer.isSupported = false;
                result.hasUnsupportedChemistry = true;
                
                result.issues.append({
                    ImportIssueSeverity::Error, "UNSUPPORTED_SYMBOL",
                    QString("Unsupported symbol '%1' in chain '%2'").arg(symbol, chain.name),
                    monomer.location,
                    "Use standard amino acid or nucleotide symbols"
                });
                result.success = false;
                
                m_unsupportedFeatures.insert(QString("SYMBOL_%1").arg(symbol));
            }
            
            chain.monomers.append(monomer);
            column++;
        }
        
        // Validate the chain
        QList<ImportIssue> chainIssues = validateChain(chain, i);
        result.issues.append(chainIssues);
        
        for (const auto& issue : chainIssues) {
            if (issue.blocksCommit()) {
                result.success = false;
            }
        }
        
        m_parsedChains.append(chain);
    }
    
    // Detect unsupported features
    result.unsupportedFeatures = m_unsupportedFeatures;
    if (m_options.detectUnsupportedFeatures) {
        detectUnsupportedFeaturesInChains(result);
    }
    
    result.chains = m_parsedChains;
    m_parseSuccess = result.success;
    m_issues = result.issues;
    m_unsupportedFeatures = result.unsupportedFeatures;
    
    return result;
}

// ========== Static Parse Methods ==========

ParseResult BiopolymerImportSession::parseFasta(const QString& text, const ImportOptions& options) {
    BiopolymerImportSession session;
    session.m_options = options;
    session.m_sourceText = text;
    session.m_format = ImportFormat::FASTA;
    session.m_formatExplicit = true;
    return session.parseFastaInternal(text);
}

ParseResult BiopolymerImportSession::parseSequence(const QString& text, const ImportOptions& options) {
    BiopolymerImportSession session;
    session.m_options = options;
    session.m_sourceText = text;
    session.m_format = ImportFormat::Sequence;
    session.m_formatExplicit = true;
    return session.parseSequenceInternal(text);
}

ParseResult BiopolymerImportSession::parseSimple(const QString& text, const ImportOptions& options) {
    BiopolymerImportSession session;
    session.m_options = options;
    session.m_sourceText = text;
    session.m_format = ImportFormat::Simple;
    session.m_formatExplicit = true;
    return session.parseSimpleInternal(text);
}

ParseResult BiopolymerImportSession::parseHelm(const QString& text, const ImportOptions& options) {
    BiopolymerImportSession session;
    session.m_options = options;
    session.m_sourceText = text;
    session.m_format = ImportFormat::HELM;
    session.m_formatExplicit = true;
    return session.parseHelmInternal(text);
}

ParseResult BiopolymerImportSession::parseIdt(const QString& text, const ImportOptions& options) {
    BiopolymerImportSession session;
    session.m_options = options;
    session.m_sourceText = text;
    session.m_format = ImportFormat::IDT;
    session.m_formatExplicit = true;
    return session.parseIdtInternal(text);
}

ParseResult BiopolymerImportSession::parseAxoLabs(const QString& text, const ImportOptions& options) {
    BiopolymerImportSession session;
    session.m_options = options;
    session.m_sourceText = text;
    session.m_format = ImportFormat::AxoLabs;
    session.m_formatExplicit = true;
    return session.parseAxoLabsInternal(text);
}

ParseResult BiopolymerImportSession::parseHelmInternal(const QString& text) {
    ParseResult result;
    result.success = true;
    const QStringList sections = text.split(QLatin1Char('$'));
    const QString polymerSection = sections.value(0);
    if (sections.size() > 1 && !sections[1].trimmed().isEmpty()) {
        int line = 1, col = 1;
        lineAndColAt(text, polymerSection.size() + 1, line, col);
        result.success = false;
        result.hasUnsupportedChemistry = true;
        result.unsupportedFeatures.insert(QStringLiteral("HELM_CONNECTIONS"));
        result.issues.append({
            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_CONNECTION"),
            QStringLiteral("HELM cross-links/connections are not supported in Release 1"),
            SourceLocation{line, col, 0, QStringLiteral("HELM")},
            QStringLiteral("Import linear chains without section-2 connections")
        });
    }

    const QStringList polyStrs = polymerSection.split(QLatin1Char('|'));
    int polyOffset = 0;
    int recIdx = 0;
    LineColCursor cursor{text};
    for (const QString& rawPoly : polyStrs) {
        const QString poly = rawPoly.trimmed();
        const int leadWs = rawPoly.indexOf(poly);
        const int curBase = polyOffset + std::max(0, leadWs);
        polyOffset += rawPoly.size() + 1;
        if (poly.isEmpty()) continue;

        int line = 1, col = 1;
        cursor.at(curBase, line, col);
        static const QRegularExpression kHelmHeader(QStringLiteral("^([A-Za-z]+)(\\d*)\\{([^}]*)\\}$"));
        const QRegularExpressionMatch m = kHelmHeader.match(poly);
        if (!m.hasMatch()) {
            result.success = false;
            result.issues.append({
                ImportIssueSeverity::Error, QStringLiteral("INVALID_HELM_POLYMER"),
                QStringLiteral("Malformed HELM polymer '%1'").arg(poly),
                SourceLocation{line, col, recIdx, poly},
                QStringLiteral("Expected PEPTIDE1{...}, RNA1{...}, or DNA1{...}")
            });
            ++recIdx;
            continue;
        }

        const QString kind = m.captured(1).toUpper();
        const QString chainIdStr = kind + m.captured(2);
        const QString body = m.captured(3);
        const int bodyOffset = curBase + m.capturedStart(3);

        ParsedChain chain;
        chain.name = chainIdStr;
        chain.originalName = chainIdStr;
        chain.recordIndex = recIdx;
        chain.recordId = chainIdStr;
        chain.headerLocation = SourceLocation{line, col, recIdx, chainIdStr};
        cursor.at(bodyOffset, chain.bodyLocation.line, chain.bodyLocation.column);
        chain.bodyLocation.recordIndex = recIdx;
        chain.bodyLocation.recordId = chainIdStr;

        if (kind == QLatin1String("PEPTIDE")) {
            chain.polymerType = PolymerType::Peptide;
        } else if (kind == QLatin1String("RNA")) {
            chain.polymerType = PolymerType::RNA;
        } else if (kind == QLatin1String("DNA")) {
            chain.polymerType = PolymerType::DNA;
        } else {
            result.success = false;
            result.hasUnsupportedChemistry = true;
            result.unsupportedFeatures.insert(QStringLiteral("HELM_") + kind);
            result.issues.append({
                ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_POLYMER"),
                QStringLiteral("HELM polymer type '%1' is not supported in Release 1").arg(kind),
                SourceLocation{line, col, recIdx, chainIdStr},
                QStringLiteral("Use PEPTIDE, DNA, or RNA linear polymers")
            });
            ++recIdx;
            continue;
        }
        chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);

        const QStringList tokens = body.split(QLatin1Char('.'));
        int tokOffset = bodyOffset;
        if (chain.polymerType == PolymerType::Peptide) {
            for (const QString& rawTok : tokens) {
                const QString tok = rawTok.trimmed();
                const int tokPos = tokOffset + std::max(0, static_cast<int>(rawTok.indexOf(tok)));
                tokOffset += rawTok.size() + 1;
                if (tok.isEmpty()) {
                    if (tokens.size() > 1) {
                        int tl = 1, tc = 1;
                        cursor.at(tokPos, tl, tc);
                        result.success = false;
                        chain.isValid = false;
                        chain.invalidityReason = QStringLiteral("Malformed empty HELM token");
                        result.issues.append({
                            ImportIssueSeverity::Error, QStringLiteral("INVALID_HELM_POLYMER"),
                            QStringLiteral("Empty token in HELM polymer '%1'").arg(chainIdStr),
                            SourceLocation{tl, tc, recIdx, chainIdStr},
                            QStringLiteral("Remove extra '.' separators in HELM sequence")
                        });
                    }
                    continue;
                }
                int tl = 1, tc = 1;
                cursor.at(tokPos, tl, tc);
                const QString normSym = normalizeHelmPeptideToken(tok);
                if (normSym.isEmpty()) {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("HELM_MONOMER_") + tok);
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MONOMER"),
                        QStringLiteral("Unsupported HELM peptide monomer '%1'").arg(tok),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Use one of the 20 standard L-amino acids")
                    });
                    continue;
                }
                ParsedMonomer pm;
                pm.symbol = normSym;
                pm.originalSymbol = tok;
                pm.position = chain.monomers.size() + 1;
                pm.location = SourceLocation{tl, tc, recIdx, chainIdStr};
                pm.isSupported = true;
                chain.monomers.append(pm);
            }
        } else {
            // DNA or RNA HELM: [P.]<sugar>(<base>)[.P]
            static const QRegularExpression kNucTok(QStringLiteral("^(\\[[^\\]]+\\]|[A-Za-z])\\(([^)]+)\\)(P|\\[[^\\]]+\\])?$"));
            int leadingPhos = 0;
            int pendingPhosAfterLastNuc = 0;
            int validNucCount = 0;
            bool sawErrorToken = false;
            bool phosOk = true;
            bool sawDnaSugar = false;
            bool sawRnaSugar = false;
            for (int ti = 0; ti < tokens.size(); ++ti) {
                const QString rawTok = tokens[ti];
                const QString tok = rawTok.trimmed();
                const int tokPos = tokOffset + std::max(0, static_cast<int>(rawTok.indexOf(tok)));
                tokOffset += rawTok.size() + 1;
                if (tok.isEmpty()) {
                    if (tokens.size() > 1) {
                        int tl = 1, tc = 1;
                        cursor.at(tokPos, tl, tc);
                        result.success = false;
                        sawErrorToken = true;
                        phosOk = false;
                        chain.isValid = false;
                        chain.invalidityReason = QStringLiteral("Malformed empty HELM token");
                        result.issues.append({
                            ImportIssueSeverity::Error, QStringLiteral("INVALID_HELM_POLYMER"),
                            QStringLiteral("Empty token in HELM polymer '%1'").arg(chainIdStr),
                            SourceLocation{tl, tc, recIdx, chainIdStr},
                            QStringLiteral("Remove extra '.' separators in HELM sequence")
                        });
                    }
                    continue;
                }
                int tl = 1, tc = 1;
                cursor.at(tokPos, tl, tc);

                if (tok == QLatin1String("P")) {
                    if (validNucCount == 0 && !sawErrorToken) {
                        ++leadingPhos;
                        if (leadingPhos > 1) {
                            result.success = false;
                            result.hasUnsupportedChemistry = true;
                            result.unsupportedFeatures.insert(QStringLiteral("HELM_MISPLACED_PHOS"));
                            phosOk = false;
                            chain.isValid = false;
                            chain.invalidityReason = QStringLiteral("Unsupported multiple 5' phosphates");
                            result.issues.append({
                                ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                                QStringLiteral("Unsupported multiple 5' phosphate markers 'P' in chain '%1'").arg(chainIdStr),
                                SourceLocation{tl, tc, recIdx, chainIdStr},
                                QStringLiteral("Use at most one leading 'P' for a 5'-phosphate")
                            });
                        }
                    } else if (!sawErrorToken) {
                        ++pendingPhosAfterLastNuc;
                        if (pendingPhosAfterLastNuc > 1) {
                            result.success = false;
                            result.hasUnsupportedChemistry = true;
                            result.unsupportedFeatures.insert(QStringLiteral("HELM_MISPLACED_PHOS"));
                            phosOk = false;
                            chain.isValid = false;
                            chain.invalidityReason = QStringLiteral("Unsupported duplicate or internal phosphate linkage");
                            result.issues.append({
                                ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                                QStringLiteral("Unsupported duplicate or internal HELM phosphate marker 'P' in chain '%1'").arg(chainIdStr),
                                SourceLocation{tl, tc, recIdx, chainIdStr},
                                QStringLiteral("Use a single 'P' linkage between adjacent nucleotides and at most one trailing 'P'")
                            });
                        }
                    }
                    continue;
                }
                if (tok.startsWith(QLatin1Char('[')) && tok.endsWith(QLatin1Char(']')) && !tok.contains(QLatin1Char('('))) {
                    sawErrorToken = true;
                    pendingPhosAfterLastNuc = 0;
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("HELM_MOD_") + tok);
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                        QStringLiteral("Unsupported HELM backbone modification '%1'").arg(tok),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Use unmodified linear DNA/RNA with standard P linkages")
                    });
                    continue;
                }

                const QRegularExpressionMatch nm = kNucTok.match(tok);
                if (!nm.hasMatch()) {
                    sawErrorToken = true;
                    pendingPhosAfterLastNuc = 0;
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("HELM_MOD_") + tok);
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                        QStringLiteral("Unsupported or malformed HELM nucleotide token '%1'").arg(tok),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Expected R(A)P or [dR](A)P")
                    });
                    continue;
                }

                const QString sugar = nm.captured(1);
                QString base = nm.captured(2).trimmed();
                if (base.startsWith(QLatin1Char('[')) && base.endsWith(QLatin1Char(']')) && base.size() > 2) {
                    base = base.mid(1, base.size() - 2);
                }
                base = base.toUpper();
                const QString trailingP = nm.captured(3);

                if (sugar == QLatin1String("R")) {
                    sawRnaSugar = true;
                } else if (sugar == QLatin1String("[dR]") || sugar == QLatin1String("dR")) {
                    sawDnaSugar = true;
                } else {
                    sawErrorToken = true;
                    pendingPhosAfterLastNuc = 0;
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("HELM_SUGAR_") + sugar);
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                        QStringLiteral("Unsupported HELM sugar '%1'").arg(sugar),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Use R (RNA) or [dR] (DNA)")
                    });
                    continue;
                }

                if (!trailingP.isEmpty() && trailingP != QLatin1String("P")) {
                    sawErrorToken = true;
                    pendingPhosAfterLastNuc = 0;
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("HELM_PHOS_") + trailingP);
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                        QStringLiteral("Unsupported HELM phosphate modification '%1'").arg(trailingP),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Use unmodified P linkage")
                    });
                    continue;
                }

                const PolymerType unitType = (sugar == QLatin1String("R")) ? PolymerType::RNA : PolymerType::DNA;
                if (!isValidMonomerForType(base, unitType)) {
                    sawErrorToken = true;
                    pendingPhosAfterLastNuc = 0;
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                        QStringLiteral("Unsupported base '%1' for sugar '%2'").arg(base, sugar),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Use A,C,G,U for RNA or A,C,G,T for DNA")
                    });
                    continue;
                }
                if (validNucCount > 0 && !sawErrorToken && pendingPhosAfterLastNuc == 0) {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("HELM_MISSING_BACKBONE_PHOS"));
                    phosOk = false;
                    chain.isValid = false;
                    chain.invalidityReason = QStringLiteral("Missing backbone phosphate between HELM nucleotides");
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                        QStringLiteral("Missing backbone phosphate 'P' before HELM nucleotide '%1'").arg(tok),
                        SourceLocation{tl, tc, recIdx, chainIdStr},
                        QStringLiteral("Use standard phosphodiester linkages such as R(A)P.R(C) or R(A).P.R(C)")
                    });
                }
                ++validNucCount;
                pendingPhosAfterLastNuc = (trailingP == QLatin1String("P")) ? 1 : 0;
                ParsedMonomer pm;
                pm.symbol = base;
                pm.originalSymbol = tok;
                pm.position = chain.monomers.size() + 1;
                pm.location = SourceLocation{tl, tc, recIdx, chainIdStr};
                pm.isSupported = true;
                chain.monomers.append(pm);
            }
            if (validNucCount == 0 && leadingPhos > 0 && !sawErrorToken) {
                result.success = false;
                chain.isValid = false;
                chain.invalidityReason = QStringLiteral("Standalone HELM phosphate without nucleotides");
            } else if (phosOk && validNucCount > 0) {
                chain.has5PrimePhosphate = (leadingPhos == 1);
                chain.has3PrimePhosphate = (pendingPhosAfterLastNuc == 1);
            }
            if (sawDnaSugar && sawRnaSugar) {
                result.success = false;
                result.hasUnsupportedChemistry = true;
                result.issues.append({
                    ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_HELM_MODIFICATION"),
                    QStringLiteral("Mixed DNA and RNA sugars in chain '%1' are not supported in Release 1").arg(chainIdStr),
                    chain.headerLocation,
                    QStringLiteral("Split DNA and RNA into separate chains")
                });
            } else if (sawDnaSugar) {
                chain.polymerType = PolymerType::DNA;
                chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);
            } else if (sawRnaSugar) {
                chain.polymerType = PolymerType::RNA;
                chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);
            }
        }

        const QList<ImportIssue> cIssues = validateChain(chain, recIdx);
        for (const auto& iss : cIssues) {
            if (iss.code == QLatin1String("INVALID_CHAIN_CHEMISTRY")) {
                bool hasBlockingForChain = false;
                for (const auto& existing : result.issues) {
                    if (existing.blocksCommit() && existing.location.recordIndex == recIdx) {
                        hasBlockingForChain = true;
                        break;
                    }
                }
                if (hasBlockingForChain) continue;
            }
            result.issues.append(iss);
            if (iss.blocksCommit()) result.success = false;
        }
        m_parsedChains.append(chain);
        ++recIdx;
    }

    if (m_parsedChains.isEmpty()) result.success = false;
    result.chains = m_parsedChains;
    m_unsupportedFeatures = result.unsupportedFeatures;
    m_parseSuccess = result.success;
    m_issues = result.issues;
    return result;
}

ParseResult BiopolymerImportSession::parseIdtInternal(const QString& text) {
    ParseResult result;
    result.success = true;
    ParsedChain chain;
    chain.name = QStringLiteral("A");
    chain.originalName = QStringLiteral("A");
    chain.recordIndex = 0;
    chain.recordId = QStringLiteral("IDT");
    chain.headerLocation = SourceLocation{1, 1, 0, QStringLiteral("IDT")};
    chain.bodyLocation = SourceLocation{1, 1, 0, QStringLiteral("IDT")};

    bool sawDna = false;
    bool sawRna = false;
    bool saw5Phos = false;
    bool saw3Phos = false;
    bool phosOk = true;
    int lineNum = 0;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        ++lineNum;
        const QString trimmedLine = line.trimmed();
        if (trimmedLine.startsWith(QStringLiteral("Scale:"), Qt::CaseInsensitive) ||
            trimmedLine.startsWith(QStringLiteral("Purification:"), Qt::CaseInsensitive)) {
            continue;
        }
        int i = 0;
        int col = 1;
        while (i < line.size() && line[i].isSpace() && line[i] != QLatin1Char('\r')) {
            ++i;
            ++col;
        }
        if (line.mid(i).startsWith(QStringLiteral("IDT:"), Qt::CaseInsensitive)) {
            i += 4;
            col += 4;
        }
        while (i < line.size()) {
            const QChar ch = line[i];
            if (ch == QLatin1Char('\r')) { ++i; continue; }
            if (ch.isSpace()) { ++i; ++col; continue; }
            if (ch == QLatin1Char('/')) {
                const int end = line.indexOf(QLatin1Char('/'), i + 1);
                if (end < 0) {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                        QStringLiteral("Unterminated IDT modification tag"),
                        SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                        QStringLiteral("Use /5Phos/ or /3Phos/ only in Release 1")
                    });
                    break;
                }
                const QString tag = line.mid(i, end - i + 1);
                if (tag.compare(QLatin1String("/5Phos/"), Qt::CaseInsensitive) == 0) {
                    if (!saw5Phos && !saw3Phos && chain.monomers.isEmpty()) {
                        saw5Phos = true;
                    } else {
                        result.success = false;
                        result.hasUnsupportedChemistry = true;
                        result.unsupportedFeatures.insert(QStringLiteral("IDT_MISPLACED_5PHOS"));
                        phosOk = false;
                        chain.isValid = false;
                        chain.invalidityReason = QStringLiteral("Misplaced or duplicate /5Phos/ marker");
                        result.issues.append({
                            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                            QStringLiteral("Misplaced or duplicate IDT '/5Phos/' marker"),
                            SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                            QStringLiteral("Place a single '/5Phos/' marker only at the 5' start of the strand")
                        });
                    }
                } else if (tag.compare(QLatin1String("/3Phos/"), Qt::CaseInsensitive) == 0) {
                    if (!saw3Phos && !chain.monomers.isEmpty()) {
                        saw3Phos = true;
                    } else {
                        result.success = false;
                        result.hasUnsupportedChemistry = true;
                        result.unsupportedFeatures.insert(QStringLiteral("IDT_MISPLACED_3PHOS"));
                        phosOk = false;
                        chain.isValid = false;
                        chain.invalidityReason = QStringLiteral("Misplaced or duplicate /3Phos/ marker");
                        result.issues.append({
                            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                            QStringLiteral("Misplaced or duplicate IDT '/3Phos/' marker"),
                            SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                            QStringLiteral("Place a single '/3Phos/' marker only at the 3' end of the strand")
                        });
                    }
                } else {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("IDT_") + tag);
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                        QStringLiteral("Unsupported IDT modification '%1'").arg(tag),
                        SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                        QStringLiteral("Only linear DNA/RNA with optional /5Phos/ and /3Phos/ supported in Release 1")
                    });
                }
                col += (end - i + 1);
                i = end + 1;
                continue;
            }
            if (ch == QLatin1Char('*') || ch == QLatin1Char('+') || ch == QLatin1Char('m')) {
                result.success = false;
                result.hasUnsupportedChemistry = true;
                result.unsupportedFeatures.insert(QStringLiteral("IDT_MOD_") + QString(ch));
                result.issues.append({
                    ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                    QStringLiteral("Unsupported IDT modification marker '%1'").arg(ch),
                    SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                    QStringLiteral("Remove phosphorothioate/LNA/2'-OMe modifications for Release 1")
                });
                ++i; ++col;
                continue;
            }
            if (ch == QLatin1Char('r') && i + 1 < line.size()) {
                const QChar b = line[i + 1].toUpper();
                const QString sym(1, b);
                if (isValidMonomerForType(sym, PolymerType::RNA)) {
                    if (saw3Phos) {
                        result.success = false;
                        result.hasUnsupportedChemistry = true;
                        result.unsupportedFeatures.insert(QStringLiteral("IDT_MISPLACED_3PHOS"));
                        phosOk = false;
                        chain.isValid = false;
                        chain.invalidityReason = QStringLiteral("Residue after /3Phos/ marker");
                        result.issues.append({
                            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                            QStringLiteral("IDT nucleotide '%1' appears after '/3Phos/' marker").arg(line.mid(i, 2)),
                            SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                            QStringLiteral("Place '/3Phos/' only at the 3' end of the strand")
                        });
                    }
                    sawRna = true;
                    ParsedMonomer pm;
                    pm.symbol = sym;
                    pm.originalSymbol = line.mid(i, 2);
                    pm.position = chain.monomers.size() + 1;
                    pm.location = SourceLocation{lineNum, col, 0, QStringLiteral("IDT")};
                    pm.isSupported = true;
                    chain.monomers.append(pm);
                    i += 2; col += 2;
                    continue;
                }
            }
            const QString sym(1, ch.toUpper());
            if (sym == QLatin1String("T")) sawDna = true;
            else if (sym == QLatin1String("U")) sawRna = true;
            else if (isValidMonomerForType(sym, PolymerType::DNA)) sawDna = true;

            if (!isValidMonomerForType(sym, PolymerType::DNA) && !isValidMonomerForType(sym, PolymerType::RNA)) {
                result.success = false;
                result.hasUnsupportedChemistry = true;
                result.issues.append({
                    ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                    QStringLiteral("Unsupported IDT symbol '%1'").arg(sym),
                    SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                    QStringLiteral("Use A,C,G,T or rA,rC,rG,rU")
                });
                ++i; ++col;
                continue;
            }
            if (saw3Phos) {
                result.success = false;
                result.hasUnsupportedChemistry = true;
                result.unsupportedFeatures.insert(QStringLiteral("IDT_MISPLACED_3PHOS"));
                phosOk = false;
                chain.isValid = false;
                chain.invalidityReason = QStringLiteral("Residue after /3Phos/ marker");
                result.issues.append({
                    ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
                    QStringLiteral("IDT nucleotide '%1' appears after '/3Phos/' marker").arg(sym),
                    SourceLocation{lineNum, col, 0, QStringLiteral("IDT")},
                    QStringLiteral("Place '/3Phos/' only at the 3' end of the strand")
                });
            }
            ParsedMonomer pm;
            pm.symbol = sym;
            pm.originalSymbol = QString(ch);
            pm.position = chain.monomers.size() + 1;
            pm.location = SourceLocation{lineNum, col, 0, QStringLiteral("IDT")};
            pm.isSupported = true;
            chain.monomers.append(pm);
            ++i; ++col;
        }
    }

    if (phosOk && !chain.monomers.isEmpty()) {
        chain.has5PrimePhosphate = saw5Phos;
        chain.has3PrimePhosphate = saw3Phos;
    }

    if (sawDna && sawRna) {
        result.success = false;
        result.hasUnsupportedChemistry = true;
        result.issues.append({
            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_IDT_MODIFICATION"),
            QStringLiteral("Mixed DNA and RNA residues in one IDT strand are not supported in Release 1"),
            chain.headerLocation,
            QStringLiteral("Use pure DNA or pure RNA sequence")
        });
    }
    chain.polymerType = sawRna ? PolymerType::RNA : PolymerType::DNA;
    chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);

    const QList<ImportIssue> cIssues = validateChain(chain, 0);
    for (const auto& iss : cIssues) {
        if (iss.code == QLatin1String("INVALID_CHAIN_CHEMISTRY")) {
            bool hasBlockingForChain = false;
            for (const auto& existing : result.issues) {
                if (existing.blocksCommit() && existing.location.recordIndex == 0) {
                    hasBlockingForChain = true;
                    break;
                }
            }
            if (hasBlockingForChain) continue;
        }
        result.issues.append(iss);
        if (iss.blocksCommit()) result.success = false;
    }
    m_parsedChains.append(chain);
    result.chains = m_parsedChains;
    m_unsupportedFeatures = result.unsupportedFeatures;
    m_parseSuccess = result.success;
    m_issues = result.issues;
    return result;
}

ParseResult BiopolymerImportSession::parseAxoLabsInternal(const QString& text) {
    ParseResult result;
    result.success = true;
    ParsedChain chain;
    chain.name = QStringLiteral("A");
    chain.originalName = QStringLiteral("A");
    chain.recordIndex = 0;
    chain.recordId = QStringLiteral("AxoLabs");
    chain.headerLocation = SourceLocation{1, 1, 0, QStringLiteral("AxoLabs")};
    chain.bodyLocation = SourceLocation{1, 1, 0, QStringLiteral("AxoLabs")};

    QString body = text;
    int bodyStartOffset = 0;
    if (body.trimmed().startsWith(QStringLiteral("AxoLabs:"), Qt::CaseInsensitive)) {
        const int idx = body.indexOf(QLatin1Char(':'));
        body = body.mid(idx + 1);
        bodyStartOffset += idx + 1;
    }
    const QString trimmed = body.trimmed();
    if (trimmed.startsWith(QStringLiteral("5'-")) && trimmed.endsWith(QStringLiteral("-3'"))) {
        const int idx = body.indexOf(QStringLiteral("5'-"));
        body = body.mid(idx + 3, trimmed.size() - 6);
        bodyStartOffset += idx + 3;
    }

    bool sawDna = false;
    bool sawRna = false;
    bool saw5Phos = false;
    bool saw3Phos = false;
    bool phosOk = true;
    int i = 0;
    int lineNum = 1;
    int col = 1;
    lineAndColAt(text, bodyStartOffset, lineNum, col);
    while (i < body.size()) {
        const QChar ch = body[i];
        if (ch == QLatin1Char('\n')) { ++lineNum; col = 1; ++i; continue; }
        if (ch == QLatin1Char('\r')) { ++i; continue; }
        if (ch.isSpace() || ch == QLatin1Char('-')) { ++i; ++col; continue; }
        if (ch == QLatin1Char('p')) {
            if (chain.monomers.isEmpty()) {
                if (!saw5Phos) {
                    saw5Phos = true;
                } else {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_MISPLACED_PHOS"));
                    phosOk = false;
                    chain.isValid = false;
                    chain.invalidityReason = QStringLiteral("Duplicate 5' phosphate marker 'p'");
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                        QStringLiteral("Duplicate 5' phosphate marker 'p' in AxoLabs strand"),
                        SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                        QStringLiteral("Use at most one leading 'p' for a 5'-phosphate")
                    });
                }
            } else {
                if (!saw3Phos) {
                    saw3Phos = true;
                } else {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_MISPLACED_PHOS"));
                    phosOk = false;
                    chain.isValid = false;
                    chain.invalidityReason = QStringLiteral("Duplicate 3' phosphate marker 'p'");
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                        QStringLiteral("Duplicate 3' phosphate marker 'p' in AxoLabs strand"),
                        SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                        QStringLiteral("Use at most one trailing 'p' for a 3'-phosphate")
                    });
                }
            }
            ++i; ++col;
            continue;
        }
        if (ch == QLatin1Char('s')) {
            result.success = false;
            result.hasUnsupportedChemistry = true;
            result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_PS"));
            result.issues.append({
                ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                QStringLiteral("Phosphorothioate linkage 's' is not supported in Release 1"),
                SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                QStringLiteral("Use unmodified phosphodiester strands")
            });
            ++i; ++col;
            continue;
        }
        if (ch == QLatin1Char('d') && i + 1 < body.size()) {
            const QString sym(1, body[i + 1].toUpper());
            if (isValidMonomerForType(sym, PolymerType::DNA)) {
                if (saw3Phos) {
                    result.success = false;
                    result.hasUnsupportedChemistry = true;
                    result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_MISPLACED_PHOS"));
                    phosOk = false;
                    chain.isValid = false;
                    chain.invalidityReason = QStringLiteral("Internal or misplaced phosphate marker 'p'");
                    result.issues.append({
                        ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                        QStringLiteral("Internal or misplaced AxoLabs phosphate marker 'p' before '%1'").arg(body.mid(i, 2)),
                        SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                        QStringLiteral("Place 'p' only at the 5' start or 3' end of the strand")
                    });
                }
                sawDna = true;
                ParsedMonomer pm;
                pm.symbol = sym;
                pm.originalSymbol = body.mid(i, 2);
                pm.position = chain.monomers.size() + 1;
                pm.location = SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")};
                pm.isSupported = true;
                chain.monomers.append(pm);
                i += 2; col += 2;
                continue;
            }
        }
        if (i + 1 < body.size() && body[i + 1] == QLatin1Char('f')) {
            result.success = false;
            result.hasUnsupportedChemistry = true;
            result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_2F"));
            result.issues.append({
                ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                QStringLiteral("2'-F modification '%1' is not supported in Release 1").arg(body.mid(i, 2)),
                SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                QStringLiteral("Use unmodified A,C,G,U or dA,dC,dG,dT")
            });
            i += 2; col += 2;
            continue;
        }
        if (ch.isLower()) {
            result.success = false;
            result.hasUnsupportedChemistry = true;
            result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_2OME"));
            result.issues.append({
                ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                QStringLiteral("2'-OMe nucleotide '%1' is not supported in Release 1").arg(ch),
                SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                QStringLiteral("Use uppercase unmodified A,C,G,U or dA,dC,dG,dT")
            });
            ++i; ++col;
            continue;
        }
        const QString sym(1, ch);
        if (isValidMonomerForType(sym, PolymerType::RNA)) {
            if (saw3Phos) {
                result.success = false;
                result.hasUnsupportedChemistry = true;
                result.unsupportedFeatures.insert(QStringLiteral("AXOLABS_MISPLACED_PHOS"));
                phosOk = false;
                chain.isValid = false;
                chain.invalidityReason = QStringLiteral("Internal or misplaced phosphate marker 'p'");
                result.issues.append({
                    ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
                    QStringLiteral("Internal or misplaced AxoLabs phosphate marker 'p' before '%1'").arg(sym),
                    SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
                    QStringLiteral("Place 'p' only at the 5' start or 3' end of the strand")
                });
            }
            sawRna = true;
            ParsedMonomer pm;
            pm.symbol = sym;
            pm.originalSymbol = QString(ch);
            pm.position = chain.monomers.size() + 1;
            pm.location = SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")};
            pm.isSupported = true;
            chain.monomers.append(pm);
            ++i; ++col;
            continue;
        }
        result.success = false;
        result.hasUnsupportedChemistry = true;
        result.issues.append({
            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
            QStringLiteral("Unsupported AxoLabs token '%1'").arg(ch),
            SourceLocation{lineNum, col, 0, QStringLiteral("AxoLabs")},
            QStringLiteral("Use unmodified A,C,G,U or dA,dC,dG,dT")
        });
        ++i; ++col;
    }

    if (phosOk && !chain.monomers.isEmpty()) {
        chain.has5PrimePhosphate = saw5Phos;
        chain.has3PrimePhosphate = saw3Phos;
    }

    if (sawDna && sawRna) {
        result.success = false;
        result.hasUnsupportedChemistry = true;
        result.issues.append({
            ImportIssueSeverity::Error, QStringLiteral("UNSUPPORTED_AXOLABS_MODIFICATION"),
            QStringLiteral("Mixed DNA and RNA residues in one AxoLabs strand are not supported in Release 1"),
            chain.headerLocation,
            QStringLiteral("Use pure DNA or pure RNA sequence")
        });
    }
    chain.polymerType = sawDna ? PolymerType::DNA : PolymerType::RNA;
    chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);

    const QList<ImportIssue> cIssues = validateChain(chain, 0);
    for (const auto& iss : cIssues) {
        if (iss.code == QLatin1String("INVALID_CHAIN_CHEMISTRY")) {
            bool hasBlockingForChain = false;
            for (const auto& existing : result.issues) {
                if (existing.blocksCommit() && existing.location.recordIndex == 0) {
                    hasBlockingForChain = true;
                    break;
                }
            }
            if (hasBlockingForChain) continue;
        }
        result.issues.append(iss);
        if (iss.blocksCommit()) result.success = false;
    }
    m_parsedChains.append(chain);
    result.chains = m_parsedChains;
    m_unsupportedFeatures = result.unsupportedFeatures;
    m_parseSuccess = result.success;
    m_issues = result.issues;
    return result;
}

// ========== Validation ==========

QList<ImportIssue> BiopolymerImportSession::validateChain(const ParsedChain& chain, 
                                                         int chainIndex) const {
    QList<ImportIssue> issues;
    
    if (chain.monomers.isEmpty()) {
        issues.append({
            ImportIssueSeverity::Error, "EMPTY_CHAIN",
            QString("Chain '%1' has no monomers").arg(chain.name),
            chain.headerLocation,
            "Add at least one monomer to the chain"
        });
        if (!chain.isValid && !chain.invalidityReason.isEmpty()) {
            issues.append({
                ImportIssueSeverity::Error, QStringLiteral("INVALID_CHAIN_CHEMISTRY"),
                chain.invalidityReason,
                chain.headerLocation,
                QStringLiteral("Correct unsupported or misplaced chemistry markers")
            });
        }
        return issues;
    }
    
    // Check for duplicate positions
    QSet<int> positions;
    for (const ParsedMonomer& monomer : chain.monomers) {
        if (positions.contains(monomer.position)) {
            issues.append({
                ImportIssueSeverity::Error, "DUPLICATE_POSITION",
                QString("Duplicate position %1 in chain '%2'").arg(monomer.position).arg(chain.name),
                monomer.location,
                "Each monomer must have a unique position"
            });
        }
        positions.insert(monomer.position);
    }
    
    // Check for gaps in positions
    int expectedPosition = 1;
    for (const ParsedMonomer& monomer : chain.monomers) {
        if (monomer.position != expectedPosition) {
            issues.append({
                ImportIssueSeverity::Warning, "POSITION_GAP",
                QString("Position gap in chain '%1': expected %2, found %3")
                    .arg(chain.name).arg(expectedPosition).arg(monomer.position),
                monomer.location,
                "Positions should be consecutive"
            });
        }
        expectedPosition = monomer.position + 1;
    }
    
    if ((chain.has5PrimePhosphate || chain.has3PrimePhosphate) &&
        chain.polymerType != PolymerType::DNA && chain.polymerType != PolymerType::RNA) {
        issues.append({
            ImportIssueSeverity::Error, QStringLiteral("INVALID_TERMINAL_PHOSPHATE"),
            QStringLiteral("5'/3' terminal phosphate flags are only supported on DNA and RNA chains"),
            chain.headerLocation,
            QStringLiteral("Remove terminal phosphate markers or use a DNA/RNA polymer type")
        });
    }

    if (!chain.isValid) {
        issues.append({
            ImportIssueSeverity::Error, QStringLiteral("INVALID_CHAIN_CHEMISTRY"),
            chain.invalidityReason.isEmpty()
                ? QStringLiteral("Chain '%1' failed chemistry validation").arg(chain.name)
                : chain.invalidityReason,
            chain.headerLocation,
            QStringLiteral("Correct unsupported or misplaced chemistry markers")
        });
    }

    return issues;
}

QList<ImportIssue> BiopolymerImportSession::validateMonomer(const ParsedMonomer& monomer,
                                                          int chainIndex, 
                                                          int monomerIndex) const {
    QList<ImportIssue> issues;
    
    if (monomer.symbol.isEmpty()) {
        issues.append({
            ImportIssueSeverity::Error, "EMPTY_SYMBOL",
            "Monomer has empty symbol",
            monomer.location,
            "Provide a valid monomer symbol"
        });
    } else if (!monomer.isSupported && !monomer.isAmbiguous) {
        issues.append({
            ImportIssueSeverity::Error, "UNSUPPORTED_MONOMER",
            QString("Unsupported monomer symbol: '%1'").arg(monomer.symbol),
            monomer.location,
            "Use a standard amino acid or nucleotide symbol"
        });
    }
    
    return issues;
}

// ========== Validation (Public) ==========

QList<ImportIssue> BiopolymerImportSession::validate() const {
    return validate(m_options);
}

QList<ImportIssue> BiopolymerImportSession::validate(const ImportOptions& options) const {
    QList<ImportIssue> issues = m_issues;
    
    // Re-validate with new options if different
    if (options.autoResolveAmbiguous != m_options.autoResolveAmbiguous ||
        options.defaultPolymerType != m_options.defaultPolymerType) {
        
        for (int i = 0; i < m_parsedChains.size(); i++) {
            const ParsedChain& chain = m_parsedChains[i];
            QList<ImportIssue> chainIssues = validateChain(chain, i);
            for (const ImportIssue& ci : chainIssues) {
                if (ci.code == QLatin1String("INVALID_CHAIN_CHEMISTRY")) {
                    bool hasBlockingForChain = false;
                    for (const ImportIssue& existing : issues) {
                        if (existing.blocksCommit() && existing.location.recordIndex == i) {
                            hasBlockingForChain = true;
                            break;
                        }
                    }
                    if (hasBlockingForChain) continue;
                }
                issues.append(ci);
            }
            
            for (int j = 0; j < chain.monomers.size(); j++) {
                const ParsedMonomer& monomer = chain.monomers[j];
                
                // Check for ambiguous symbols with new settings
                if (isAmbiguousSymbol(monomer.symbol) && !options.autoResolveAmbiguous) {
                    // Find if we already have this issue
                    bool alreadyReported = false;
                    for (const ImportIssue& issue : issues) {
                        if (issue.code == "AMBIGUOUS_SYMBOL" &&
                            issue.location.line == monomer.location.line &&
                            issue.location.column == monomer.location.column) {
                            alreadyReported = true;
                            break;
                        }
                    }
                    
                    if (!alreadyReported) {
                        issues.append({
                            ImportIssueSeverity::Error, "AMBIGUOUS_SYMBOL",
                            QString("Ambiguous symbol '%1' requires resolution").arg(monomer.symbol),
                            monomer.location,
                            "Resolve to a specific monomer"
                        });
                    }
                }
            }
        }
    }
    
    return issues;
}

bool BiopolymerImportSession::canCommit() const {
    if (!m_isParsed || !m_parseSuccess) {
        return false;
    }
    
    // Check for blocking issues
    for (const ImportIssue& issue : m_issues) {
        if (issue.blocksCommit()) {
            return false;
        }
    }
    
    // Check for unsupported chemistry if not allowed
    if (!m_options.allowPartialImport && m_unsupportedFeatures.size() > 0) {
        return false;
    }
    
    return true;
}

// ========== Draft Access ==========

QList<ParsedChain> BiopolymerImportSession::parsedChains() const {
    return m_parsedChains;
}

ParsedChain* BiopolymerImportSession::parsedChain(int index) {
    if (index >= 0 && index < m_parsedChains.size()) {
        return &m_parsedChains[index];
    }
    return nullptr;
}

const ParsedChain* BiopolymerImportSession::parsedChain(int index) const {
    if (index >= 0 && index < m_parsedChains.size()) {
        return &m_parsedChains[index];
    }
    return nullptr;
}

ParsedChain* BiopolymerImportSession::parsedChainByName(const QString& name) {
    for (auto& chain : m_parsedChains) {
        if (chain.name == name || chain.originalName == name) {
            return &chain;
        }
    }
    return nullptr;
}

const ParsedChain* BiopolymerImportSession::parsedChainByName(const QString& name) const {
    for (const auto& chain : m_parsedChains) {
        if (chain.name == name || chain.originalName == name) {
            return &chain;
        }
    }
    return nullptr;
}

int BiopolymerImportSession::monomerCount() const {
    int count = 0;
    for (const auto& chain : m_parsedChains) {
        count += chain.monomers.size();
    }
    return count;
}

QList<ImportIssue> BiopolymerImportSession::allIssues() const {
    return m_issues;
}

QList<ImportIssue> BiopolymerImportSession::issuesForChain(int chainIndex) const {
    QList<ImportIssue> result;
    for (const ImportIssue& issue : m_issues) {
        if (issue.location.recordIndex == chainIndex) {
            result.append(issue);
        }
    }
    return result;
}

QList<ImportIssue> BiopolymerImportSession::issuesForMonomer(int chainIndex, int monomerIndex) const {
    QList<ImportIssue> result;
    const ParsedChain* chain = parsedChain(chainIndex);
    if (!chain || monomerIndex < 0 || monomerIndex >= chain->monomers.size()) {
        return result;
    }
    
    const ParsedMonomer& monomer = chain->monomers[monomerIndex];
    for (const ImportIssue& issue : m_issues) {
        if (issue.location.recordIndex == chainIndex &&
            issue.location.line == monomer.location.line &&
            issue.location.column == monomer.location.column) {
            result.append(issue);
        }
    }
    return result;
}

// ========== Ambiguity Resolution ==========

QList<ParsedMonomer*> BiopolymerImportSession::ambiguousSymbols() {
    QList<ParsedMonomer*> result;
    for (auto& chain : m_parsedChains) {
        for (auto& monomer : chain.monomers) {
            if (monomer.isAmbiguous && !monomer.isSupported) {
                result.append(&monomer);
            }
        }
    }
    return result;
}

void BiopolymerImportSession::recomputeParseEligibility() {
    if (!m_isParsed || m_parsedChains.isEmpty()) {
        m_parseSuccess = false;
        return;
    }
    if (!m_options.allowPartialImport && !m_unsupportedFeatures.isEmpty()) {
        m_parseSuccess = false;
        return;
    }
    for (const ImportIssue& issue : m_issues) {
        if (issue.blocksCommit()) {
            m_parseSuccess = false;
            return;
        }
    }
    for (const ParsedChain& chain : m_parsedChains) {
        if (chain.monomers.isEmpty()) {
            m_parseSuccess = false;
            return;
        }
        for (const ParsedMonomer& m : chain.monomers) {
            if (!m.isSupported || (!m_options.autoResolveAmbiguous && m.isAmbiguous)) {
                m_parseSuccess = false;
                return;
            }
        }
    }
    m_parseSuccess = true;
}

bool BiopolymerImportSession::resolveAmbiguousSymbol(int chainIndex, int monomerIndex, 
                                                    const QString& resolvedSymbol) {
    if (chainIndex < 0 || chainIndex >= m_parsedChains.size()) {
        return false;
    }
    
    ParsedChain& chain = m_parsedChains[chainIndex];
    if (monomerIndex < 0 || monomerIndex >= chain.monomers.size()) {
        return false;
    }
    
    ParsedMonomer& monomer = chain.monomers[monomerIndex];
    const QString normSym = resolvedSymbol.trimmed().toUpper();
    if (normSym.isEmpty()) {
        return false;
    }
    
    // Validate resolved symbol against the chain's polymer type
    if (chain.polymerType != PolymerType::Unknown) {
        if (!isValidMonomerForType(normSym, chain.polymerType)) {
            return false;
        }
    } else if (!isValidMonomerForType(normSym, PolymerType::Peptide) &&
               !isValidMonomerForType(normSym, PolymerType::DNA) &&
               !isValidMonomerForType(normSym, PolymerType::RNA)) {
        return false;
    }
    
    // Update the monomer
    monomer.resolvedSymbol = normSym;
    monomer.symbol = normSym;
    monomer.isAmbiguous = false;
    monomer.isSupported = true;
    
    // Remove ambiguity issues for this monomer
    QList<ImportIssue> newIssues;
    for (const ImportIssue& issue : m_issues) {
        if (issue.location.recordIndex == chainIndex &&
            issue.location.line == monomer.location.line &&
            issue.location.column == monomer.location.column &&
            issue.code == "AMBIGUOUS_SYMBOL") {
            continue;
        }
        newIssues.append(issue);
    }
    m_issues = newIssues;
    
    // Only infer polymer type if it was Unknown; never coerce RNA/Peptide to DNA
    if (chain.polymerType == PolymerType::Unknown) {
        QString seq;
        for (const ParsedMonomer& m : chain.monomers) seq.append(m.symbol);
        chain.polymerType = inferChainPolymerType(seq, PolymerType::Unknown);
        chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);
    }
    recomputeParseEligibility();
    ++m_draftRevision;
    return true;
}

int BiopolymerImportSession::autoResolveAllAmbiguous() {
    int resolvedCount = 0;
    QSet<QPair<int, QPair<int, int>>> resolvedLocations;
    
    for (int ci = 0; ci < m_parsedChains.size(); ++ci) {
        ParsedChain& chain = m_parsedChains[ci];
        for (auto& monomer : chain.monomers) {
            if (monomer.isAmbiguous && !monomer.isSupported) {
                const QString resolved = resolveAmbiguousSymbol(monomer.originalSymbol, chain.polymerType);
                if (!resolved.isEmpty()) {
                    monomer.resolvedSymbol = resolved;
                    monomer.symbol = resolved;
                    monomer.isAmbiguous = false;
                    monomer.isSupported = true;
                    resolvedLocations.insert(qMakePair(ci, qMakePair(monomer.location.line, monomer.location.column)));
                    ++resolvedCount;
                }
            }
        }
        if (chain.polymerType == PolymerType::Unknown) {
            QString seq;
            for (const ParsedMonomer& m : chain.monomers) seq.append(m.symbol);
            chain.polymerType = inferChainPolymerType(seq, PolymerType::Unknown);
            chain.polymerTypeStr = BiopolymerState::polymerTypeToString(chain.polymerType);
        }
    }
    
    if (!resolvedLocations.isEmpty()) {
        QList<ImportIssue> keptIssues;
        keptIssues.reserve(m_issues.size());
        for (const ImportIssue& issue : m_issues) {
            if (issue.code == "AMBIGUOUS_SYMBOL" &&
                resolvedLocations.contains(qMakePair(issue.location.recordIndex,
                                                     qMakePair(issue.location.line, issue.location.column)))) {
                continue;
            }
            keptIssues.append(issue);
        }
        m_issues = keptIssues;
        ++m_draftRevision;
    }
    recomputeParseEligibility();
    return resolvedCount;
}

// ========== Preview ==========

ImportPreview BiopolymerImportSession::generatePreview() const {
    ImportPreview preview;

    if (!m_isParsed) {
        preview.commitBlocked = true;
        return preview;
    }

    preview.chainCount = m_parsedChains.size();

    for (const ParsedChain& chain : m_parsedChains) {
        PreviewChain previewChain;
        previewChain.name = chain.name;
        previewChain.polymerType = chain.polymerType;
        previewChain.residueCount = chain.monomers.size();

        int atomCount = 0;
        const IndigoMonomerAdapter adapter;
        for (const ParsedMonomer& monomer : chain.monomers) {
            const QString sym = monomer.resolvedSymbol.isEmpty() ? monomer.symbol : monomer.resolvedSymbol;
            const MonomerTemplate* tpl = adapter.templateForSymbol(sym, chain.polymerType);
            atomCount += (tpl && !tpl->atomLabels.isEmpty()) ? tpl->atomLabels.size() : 10;
        }
        const int bondCount = std::max(0, atomCount - static_cast<int>(chain.monomers.size()));

        previewChain.estimatedAtomCount = atomCount;
        previewChain.hasErrors = false;
        previewChain.hasWarnings = false;

        for (const ImportIssue& issue : m_issues) {
            const bool matches = (issue.location.recordIndex >= 0)
                ? (issue.location.recordIndex == chain.recordIndex)
                : (!issue.location.recordId.isEmpty() && issue.location.recordId == chain.recordId);
            if (matches) {
                if (issue.blocksCommit()) previewChain.hasErrors = true;
                else previewChain.hasWarnings = true;
            }
        }

        preview.chains.append(previewChain);
        preview.residueCount += previewChain.residueCount;
        preview.estimatedAtomCount += previewChain.estimatedAtomCount;
        preview.estimatedBondCount += bondCount;
    }

    preview.commitBlocked = !canCommit();
    preview.blockingIssues = this->blockingIssues();
    preview.warnings = this->warnings();
    return preview;
}

PreviewChain BiopolymerImportSession::estimateChainPreview(const ParsedChain& chain) {
    PreviewChain previewChain;
    previewChain.name = chain.name;
    previewChain.polymerType = chain.polymerType;
    previewChain.residueCount = chain.monomers.size();
    
    int atomCount = 0;
    for (const ParsedMonomer& monomer : chain.monomers) {
        if (isValidAminoAcid(monomer.symbol) || isValidAminoAcid(monomer.resolvedSymbol)) {
            atomCount += 15;
        } else if (isValidNucleotide(monomer.symbol) || isValidNucleotide(monomer.resolvedSymbol)) {
            atomCount += 25;
        } else {
            atomCount += 10;
        }
    }
    
    previewChain.estimatedAtomCount = atomCount;
    previewChain.hasErrors = false;
    previewChain.hasWarnings = false;
    
    return previewChain;
}

// ========== Commit ==========

bool BiopolymerImportSession::commitToState(BiopolymerState& state, 
                                           EditableMolecule& molecule) const {
    return commitToState(state, molecule, nullptr);
}

bool BiopolymerImportSession::commitToState(BiopolymerState& state,
                                           EditableMolecule& molecule,
                                           const ProgressCallback& progress) const {
    if (!canCommit() || m_parsedChains.isEmpty()) {
        return false;
    }

    const MoleculeSnapshot beforeMol = molecule.untrackedSnapshot();
    const BiopolymerState beforeBio(state);
    const IndigoMonomerAdapter adapter;

    const int totalSteps = m_parsedChains.size();
    for (int idx = 0; idx < m_parsedChains.size(); ++idx) {
        const ParsedChain& chain = m_parsedChains[idx];
        if (progress) {
            progress(idx, totalSteps, QStringLiteral("Expanding chain '%1'").arg(chain.name));
        }

        QStringList symbols;
        symbols.reserve(chain.monomers.size());
        for (const ParsedMonomer& monomer : chain.monomers) {
            const QString sym = monomer.resolvedSymbol.isEmpty() ? monomer.symbol : monomer.resolvedSymbol;
            symbols.append(sym);
        }

        ChainExpansionOptions opts;
        opts.chainName = chain.name;
        opts.has5PrimePhosphate = chain.has5PrimePhosphate;
        opts.has3PrimePhosphate = chain.has3PrimePhosphate;
        opts.bondLength = 1.5;
        opts.centerX = 0.0;
        opts.centerY = static_cast<double>(idx) * 24.0;

        const ChainExpansionResult expanded = adapter.expandChain(molecule, state, chain.polymerType, symbols, opts);
        if (!expanded.success) {
            molecule.restore(beforeMol);
            state = beforeBio;
            return false;
        }
    }

    ImportProvenance provenance;
    provenance.sourceFormat = ImportFormatRegistry::formatName(m_format);
    provenance.sourceText = m_sourceText;
    provenance.importTime = QDateTime::currentDateTime();
    provenance.unsupportedFeatures = m_unsupportedFeatures;
    provenance.fullyMapped = true;
    state.setImportProvenance(provenance);
    return true;
}

int BiopolymerImportSession::commitChain(const ParsedChain& chain, 
                                        BiopolymerState& state, 
                                        EditableMolecule& molecule,
                                        const ProgressCallback& progress,
                                        int& currentStep) const {
    // Add chain to biopolymer state
    int chainId = state.addChain(chain.name, chain.polymerType);
    
    // Position tracking
    QList<QPointF> positions;
    double x = 0.0;
    double y = 0.0;
    
    // Create residues
    for (int i = 0; i < chain.monomers.size(); i++) {
        const ParsedMonomer& monomer = chain.monomers[i];
        
        if (progress) {
            currentStep++;
            progress(currentStep, -1, 
                    QString("Creating residue %1/%2 in chain '%3'")
                        .arg(i + 1).arg(chain.monomers.size()).arg(chain.name));
        }
        
        // Get the symbol to use
        QString symbol = monomer.resolvedSymbol.isEmpty() ? monomer.symbol : monomer.resolvedSymbol;
        
        // Create monomer identity
        MonomerIdentity identity;
        identity.symbol = symbol;
        identity.alias = IndigoMonomerAdapter::monomerAlias(symbol, chain.polymerType);
        identity.monomerClass = (chain.polymerType == PolymerType::Peptide) ? "AminoAcid" : "Base";
        identity.ambiguous = monomer.isAmbiguous;
        identity.stereochemistry = "L"; // Default for now
        
        // Add residue to chain
        int residueId = state.addResidue(chainId, identity, i + 1);
        
        // Create atoms for this residue
        QList<AtomId> atomIds = createMonomerAtoms(residueId, monomer, molecule, x, y);
        
        // Set residue atoms
        state.setResidueAtoms(residueId, atomIds);
        
        // Position for next residue
        x += 3.0; // Bond length
        positions.append(QPointF(x, y));
    }
    
    // Create connections between residues
    for (int i = 0; i < chain.monomers.size() - 1; i++) {
        int fromResidueId = state.residueIdsInChain(chainId)[i];
        int toResidueId = state.residueIdsInChain(chainId)[i + 1];
        
        // Find atoms to connect
        // For now, we'll just create a placeholder bond
        // In a real implementation, we'd find the correct atoms based on monomer templates
        
        if (!state.atomsOwnedByResidue(fromResidueId).isEmpty() && 
            !state.atomsOwnedByResidue(toResidueId).isEmpty()) {
            
            AtomId fromAtom = state.atomsOwnedByResidue(fromResidueId).first();
            AtomId toAtom = state.atomsOwnedByResidue(toResidueId).first();
            
            BondId bondId = molecule.addBond(fromAtom, toAtom, 1); // Single bond
            
            // Set connection in biopolymer state
            QString connectionType = (chain.polymerType == PolymerType::Peptide) ? "peptide" : "phosphodiester";
            state.setResidueConnection(fromResidueId, toResidueId, bondId, connectionType);
        }
    }
    
    return chainId;
}

QList<AtomId> BiopolymerImportSession::createMonomerAtoms(int residueId, 
                                                         const ParsedMonomer& monomer,
                                                         EditableMolecule& molecule,
                                                         double x, double y) const {
    QList<AtomId> atomIds;
    
    QString symbol = monomer.resolvedSymbol.isEmpty() ? monomer.symbol : monomer.resolvedSymbol;
    static const QHash<QString, QString> kSingleToPseudo = {
        {QStringLiteral("A"), QStringLiteral("Ala")}, {QStringLiteral("C"), QStringLiteral("Cys")},
        {QStringLiteral("D"), QStringLiteral("Asp")}, {QStringLiteral("E"), QStringLiteral("Glu")},
        {QStringLiteral("F"), QStringLiteral("Phe")}, {QStringLiteral("G"), QStringLiteral("Gly")},
        {QStringLiteral("H"), QStringLiteral("His")}, {QStringLiteral("I"), QStringLiteral("Ile")},
        {QStringLiteral("K"), QStringLiteral("Lys")}, {QStringLiteral("L"), QStringLiteral("Leu")},
        {QStringLiteral("M"), QStringLiteral("Met")}, {QStringLiteral("N"), QStringLiteral("Asn")},
        {QStringLiteral("P"), QStringLiteral("Pro")}, {QStringLiteral("Q"), QStringLiteral("Gln")},
        {QStringLiteral("R"), QStringLiteral("Arg")}, {QStringLiteral("S"), QStringLiteral("Ser")},
        {QStringLiteral("T"), QStringLiteral("Thr")}, {QStringLiteral("U"), QStringLiteral("Ura")},
        {QStringLiteral("V"), QStringLiteral("Val")}, {QStringLiteral("W"), QStringLiteral("Trp")},
        {QStringLiteral("Y"), QStringLiteral("Tyr")}, {QStringLiteral("X"), QStringLiteral("Xaa")},
    };
    const QString pseudoLabel = kSingleToPseudo.value(symbol.toUpper(), symbol);

    // Add a central monomer pseudoatom using its unambiguous 3-letter alias
    AtomId centralAtom = molecule.addPseudoAtom(pseudoLabel, x, y);
    if (centralAtom < 0) {
        centralAtom = molecule.addAtom(QStringLiteral("C"), x, y);
    }
    atomIds.append(centralAtom);
    
    // Add side chain atoms based on monomer type
    // This is a placeholder - real implementation would use monomer templates
    
    if (symbol == "Gly" || symbol == "A" || symbol == "G" || symbol == "C" || symbol == "T" || symbol == "U") {
        // Simple representation for glycine and nucleotides
        // For now, just add a few atoms in a simple pattern
        atomIds.append(molecule.addAtom("C", x + 1.0, y + 0.5));
        atomIds.append(molecule.addAtom("O", x + 1.0, y - 0.5));
        
        // Connect them
        molecule.addBond(centralAtom, atomIds[1], 1);
        molecule.addBond(centralAtom, atomIds[2], 1);
    } else {
        // Standard amino acid - add side chain
        atomIds.append(molecule.addAtom("C", x + 1.0, y + 0.5));
        atomIds.append(molecule.addAtom("C", x + 2.0, y + 0.5));
        atomIds.append(molecule.addAtom("O", x + 3.0, y + 0.5));
        
        // Connect them
        molecule.addBond(centralAtom, atomIds[1], 1);
        molecule.addBond(atomIds[1], atomIds[2], 1);
        molecule.addBond(atomIds[2], atomIds[3], 1);
    }
    
    return atomIds;
}

// ========== State Queries ==========

bool BiopolymerImportSession::hasValidData() const {
    return m_isParsed && m_parseSuccess && !m_parsedChains.isEmpty();
}

bool BiopolymerImportSession::hasErrors() const {
    for (const ImportIssue& issue : m_issues) {
        if (issue.severity == ImportIssueSeverity::Error) {
            return true;
        }
    }
    return false;
}

bool BiopolymerImportSession::hasWarnings() const {
    for (const ImportIssue& issue : m_issues) {
        if (issue.severity == ImportIssueSeverity::Warning) {
            return true;
        }
    }
    return false;
}

bool BiopolymerImportSession::hasUnsupportedFeatures() const {
    return !m_unsupportedFeatures.isEmpty();
}

QSet<QString> BiopolymerImportSession::unsupportedFeatures() const {
    return m_unsupportedFeatures;
}

// ========== Options ==========

ImportOptions BiopolymerImportSession::options() const {
    return m_options;
}

void BiopolymerImportSession::setOptions(const ImportOptions& options) {
    m_options = options;
    ++m_draftRevision;
    clearParseState();
}

// ========== Reset ==========

void BiopolymerImportSession::reset() {
    m_sourceText.clear();
    m_parsedChains.clear();
    m_issues.clear();
    m_unsupportedFeatures.clear();
    m_format = ImportFormat::Unknown;
    m_formatExplicit = false;
    m_isParsed = false;
    m_parseSuccess = false;
    ++m_draftRevision;
}

// ========== Helper Methods ==========

QList<ImportIssue> BiopolymerImportSession::blockingIssues() const {
    QList<ImportIssue> blocking;
    for (const ImportIssue& issue : m_issues) {
        if (issue.blocksCommit()) {
            blocking.append(issue);
        }
    }
    return blocking;
}

QList<ImportIssue> BiopolymerImportSession::warnings() const {
    QList<ImportIssue> result;
    for (const ImportIssue& issue : m_issues) {
        if (!issue.blocksCommit()) {
            result.append(issue);
        }
    }
    return result;
}

// ========== Static Validation Methods ==========

bool BiopolymerImportSession::isValidMonomerForType(const QString& symbol, PolymerType type) {
    if (!BiopolymerState::isPolymerTypeSupported(type)) return false;
    static const IndigoMonomerAdapter adapter;
    const MonomerTemplate* tpl = adapter.templateForSymbol(symbol, type);
    return tpl != nullptr && !tpl->ambiguous;
}

bool BiopolymerImportSession::isAmbiguousSymbolForType(const QString& symbol, PolymerType type) {
    if (!BiopolymerState::isPolymerTypeSupported(type)) return false;
    static const IndigoMonomerAdapter adapter;
    const MonomerTemplate* tpl = adapter.templateForSymbol(symbol, type);
    return tpl != nullptr && tpl->ambiguous;
}

bool BiopolymerImportSession::isValidAminoAcid(const QString& symbol) {
    static const QSet<QString> validAminoAcids = {
        "A", "R", "N", "D", "C", "E", "Q", "G", "H", "I",
        "L", "K", "M", "F", "P", "S", "T", "W", "Y", "V",
        "ALA", "ARG", "ASN", "ASP", "CYS", "GLU", "GLN", "GLY", "HIS", "ILE",
        "LEU", "LYS", "MET", "PHE", "PRO", "SER", "THR", "TRP", "TYR", "VAL"
    };
    return validAminoAcids.contains(symbol.trimmed().toUpper());
}

bool BiopolymerImportSession::isValidNucleotide(const QString& symbol) {
    static const QSet<QString> validNucleotides = {
        "A", "G", "C", "T", "U",
        "DA", "DG", "DC", "DT", "DU",
        "RA", "RG", "RC", "RU",
        "ADE", "GUA", "CYT", "THY", "URA",
        "ADENINE", "GUANINE", "CYTOSINE", "THYMINE", "URACIL"
    };
    return validNucleotides.contains(symbol.trimmed().toUpper());
}

bool BiopolymerImportSession::isAmbiguousSymbol(const QString& symbol) {
    static const QSet<QString> ambiguousSymbols = {
        "B", "Z", "X", "N", "J", "O", "U"
    };
    return ambiguousSymbols.contains(symbol.toUpper());
}

QSet<QString> BiopolymerImportSession::validAminoAcidSymbols() {
    return {
        "A", "R", "N", "D", "C", "E", "Q", "G", "H", "I",
        "L", "K", "M", "F", "P", "S", "T", "W", "Y", "V"
    };
}

QSet<QString> BiopolymerImportSession::validNucleotideSymbols() {
    return {"A", "G", "C", "T", "U"};
}

QSet<QString> BiopolymerImportSession::ambiguousSymbolNames() {
    return {"B", "Z", "X", "N", "J", "O", "U"};
}

QString BiopolymerImportSession::resolveAmbiguousSymbol(const QString& symbol, 
                                                        PolymerType polymerType) {
    // Default resolution rules
    // For peptides: X -> Ala (most common), B -> Asx (Asn/Asp), Z -> Glx (Gln/Glu)
    // For nucleotides: N -> A (adenine), etc.
    
    QString upper = symbol.toUpper();
    
    if (polymerType == PolymerType::Peptide || polymerType == PolymerType::Unknown) {
        if (upper == "X") return "A"; // Ala
        if (upper == "B") return "N"; // Asn (Asn or Asp)
        if (upper == "Z") return "Q"; // Gln (Gln or Glu)
    } else if (polymerType == PolymerType::DNA || polymerType == PolymerType::RNA) {
        if (upper == "N") return "A";
        if (upper == "X") return "A";
        if (upper == "B") return "G"; // In IUPAC, B = C/G/T (not A)
    }
    
    return ""; // Cannot resolve
}

QString BiopolymerImportSession::normalizeSequence(const QString& sequence) {
    QString result;
    for (QChar c : sequence) {
        if (!c.isSpace() && c != '-' && c != '_' && c != '.' && c != ',') {
            result.append(c.toUpper());
        }
    }
    return result;
}

// ========== Format Registry ==========

QMap<ImportFormat, ImportFormatRegistry::FormatInfo>& ImportFormatRegistry::registry() {
    static QMap<ImportFormat, FormatInfo> instance = []() {
        QMap<ImportFormat, FormatInfo> m;
        m.insert(ImportFormat::FASTA, {
            QStringLiteral("FASTA"),
            [](const QString& text, const ImportOptions& options) {
                return BiopolymerImportSession::parseFasta(text, options);
            }
        });
        m.insert(ImportFormat::Sequence, {
            QStringLiteral("Sequence"),
            [](const QString& text, const ImportOptions& options) {
                return BiopolymerImportSession::parseSequence(text, options);
            }
        });
        m.insert(ImportFormat::Simple, {
            QStringLiteral("Simple"),
            [](const QString& text, const ImportOptions& options) {
                return BiopolymerImportSession::parseSimple(text, options);
            }
        });
        m.insert(ImportFormat::HELM, {
            QStringLiteral("HELM"),
            [](const QString& text, const ImportOptions& options) {
                return BiopolymerImportSession::parseHelm(text, options);
            }
        });
        m.insert(ImportFormat::IDT, {
            QStringLiteral("IDT"),
            [](const QString& text, const ImportOptions& options) {
                return BiopolymerImportSession::parseIdt(text, options);
            }
        });
        m.insert(ImportFormat::AxoLabs, {
            QStringLiteral("AxoLabs"),
            [](const QString& text, const ImportOptions& options) {
                return BiopolymerImportSession::parseAxoLabs(text, options);
            }
        });
        return m;
    }();
    return instance;
}

void ImportFormatRegistry::registerParser(ImportFormat format, const QString& name,
                                         const FormatParser& parser) {
    registry()[format] = {name, parser};
}

ImportFormatRegistry::FormatParser ImportFormatRegistry::getParser(ImportFormat format) {
    auto it = registry().find(format);
    if (it != registry().end()) {
        return it->parser;
    }
    return nullptr;
}

QList<ImportFormat> ImportFormatRegistry::allFormats() {
    return registry().keys();
}

QString ImportFormatRegistry::formatName(ImportFormat format) {
    auto it = registry().find(format);
    if (it != registry().end()) {
        return it->name;
    }
    return "Unknown";
}

ImportFormat ImportFormatRegistry::formatByName(const QString& name) {
    const QString trimmed = name.trimmed();
    for (auto it = registry().begin(); it != registry().end(); ++it) {
        if (it->name.compare(trimmed, Qt::CaseInsensitive) == 0) {
            return it.key();
        }
    }
    return ImportFormat::Unknown;
}

// ========== Serialization Support ==========

QMap<QString, QVariant> BiopolymerImportSession::toJson() const {
    QMap<QString, QVariant> json;
    json["sourceText"] = m_sourceText;
    json["format"] = static_cast<int>(m_format);
    json["formatExplicit"] = m_formatExplicit;
    json["isParsed"] = m_isParsed;
    json["parseSuccess"] = m_parseSuccess;
    
    // Serialize options
    QMap<QString, QVariant> optionsJson;
    optionsJson["autoResolveAmbiguous"] = m_options.autoResolveAmbiguous;
    optionsJson["defaultPolymerType"] = static_cast<int>(m_options.defaultPolymerType);
    optionsJson["createMultipleChains"] = m_options.createMultipleChains;
    optionsJson["preserveRecordBoundaries"] = m_options.preserveRecordBoundaries;
    optionsJson["validateStereochemistry"] = m_options.validateStereochemistry;
    optionsJson["detectUnsupportedFeatures"] = m_options.detectUnsupportedFeatures;
    optionsJson["allowPartialImport"] = m_options.allowPartialImport;
    json["options"] = optionsJson;
    
    // Serialize parsed chains
    QList<QVariant> chainsJson;
    for (const ParsedChain& chain : m_parsedChains) {
        QMap<QString, QVariant> chainJson;
        chainJson["name"] = chain.name;
        chainJson["originalName"] = chain.originalName;
        chainJson["polymerType"] = static_cast<int>(chain.polymerType);
        chainJson["polymerTypeStr"] = chain.polymerTypeStr;
        chainJson["recordIndex"] = chain.recordIndex;
        chainJson["recordId"] = chain.recordId;
        chainJson["description"] = chain.description;
        chainJson["isValid"] = chain.isValid;
        chainJson["invalidityReason"] = chain.invalidityReason;
        
        // Serialize header location
        QMap<QString, QVariant> headerLocJson;
        headerLocJson["line"] = chain.headerLocation.line;
        headerLocJson["column"] = chain.headerLocation.column;
        headerLocJson["recordIndex"] = chain.headerLocation.recordIndex;
        headerLocJson["recordId"] = chain.headerLocation.recordId;
        chainJson["headerLocation"] = headerLocJson;
        
        // Serialize body location
        QMap<QString, QVariant> bodyLocJson;
        bodyLocJson["line"] = chain.bodyLocation.line;
        bodyLocJson["column"] = chain.bodyLocation.column;
        bodyLocJson["recordIndex"] = chain.bodyLocation.recordIndex;
        bodyLocJson["recordId"] = chain.bodyLocation.recordId;
        chainJson["bodyLocation"] = bodyLocJson;
        
        // Serialize monomers
        QList<QVariant> monomersJson;
        for (const ParsedMonomer& monomer : chain.monomers) {
            QMap<QString, QVariant> monomerJson;
            monomerJson["symbol"] = monomer.symbol;
            monomerJson["originalSymbol"] = monomer.originalSymbol;
            monomerJson["position"] = monomer.position;
            monomerJson["isAmbiguous"] = monomer.isAmbiguous;
            monomerJson["isSupported"] = monomer.isSupported;
            monomerJson["resolvedSymbol"] = monomer.resolvedSymbol;
            
            // Serialize location
            QMap<QString, QVariant> locJson;
            locJson["line"] = monomer.location.line;
            locJson["column"] = monomer.location.column;
            locJson["recordIndex"] = monomer.location.recordIndex;
            locJson["recordId"] = monomer.location.recordId;
            monomerJson["location"] = locJson;
            
            monomersJson.append(monomerJson);
        }
        chainJson["monomers"] = monomersJson;
        
        chainsJson.append(chainJson);
    }
    json["chains"] = chainsJson;
    
    // Serialize issues
    QList<QVariant> issuesJson;
    for (const ImportIssue& issue : m_issues) {
        QMap<QString, QVariant> issueJson;
        issueJson["severity"] = static_cast<int>(issue.severity);
        issueJson["code"] = issue.code;
        issueJson["message"] = issue.message;
        issueJson["suggestion"] = issue.suggestion;
        
        QMap<QString, QVariant> locJson;
        locJson["line"] = issue.location.line;
        locJson["column"] = issue.location.column;
        locJson["recordIndex"] = issue.location.recordIndex;
        locJson["recordId"] = issue.location.recordId;
        issueJson["location"] = locJson;
        
        issuesJson.append(issueJson);
    }
    json["issues"] = issuesJson;
    
    // Serialize unsupported features
    QList<QVariant> unsupportedJson;
    for (const QString& feature : m_unsupportedFeatures) {
        unsupportedJson.append(feature);
    }
    json["unsupportedFeatures"] = unsupportedJson;
    
    return json;
}

BiopolymerImportSession BiopolymerImportSession::fromJson(const QMap<QString, QVariant>& json) {
    BiopolymerImportSession session;
    
    session.m_sourceText = json.value("sourceText").toString();
    session.m_format = static_cast<ImportFormat>(json.value("format").toInt());
    session.m_formatExplicit = json.value("formatExplicit").toBool();
    session.m_isParsed = json.value("isParsed").toBool();
    session.m_parseSuccess = json.value("parseSuccess").toBool();
    
    // Deserialize options
    QMap<QString, QVariant> optionsJson = json.value("options").toMap();
    session.m_options.autoResolveAmbiguous = optionsJson.value("autoResolveAmbiguous").toBool();
    session.m_options.defaultPolymerType = static_cast<PolymerType>(optionsJson.value("defaultPolymerType").toInt());
    session.m_options.createMultipleChains = optionsJson.value("createMultipleChains").toBool();
    session.m_options.preserveRecordBoundaries = optionsJson.value("preserveRecordBoundaries").toBool();
    session.m_options.validateStereochemistry = optionsJson.value("validateStereochemistry").toBool();
    session.m_options.detectUnsupportedFeatures = optionsJson.value("detectUnsupportedFeatures").toBool();
    session.m_options.allowPartialImport = optionsJson.value("allowPartialImport").toBool();
    
    // Deserialize chains
    QList<QVariant> chainsJson = json.value("chains").toList();
    for (const QVariant& chainVar : chainsJson) {
        QMap<QString, QVariant> chainJson = chainVar.toMap();
        ParsedChain chain;
        
        chain.name = chainJson.value("name").toString();
        chain.originalName = chainJson.value("originalName").toString();
        chain.polymerType = static_cast<PolymerType>(chainJson.value("polymerType").toInt());
        chain.polymerTypeStr = chainJson.value("polymerTypeStr").toString();
        chain.recordIndex = chainJson.value("recordIndex").toInt();
        chain.recordId = chainJson.value("recordId").toString();
        chain.description = chainJson.value("description").toString();
        chain.isValid = chainJson.value("isValid").toBool();
        chain.invalidityReason = chainJson.value("invalidityReason").toString();
        
        // Deserialize header location
        QMap<QString, QVariant> headerLocJson = chainJson.value("headerLocation").toMap();
        chain.headerLocation.line = headerLocJson.value("line").toInt();
        chain.headerLocation.column = headerLocJson.value("column").toInt();
        chain.headerLocation.recordIndex = headerLocJson.value("recordIndex").toInt();
        chain.headerLocation.recordId = headerLocJson.value("recordId").toString();
        
        // Deserialize body location
        QMap<QString, QVariant> bodyLocJson = chainJson.value("bodyLocation").toMap();
        chain.bodyLocation.line = bodyLocJson.value("line").toInt();
        chain.bodyLocation.column = bodyLocJson.value("column").toInt();
        chain.bodyLocation.recordIndex = bodyLocJson.value("recordIndex").toInt();
        chain.bodyLocation.recordId = bodyLocJson.value("recordId").toString();
        
        // Deserialize monomers
        QList<QVariant> monomersJson = chainJson.value("monomers").toList();
        for (const QVariant& monomerVar : monomersJson) {
            QMap<QString, QVariant> monomerJson = monomerVar.toMap();
            ParsedMonomer monomer;
            
            monomer.symbol = monomerJson.value("symbol").toString();
            monomer.originalSymbol = monomerJson.value("originalSymbol").toString();
            monomer.position = monomerJson.value("position").toInt();
            monomer.isAmbiguous = monomerJson.value("isAmbiguous").toBool();
            monomer.isSupported = monomerJson.value("isSupported").toBool();
            monomer.resolvedSymbol = monomerJson.value("resolvedSymbol").toString();
            
            // Deserialize location
            QMap<QString, QVariant> locJson = monomerJson.value("location").toMap();
            monomer.location.line = locJson.value("line").toInt();
            monomer.location.column = locJson.value("column").toInt();
            monomer.location.recordIndex = locJson.value("recordIndex").toInt();
            monomer.location.recordId = locJson.value("recordId").toString();
            
            chain.monomers.append(monomer);
        }
        
        session.m_parsedChains.append(chain);
    }
    
    // Deserialize issues
    QList<QVariant> issuesJson = json.value("issues").toList();
    for (const QVariant& issueVar : issuesJson) {
        QMap<QString, QVariant> issueJson = issueVar.toMap();
        ImportIssue issue;
        
        issue.severity = static_cast<ImportIssueSeverity>(issueJson.value("severity").toInt());
        issue.code = issueJson.value("code").toString();
        issue.message = issueJson.value("message").toString();
        issue.suggestion = issueJson.value("suggestion").toString();
        
        QMap<QString, QVariant> locJson = issueJson.value("location").toMap();
        issue.location.line = locJson.value("line").toInt();
        issue.location.column = locJson.value("column").toInt();
        issue.location.recordIndex = locJson.value("recordIndex").toInt();
        issue.location.recordId = locJson.value("recordId").toString();
        
        session.m_issues.append(issue);
    }
    
    // Deserialize unsupported features
    QList<QVariant> unsupportedJson = json.value("unsupportedFeatures").toList();
    for (const QVariant& featureVar : unsupportedJson) {
        session.m_unsupportedFeatures.insert(featureVar.toString());
    }
    
    return session;
}
