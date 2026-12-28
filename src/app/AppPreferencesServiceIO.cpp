// src/app/AppPreferencesServiceIO.cpp
#include "AppPreferencesService.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyleHints>
#include <algorithm>
#include <cmath>

namespace {
QMutex& bootstrapErrorMutex() { static QMutex m; return m; }
QHash<QString, QString>& pendingBootstrapErrors() {
    static QHash<QString, QString> errors;
    return errors;
}
QString normalizeThemeMode(const QString& raw) {
    const QString v = raw.trimmed().toLower();
    if (v == QLatin1String("dark")) return QStringLiteral("dark");
    if (v == QLatin1String("system")) return QStringLiteral("system");
    return QStringLiteral("light");
}

QString normalizeRibbonMode(const QString& raw) {
    const QString v = raw.trimmed().toLower();
    if (v == QLatin1String("simplified")) return QStringLiteral("simplified");
    if (v == QLatin1String("minimized")) return QStringLiteral("minimized");
    return QStringLiteral("classic");
}

QString normalizeStartupBehavior(const QString& raw) {
    return raw.trimmed().toLower() == QLatin1String("restore")
        ? QStringLiteral("restore")
        : QStringLiteral("blank");
}

QString normalizeColorModeOverride(const QString& raw) {
    const QString v = raw.trimmed().toLower();
    if (v == QLatin1String("monochrome")) return QStringLiteral("monochrome");
    if (v == QLatin1String("cpk")) return QStringLiteral("cpk");
    return QString();
}

QString normalizePngBackground(const QString& raw) {
    return raw.trimmed().toLower() == QLatin1String("transparent")
        ? QStringLiteral("transparent")
        : QStringLiteral("white");
}

int normalizeAutosaveSec(int sec) {
    if (sec == 0 || sec == 30 || sec == 60 || sec == 300) return sec;
    if (sec < 0) return 0;
    if (sec <= 45) return 30;
    if (sec <= 180) return 60;
    return 300;
}

int normalizePngDpi(int dpi) {
    if (dpi == 150 || dpi == 300 || dpi == 600 || dpi == 1200) return dpi;
    if (dpi < 225) return 150;
    if (dpi < 450) return 300;
    if (dpi < 900) return 600;
    return 1200;
}

double clampCropMarginPt(double pt) {
    return std::isfinite(pt) ? std::clamp(pt, 0.0, 36.0) : 6.0;
}

void applyThemeToStyleHints(const QString& mode) {
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return;
    QStyleHints* sh = QGuiApplication::styleHints();
    if (!sh) return;
    if (mode == QLatin1String("dark")) sh->setColorScheme(Qt::ColorScheme::Dark);
    else if (mode == QLatin1String("system")) sh->unsetColorScheme();
    else sh->setColorScheme(Qt::ColorScheme::Light);
}
} // namespace

bool AppPreferencesService::isNetworkPath(const QString& path) {
    // Normalize backslashes explicitly: QDir::fromNativeSeparators is a no-op on POSIX.
    QString p = path.trimmed();
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (!p.startsWith(QLatin1String("//"))) return false;
    // "//?/C:/..." and "//./C:/..." are local device paths; "//?/UNC/host/..." and "//host/..." are network.
    if (p.startsWith(QLatin1String("//?/")) || p.startsWith(QLatin1String("//./"))) {
        const QString rest = p.mid(4);
        return rest.startsWith(QLatin1String("UNC/"), Qt::CaseInsensitive);
    }
    return true;
}

bool AppPreferencesService::normalizeLibraryPath(const QString& raw, bool strictOffline, QString& out) {
    // Trailing whitespace is significant in filesystem paths, so the value is not trimmed.
    if (raw.trimmed().isEmpty()) { out.clear(); return true; }
    // Windows drive-absolute and UNC forms are accepted on every platform so stored prefs stay portable.
    const bool driveAbs = raw.size() >= 3 && raw.at(0).isLetter() && raw.at(1) == QLatin1Char(':')
        && (raw.at(2) == QLatin1Char('/') || raw.at(2) == QLatin1Char('\\'));
    const bool net = isNetworkPath(raw);
    if (!driveAbs && !net && !QFileInfo(raw).isAbsolute()) return false;
    if (strictOffline && net) return false;
    out = net ? raw : QDir::cleanPath(raw);
    return true;
}

