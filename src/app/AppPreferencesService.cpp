// src/app/AppPreferencesService.cpp
#include "AppPreferencesService.h"
#include "AppPreferencesSnapshotsInternal.h"
#include <QGuiApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QStandardPaths>
#include <QStyleHints>
#include <atomic>
#include <cmath>
#include <vector>

namespace {
struct StrictOfflineListener {
    QPointer<QObject> owner;
    std::function<void()> onEnabled;
};

std::atomic<bool> g_strictOfflineMode{false};
QMutex& listenerMutex() { static QMutex m; return m; }
std::vector<StrictOfflineListener>& strictOfflineListeners() {
    static std::vector<StrictOfflineListener> listeners;
    return listeners;
}

void updateStrictOfflineFlag(bool enabled) {
    const bool prev = g_strictOfflineMode.exchange(enabled, std::memory_order_acq_rel);
    if (!enabled || prev) return;
    std::vector<StrictOfflineListener> toNotify;
    {
        QMutexLocker lock(&listenerMutex());
        auto& listeners = strictOfflineListeners();
        listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                       [](const StrictOfflineListener& l) { return l.owner.isNull(); }),
                        listeners.end());
        toNotify = listeners;
    }
    for (const auto& l : toNotify) {
        if (!l.owner.isNull() && l.onEnabled) l.onEnabled();
    }
}
} // namespace

namespace AppPrefsInternal {
QMutex& snapshotMutex() { static QMutex m; return m; }
ProcessSnapshots& processSnapshots() { static ProcessSnapshots s; return s; }
} // namespace AppPrefsInternal

AppPreferencesService::AppPreferencesService(QObject* parent)
    : AppPreferencesService(defaultPreferencesFilePath(), true, parent) {}

AppPreferencesService::AppPreferencesService(const QString& customFilePath, bool migrateLegacySettings, QObject* parent)
    : QObject(parent), m_filePath(customFilePath) {
    initAndLoad(migrateLegacySettings);
}

QString AppPreferencesService::defaultPreferencesFilePath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/preferences.json");
}

bool AppPreferencesService::isStrictOfflineModeActive() {
    return g_strictOfflineMode.load(std::memory_order_acquire);
}

void AppPreferencesService::setStrictOfflineModeForTesting(bool enabled) {
    updateStrictOfflineFlag(enabled);
}

void AppPreferencesService::registerStrictOfflineListener(QObject* owner, std::function<void()> onEnabled) {
    if (!owner || !onEnabled) return;
    QMutexLocker lock(&listenerMutex());
    auto& listeners = strictOfflineListeners();
    listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                   [](const StrictOfflineListener& l) { return l.owner.isNull(); }),
                    listeners.end());
    listeners.push_back({QPointer<QObject>(owner), std::move(onEnabled)});
}

int AppPreferencesService::exportPngDpiSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().exportPngDpi;
}

QString AppPreferencesService::exportPngBackgroundSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().exportPngBackground;
}

double AppPreferencesService::exportCropMarginPtSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().exportCropMarginPt;
}

QString AppPreferencesService::customTemplatesDirSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().customTemplatesDir;
}

QString AppPreferencesService::customMonomerKetPathSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().customMonomerKetPath;
}

QString AppPreferencesService::defaultStylePresetSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().defaultStylePreset;
}

QString AppPreferencesService::newDocColorModeOverrideSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().newDocColorModeOverride;
}

bool AppPreferencesService::defaultShowGridSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().defaultShowGrid;
}

bool AppPreferencesService::defaultShowPageFrameSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().defaultShowPageFrame;
}

void AppPreferencesService::initAndLoad(bool migrateLegacySettings) {
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        if (QStyleHints* sh = QGuiApplication::styleHints()) {
            connect(sh, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme scheme) {
                if (m_themeMode == QLatin1String("system")) {
                    setEffectiveDarkMode(scheme == Qt::ColorScheme::Dark);
                }
            });
        }
    }
    loadFromDisk(migrateLegacySettings);
    applyColorSchemeHint();
    syncProcessSnapshots();
}

void AppPreferencesService::simulateSystemColorSchemeForTesting(Qt::ColorScheme scheme) {
    if (m_themeMode == QLatin1String("system")) {
        setEffectiveDarkMode(scheme == Qt::ColorScheme::Dark);
    }
}

void AppPreferencesService::setEffectiveDarkMode(bool dark) {
    if (m_effectiveDarkMode == dark) return;
    m_effectiveDarkMode = dark;
    emit effectiveDarkModeChanged();
}

