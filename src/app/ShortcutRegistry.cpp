// src/app/ShortcutRegistry.cpp
#include "ShortcutRegistry.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyCombination>
#include <QKeySequence>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
bool isModifierOnlyKey(int key) {
    return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt ||
           key == Qt::Key_Meta || key == Qt::Key_AltGr || key == Qt::Key_unknown || key == 0;
}

QString localPathFromUrl(const QUrl& url) {
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}
} // namespace

ShortcutRegistry::ShortcutRegistry(QObject* parent)
    : ShortcutRegistry(defaultShortcutsFilePath(), parent) {}

ShortcutRegistry::ShortcutRegistry(const QString& customFilePath, QObject* parent)
    : QObject(parent), m_filePath(customFilePath) {
    loadFromDisk();
}

QString ShortcutRegistry::defaultShortcutsFilePath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/shortcuts.json");
}

QString ShortcutRegistry::normalizeProfile(const QString& raw) {
    const QString v = raw.trimmed().toLower();
    if (v == QLatin1String("chemdraw")) return QStringLiteral("chemdraw");
    if (v == QLatin1String("marvin")) return QStringLiteral("marvin");
    return QStringLiteral("default");
}

QString ShortcutRegistry::normalizeSequenceString(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return QString();
    if (trimmed == QLatin1String("+") || trimmed == QLatin1String("-")) return trimmed;
    if (trimmed.compare(QLatin1String("Shift++"), Qt::CaseInsensitive) == 0 ||
        trimmed.compare(QLatin1String("Shift+="), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("+");
    }
    const QKeySequence ks = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (ks.isEmpty()) return trimmed;
    return ks.toString(QKeySequence::PortableText);
}

// Empty means "unbound" and is valid. A non-empty string must parse to real keys: Qt turns
// a misspelt key ("Ctr+S") into Qt::Key_unknown, which normalizes to an empty binding.
bool ShortcutRegistry::isValidSequenceString(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return true;
    if (trimmed == QLatin1String("+") || trimmed == QLatin1String("-")) return true;
    if (trimmed.compare(QLatin1String("Shift++"), Qt::CaseInsensitive) == 0 ||
        trimmed.compare(QLatin1String("Shift+="), Qt::CaseInsensitive) == 0) {
        return true;
    }
    const QKeySequence ks = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (ks.isEmpty()) return false;
    for (int i = 0; i < ks.count(); ++i) {
        const Qt::Key key = ks[i].key();
        if (key == Qt::Key_unknown || key == 0) return false;
    }
    return !ks.toString(QKeySequence::PortableText).isEmpty();
}

bool ShortcutRegistry::isWindowLevelAction(const ShortcutActionDef& def) {
    return QLatin1String(def.scope) == QLatin1String("app") &&
           (QLatin1String(def.actionKind) == QLatin1String("window_app") ||
            QLatin1String(def.actionKind) == QLatin1String("canvas_app"));
}

void ShortcutRegistry::setLastError(const QString& err) {
    if (m_lastError == err) return;
    m_lastError = err;
    emit lastErrorChanged();
}

void ShortcutRegistry::bumpRevision() {
    ++m_revision;
    emit shortcutsChanged();
}

void ShortcutRegistry::setActiveProfile(const QString& profile) {
    (void)selectProfile(profile);
}

bool ShortcutRegistry::selectProfile(const QString& profile) {
    const QString norm = normalizeProfile(profile);
    if (m_activeProfile == norm) return true;
    const QString prev = m_activeProfile;
    m_activeProfile = norm;
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, true)) {
        m_activeProfile = prev;
        return false;
    }
    bumpRevision();
    return true;
}

QString ShortcutRegistry::defaultSequenceFor(const QString& actionId) const {
    const ShortcutActionDef* def = findAction(actionId);
    return def ? builtInSequence(*def, m_activeProfile) : QString();
}

