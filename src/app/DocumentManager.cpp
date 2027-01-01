#include "DocumentManager.h"
#include "AppPreferencesService.h"
#include "app/molecule/BiopolymerWorkspace.h"
#include "app/molecule/ProjectFile.h"
#include "app/molecule/SettingsService.h"
#include "app/render/ChemImageProvider.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QTimer>
#include <QUuid>

namespace {
// Same "walk up from the binary, up to 5 levels" discovery pattern already proven in
// V8Process's own constructor for src/v8_worker.js (v8_process.cpp:23-36) -- templates/
// sits at the repo root, structurally parallel to src/, so the identical loop applies
// unchanged. Returns the templates/ directory path, or an empty string if not found
// within 5 levels (harmless either way -- see the comment at its call site below).
QString findTemplatesDir() {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList packagedDirs = {
        QDir::cleanPath(appDir + QStringLiteral("/../Resources/templates")),
        QDir::cleanPath(appDir + QStringLiteral("/../share/qtsketch/templates")),
    };
    for (const QString &cand : packagedDirs) {
        if (QFile::exists(cand + QStringLiteral("/fg.sdf"))) return cand;
    }
    QDir dir(appDir);
    for (int i = 0; i < 6; ++i) {
        QString candidate = dir.filePath(QStringLiteral("templates/fg.sdf"));
        if (QFile::exists(candidate)) return dir.filePath(QStringLiteral("templates"));
        if (!dir.cdUp()) break;
    }
    qWarning() << "QtSketch: templates/fg.sdf not found above" << appDir
               << "- the template library will be empty.";
    return QString();
}

struct ResolvedTemplatePaths {
    QString fg;
    QString library;
    QString salts;
    QString bundledFg;
    QString bundledLibrary;
    QString bundledSalts;
    QString customDir;
};

ResolvedTemplatePaths resolveTemplatePaths() {
    ResolvedTemplatePaths out;
    const QString dir = findTemplatesDir();
    out.customDir = AppPreferencesService::customTemplatesDirSnapshot();
    const auto bundled = [&](const QString &name) {
        return dir.isEmpty() ? QString() : (dir + QLatin1Char('/') + name);
    };
    const auto pick = [&](const QString &name, const QString &bundledPath) {
        if (!out.customDir.isEmpty()) {
            const QString customCandidate = QDir(out.customDir).filePath(name);
            if (QFileInfo::exists(customCandidate)) return customCandidate;
        }
        return bundledPath;
    };
    out.bundledFg = bundled(QStringLiteral("fg.sdf"));
    out.bundledLibrary = bundled(QStringLiteral("library.sdf"));
    out.bundledSalts = bundled(QStringLiteral("salts-and-solvents.sdf"));
    out.fg = pick(QStringLiteral("fg.sdf"), out.bundledFg);
    out.library = pick(QStringLiteral("library.sdf"), out.bundledLibrary);
    out.salts = pick(QStringLiteral("salts-and-solvents.sdf"), out.bundledSalts);
    return out;
}

QString computeFileFingerprint(const QString &path) {
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile() || fi.size() > ProjectFile::MaxProjectFileBytes) return QString();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 totalRead = 0;
    char buf[65536];
    while (!f.atEnd()) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n < 0) return QString();
        if (n == 0) break;
        totalRead += n;
        if (totalRead > ProjectFile::MaxProjectFileBytes) return QString();
        hash.addData(QByteArrayView(buf, static_cast<qsizetype>(n)));
    }
    f.close();
    return QString::fromLatin1(hash.result().toHex());
}

QString resolveSaveTargetPath(const QString &rawPath) {
    const QFileInfo targetInfo(rawPath);
    QString resolved = targetInfo.canonicalFilePath();
    if (resolved.isEmpty()) {
        const QString canonDir = QFileInfo(targetInfo.dir().absolutePath()).canonicalFilePath();
        const QString baseDir = canonDir.isEmpty() ? targetInfo.dir().absolutePath() : canonDir;
        resolved = QDir::cleanPath(baseDir + QLatin1Char('/') + targetInfo.fileName());
    }
    return resolved;
}
}

DocumentManager::DocumentManager(QObject *parent) : QObject(parent) {
    addDocument();
}

DocumentManager::~DocumentManager() {
    // Destroy V8Process children before m_templateLibrary goes out of scope so
    // their raw m_templateLibrary pointers never dangle during teardown.
    const auto docs = std::exchange(m_documents, {});
    m_recoveryIds.clear();
    m_order.clear();
    qDeleteAll(docs);
}

QVariantList DocumentManager::docIds() const {
    QVariantList out;
    for (int id : m_order) out.append(id);
    return out;
}

void DocumentManager::setActiveDocId(int docId) {
    if (m_activeDocId == docId || !m_documents.contains(docId)) return;
    m_activeDocId = docId;
    emit activeDocIdChanged();
}