void AppPreferencesService::applyStartupColorScheme(const QString& prefsPath) {
    const QString path = prefsPath.isEmpty() ? defaultPreferencesFilePath() : prefsPath;
    const QString key = path.isEmpty() ? QString() : QDir::cleanPath(path);
    if (!key.isEmpty()) {
        QMutexLocker lock(&bootstrapErrorMutex());
        pendingBootstrapErrors().remove(key);
    }
    AppPreferencesService bootstrap(path, prefsPath.isEmpty());
    if (!bootstrap.lastError().isEmpty() && !key.isEmpty()) {
        QMutexLocker lock(&bootstrapErrorMutex());
        pendingBootstrapErrors().insert(key, bootstrap.lastError());
    }
}

void AppPreferencesService::applyColorSchemeHint() {
    applyThemeToStyleHints(m_themeMode);
    if (m_themeMode == QLatin1String("dark")) {
        setEffectiveDarkMode(true);
    } else if (m_themeMode == QLatin1String("system")) {
        bool dark = false;
        if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
            if (QStyleHints* sh = QGuiApplication::styleHints()) dark = (sh->colorScheme() == Qt::ColorScheme::Dark);
        }
        setEffectiveDarkMode(dark);
    } else {
        setEffectiveDarkMode(false);
    }
}

void AppPreferencesService::applyDefaults() {
    m_themeMode = QStringLiteral("light");
    m_keepCanvasPaperWhiteInDarkMode = false;
    m_compactDensity = false;
    m_defaultRibbonMode = QStringLiteral("classic");
    m_reducedMotion = false;
    m_defaultShowRulers = true;
    m_defaultShowGrid = false;
    m_defaultShowPageFrame = true;
    m_defaultShowInspector = true;
    m_startupBehavior = QStringLiteral("blank");
    m_lastSessionFiles.clear();

    m_defaultStylePreset = QStringLiteral("ACD/ChemSketch");
    m_newDocColorModeOverride.clear();
    m_defaultFgExpanded = true;
    m_undoMaxSteps = 200;
    m_undoMaxMemoryMiB = 64;
    m_wheelMode = QStringLiteral("zoom");
    m_wheelZoomFactor = 1.15;
    m_atomSnapRadiusPx = 14;
    m_validationMode = QStringLiteral("live");
    m_checkValence = true;
    m_checkStereo = true;
    m_checkOverlapAtoms = true;
    m_checkOverlapBonds = true;
    m_checkRadicals = true;
    m_checkQueryRGroups = true;

    m_crashRecoveryIntervalSec = 60;
    m_autoSaveSavedFilesInPlace = false;
    m_customTemplatesDir.clear();
    m_customMonomerKetPath.clear();
    m_exportPngDpi = 600;
    m_exportPngBackground = QStringLiteral("white");
    m_exportCropMarginPt = 6.0;
    m_clipboardCopyPng = true;
    m_clipboardCopySvg = true;
    m_clipboardCopyMolfile = true;
    m_clipboardCopySmiles = true;

    m_strictOfflineMode = false;
    m_allowPubChemNameLookup = false;
}

