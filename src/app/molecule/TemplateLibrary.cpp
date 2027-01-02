#include "TemplateLibrary.h"
#include "indigo.h"
#include <QDebug>
#include <QRegularExpression>
#include <QFile>

TemplateLibrary::TemplateLibrary() {
    m_session = indigoAllocSessionId();
}

TemplateLibrary::TemplateLibrary(const QString& fgSdfPath, const QString& librarySdfPath, const QString& saltsSdfPath) {
    m_session = indigoAllocSessionId();
    reload(fgSdfPath, librarySdfPath, saltsSdfPath);
}

bool TemplateLibrary::reload(const QString& fgSdfPath, const QString& librarySdfPath, const QString& saltsSdfPath, QString* errorOut) {
    activateSession();
    QHash<QString, int> nextFgStructs;
    QHash<QString, int> nextLibStructs;
    QHash<QString, int> nextSaltsStructs;
    QList<QString> nextFgOrder;
    QList<QString> nextLibOrder;
    QList<QString> nextSaltsOrder;

    auto freeTemp = [&]() {
        for (int h : std::as_const(nextFgStructs)) indigoFree(h);
        for (int h : std::as_const(nextLibStructs)) indigoFree(h);
        for (int h : std::as_const(nextSaltsStructs)) indigoFree(h);
    };

    QStringList warnings;
    QString stepMsg;
    if (!loadSdf(fgSdfPath, nextFgStructs, nextFgOrder, &stepMsg)) {
        if (errorOut) *errorOut = stepMsg;
        freeTemp();
        return false;
    }
    if (!stepMsg.isEmpty()) warnings.append(stepMsg);
    stepMsg.clear();
    if (!loadSdf(librarySdfPath, nextLibStructs, nextLibOrder, &stepMsg)) {
        if (errorOut) *errorOut = stepMsg;
        freeTemp();
        return false;
    }
    if (!stepMsg.isEmpty()) warnings.append(stepMsg);
    stepMsg.clear();
    if (!loadSdf(saltsSdfPath, nextSaltsStructs, nextSaltsOrder, &stepMsg)) {
        if (errorOut) *errorOut = stepMsg;
        freeTemp();
        return false;
    }
    if (!stepMsg.isEmpty()) warnings.append(stepMsg);

    for (int h : std::as_const(m_fgStructs)) indigoFree(h);
    for (int h : std::as_const(m_libraryStructs)) indigoFree(h);
    for (int h : std::as_const(m_saltsStructs)) indigoFree(h);

    m_fgStructs = std::move(nextFgStructs);
    m_libraryStructs = std::move(nextLibStructs);
    m_saltsStructs = std::move(nextSaltsStructs);
    m_fgNamesInOrder = std::move(nextFgOrder);
    m_libraryNamesInOrder = std::move(nextLibOrder);
    m_saltsNamesInOrder = std::move(nextSaltsOrder);
    m_libraryBondIdx.clear();
    m_fgGroups.clear();
    m_libraryGroups.clear();

    loadLibraryBondIdx(m_libraryStructs, m_libraryBondIdx);
    loadGroupMeta(m_fgStructs, m_fgGroups);
    loadGroupMeta(m_libraryStructs, m_libraryGroups);
    ++m_reloadEpoch;
    if (errorOut) *errorOut = warnings.join(QLatin1Char('\n'));
    return true;
}

TemplateLibrary::~TemplateLibrary() {
    activateSession();
    for (int h : m_fgStructs) indigoFree(h);
    for (int h : m_libraryStructs) indigoFree(h);
    for (int h : m_saltsStructs) indigoFree(h);
    indigoFreeAllObjects();
    indigoReleaseSessionId(m_session);
}

void TemplateLibrary::activateSession() const {
    indigoSetSessionId(m_session);
}