QString DocumentManager::reloadTemplateLibrary() {
    if (!m_templateLibrary) return QString();
    const ResolvedTemplatePaths paths = resolveTemplatePaths();
    QString err;
    if (!m_templateLibrary->reload(paths.fg, paths.library, paths.salts, &err)) {
        m_failedCustomTemplatesDir = paths.customDir;
        return err;
    }
    m_loadedCustomTemplatesDir = paths.customDir;
    m_failedCustomTemplatesDir.reset();
    emit templateLibraryReloaded();
    if (err.isEmpty()) return QString();
    QStringList customWarnings;
    for (const QString& line : err.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if ((paths.fg != paths.bundledFg && line.contains(paths.fg)) ||
            (paths.library != paths.bundledLibrary && line.contains(paths.library)) ||
            (paths.salts != paths.bundledSalts && line.contains(paths.salts))) {
            customWarnings.append(line);
        }
    }
    return customWarnings.join(QLatin1Char('\n'));
}

QVariantMap DocumentManager::saveDocumentProject(int docId, const QUrl &fileUrl, const QString &expectedFingerprint) {
    QVariantMap out{{QStringLiteral("ok"), false}, {QStringLiteral("conflict"), false}};
    V8Process *proc = m_documents.value(docId, nullptr);
    DocumentState *ds = proc ? proc->docState() : nullptr;
    const QString filePath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (!ds || filePath.isEmpty()) return out;

    const QJsonObject json = ProjectFile::toJsonWithBiopolymer(
        ds->molecule(), ds->drawingStyle(), ds->pageSettings(), ds->biopolymerState(), ds->annotationLinks());
    if (json.isEmpty()) return out;
    const QByteArray bytes = QJsonDocument(json).toJson(QJsonDocument::Indented);
    if (bytes.size() > ProjectFile::MaxProjectFileBytes) {
        qWarning() << "DocumentManager::saveDocumentProject: Refusing to save oversized project ("
                   << bytes.size() << "bytes, limit" << ProjectFile::MaxProjectFileBytes
                   << "bytes):" << filePath;
        out.insert(QStringLiteral("error"),
                   QStringLiteral("Project exceeds the 50 MB size limit and cannot be saved."));
        return out;
    }

    const QString targetPath = resolveSaveTargetPath(filePath);
    QLockFile lock(targetPath + QStringLiteral(".lock"));
    lock.setStaleLockTime(5000);
    if (!lock.tryLock(250)) {
        out.insert(QStringLiteral("error"),
                   QStringLiteral("The project file is currently locked by another save operation."));
        return out;
    }

    QSaveFile saveFile(targetPath);
    if (!saveFile.open(QIODevice::WriteOnly) ||
        saveFile.write(bytes) != bytes.size()) {
        saveFile.cancelWriting();
        return out;
    }
    if (!expectedFingerprint.isEmpty()) {
        const QString curFp = computeFileFingerprint(targetPath);
        if (curFp != expectedFingerprint) {
            saveFile.cancelWriting();
            out.insert(QStringLiteral("conflict"), true);
            out.insert(QStringLiteral("fingerprint"), curFp);
            return out;
        }
    }
    if (!saveFile.commit()) return out;
    const QString writtenFp =
        QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("fingerprint"), writtenFp);
    return out;
}