QString ShortcutRegistry::sequenceFor(const QString& actionId) const {
    const ShortcutActionDef* def = findAction(actionId);
    if (!def) return QString();
    const auto profIt = m_profileOverrides.constFind(m_activeProfile);
    if (profIt != m_profileOverrides.constEnd()) {
        const auto actIt = profIt->constFind(actionId);
        if (actIt != profIt->constEnd()) return *actIt;
    }
    return builtInSequence(*def, m_activeProfile);
}

QVariantList ShortcutRegistry::entriesForTable(const QString& tableGroup, const QString& filterText) const {
    const QString needle = filterText.trimmed().toLower();
    QVariantList out;
    for (const ShortcutActionDef& def : actionCatalog()) {
        const bool isChem = (QLatin1String(def.scope) == QLatin1String("hover_atom") ||
                             QLatin1String(def.scope) == QLatin1String("hover_bond"));
        if (tableGroup == QLatin1String("chem") && !isChem) continue;
        if (tableGroup == QLatin1String("app") && isChem) continue;

        const QString id = QString::fromUtf8(def.id);
        const QString label = QString::fromUtf8(def.label);
        const QString badge = QString::fromUtf8(def.scopeBadge);
        const QString defSeq = builtInSequence(def, m_activeProfile);
        const QString seq = sequenceFor(id);

        if (!needle.isEmpty() &&
            !label.toLower().contains(needle) &&
            !badge.toLower().contains(needle) &&
            !seq.toLower().contains(needle) &&
            !id.toLower().contains(needle)) {
            continue;
        }
        out.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("scope"), QString::fromUtf8(def.scope)},
            {QStringLiteral("scopeBadge"), badge},
            {QStringLiteral("label"), label},
            {QStringLiteral("sequence"), seq},
            {QStringLiteral("defaultSequence"), defSeq},
            {QStringLiteral("isModified"), seq != defSeq}
        });
    }
    return out;
}

QString ShortcutRegistry::formatKeyEvent(int key, int modifiers) const {
    if (isModifierOnlyKey(key)) return QString();
    const int cleanMods = modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier | Qt::MetaModifier);
    const bool hasCtrlAltMeta = (cleanMods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
    const bool hasShift = (cleanMods & Qt::ShiftModifier) != 0;

    if (!hasCtrlAltMeta) {
        if (key == Qt::Key_Plus || (key == Qt::Key_Equal && hasShift)) {
            return QStringLiteral("+");
        }
        if (key == Qt::Key_Minus && !hasShift) {
            return QStringLiteral("-");
        }
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            const QChar ch(QLatin1Char('A').unicode() + (key - Qt::Key_A));
            return hasShift ? (QStringLiteral("Shift+") + ch) : QString(ch);
        }
        if (key >= Qt::Key_0 && key <= Qt::Key_9 && !hasShift) {
            return QString(QChar(QLatin1Char('0').unicode() + (key - Qt::Key_0)));
        }
    }

    const QKeyCombination combo{Qt::KeyboardModifiers(cleanMods), Qt::Key(key)};
    return QKeySequence(combo).toString(QKeySequence::PortableText);
}

QStringList ShortcutRegistry::conflictingIds(const QString& actionId, const QString& normSeq) const {
    QStringList conflicts;
    if (normSeq.isEmpty()) return conflicts;
    const ShortcutActionDef* target = findAction(actionId);
    if (!target) return conflicts;

    for (const ShortcutActionDef& other : actionCatalog()) {
        const QString otherId = QString::fromUtf8(other.id);
        if (otherId == actionId) continue;
        if (!scopesOverlap(*target, other)) continue;
        if (sequencesConflict(sequenceFor(otherId), normSeq)) {
            conflicts.append(otherId);
        }
    }
    return conflicts;
}

QVariantMap ShortcutRegistry::checkConflict(const QString& actionId, const QString& sequence) const {
    const QString norm = normalizeSequenceString(sequence);
    if (isReservedCanvasSequence(norm)) {
        return QVariantMap{{QStringLiteral("hasConflict"), true},
                           {QStringLiteral("conflictId"), QStringLiteral("__reserved__")},
                           {QStringLiteral("conflictLabel"), QStringLiteral("Reserved canvas key")}};
    }
    const QStringList ids = conflictingIds(actionId, norm);
    if (ids.isEmpty()) {
        return QVariantMap{{QStringLiteral("hasConflict"), false},
                           {QStringLiteral("conflictId"), QString()},
                           {QStringLiteral("conflictLabel"), QString()}};
    }
    const ShortcutActionDef* def = findAction(ids.first());
    return QVariantMap{{QStringLiteral("hasConflict"), true},
                       {QStringLiteral("conflictId"), ids.first()},
                       {QStringLiteral("conflictLabel"), def ? QString::fromUtf8(def->label) : ids.first()}};
}