bool TemplateLibrary::loadSdf(const QString& path, QHash<QString, int>& target, QList<QString>& order, QString* errorOut) {
    static const QRegularExpression kGLine(QStringLiteral("^G[ \\t]+\\d+[ \\t]+\\d+[ \\t]*\\r?\\n?"),
                                            QRegularExpression::MultilineOption);

    if (path.isEmpty()) return true;
    activateSession();

    // Records are split MANUALLY on the "$$$$" delimiter line, rather than via
    // indigoIterateSDFile/indigoNext, because that Indigo API pair was found (sub-project
    // 14, while adding the enumeration accessors that were the first code to ever check
    // an SDF file's record count end-to-end) to silently DROP records for reasons internal
    // to Indigo's own SDF scanner: fg.sdf has 62 real records but indigoNext only ever
    // yielded 59 of them, permanently skipping "Bz", "CCl3", and "CF3" every single run.
    // Confirmed by direct isolation: extracting one of the dropped records' exact text
    // (blank-line-stripped, G-line intact) and feeding it straight to
    // indigoLoadMoleculeFromString parses it successfully -- the record itself is fine,
    // Indigo's iterator just never hands it to the caller. Splitting the file ourselves
    // sidesteps that scanner entirely and is immune to it. Previously invisible because
    // every prior caller only ever looked up a name from the front of a file (which the
    // buggy iterator does yield correctly).
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString msg = QStringLiteral("Could not open template SDF '%1': %2").arg(path, file.errorString());
        qWarning().noquote() << "TemplateLibrary:" << msg;
        if (errorOut) *errorOut = msg;
        return false;
    }
    const QString content = QString::fromUtf8(file.readAll());
    file.close();

    static const QRegularExpression kRecordDelim(
        QStringLiteral("^\\$\\$\\$\\$[ \\t\\r]*(?:\\n|$)"),
        QRegularExpression::MultilineOption);
    int pos = 0;
    QRegularExpressionMatchIterator recordIt = kRecordDelim.globalMatch(content);
    bool more = true;
    int invalidCount = 0;
    while (more) {
        QString rawRecord;
        if (recordIt.hasNext()) {
            QRegularExpressionMatch m = recordIt.next();
            rawRecord = content.mid(pos, m.capturedStart() - pos);
            pos = m.capturedEnd();
        } else {
            rawRecord = content.mid(pos);
            more = false;
        }
        QString text = rawRecord;
        // Every record but the first is preceded by a blank line left over from the
        // previous record's "$$$$" delimiter (confirmed directly: fg.sdf line 25, right
        // after the first "$$$$" at line 24, is blank, before the second record's title
        // "Bn" on line 26). An MDL molfile's first 4 lines are fixed-position
        // (title/program-line/comment/counts), so this stray leading blank line shifts
        // everything by one and makes indigoLoadMoleculeFromString fail ("scanner:
        // BufferScanner::read() error") if left in place.
        while (text.startsWith(QLatin1Char('\n'))) {
            text.remove(0, 1);
        }
        if (text.trimmed().isEmpty()) continue;   // trailing empty chunk after the last "$$$$"
        text.remove(kGLine);
        int mol = indigoLoadMoleculeFromString(text.toUtf8().constData());
        if (mol < 0) { ++invalidCount; continue; }
        const char* name = indigoName(mol);
        if (name && *name) {
            QString qname = QString::fromUtf8(name);
            if (!target.contains(qname)) {
                target.insert(qname, mol);
                order.append(qname);
            } else {
                indigoFree(mol);   // duplicate name in the file: keep the first
            }
        } else {
            ++invalidCount;
            indigoFree(mol);
        }
    }
    if (target.isEmpty()) {
        const QString msg = QStringLiteral("Template SDF '%1' contains no valid named structures (%2 invalid record(s)).")
                                .arg(path).arg(invalidCount);
        qWarning().noquote() << "TemplateLibrary:" << msg;
        if (errorOut) *errorOut = msg;
        return false;
    }
    if (invalidCount > 0) {
        const QString msg = QStringLiteral("Skipped %1 invalid record(s) in template SDF '%2'.")
                                .arg(invalidCount).arg(path);
        qWarning().noquote() << "TemplateLibrary:" << msg;
        if (errorOut) *errorOut = msg;
    } else if (errorOut) {
        errorOut->clear();
    }
    return true;
}