QJsonObject AppPreferencesService::toJsonObject() const {
    QJsonObject obj = m_unknownKeys;
    obj.insert(QStringLiteral("schemaVersion"), std::max(kSchemaVersion, m_loadedSchemaVersion));
    obj.insert(QStringLiteral("migratedFromQtSettings"), m_migratedFromQtSettings);
    obj.insert(QStringLiteral("themeMode"), m_themeMode);
    obj.insert(QStringLiteral("keepCanvasPaperWhiteInDarkMode"), m_keepCanvasPaperWhiteInDarkMode);
    obj.insert(QStringLiteral("compactDensity"), m_compactDensity);
    obj.insert(QStringLiteral("defaultRibbonMode"), m_defaultRibbonMode);
    obj.insert(QStringLiteral("reducedMotion"), m_reducedMotion);
    obj.insert(QStringLiteral("defaultShowRulers"), m_defaultShowRulers);
    obj.insert(QStringLiteral("defaultShowGrid"), m_defaultShowGrid);
    obj.insert(QStringLiteral("defaultShowPageFrame"), m_defaultShowPageFrame);
    obj.insert(QStringLiteral("defaultShowInspector"), m_defaultShowInspector);
    obj.insert(QStringLiteral("startupBehavior"), m_startupBehavior);

    QJsonArray sessionArr;
    for (const QString& p : m_lastSessionFiles) sessionArr.append(p);
    obj.insert(QStringLiteral("lastSessionFiles"), sessionArr);

    obj.insert(QStringLiteral("defaultStylePreset"), m_defaultStylePreset);
    obj.insert(QStringLiteral("newDocColorModeOverride"), m_newDocColorModeOverride);
    obj.insert(QStringLiteral("defaultFgExpanded"), m_defaultFgExpanded);
    obj.insert(QStringLiteral("undoMaxSteps"), m_undoMaxSteps);
    obj.insert(QStringLiteral("undoMaxMemoryMiB"), m_undoMaxMemoryMiB);
    obj.insert(QStringLiteral("wheelMode"), m_wheelMode);
    obj.insert(QStringLiteral("wheelZoomFactor"), m_wheelZoomFactor);
    obj.insert(QStringLiteral("atomSnapRadiusPx"), m_atomSnapRadiusPx);
    obj.insert(QStringLiteral("validationMode"), m_validationMode);
    obj.insert(QStringLiteral("checkValence"), m_checkValence);
    obj.insert(QStringLiteral("checkStereo"), m_checkStereo);
    obj.insert(QStringLiteral("checkOverlapAtoms"), m_checkOverlapAtoms);
    obj.insert(QStringLiteral("checkOverlapBonds"), m_checkOverlapBonds);
    obj.insert(QStringLiteral("checkRadicals"), m_checkRadicals);
    obj.insert(QStringLiteral("checkQueryRGroups"), m_checkQueryRGroups);

    obj.insert(QStringLiteral("crashRecoveryIntervalSec"), m_crashRecoveryIntervalSec);
    obj.insert(QStringLiteral("autoSaveSavedFilesInPlace"), m_autoSaveSavedFilesInPlace);
    obj.insert(QStringLiteral("customTemplatesDir"), m_customTemplatesDir);
    obj.insert(QStringLiteral("customMonomerKetPath"), m_customMonomerKetPath);
    obj.insert(QStringLiteral("exportPngDpi"), m_exportPngDpi);
    obj.insert(QStringLiteral("exportPngBackground"), m_exportPngBackground);
    obj.insert(QStringLiteral("exportCropMarginPt"), m_exportCropMarginPt);
    obj.insert(QStringLiteral("clipboardCopyPng"), m_clipboardCopyPng);
    obj.insert(QStringLiteral("clipboardCopySvg"), m_clipboardCopySvg);
    obj.insert(QStringLiteral("clipboardCopyMolfile"), m_clipboardCopyMolfile);
    obj.insert(QStringLiteral("clipboardCopySmiles"), m_clipboardCopySmiles);

    obj.insert(QStringLiteral("strictOfflineMode"), m_strictOfflineMode);
    obj.insert(QStringLiteral("allowPubChemNameLookup"), m_allowPubChemNameLookup);
    return obj;
}