bool ShortcutRegistry::assignBinding(const QString& actionId, const QString& sequence, bool reassignOnConflict) {
    const ShortcutActionDef* def = findAction(actionId);
    if (!def) return false;
    if (!isValidSequenceString(sequence)) {
        setLastError(QStringLiteral("'%1' is not a valid key sequence.").arg(sequence.trimmed()));
        return false;
    }
    const QString norm = normalizeSequenceString(sequence);
    if (isReservedCanvasSequence(norm)) {
        setLastError(QStringLiteral("'%1' is reserved for built-in canvas handling.").arg(norm));
        return false;
    }
    const bool isCanvasAction = QLatin1String(def->actionKind) != QLatin1String("window_app");
    if (isCanvasAction && norm.contains(QLatin1String(", "))) {
        setLastError(QStringLiteral("Multi-stroke binding '%1' is not supported for canvas action '%2'.").arg(norm, actionId));
        return false;
    }
    if (isCanvasAction && hasKeypadStroke(norm)) {
        setLastError(QStringLiteral("Keypad binding '%1' is not supported for canvas action '%2'.").arg(norm, actionId));
        return false;
    }
    const QStringList conflicts = conflictingIds(actionId, norm);
    if (!conflicts.isEmpty() && !reassignOnConflict) return false;

    const auto prevOverrides = m_profileOverrides;
    QHash<QString, QString>& overrides = m_profileOverrides[m_activeProfile];
    for (const QString& cid : conflicts) {
        const ShortcutActionDef* cdef = findAction(cid);
        if (cdef && builtInSequence(*cdef, m_activeProfile).isEmpty()) overrides.remove(cid);
        else overrides.insert(cid, QString());
    }
    if (norm == builtInSequence(*def, m_activeProfile)) overrides.remove(actionId);
    else overrides.insert(actionId, norm);

    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, true)) {
        m_profileOverrides = prevOverrides;
        return false;
    }
    setLastError(QString());
    bumpRevision();
    return true;
}

bool ShortcutRegistry::resetKey(const QString& actionId) {
    const ShortcutActionDef* def = findAction(actionId);
    if (!def) return false;
    const auto it = m_profileOverrides.constFind(m_activeProfile);
    if (it == m_profileOverrides.constEnd() || !it->contains(actionId)) return true;

    const QString defSeq = builtInSequence(*def, m_activeProfile);
    const QStringList conflicts = conflictingIds(actionId, defSeq);
    if (!conflicts.isEmpty()) {
        const ShortcutActionDef* cdef = findAction(conflicts.first());
        setLastError(QStringLiteral("Cannot reset '%1': '%2' is currently bound to '%3'.")
                         .arg(QString::fromUtf8(def->label), defSeq,
                              cdef ? QString::fromUtf8(cdef->label) : conflicts.first()));
        return false;
    }
    const auto prevOverrides = m_profileOverrides;
    m_profileOverrides[m_activeProfile].remove(actionId);
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, true)) {
        m_profileOverrides = prevOverrides;
        return false;
    }
    setLastError(QString());
    bumpRevision();
    return true;
}

bool ShortcutRegistry::resetProfile() {
    if (!m_profileOverrides.contains(m_activeProfile) || m_profileOverrides[m_activeProfile].isEmpty()) return true;
    const auto prevOverrides = m_profileOverrides;
    m_profileOverrides.remove(m_activeProfile);
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, true)) {
        m_profileOverrides = prevOverrides;
        return false;
    }
    setLastError(QString());
    bumpRevision();
    return true;
}

