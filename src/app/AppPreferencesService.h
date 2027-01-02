// src/app/AppPreferencesService.h
#ifndef APPPREFERENCESSERVICE_H
#define APPPREFERENCESSERVICE_H

#include <QJsonObject>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <Qt>
#include <QtQml/qqml.h>
#include <functional>

// Application-level preferences singleton persisted atomically at
// <AppDataLocation>/preferences.json (schemaVersion: 1), with one-time
// migration from legacy QtCore.Settings category "ui".
class AppPreferencesService : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Category 1: General & Appearance
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY themeModeChanged)
    Q_PROPERTY(bool effectiveDarkMode READ effectiveDarkMode NOTIFY effectiveDarkModeChanged)
    Q_PROPERTY(bool keepCanvasPaperWhiteInDarkMode READ keepCanvasPaperWhiteInDarkMode WRITE setKeepCanvasPaperWhiteInDarkMode NOTIFY keepCanvasPaperWhiteInDarkModeChanged)
    Q_PROPERTY(bool compactDensity READ compactDensity WRITE setCompactDensity NOTIFY compactDensityChanged)
    Q_PROPERTY(QString defaultRibbonMode READ defaultRibbonMode WRITE setDefaultRibbonMode NOTIFY defaultRibbonModeChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
    Q_PROPERTY(bool defaultShowRulers READ defaultShowRulers WRITE setDefaultShowRulers NOTIFY defaultShowRulersChanged)
    Q_PROPERTY(bool defaultShowGrid READ defaultShowGrid WRITE setDefaultShowGrid NOTIFY defaultShowGridChanged)
    Q_PROPERTY(bool defaultShowPageFrame READ defaultShowPageFrame WRITE setDefaultShowPageFrame NOTIFY defaultShowPageFrameChanged)
    Q_PROPERTY(bool defaultShowInspector READ defaultShowInspector WRITE setDefaultShowInspector NOTIFY defaultShowInspectorChanged)
    Q_PROPERTY(QString startupBehavior READ startupBehavior WRITE setStartupBehavior NOTIFY startupBehaviorChanged)
    Q_PROPERTY(QStringList lastSessionFiles READ lastSessionFiles WRITE setLastSessionFiles NOTIFY lastSessionFilesChanged)

    // Category 2: Editing & Chemistry
    Q_PROPERTY(QString defaultStylePreset READ defaultStylePreset WRITE setDefaultStylePreset NOTIFY defaultStylePresetChanged)
    Q_PROPERTY(QString newDocColorModeOverride READ newDocColorModeOverride WRITE setNewDocColorModeOverride NOTIFY newDocColorModeOverrideChanged)
    Q_PROPERTY(bool defaultFgExpanded READ defaultFgExpanded WRITE setDefaultFgExpanded NOTIFY defaultFgExpandedChanged)
    Q_PROPERTY(int undoMaxSteps READ undoMaxSteps WRITE setUndoMaxSteps NOTIFY undoMaxStepsChanged)
    Q_PROPERTY(int undoMaxMemoryMiB READ undoMaxMemoryMiB WRITE setUndoMaxMemoryMiB NOTIFY undoMaxMemoryMiBChanged)
    Q_PROPERTY(QString wheelMode READ wheelMode WRITE setWheelMode NOTIFY wheelModeChanged)
    Q_PROPERTY(double wheelZoomFactor READ wheelZoomFactor WRITE setWheelZoomFactor NOTIFY wheelZoomFactorChanged)
    Q_PROPERTY(int atomSnapRadiusPx READ atomSnapRadiusPx WRITE setAtomSnapRadiusPx NOTIFY atomSnapRadiusPxChanged)
    Q_PROPERTY(QString validationMode READ validationMode WRITE setValidationMode NOTIFY validationModeChanged)
    Q_PROPERTY(bool checkValence READ checkValence WRITE setCheckValence NOTIFY checkValenceChanged)
    Q_PROPERTY(bool checkStereo READ checkStereo WRITE setCheckStereo NOTIFY checkStereoChanged)
    Q_PROPERTY(bool checkOverlapAtoms READ checkOverlapAtoms WRITE setCheckOverlapAtoms NOTIFY checkOverlapAtomsChanged)
    Q_PROPERTY(bool checkOverlapBonds READ checkOverlapBonds WRITE setCheckOverlapBonds NOTIFY checkOverlapBondsChanged)
    Q_PROPERTY(bool checkRadicals READ checkRadicals WRITE setCheckRadicals NOTIFY checkRadicalsChanged)
    Q_PROPERTY(bool checkQueryRGroups READ checkQueryRGroups WRITE setCheckQueryRGroups NOTIFY checkQueryRGroupsChanged)

    // Category 3: Files & Export
    Q_PROPERTY(int crashRecoveryIntervalSec READ crashRecoveryIntervalSec WRITE setCrashRecoveryIntervalSec NOTIFY crashRecoveryIntervalSecChanged)
    Q_PROPERTY(bool autoSaveSavedFilesInPlace READ autoSaveSavedFilesInPlace WRITE setAutoSaveSavedFilesInPlace NOTIFY autoSaveSavedFilesInPlaceChanged)
    Q_PROPERTY(QString customTemplatesDir READ customTemplatesDir WRITE setCustomTemplatesDir NOTIFY customTemplatesDirChanged)
    Q_PROPERTY(QString customMonomerKetPath READ customMonomerKetPath WRITE setCustomMonomerKetPath NOTIFY customMonomerKetPathChanged)
    Q_PROPERTY(int exportPngDpi READ exportPngDpi WRITE setExportPngDpi NOTIFY exportPngDpiChanged)
    Q_PROPERTY(QString exportPngBackground READ exportPngBackground WRITE setExportPngBackground NOTIFY exportPngBackgroundChanged)
    Q_PROPERTY(double exportCropMarginPt READ exportCropMarginPt WRITE setExportCropMarginPt NOTIFY exportCropMarginPtChanged)
    Q_PROPERTY(bool clipboardCopyPng READ clipboardCopyPng WRITE setClipboardCopyPng NOTIFY clipboardCopyPngChanged)
    Q_PROPERTY(bool clipboardCopySvg READ clipboardCopySvg WRITE setClipboardCopySvg NOTIFY clipboardCopySvgChanged)
    Q_PROPERTY(bool clipboardCopyMolfile READ clipboardCopyMolfile WRITE setClipboardCopyMolfile NOTIFY clipboardCopyMolfileChanged)
    Q_PROPERTY(bool clipboardCopySmiles READ clipboardCopySmiles WRITE setClipboardCopySmiles NOTIFY clipboardCopySmilesChanged)

    // Category 4: Privacy & Network
    Q_PROPERTY(bool strictOfflineMode READ strictOfflineMode WRITE setStrictOfflineMode NOTIFY strictOfflineModeChanged)
    Q_PROPERTY(bool allowPubChemNameLookup READ allowPubChemNameLookup WRITE setAllowPubChemNameLookup NOTIFY allowPubChemNameLookupChanged)
    Q_PROPERTY(bool effectiveOnlineLookupAllowed READ effectiveOnlineLookupAllowed NOTIFY effectiveOnlineLookupAllowedChanged)

    // Metadata / diagnostics
    Q_PROPERTY(bool migratedFromQtSettings READ migratedFromQtSettings NOTIFY migratedFromQtSettingsChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    static constexpr int kSchemaVersion = 1;

    explicit AppPreferencesService(QObject* parent = nullptr);
    explicit AppPreferencesService(const QString& customFilePath, bool migrateLegacySettings, QObject* parent = nullptr);
    ~AppPreferencesService() override = default;

    // Static paths, startup hook, and thread-safe snapshots for C++ services.
    static QString defaultPreferencesFilePath();
    static void applyStartupColorScheme(const QString& prefsPath = QString());

    struct ValidationRulesSnapshot {
        bool valence = true;
        bool stereo = true;
        bool overlapAtoms = true;
        bool overlapBonds = true;
        bool radicals = true;
        bool queryRGroups = true;
    };
    struct ClipboardFormatsSnapshot {
        bool png = true;
        bool svg = true;
        bool molfile = true;
        bool smiles = true;
    };

    static bool isStrictOfflineModeActive();
    static void setStrictOfflineModeForTesting(bool enabled);
    static void registerStrictOfflineListener(QObject* owner, std::function<void()> onEnabled);
    static int exportPngDpiSnapshot();
    static QString exportPngBackgroundSnapshot();
    static double exportCropMarginPtSnapshot();
    static QString customTemplatesDirSnapshot();
    static QString customMonomerKetPathSnapshot();
    static QString defaultStylePresetSnapshot();
    static QString newDocColorModeOverrideSnapshot();
    static bool defaultShowGridSnapshot();
    static bool defaultShowPageFrameSnapshot();
    static int undoMaxStepsSnapshot();
    static int undoMaxMemoryMiBSnapshot();
    static ValidationRulesSnapshot validationRulesSnapshot();
    static ClipboardFormatsSnapshot clipboardFormatsSnapshot();

    // Getters
    QString themeMode() const { return m_themeMode; }
    bool effectiveDarkMode() const { return m_effectiveDarkMode; }
    bool keepCanvasPaperWhiteInDarkMode() const { return m_keepCanvasPaperWhiteInDarkMode; }
    bool compactDensity() const { return m_compactDensity; }
    QString defaultRibbonMode() const { return m_defaultRibbonMode; }
    bool reducedMotion() const { return m_reducedMotion; }
    bool defaultShowRulers() const { return m_defaultShowRulers; }
    bool defaultShowGrid() const { return m_defaultShowGrid; }
    bool defaultShowPageFrame() const { return m_defaultShowPageFrame; }
    bool defaultShowInspector() const { return m_defaultShowInspector; }
    QString startupBehavior() const { return m_startupBehavior; }
    QStringList lastSessionFiles() const { return m_lastSessionFiles; }

    QString defaultStylePreset() const { return m_defaultStylePreset; }
    QString newDocColorModeOverride() const { return m_newDocColorModeOverride; }
    bool defaultFgExpanded() const { return m_defaultFgExpanded; }
    int undoMaxSteps() const { return m_undoMaxSteps; }
    int undoMaxMemoryMiB() const { return m_undoMaxMemoryMiB; }
    QString wheelMode() const { return m_wheelMode; }
    double wheelZoomFactor() const { return m_wheelZoomFactor; }
    int atomSnapRadiusPx() const { return m_atomSnapRadiusPx; }
    QString validationMode() const { return m_validationMode; }
    bool checkValence() const { return m_checkValence; }
    bool checkStereo() const { return m_checkStereo; }
    bool checkOverlapAtoms() const { return m_checkOverlapAtoms; }
    bool checkOverlapBonds() const { return m_checkOverlapBonds; }
    bool checkRadicals() const { return m_checkRadicals; }
    bool checkQueryRGroups() const { return m_checkQueryRGroups; }

    int crashRecoveryIntervalSec() const { return m_crashRecoveryIntervalSec; }
    bool autoSaveSavedFilesInPlace() const { return m_autoSaveSavedFilesInPlace; }
    QString customTemplatesDir() const { return m_customTemplatesDir; }
    QString customMonomerKetPath() const { return m_customMonomerKetPath; }
    int exportPngDpi() const { return m_exportPngDpi; }
    QString exportPngBackground() const { return m_exportPngBackground; }
    double exportCropMarginPt() const { return m_exportCropMarginPt; }
    bool clipboardCopyPng() const { return m_clipboardCopyPng; }
    bool clipboardCopySvg() const { return m_clipboardCopySvg; }
    bool clipboardCopyMolfile() const { return m_clipboardCopyMolfile; }
    bool clipboardCopySmiles() const { return m_clipboardCopySmiles; }

    bool strictOfflineMode() const { return m_strictOfflineMode; }
    bool allowPubChemNameLookup() const { return m_allowPubChemNameLookup; }
    bool effectiveOnlineLookupAllowed() const { return !m_strictOfflineMode && m_allowPubChemNameLookup; }

    bool migratedFromQtSettings() const { return m_migratedFromQtSettings; }
    QString lastError() const { return m_lastError; }
    QString filePath() const { return m_filePath; }

    // Setters
    void setThemeMode(const QString& value);
    void setKeepCanvasPaperWhiteInDarkMode(bool value);
    void setCompactDensity(bool value);
    void setDefaultRibbonMode(const QString& value);
    void setReducedMotion(bool value);
    void setDefaultShowRulers(bool value);
    void setDefaultShowGrid(bool value);
    void setDefaultShowPageFrame(bool value);
    void setDefaultShowInspector(bool value);
    void setStartupBehavior(const QString& value);
    void setLastSessionFiles(const QStringList& value);

    void setDefaultStylePreset(const QString& value);
    void setNewDocColorModeOverride(const QString& value);
    void setDefaultFgExpanded(bool value);
    void setUndoMaxSteps(int value);
    void setUndoMaxMemoryMiB(int value);
    void setWheelMode(const QString& value);
    void setWheelZoomFactor(double value);
    void setAtomSnapRadiusPx(int value);
    void setValidationMode(const QString& value);
    void setCheckValence(bool value);
    void setCheckStereo(bool value);
    void setCheckOverlapAtoms(bool value);
    void setCheckOverlapBonds(bool value);
    void setCheckRadicals(bool value);
    void setCheckQueryRGroups(bool value);

    void setCrashRecoveryIntervalSec(int value);
    void setAutoSaveSavedFilesInPlace(bool value);
    void setCustomTemplatesDir(const QString& value);
    void setCustomMonomerKetPath(const QString& value);
    void setExportPngDpi(int value);
    void setExportPngBackground(const QString& value);
    void setExportCropMarginPt(double value);
    void setClipboardCopyPng(bool value);
    void setClipboardCopySvg(bool value);
    void setClipboardCopyMolfile(bool value);
    void setClipboardCopySmiles(bool value);

    void setStrictOfflineMode(bool value);
    void setAllowPubChemNameLookup(bool value);

    // Migration, backup/restore, reset, and QML utility
    void migrateFromQSettings(QSettings& settings);
    void simulateSystemColorSchemeForTesting(Qt::ColorScheme scheme);

    Q_INVOKABLE bool exportPreferencesToFile(const QUrl& fileUrl);
    Q_INVOKABLE bool importPreferencesFromFile(const QUrl& fileUrl);
    bool exportPreferencesJson(const QString& filePath);
    bool importPreferencesJson(const QString& filePath);
    Q_INVOKABLE void resetToFactoryDefaults();
    Q_INVOKABLE QString urlToLocalPath(const QUrl& url) const;
    Q_INVOKABLE QUrl localPathToUrl(const QString& pathOrUrl) const;

Q_SIGNALS:
    void themeModeChanged();
    void effectiveDarkModeChanged();
    void keepCanvasPaperWhiteInDarkModeChanged();
    void compactDensityChanged();
    void defaultRibbonModeChanged();
    void reducedMotionChanged();
    void defaultShowRulersChanged();
    void defaultShowGridChanged();
    void defaultShowPageFrameChanged();
    void defaultShowInspectorChanged();
    void startupBehaviorChanged();
    void lastSessionFilesChanged();

    void defaultStylePresetChanged();
    void newDocColorModeOverrideChanged();
    void defaultFgExpandedChanged();
    void undoMaxStepsChanged();
    void undoMaxMemoryMiBChanged();
    void wheelModeChanged();
    void wheelZoomFactorChanged();
    void atomSnapRadiusPxChanged();
    void validationModeChanged();
    void checkValenceChanged();
    void checkStereoChanged();
    void checkOverlapAtomsChanged();
    void checkOverlapBondsChanged();
    void checkRadicalsChanged();
    void checkQueryRGroupsChanged();

    void crashRecoveryIntervalSecChanged();
    void autoSaveSavedFilesInPlaceChanged();
    void customTemplatesDirChanged();
    void customMonomerKetPathChanged();
    void exportPngDpiChanged();
    void exportPngBackgroundChanged();
    void exportCropMarginPtChanged();
    void clipboardCopyPngChanged();
    void clipboardCopySvgChanged();
    void clipboardCopyMolfileChanged();
    void clipboardCopySmilesChanged();

    void strictOfflineModeChanged();
    void allowPubChemNameLookupChanged();
    void effectiveOnlineLookupAllowedChanged();

    void migratedFromQtSettingsChanged();
    void lastErrorChanged();
    void preferencesReloaded();

private:
    void initAndLoad(bool migrateLegacySettings);
    void applyDefaults();
    void loadFromDisk(bool migrateLegacySettings);
    bool saveToDisk(const QString& path, bool recordError = true);
    QJsonObject toJsonObject() const;
    void applyJsonObject(const QJsonObject& obj, bool includeMigratedFlag);
    void applyAppearanceJson(const QJsonObject& obj);
    void applyEditorJson(const QJsonObject& obj);
    void applyFilesAndPrivacyJson(const QJsonObject& obj);
    void applyColorSchemeHint();
    void setEffectiveDarkMode(bool dark);
    void syncProcessSnapshots() const;
    void syncPhase3Snapshots() const;
    void setLastError(const QString& err);
    void emitAllChanged();
    void emitPhase3Changed();

    static QString normalizeThemeMode(const QString& raw);
    static QString normalizeRibbonMode(const QString& raw);
    static QString normalizeStartupBehavior(const QString& raw);
    static QString normalizeColorModeOverride(const QString& raw);
    static QString normalizePngBackground(const QString& raw);
    static int normalizeAutosaveSec(int sec);
    static int normalizePngDpi(int dpi);
    static double clampCropMarginPt(double pt);
    // Library path validation: returns true and sets `out` (cleaned, absolute) when acceptable.
    // Empty clears; relative paths are rejected; UNC/network paths are rejected while Strict Offline is on.
    static bool normalizeLibraryPath(const QString& raw, bool strictOffline, QString& out);
public:
    static bool isNetworkPath(const QString& path);
private:
    static int normalizeUndoMaxSteps(int value);
    static int normalizeUndoMaxMemoryMiB(int value);
    static QString normalizeWheelMode(const QString& raw);
    static double clampWheelZoomFactor(double value);
    static int normalizeAtomSnapRadiusPx(int value);
    static QString normalizeValidationMode(const QString& raw);

    QString m_filePath;
    // Set when the existing preferences file could not be read or backed up: setters must not
    // overwrite it (the original may hold the user's real preferences).
    bool m_persistenceBlocked = false;
    int m_loadedSchemaVersion = 0;
    QJsonObject m_unknownKeys; // keys written by a newer/other build, preserved verbatim on save

    QString m_themeMode = QStringLiteral("light");
    bool m_effectiveDarkMode = false;
    bool m_keepCanvasPaperWhiteInDarkMode = false;
    bool m_compactDensity = false;
    QString m_defaultRibbonMode = QStringLiteral("classic");
    bool m_reducedMotion = false;
    bool m_defaultShowRulers = true;
    bool m_defaultShowGrid = false;
    bool m_defaultShowPageFrame = true;
    bool m_defaultShowInspector = true;
    QString m_startupBehavior = QStringLiteral("blank");
    QStringList m_lastSessionFiles;

    QString m_defaultStylePreset = QStringLiteral("ACD/ChemSketch");
    QString m_newDocColorModeOverride;
    bool m_defaultFgExpanded = true;
    int m_undoMaxSteps = 200;
    int m_undoMaxMemoryMiB = 64;
    QString m_wheelMode = QStringLiteral("zoom");
    double m_wheelZoomFactor = 1.15;
    int m_atomSnapRadiusPx = 14;
    QString m_validationMode = QStringLiteral("live");
    bool m_checkValence = true;
    bool m_checkStereo = true;
    bool m_checkOverlapAtoms = true;
    bool m_checkOverlapBonds = true;
    bool m_checkRadicals = true;
    bool m_checkQueryRGroups = true;

    int m_crashRecoveryIntervalSec = 60;
    bool m_autoSaveSavedFilesInPlace = false;
    QString m_customTemplatesDir;
    QString m_customMonomerKetPath;
    int m_exportPngDpi = 600;
    QString m_exportPngBackground = QStringLiteral("white");
    double m_exportCropMarginPt = 6.0;
    bool m_clipboardCopyPng = true;
    bool m_clipboardCopySvg = true;
    bool m_clipboardCopyMolfile = true;
    bool m_clipboardCopySmiles = true;

    bool m_strictOfflineMode = false;
    bool m_allowPubChemNameLookup = false;

    bool m_migratedFromQtSettings = false;
    QString m_lastError;
};

#endif // APPPREFERENCESSERVICE_H