void AppPreferencesService::applyJsonObject(const QJsonObject& obj, bool includeMigratedFlag) {
    if (includeMigratedFlag && obj.contains(QLatin1String("migratedFromQtSettings"))) {
        m_migratedFromQtSettings = obj.value(QLatin1String("migratedFromQtSettings")).toBool();
    }
    if (obj.contains(QLatin1String("themeMode"))) m_themeMode = normalizeThemeMode(obj.value(QLatin1String("themeMode")).toString());
    if (obj.contains(QLatin1String("keepCanvasPaperWhiteInDarkMode"))) m_keepCanvasPaperWhiteInDarkMode = obj.value(QLatin1String("keepCanvasPaperWhiteInDarkMode")).toBool();
    if (obj.contains(QLatin1String("compactDensity"))) m_compactDensity = obj.value(QLatin1String("compactDensity")).toBool();
    if (obj.contains(QLatin1String("defaultRibbonMode"))) m_defaultRibbonMode = normalizeRibbonMode(obj.value(QLatin1String("defaultRibbonMode")).toString());
    if (obj.contains(QLatin1String("reducedMotion"))) m_reducedMotion = obj.value(QLatin1String("reducedMotion")).toBool();
    if (obj.contains(QLatin1String("defaultShowRulers"))) m_defaultShowRulers = obj.value(QLatin1String("defaultShowRulers")).toBool();
    if (obj.contains(QLatin1String("defaultShowGrid"))) m_defaultShowGrid = obj.value(QLatin1String("defaultShowGrid")).toBool();
    if (obj.contains(QLatin1String("defaultShowPageFrame"))) m_defaultShowPageFrame = obj.value(QLatin1String("defaultShowPageFrame")).toBool();
    if (obj.contains(QLatin1String("defaultShowInspector"))) m_defaultShowInspector = obj.value(QLatin1String("defaultShowInspector")).toBool();
    if (obj.contains(QLatin1String("startupBehavior"))) m_startupBehavior = normalizeStartupBehavior(obj.value(QLatin1String("startupBehavior")).toString());
    if (obj.contains(QLatin1String("lastSessionFiles")) && obj.value(QLatin1String("lastSessionFiles")).isArray()) {
        QStringList files;
        for (const QJsonValue& v : obj.value(QLatin1String("lastSessionFiles")).toArray()) {
            const QString s = v.toString();
            if (!s.isEmpty() && !files.contains(s)) files.append(s);
        }
        m_lastSessionFiles = files;
    }

    if (obj.contains(QLatin1String("defaultStylePreset"))) {
        const QString preset = obj.value(QLatin1String("defaultStylePreset")).toString().trimmed();
        if (!preset.isEmpty()) m_defaultStylePreset = preset;
    }
    if (obj.contains(QLatin1String("newDocColorModeOverride"))) {
        m_newDocColorModeOverride = normalizeColorModeOverride(obj.value(QLatin1String("newDocColorModeOverride")).toString());
    }
    if (obj.contains(QLatin1String("defaultFgExpanded"))) m_defaultFgExpanded = obj.value(QLatin1String("defaultFgExpanded")).toBool();
    if (obj.contains(QLatin1String("undoMaxSteps"))) m_undoMaxSteps = normalizeUndoMaxSteps(obj.value(QLatin1String("undoMaxSteps")).toInt(200));
    if (obj.contains(QLatin1String("undoMaxMemoryMiB"))) m_undoMaxMemoryMiB = normalizeUndoMaxMemoryMiB(obj.value(QLatin1String("undoMaxMemoryMiB")).toInt(64));
    if (obj.contains(QLatin1String("wheelMode"))) m_wheelMode = normalizeWheelMode(obj.value(QLatin1String("wheelMode")).toString());
    if (obj.contains(QLatin1String("wheelZoomFactor"))) m_wheelZoomFactor = clampWheelZoomFactor(obj.value(QLatin1String("wheelZoomFactor")).toDouble(1.15));
    if (obj.contains(QLatin1String("atomSnapRadiusPx"))) m_atomSnapRadiusPx = normalizeAtomSnapRadiusPx(obj.value(QLatin1String("atomSnapRadiusPx")).toInt(14));
    if (obj.contains(QLatin1String("validationMode"))) m_validationMode = normalizeValidationMode(obj.value(QLatin1String("validationMode")).toString());
    if (obj.contains(QLatin1String("checkValence"))) m_checkValence = obj.value(QLatin1String("checkValence")).toBool(true);
    if (obj.contains(QLatin1String("checkStereo"))) m_checkStereo = obj.value(QLatin1String("checkStereo")).toBool(true);
    if (obj.contains(QLatin1String("checkOverlapAtoms"))) m_checkOverlapAtoms = obj.value(QLatin1String("checkOverlapAtoms")).toBool(true);
    if (obj.contains(QLatin1String("checkOverlapBonds"))) m_checkOverlapBonds = obj.value(QLatin1String("checkOverlapBonds")).toBool(true);
    if (obj.contains(QLatin1String("checkRadicals"))) m_checkRadicals = obj.value(QLatin1String("checkRadicals")).toBool(true);
    if (obj.contains(QLatin1String("checkQueryRGroups"))) m_checkQueryRGroups = obj.value(QLatin1String("checkQueryRGroups")).toBool(true);

    if (obj.contains(QLatin1String("crashRecoveryIntervalSec"))) m_crashRecoveryIntervalSec = normalizeAutosaveSec(obj.value(QLatin1String("crashRecoveryIntervalSec")).toInt(60));
    if (obj.contains(QLatin1String("autoSaveSavedFilesInPlace"))) m_autoSaveSavedFilesInPlace = obj.value(QLatin1String("autoSaveSavedFilesInPlace")).toBool();
    // Preserve stored UNC paths across restarts/rollbacks even when Strict Offline is on;
    // syncProcessSnapshots() hides network paths from all loaders whenever Strict Offline is active.
    QString cleanedPath;
    if (obj.contains(QLatin1String("customTemplatesDir"))
        && normalizeLibraryPath(obj.value(QLatin1String("customTemplatesDir")).toString(), /*strictOffline=*/false, cleanedPath)) {
        m_customTemplatesDir = cleanedPath;
    }
    if (obj.contains(QLatin1String("customMonomerKetPath"))
        && normalizeLibraryPath(obj.value(QLatin1String("customMonomerKetPath")).toString(), /*strictOffline=*/false, cleanedPath)) {
        m_customMonomerKetPath = cleanedPath;
    }
    if (obj.contains(QLatin1String("exportPngDpi"))) m_exportPngDpi = normalizePngDpi(obj.value(QLatin1String("exportPngDpi")).toInt(600));
    if (obj.contains(QLatin1String("exportPngBackground"))) m_exportPngBackground = normalizePngBackground(obj.value(QLatin1String("exportPngBackground")).toString());
    if (obj.contains(QLatin1String("exportCropMarginPt"))) m_exportCropMarginPt = clampCropMarginPt(obj.value(QLatin1String("exportCropMarginPt")).toDouble(6.0));
    if (obj.contains(QLatin1String("clipboardCopyPng"))) m_clipboardCopyPng = obj.value(QLatin1String("clipboardCopyPng")).toBool(true);
    if (obj.contains(QLatin1String("clipboardCopySvg"))) m_clipboardCopySvg = obj.value(QLatin1String("clipboardCopySvg")).toBool(true);
    if (obj.contains(QLatin1String("clipboardCopyMolfile"))) m_clipboardCopyMolfile = obj.value(QLatin1String("clipboardCopyMolfile")).toBool(true);
    if (obj.contains(QLatin1String("clipboardCopySmiles"))) m_clipboardCopySmiles = obj.value(QLatin1String("clipboardCopySmiles")).toBool(true);

    if (obj.contains(QLatin1String("strictOfflineMode"))) m_strictOfflineMode = obj.value(QLatin1String("strictOfflineMode")).toBool();
    if (obj.contains(QLatin1String("allowPubChemNameLookup"))) m_allowPubChemNameLookup = obj.value(QLatin1String("allowPubChemNameLookup")).toBool();
}