bool ShortcutRegistry::resetAllToDefaultProfile() {
    const QString prevProfile = m_activeProfile;
    const auto prevOverrides = m_profileOverrides;
    const bool prevBlocked = m_persistenceBlocked;
    m_activeProfile = QStringLiteral("default");
    m_profileOverrides.clear();
    m_persistenceBlocked = false;
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, true)) {
        m_activeProfile = prevProfile;
        m_profileOverrides = prevOverrides;
        m_persistenceBlocked = prevBlocked;
        return false;
    }
    setLastError(QString());
    bumpRevision();
    return true;
}

QVariantMap ShortcutRegistry::resolveCanvasKey(int key, int modifiers, bool hoveringAtom, bool hoveringBond) const {
    const QString seq = formatKeyEvent(key, modifiers);
    if (seq.isEmpty()) return QVariantMap{{QStringLiteral("matched"), false}};

    auto matchBy = [&](auto pred) -> QVariantMap {
        for (const ShortcutActionDef& def : actionCatalog()) {
            if (!pred(def)) continue;
            const QString id = QString::fromUtf8(def.id);
            if (sequenceFor(id).compare(seq, Qt::CaseInsensitive) == 0) {
                return QVariantMap{
                    {QStringLiteral("matched"), true},
                    {QStringLiteral("id"), id},
                    {QStringLiteral("kind"), QString::fromUtf8(def.actionKind)},
                    {QStringLiteral("payload"), QString::fromUtf8(def.payload)},
                    {QStringLiteral("bondOrder"), def.bondOrder},
                    {QStringLiteral("bondStereo"), def.bondStereo}
                };
            }
        }
        return QVariantMap{{QStringLiteral("matched"), false}};
    };

    if (hoveringAtom) {
        const QVariantMap r = matchBy([](const ShortcutActionDef& d) {
            return QLatin1String(d.scope) == QLatin1String("hover_atom");
        });
        if (r.value(QStringLiteral("matched")).toBool()) return r;
    } else if (hoveringBond) {
        const QVariantMap r = matchBy([](const ShortcutActionDef& d) {
            return QLatin1String(d.scope) == QLatin1String("hover_bond");
        });
        if (r.value(QStringLiteral("matched")).toBool()) return r;
    }
    const QVariantMap toolMatch = matchBy([](const ShortcutActionDef& d) {
        return QLatin1String(d.actionKind) == QLatin1String("tool");
    });
    if (toolMatch.value(QStringLiteral("matched")).toBool()) return toolMatch;

    return matchBy([](const ShortcutActionDef& d) {
        return QLatin1String(d.actionKind) == QLatin1String("canvas_app");
    });
}

QJsonObject ShortcutRegistry::toJsonObject() const {
    QJsonObject profilesObj;
    for (auto pit = m_profileOverrides.constBegin(); pit != m_profileOverrides.constEnd(); ++pit) {
        if (pit->isEmpty()) continue;
        QJsonObject mapObj;
        for (auto it = pit->constBegin(); it != pit->constEnd(); ++it) {
            mapObj.insert(it.key(), it.value());
        }
        profilesObj.insert(pit.key(), mapObj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), kSchemaVersion);
    root.insert(QStringLiteral("activeProfile"), m_activeProfile);
    root.insert(QStringLiteral("profiles"), profilesObj);
    return root;
}

void ShortcutRegistry::applyJsonObject(const QJsonObject& obj) {
    m_activeProfile = normalizeProfile(obj.value(QStringLiteral("activeProfile")).toString());
    m_profileOverrides.clear();
    const QJsonObject profilesObj = obj.value(QStringLiteral("profiles")).toObject();
    for (auto pit = profilesObj.constBegin(); pit != profilesObj.constEnd(); ++pit) {
        const QString prof = normalizeProfile(pit.key());
        const QJsonObject mapObj = pit.value().toObject();
        QHash<QString, QString> overrides;
        for (auto it = mapObj.constBegin(); it != mapObj.constEnd(); ++it) {
            const ShortcutActionDef* def = findAction(it.key());
            if (!def) continue;
            if (!isValidSequenceString(it.value().toString())) continue;
            const QString norm = normalizeSequenceString(it.value().toString());
            if (isReservedCanvasSequence(norm)) continue;
            const bool isCanvasAction = QLatin1String(def->actionKind) != QLatin1String("window_app");
            if (isCanvasAction && (norm.contains(QLatin1String(", ")) || hasKeypadStroke(norm))) continue;
            overrides.insert(it.key(), norm);
        }
        if (!overrides.isEmpty()) m_profileOverrides.insert(prof, overrides);
    }
}