void AppPreferencesService::syncProcessSnapshots() const {
    updateStrictOfflineFlag(m_strictOfflineMode);
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    auto& s = AppPrefsInternal::processSnapshots();
    s.exportPngDpi = m_exportPngDpi;
    s.exportPngBackground = m_exportPngBackground;
    s.exportCropMarginPt = m_exportCropMarginPt;
    // Network paths are never handed to loaders while Strict Offline is on (covers pref toggled after path set).
    s.customTemplatesDir = (m_strictOfflineMode && isNetworkPath(m_customTemplatesDir)) ? QString() : m_customTemplatesDir;
    s.customMonomerKetPath = (m_strictOfflineMode && isNetworkPath(m_customMonomerKetPath)) ? QString() : m_customMonomerKetPath;
    s.defaultStylePreset = m_defaultStylePreset;
    s.newDocColorModeOverride = m_newDocColorModeOverride;
    s.defaultShowGrid = m_defaultShowGrid;
    s.defaultShowPageFrame = m_defaultShowPageFrame;
    syncPhase3Snapshots();
}

void AppPreferencesService::setLastError(const QString& err) {
    if (m_lastError == err) return;
    m_lastError = err;
    emit lastErrorChanged();
}

void AppPreferencesService::emitAllChanged() {
    emit themeModeChanged();
    emit effectiveDarkModeChanged();
    emit keepCanvasPaperWhiteInDarkModeChanged();
    emit compactDensityChanged();
    emit defaultRibbonModeChanged();
    emit reducedMotionChanged();
    emit defaultShowRulersChanged();
    emit defaultShowGridChanged();
    emit defaultShowPageFrameChanged();
    emit defaultShowInspectorChanged();
    emit startupBehaviorChanged();
    emit lastSessionFilesChanged();
    emit defaultStylePresetChanged();
    emit newDocColorModeOverrideChanged();
    emit defaultFgExpandedChanged();
    emit crashRecoveryIntervalSecChanged();
    emit autoSaveSavedFilesInPlaceChanged();
    emit customTemplatesDirChanged();
    emit customMonomerKetPathChanged();
    emit exportPngDpiChanged();
    emit exportPngBackgroundChanged();
    emit exportCropMarginPtChanged();
    emit strictOfflineModeChanged();
    emit allowPubChemNameLookupChanged();
    emit effectiveOnlineLookupAllowedChanged();
    emitPhase3Changed();
    emit preferencesReloaded();
}

void AppPreferencesService::setThemeMode(const QString& value) {
    const QString norm = normalizeThemeMode(value);
    if (m_themeMode == norm) return;
    m_themeMode = norm;
    applyColorSchemeHint();
    saveToDisk(m_filePath);
    emit themeModeChanged();
}

void AppPreferencesService::setKeepCanvasPaperWhiteInDarkMode(bool value) {
    if (m_keepCanvasPaperWhiteInDarkMode == value) return;
    m_keepCanvasPaperWhiteInDarkMode = value;
    saveToDisk(m_filePath);
    emit keepCanvasPaperWhiteInDarkModeChanged();
}

void AppPreferencesService::setCompactDensity(bool value) {
    if (m_compactDensity == value) return;
    m_compactDensity = value;
    saveToDisk(m_filePath);
    emit compactDensityChanged();
}

void AppPreferencesService::setDefaultRibbonMode(const QString& value) {
    const QString norm = normalizeRibbonMode(value);
    if (m_defaultRibbonMode == norm) return;
    m_defaultRibbonMode = norm;
    saveToDisk(m_filePath);
    emit defaultRibbonModeChanged();
}

void AppPreferencesService::setReducedMotion(bool value) {
    if (m_reducedMotion == value) return;
    m_reducedMotion = value;
    saveToDisk(m_filePath);
    emit reducedMotionChanged();
}

void AppPreferencesService::setDefaultShowRulers(bool value) {
    if (m_defaultShowRulers == value) return;
    m_defaultShowRulers = value;
    saveToDisk(m_filePath);
    emit defaultShowRulersChanged();
}

void AppPreferencesService::setDefaultShowGrid(bool value) {
    if (m_defaultShowGrid == value) return;
    m_defaultShowGrid = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit defaultShowGridChanged();
}

void AppPreferencesService::setDefaultShowPageFrame(bool value) {
    if (m_defaultShowPageFrame == value) return;
    m_defaultShowPageFrame = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit defaultShowPageFrameChanged();
}

void AppPreferencesService::setDefaultShowInspector(bool value) {
    if (m_defaultShowInspector == value) return;
    m_defaultShowInspector = value;
    saveToDisk(m_filePath);
    emit defaultShowInspectorChanged();
}

void AppPreferencesService::setStartupBehavior(const QString& value) {
    const QString norm = normalizeStartupBehavior(value);
    if (m_startupBehavior == norm) return;
    m_startupBehavior = norm;
    saveToDisk(m_filePath);
    emit startupBehaviorChanged();
}