void AppPreferencesService::loadFromDisk(bool migrateLegacySettings) {
    applyDefaults();
    m_migratedFromQtSettings = false;
    m_persistenceBlocked = false;
    m_loadedSchemaVersion = 0;
    m_unknownKeys = QJsonObject();

    bool loadedOk = false;
    bool needRewrite = false;
    if (!m_filePath.isEmpty() && QFile::exists(m_filePath)) {
        QFile f(m_filePath);
        if (!f.open(QIODevice::ReadOnly)) {
            m_persistenceBlocked = true;
            setLastError(QStringLiteral("Could not read existing preferences file: %1. Changes apply to this session only; the file will not be overwritten.").arg(m_filePath));
            return;
        }
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
        f.close();
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            const QJsonObject root = doc.object();
            applyJsonObject(root, true);
            m_loadedSchemaVersion = root.value(QLatin1String("schemaVersion")).toInt(0);
            const QJsonObject known = toJsonObject();
            for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
                if (!known.contains(it.key())) m_unknownKeys.insert(it.key(), it.value());
            }
            loadedOk = true;
        } else {
            const QString corruptPath = m_filePath + QStringLiteral(".corrupt");
            QFile::remove(corruptPath);
            if (!QFile::copy(m_filePath, corruptPath)) {
                m_persistenceBlocked = true;
                setLastError(QStringLiteral("Corrupt preferences file could not be backed up to %1; original preserved. Changes apply to this session only.").arg(corruptPath));
                return;
            }
            setLastError(QStringLiteral("Corrupt preferences file backed up to %1").arg(corruptPath));
            needRewrite = true;
        }
    }

    if (migrateLegacySettings && !m_migratedFromQtSettings) {
        QSettings legacy;
        migrateFromQSettings(legacy);
    } else if (needRewrite || !loadedOk) {
        if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, false)) {
            const QString msg = QStringLiteral("Could not save preferences to %1. Changes apply to this session only.").arg(m_filePath);
            setLastError(m_lastError.isEmpty() ? msg : (m_lastError + QStringLiteral(". ") + msg));
        }
    }

    if (!m_filePath.isEmpty()) {
        QString carried;
        {
            QMutexLocker lock(&bootstrapErrorMutex());
            carried = pendingBootstrapErrors().take(QDir::cleanPath(m_filePath));
        }
        if (m_lastError.isEmpty() && !carried.isEmpty()) {
            setLastError(carried);
        }
    }
}