void TemplateLibrary::loadLibraryBondIdx(const QHash<QString, int>& libraryStructs, QHash<QString, int>& target) {
    activateSession();
    for (auto it = libraryStructs.constBegin(); it != libraryStructs.constEnd(); ++it) {
        int mol = it.value();
        if (!indigoHasProperty(mol, "bondid")) continue;
        const char* raw = indigoGetProperty(mol, "bondid");
        if (!raw) continue;
        bool ok = false;
        int bondIdx = QString::fromUtf8(raw).toInt(&ok);
        if (!ok || bondIdx < 0 || bondIdx >= indigoCountBonds(mol)) continue;   // defensive validation
        target.insert(it.key(), bondIdx);
    }
}

void TemplateLibrary::loadGroupMeta(const QHash<QString, int>& structs, QHash<QString, QString>& target) {
    activateSession();
    for (auto it = structs.constBegin(); it != structs.constEnd(); ++it) {
        int mol = it.value();
        if (!indigoHasProperty(mol, "group")) continue;
        const char* raw = indigoGetProperty(mol, "group");
        if (!raw) continue;
        QString group = QString::fromUtf8(raw).trimmed();
        if (group.isEmpty()) continue;
        target.insert(it.key(), group);
    }
}

int TemplateLibrary::functionalGroup(const QString& name) const {
    activateSession();
    return m_fgStructs.value(name, -1);
}
int TemplateLibrary::libraryTemplate(const QString& name) const {
    activateSession();
    return m_libraryStructs.value(name, -1);
}
int TemplateLibrary::saltOrSolvent(const QString& name) const {
    activateSession();
    return m_saltsStructs.value(name, -1);
}
int TemplateLibrary::templateHandle(const QString& name, const QString& category) const {
    const QString cat = category.trimmed().toLower();
    if (cat == QLatin1String("fg") || cat == QLatin1String("functional_groups")) return functionalGroup(name);
    if (cat == QLatin1String("ss") || cat == QLatin1String("salts")) return saltOrSolvent(name);
    if (cat == QLatin1String("lib") || cat == QLatin1String("library")) return libraryTemplate(name);
    if (!cat.isEmpty()) return -1;
    if (name.startsWith(QLatin1String("FG_"))) {
        const int h = functionalGroup(name.mid(3));
        if (h >= 0) return h;
    } else if (name.startsWith(QLatin1String("SS_"))) {
        const int h = saltOrSolvent(name.mid(3));
        if (h >= 0) return h;
    } else if (name.startsWith(QLatin1String("LIB_"))) {
        const int h = libraryTemplate(name.mid(4));
        if (h >= 0) return h;
    }
    int h = functionalGroup(name);
    if (h < 0) h = saltOrSolvent(name);
    if (h < 0) h = libraryTemplate(name);
    return h;
}
int TemplateLibrary::libraryTemplateFusionBondIdx(const QString& name) const { return m_libraryBondIdx.value(name, -1); }

QStringList TemplateLibrary::functionalGroupNames() const { return m_fgNamesInOrder; }
QStringList TemplateLibrary::libraryTemplateNames() const { return m_libraryNamesInOrder; }
QStringList TemplateLibrary::saltOrSolventNames() const { return m_saltsNamesInOrder; }

QString TemplateLibrary::functionalGroupGroup(const QString& name) const {
    return m_fgGroups.value(name, QStringLiteral("Functional Groups"));
}
QString TemplateLibrary::libraryTemplateGroup(const QString& name) const {
    return m_libraryGroups.value(name, QStringLiteral("Templates"));
}

QString TemplateLibrary::molfileText(int handle) const {
    if (handle < 0) return QString();
    activateSession();
    const char* mf = indigoMolfile(handle);
    return mf ? QString::fromUtf8(mf) : QString();
}