void AppPreferencesService::setLastSessionFiles(const QStringList& value) {
    if (m_lastSessionFiles == value) return;
    m_lastSessionFiles = value;
    saveToDisk(m_filePath);
    emit lastSessionFilesChanged();
}

void AppPreferencesService::setDefaultStylePreset(const QString& value) {
    const QString trimmed = value.trimmed();
    if (trimmed.isEmpty() || m_defaultStylePreset == trimmed) return;
    m_defaultStylePreset = trimmed;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit defaultStylePresetChanged();
}

void AppPreferencesService::setNewDocColorModeOverride(const QString& value) {
    const QString norm = normalizeColorModeOverride(value);
    if (m_newDocColorModeOverride == norm) return;
    m_newDocColorModeOverride = norm;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit newDocColorModeOverrideChanged();
}

void AppPreferencesService::setDefaultFgExpanded(bool value) {
    if (m_defaultFgExpanded == value) return;
    m_defaultFgExpanded = value;
    saveToDisk(m_filePath);
    emit defaultFgExpandedChanged();
}

void AppPreferencesService::setCrashRecoveryIntervalSec(int value) {
    const int norm = normalizeAutosaveSec(value);
    if (m_crashRecoveryIntervalSec == norm) return;
    m_crashRecoveryIntervalSec = norm;
    saveToDisk(m_filePath);
    emit crashRecoveryIntervalSecChanged();
}

void AppPreferencesService::setAutoSaveSavedFilesInPlace(bool value) {
    if (m_autoSaveSavedFilesInPlace == value) return;
    m_autoSaveSavedFilesInPlace = value;
    saveToDisk(m_filePath);
    emit autoSaveSavedFilesInPlaceChanged();
}

void AppPreferencesService::setCustomTemplatesDir(const QString& value) {
    QString clean;
    if (!normalizeLibraryPath(value, m_strictOfflineMode, clean)) {
        setLastError(QStringLiteral("Templates folder rejected: must be an absolute local path (network paths are not allowed in Strict Offline mode)."));
        emit customTemplatesDirChanged(); // resync any bound editor with the unchanged value
        return;
    }
    if (m_customTemplatesDir == clean) return;
    m_customTemplatesDir = clean;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit customTemplatesDirChanged();
}

void AppPreferencesService::setCustomMonomerKetPath(const QString& value) {
    QString clean;
    if (!normalizeLibraryPath(value, m_strictOfflineMode, clean)) {
        setLastError(QStringLiteral("Monomer library rejected: must be an absolute local path (network paths are not allowed in Strict Offline mode)."));
        emit customMonomerKetPathChanged();
        return;
    }
    if (m_customMonomerKetPath == clean) return;
    m_customMonomerKetPath = clean;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit customMonomerKetPathChanged();
}

void AppPreferencesService::setExportPngDpi(int value) {
    const int norm = normalizePngDpi(value);
    if (m_exportPngDpi == norm) return;
    m_exportPngDpi = norm;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit exportPngDpiChanged();
}

void AppPreferencesService::setExportPngBackground(const QString& value) {
    const QString norm = normalizePngBackground(value);
    if (m_exportPngBackground == norm) return;
    m_exportPngBackground = norm;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit exportPngBackgroundChanged();
}

void AppPreferencesService::setExportCropMarginPt(double value) {
    const double clamped = clampCropMarginPt(value);
    if (std::abs(m_exportCropMarginPt - clamped) < 1e-6) return;
    m_exportCropMarginPt = clamped;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit exportCropMarginPtChanged();
}

void AppPreferencesService::setStrictOfflineMode(bool value) {
    if (m_strictOfflineMode == value) return;
    const bool prevAllowed = effectiveOnlineLookupAllowed();
    m_strictOfflineMode = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit strictOfflineModeChanged();
    if (effectiveOnlineLookupAllowed() != prevAllowed) emit effectiveOnlineLookupAllowedChanged();
}

void AppPreferencesService::setAllowPubChemNameLookup(bool value) {
    if (m_allowPubChemNameLookup == value) return;
    const bool prevAllowed = effectiveOnlineLookupAllowed();
    m_allowPubChemNameLookup = value;
    saveToDisk(m_filePath);
    emit allowPubChemNameLookupChanged();
    if (effectiveOnlineLookupAllowed() != prevAllowed) emit effectiveOnlineLookupAllowedChanged();
}

QString AppPreferencesService::urlToLocalPath(const QUrl& url) const {
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

QUrl AppPreferencesService::localPathToUrl(const QString& pathOrUrl) const {
    if (pathOrUrl.isEmpty()) return QUrl();
    if (pathOrUrl.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
        const QUrl existing(pathOrUrl);
        if (existing.isLocalFile()) return existing;
    }
    return QUrl::fromLocalFile(pathOrUrl);
}