void AppPreferencesService::migrateFromQSettings(QSettings& settings) {
    settings.beginGroup(QStringLiteral("ui"));
    if (settings.contains(QLatin1String("cpkColorsEnabled")) &&
        !settings.value(QLatin1String("cpkColorsEnabled")).toBool()) {
        m_newDocColorModeOverride = QStringLiteral("monochrome");
    }
    if (settings.contains(QLatin1String("allowPubChemNameLookup"))) {
        m_allowPubChemNameLookup = settings.value(QLatin1String("allowPubChemNameLookup")).toBool();
    }
    if (settings.contains(QLatin1String("compactDensityV2"))) {
        m_compactDensity = settings.value(QLatin1String("compactDensityV2")).toBool();
    }
    if (settings.contains(QLatin1String("ribbonMode"))) {
        const QString rm = settings.value(QLatin1String("ribbonMode")).toString().trimmed();
        if (!rm.isEmpty()) m_defaultRibbonMode = normalizeRibbonMode(rm);
    } else if (settings.value(QLatin1String("ribbonCollapsed")).toBool()) {
        m_defaultRibbonMode = QStringLiteral("simplified");
    }
    if (settings.contains(QLatin1String("fgFullStructure"))) {
        m_defaultFgExpanded = settings.value(QLatin1String("fgFullStructure")).toBool();
    }
    if (settings.contains(QLatin1String("panelState"))) {
        m_defaultShowInspector = settings.value(QLatin1String("panelState")).toString() != QLatin1String("collapsed");
    }
    settings.endGroup();

    const QString presetsPath = (m_filePath == defaultPreferencesFilePath())
        ? (QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/presets/drawing_style_presets.json"))
        : (QFileInfo(m_filePath).absolutePath() + QStringLiteral("/presets/drawing_style_presets.json"));
    QFile presetsFile(presetsPath);
    if (presetsFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument pDoc = QJsonDocument::fromJson(presetsFile.readAll());
        presetsFile.close();
        if (pDoc.isObject()) {
            const QString defPreset = pDoc.object().value(QLatin1String("defaultNewDocumentPreset")).toString().trimmed();
            if (!defPreset.isEmpty()) m_defaultStylePreset = defPreset;
        }
    }

    m_migratedFromQtSettings = true;
    syncProcessSnapshots();
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, false)) {
        const QString msg = QStringLiteral("Could not save preferences to %1. Changes apply to this session only.").arg(m_filePath);
        setLastError(m_lastError.isEmpty() ? msg : (m_lastError + QStringLiteral(". ") + msg));
    }
    emit migratedFromQtSettingsChanged();
    emitAllChanged();
}