int DocumentManager::addDocument() {
    int docId = m_nextDocId++;
    const ResolvedTemplatePaths paths = resolveTemplatePaths();
    if (!m_templateLibrary) {
        auto lib = std::make_unique<TemplateLibrary>();
        QString err;
        if (lib->reload(paths.fg, paths.library, paths.salts, &err)) {
            m_loadedCustomTemplatesDir = paths.customDir;
        } else {
            lib->reload(paths.bundledFg, paths.bundledLibrary, paths.bundledSalts);
            m_loadedCustomTemplatesDir.clear();
        }
        m_templateLibrary = std::move(lib);
    } else if (m_loadedCustomTemplatesDir != paths.customDir
               && !(m_failedCustomTemplatesDir && *m_failedCustomTemplatesDir == paths.customDir)) {
        // A dir that already failed to load is not re-parsed on every new tab; it is retried
        // only when the configured dir changes (or via an explicit reloadTemplateLibrary()).
        QString err;
        if (m_templateLibrary->reload(paths.fg, paths.library, paths.salts, &err)) {
            m_loadedCustomTemplatesDir = paths.customDir;
            m_failedCustomTemplatesDir.reset();
            emit templateLibraryReloaded();
        } else {
            m_failedCustomTemplatesDir = paths.customDir;
            qWarning() << "QtSketch: custom template library failed to load from" << paths.customDir << "-" << err;
        }
    }
    auto *proc = new V8Process(this, m_templateLibrary.get());
    if (proc->docState()) {
        StylePreset preset = SettingsService::resolveDefaultNewDocumentPreset(AppPreferencesService::defaultStylePresetSnapshot());
        const QString colorOverride = AppPreferencesService::newDocColorModeOverrideSnapshot();
        if (colorOverride == QLatin1String("monochrome")) {
            preset.drawingStyle.setColorMode(DrawingStyle::ColorMode::Monochrome);
        } else if (colorOverride == QLatin1String("cpk")) {
            preset.drawingStyle.setColorMode(DrawingStyle::ColorMode::CPK);
        }
        // Preset-first contract: custom presets with gridVisible=true or Infinite canvasMode
        // keep those values unless overridden by enabled app-level workspace toggles.
        if (AppPreferencesService::defaultShowGridSnapshot()) {
            preset.pageSettings.gridVisible = true;
        }
        if (!AppPreferencesService::defaultShowPageFrameSnapshot()) {
            preset.pageSettings.canvasMode = PageSettings::CanvasMode::Infinite;
        }
        proc->docState()->setDrawingStyleDirect(preset.drawingStyle);
        proc->docState()->setPageSettingsDirect(preset.pageSettings);
        proc->docState()->setUndoLimits(
            AppPreferencesService::undoMaxStepsSnapshot(),
            static_cast<size_t>(AppPreferencesService::undoMaxMemoryMiBSnapshot()) * 1024ULL * 1024ULL);
    }
    if (proc->bio()) proc->bio()->setTabHost(this);
    QTimer::singleShot(0, proc, [proc]() { proc->init(); });
    m_documents.insert(docId, proc);
    m_recoveryIds.insert(docId, QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_order.append(docId);
    emit docIdsChanged();
    setActiveDocId(docId);
    return docId;
}

void DocumentManager::closeDocument(int docId) {
    if (!m_documents.contains(docId)) return;
    V8Process *proc = m_documents.take(docId);
    m_recoveryIds.remove(docId);
    m_order.removeAll(docId);
    const bool activeChanged = (m_activeDocId == docId);
    if (activeChanged) {
        m_activeDocId = m_order.isEmpty() ? -1 : m_order.last();
    }
    proc->deleteLater();
    emit docIdsChanged();
    if (activeChanged) {
        emit activeDocIdChanged();
    }
}

QObject* DocumentManager::documentFor(int docId) const {
    return m_documents.value(docId, nullptr);
}

QString DocumentManager::recoveryIdFor(int docId) const {
    return m_recoveryIds.value(docId, QString::number(docId));
}

QString DocumentManager::retainTransientDepiction(const QString& data) const {
    return ChemImageProvider::retainBatchStructure(data);
}

void DocumentManager::releaseTransientDepictions(const QStringList& keys) const {
    ChemImageProvider::releaseBatchStructures(keys);
}

int DocumentManager::activeTabId() const {
    return m_activeDocId;
}

DocumentState* DocumentManager::documentStateForTab(int tabId) {
    V8Process* proc = m_documents.value(tabId, nullptr);
    return proc ? proc->docState() : nullptr;
}

int DocumentManager::createFreshTab() {
    m_prevActiveBeforeFresh = m_activeDocId;
    return addDocument();
}

void DocumentManager::dropFreshTab(int tabId) {
    if (!m_documents.contains(tabId)) return;
    closeDocument(tabId);
    if (m_prevActiveBeforeFresh >= 0 && m_documents.contains(m_prevActiveBeforeFresh)) {
        setActiveDocId(m_prevActiveBeforeFresh);
    }
    m_prevActiveBeforeFresh = -1;
}

void DocumentManager::applyUndoLimits(int maxSteps, int maxMemoryMiB) {
    const size_t maxBytes = static_cast<size_t>(std::max(16, maxMemoryMiB)) * 1024ULL * 1024ULL;
    for (V8Process* proc : m_documents) {
        if (proc && proc->docState()) proc->docState()->setUndoLimits(maxSteps, maxBytes);
    }
}

int DocumentManager::undoEntriesLostWithLimits(int maxSteps, int maxMemoryMiB) const {
    const size_t maxBytes = static_cast<size_t>(std::max(16, maxMemoryMiB)) * 1024ULL * 1024ULL;
    int lost = 0;
    for (V8Process* proc : m_documents) {
        if (proc && proc->docState()) lost += proc->docState()->historyEntriesLostWithLimits(maxSteps, maxBytes);
    }
    return lost;
}

void DocumentManager::activateTab(int tabId) {
    if (!m_documents.contains(tabId)) return;
    setActiveDocId(tabId);
    if (V8Process* proc = m_documents.value(tabId, nullptr)) {
        proc->refreshState();
    }
    m_prevActiveBeforeFresh = -1;
}