void ShortcutRegistry::loadFromDisk() {
    m_activeProfile = QStringLiteral("default");
    m_profileOverrides.clear();
    m_persistenceBlocked = false;
    if (m_filePath.isEmpty() || !QFile::exists(m_filePath)) return;

    QFile f(m_filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        m_persistenceBlocked = true;
        setLastError(QStringLiteral("Could not read shortcuts file: %1. Changes will not overwrite the existing file.").arg(m_filePath));
        return;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    f.close();
    if (pe.error == QJsonParseError::NoError && doc.isObject() && validateKeymapJson(doc.object(), nullptr)) {
        applyJsonObject(doc.object());
        return;
    }
    const QString corruptPath = m_filePath + QStringLiteral(".corrupt");
    QFile::remove(corruptPath);
    if (!QFile::copy(m_filePath, corruptPath)) {
        m_persistenceBlocked = true;
        setLastError(QStringLiteral("Corrupt shortcuts file could not be backed up to %1; original preserved.").arg(corruptPath));
        return;
    }
    setLastError(QStringLiteral("Corrupt shortcuts file backed up to %1").arg(corruptPath));
    saveToDisk(m_filePath, false);
}

bool ShortcutRegistry::saveToDisk(const QString& path, bool recordError) {
    if (path.isEmpty()) return false;
    if (m_persistenceBlocked && path == m_filePath) {
        if (recordError) {
            setLastError(QStringLiteral("Shortcuts not saved: existing file %1 could not be read or backed up and was left untouched.").arg(path));
        }
        return false;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    const QByteArray payload = QJsonDocument(toJsonObject()).toJson(QJsonDocument::Indented);
    if (!out.open(QIODevice::WriteOnly) || out.write(payload) != payload.size() || !out.commit()) {
        out.cancelWriting();
        if (recordError) setLastError(QStringLiteral("Could not save shortcuts to %1").arg(path));
        return false;
    }
    if (recordError) setLastError(QString());
    return true;
}

bool ShortcutRegistry::exportKeymapToFile(const QUrl& fileUrl) {
    return exportKeymapJson(localPathFromUrl(fileUrl));
}

bool ShortcutRegistry::importKeymapFromFile(const QUrl& fileUrl) {
    return importKeymapJson(localPathFromUrl(fileUrl));
}

bool ShortcutRegistry::exportKeymapJson(const QString& filePath) {
    if (filePath.isEmpty()) {
        setLastError(QStringLiteral("Export path is empty."));
        return false;
    }
    return saveToDisk(filePath, true);
}

bool ShortcutRegistry::importKeymapJson(const QString& filePath) {
    if (filePath.isEmpty()) {
        setLastError(QStringLiteral("Import path is empty."));
        return false;
    }
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        setLastError(QStringLiteral("Could not open keymap file: %1").arg(filePath));
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        setLastError(QStringLiteral("Invalid keymap JSON file: %1").arg(pe.errorString()));
        return false;
    }
    QString schemaErr;
    if (!validateKeymapJson(doc.object(), &schemaErr)) {
        setLastError(schemaErr);
        return false;
    }
    const QJsonObject prev = toJsonObject();
    const bool prevBlocked = m_persistenceBlocked;
    m_persistenceBlocked = false;
    applyJsonObject(doc.object());
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, false)) {
        m_persistenceBlocked = prevBlocked;
        applyJsonObject(prev);
        setLastError(QStringLiteral("Could not save imported keymap to %1; previous bindings restored.").arg(m_filePath));
        return false;
    }
    setLastError(QString());
    bumpRevision();
    return true;
}