bool AppPreferencesService::saveToDisk(const QString& path, bool recordError) {
    if (path.isEmpty()) return false;
    if (m_persistenceBlocked && path == m_filePath) {
        if (recordError) {
            setLastError(QStringLiteral("Preferences not saved: the existing file %1 could not be read or backed up and was left untouched. Changes apply to this session only.").arg(path));
        }
        return false;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile out(path);
    const QByteArray payload = QJsonDocument(toJsonObject()).toJson(QJsonDocument::Indented);
    if (!out.open(QIODevice::WriteOnly) || out.write(payload) != payload.size() || !out.commit()) {
        out.cancelWriting();
        if (recordError) setLastError(QStringLiteral("Could not save preferences to %1").arg(path));
        return false;
    }
    if (recordError) setLastError(QString());
    return true;
}

bool AppPreferencesService::exportPreferencesToFile(const QUrl& fileUrl) {
    return exportPreferencesJson(urlToLocalPath(fileUrl));
}

bool AppPreferencesService::importPreferencesFromFile(const QUrl& fileUrl) {
    return importPreferencesJson(urlToLocalPath(fileUrl));
}

bool AppPreferencesService::exportPreferencesJson(const QString& filePath) {
    if (filePath.isEmpty()) {
        setLastError(QStringLiteral("Export path is empty."));
        return false;
    }
    return saveToDisk(filePath, true);
}

bool AppPreferencesService::importPreferencesJson(const QString& filePath) {
    if (filePath.isEmpty()) {
        setLastError(QStringLiteral("Import path is empty."));
        return false;
    }
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        setLastError(QStringLiteral("Could not open preferences file: %1").arg(filePath));
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        setLastError(QStringLiteral("Invalid preferences JSON file: %1").arg(pe.errorString()));
        return false;
    }
    const QJsonObject root = doc.object();
    const QJsonObject prevJson = toJsonObject();
    const bool prevMigrated = m_migratedFromQtSettings;
    const bool prevBlocked = m_persistenceBlocked;
    const int prevSchemaVersion = m_loadedSchemaVersion;
    const QJsonObject prevUnknownKeys = m_unknownKeys;
    m_persistenceBlocked = false; // explicit import is a deliberate replacement of the unreadable file
    m_loadedSchemaVersion = 0;
    m_unknownKeys = QJsonObject();
    applyJsonObject(root, false);
    m_migratedFromQtSettings = true;
    const QJsonObject known = toJsonObject();
    m_loadedSchemaVersion = root.value(QLatin1String("schemaVersion")).toInt(0);
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        if (!known.contains(it.key())) m_unknownKeys.insert(it.key(), it.value());
    }
    if (!m_filePath.isEmpty() && !saveToDisk(m_filePath, false)) {
        m_persistenceBlocked = prevBlocked;
        m_loadedSchemaVersion = prevSchemaVersion;
        m_unknownKeys = prevUnknownKeys;
        applyDefaults();
        applyJsonObject(prevJson, false);
        m_migratedFromQtSettings = prevMigrated;
        applyColorSchemeHint();
        syncProcessSnapshots();
        setLastError(QStringLiteral("Could not save imported preferences to %1; previous options were restored.").arg(m_filePath));
        return false;
    }
    setLastError(QString());
    applyColorSchemeHint();
    syncProcessSnapshots();
    if (!prevMigrated) emit migratedFromQtSettingsChanged();
    emitAllChanged();
    return true;
}

void AppPreferencesService::resetToFactoryDefaults() {
    const bool prevMigrated = m_migratedFromQtSettings;
    applyDefaults();
    m_migratedFromQtSettings = true;
    applyColorSchemeHint();
    syncProcessSnapshots();
    const bool prevBlocked = m_persistenceBlocked;
    m_persistenceBlocked = false; // explicit reset is a deliberate replacement
    if (!saveToDisk(m_filePath, true)) m_persistenceBlocked = prevBlocked; // failure surfaced via lastError
    if (!prevMigrated) emit migratedFromQtSettingsChanged();
    emitAllChanged();
}

QString AppPreferencesService::normalizeThemeMode(const QString& raw) {
    return ::normalizeThemeMode(raw);
}
QString AppPreferencesService::normalizeRibbonMode(const QString& raw) {
    return ::normalizeRibbonMode(raw);
}
QString AppPreferencesService::normalizeStartupBehavior(const QString& raw) {
    return ::normalizeStartupBehavior(raw);
}
QString AppPreferencesService::normalizeColorModeOverride(const QString& raw) {
    return ::normalizeColorModeOverride(raw);
}
QString AppPreferencesService::normalizePngBackground(const QString& raw) {
    return ::normalizePngBackground(raw);
}
int AppPreferencesService::normalizeAutosaveSec(int sec) {
    return ::normalizeAutosaveSec(sec);
}
int AppPreferencesService::normalizePngDpi(int dpi) {
    return ::normalizePngDpi(dpi);
}
double AppPreferencesService::clampCropMarginPt(double pt) {
    return ::clampCropMarginPt(pt);
}
