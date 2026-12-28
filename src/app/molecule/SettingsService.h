// src/app/molecule/SettingsService.h
#ifndef SETTINGSSERVICE_H
#define SETTINGSSERVICE_H

#include <QObject>
#include <QList>
#include <optional>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>
#include <QJsonObject>
#include <QtQml/qqml.h>
#include "DrawingStyle.h"
#include "PageSettings.h"

struct StylePreset {
    QString name;
    QString provenance;
    DrawingStyle drawingStyle;
    PageSettings pageSettings;
    bool isBuiltIn = false;
};

// QML-accessible singleton managing per-document draft style/page settings,
// built-in/custom presets, default preset for new tabs, and .qtsstyle.json IO.
class SettingsService : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit SettingsService(QObject* parent = nullptr);
    ~SettingsService();

    Q_INVOKABLE void initializeDraft(const DrawingStyle& style, const PageSettings& pageSettings);
    Q_INVOKABLE void initializeDraftFromJson(const QJsonObject& style, const QJsonObject& pageSettings);

    // Legacy scalar draft properties (kept for compatibility with existing QML/tests)
    Q_PROPERTY(double draftBondLength READ draftBondLength WRITE setDraftBondLength NOTIFY draftChanged)
    Q_PROPERTY(double draftLineWidth READ draftLineWidth WRITE setDraftLineWidth NOTIFY draftChanged)
    Q_PROPERTY(QString draftFontFamily READ draftFontFamily WRITE setDraftFontFamily NOTIFY draftChanged)
    Q_PROPERTY(int draftFontSize READ draftFontSize WRITE setDraftFontSize NOTIFY draftChanged)
    Q_PROPERTY(bool draftMonochrome READ draftMonochrome WRITE setDraftMonochrome NOTIFY draftChanged)
    Q_PROPERTY(double draftPageWidth READ draftPageWidth WRITE setDraftPageWidth NOTIFY draftChanged)
    Q_PROPERTY(double draftPageHeight READ draftPageHeight WRITE setDraftPageHeight NOTIFY draftChanged)
    Q_PROPERTY(double draftMarginLeft READ draftMarginLeft WRITE setDraftMarginLeft NOTIFY draftChanged)
    Q_PROPERTY(double draftMarginRight READ draftMarginRight WRITE setDraftMarginRight NOTIFY draftChanged)
    Q_PROPERTY(double draftMarginTop READ draftMarginTop WRITE setDraftMarginTop NOTIFY draftChanged)
    Q_PROPERTY(double draftMarginBottom READ draftMarginBottom WRITE setDraftMarginBottom NOTIFY draftChanged)

    // Full Phase 1a draft maps & preset metadata
    Q_PROPERTY(QVariantMap draftStyleMap READ draftStyleMap NOTIFY draftChanged)
    Q_PROPERTY(QVariantMap draftPageMap READ draftPageMap NOTIFY draftChanged)
    Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY presetsChanged)
    Q_PROPERTY(QString defaultNewDocumentPreset READ defaultNewDocumentPreset WRITE setDefaultNewDocumentPreset NOTIFY defaultPresetChanged)

    double draftBondLength() const { return m_draftDrawingStyle.bondLength; }
    double draftLineWidth() const { return m_draftDrawingStyle.lineWidth; }
    QString draftFontFamily() const { return m_draftDrawingStyle.fontFamily; }
    int draftFontSize() const { return qRound(m_draftDrawingStyle.effectiveAtomFontSizePt()); }
    bool draftMonochrome() const { return m_draftDrawingStyle.effectiveColorMode() == DrawingStyle::ColorMode::Monochrome; }
    double draftPageWidth() const { return m_draftPageSettings.widthMm; }
    double draftPageHeight() const { return m_draftPageSettings.heightMm; }
    double draftMarginLeft() const { return m_draftPageSettings.marginLeftMm; }
    double draftMarginRight() const { return m_draftPageSettings.marginRightMm; }
    double draftMarginTop() const { return m_draftPageSettings.marginTopMm; }
    double draftMarginBottom() const { return m_draftPageSettings.marginBottomMm; }

    QVariantMap draftStyleMap() const;
    QVariantMap draftPageMap() const;
    QStringList presetNames() const;
    QString defaultNewDocumentPreset() const { return m_defaultPresetName; }

    void setDraftBondLength(double value);
    void setDraftLineWidth(double value);
    void setDraftFontFamily(const QString& value);
    void setDraftFontSize(int value);
    void setDraftMonochrome(bool value);
    void setDraftPageWidth(double value);
    void setDraftPageHeight(double value);
    void setDraftMarginLeft(double value);
    void setDraftMarginRight(double value);
    void setDraftMarginTop(double value);
    void setDraftMarginBottom(double value);
    void setDefaultNewDocumentPreset(const QString& name);

    Q_INVOKABLE void patchDraftStyle(const QVariantMap& patch);
    Q_INVOKABLE void patchDraftPage(const QVariantMap& patch);
    Q_INVOKABLE double draftBondLengthInUnit(const QString& unit) const;
    Q_INVOKABLE void setDraftBondLengthInUnit(double value, const QString& unit);
    Q_INVOKABLE double convertLength(double value, const QString& fromUnit, const QString& toUnit) const;

    Q_INVOKABLE DrawingStyle getDraftDrawingStyle() const;
    Q_INVOKABLE PageSettings getDraftPageSettings() const;
    Q_INVOKABLE QJsonObject getDraftDrawingStyleJson() const;
    Q_INVOKABLE QJsonObject getDraftPageSettingsJson() const;

    // Preset management
    Q_INVOKABLE QVariantList getPresets() const;
    Q_INVOKABLE bool loadPreset(int index);
    Q_INVOKABLE bool loadPresetByName(const QString& name);
    Q_INVOKABLE bool savePreset(const QString& name, bool allowOverwrite = false);
    Q_INVOKABLE bool renamePreset(int index, const QString& newName);
    Q_INVOKABLE bool deletePreset(int index);
    Q_INVOKABLE bool hasPreset(const QString& name) const;
    Q_INVOKABLE bool isBuiltInPreset(int index) const;
    Q_INVOKABLE QString matchingPresetName(const QJsonObject& styleJson) const;
    Q_INVOKABLE QJsonObject presetDrawingStyleJson(const QString& name) const;
    Q_INVOKABLE QJsonObject presetPageSettingsJson(const QString& name) const;
    Q_INVOKABLE QStringList getAvailableFonts() const;

    // Native style export/import (.qtsstyle.json) & ChemDraw style import (.cdxml/.cds/.cdx)
    Q_INVOKABLE bool exportStyleToFile(const QUrl& fileUrl, const QString& presetName = QString());
    Q_INVOKABLE bool importStyleFromFile(const QUrl& fileUrl, bool saveAsCustomPreset = true);
    Q_INVOKABLE bool importChemDrawStyleFromFile(const QUrl& fileUrl, bool saveAsCustomPreset = true);

    Q_INVOKABLE void applyToDocument(int docId);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool hasChanges() const;
    Q_INVOKABLE void resetDraftToDefaults();

    // Built-in catalog & startup preset resolution for DocumentManager::addDocument()
    static QList<StylePreset> builtInPresets();
    static StylePreset resolveDefaultNewDocumentPreset(const QString& preferredPresetName = QString());
    static QString defaultPresetsFilePath();

Q_SIGNALS:
    void draftChanged();
    void presetsChanged();
    void defaultPresetChanged();
    void applyRequested(int docId);
    void cancelRequested();
    void presetOverwritePrompt(const QString& name);
    void presetError(const QString& message);

private:
    void loadPresetsFromStorage();
    bool savePresetsToStorage();
    QString getPresetsPath() const;
    void ensureBuiltInPresets();
    int findPresetIndex(const QString& name) const;
    bool savePresetWithProvenance(const QString& name, const QString& provenance, bool allowOverwrite);
    StylePreset resolvePresetByName(const QString& name) const;

    static SettingsService* s_instance;

    DrawingStyle m_draftDrawingStyle;
    PageSettings m_draftPageSettings;
    DrawingStyle m_originalDrawingStyle;
    PageSettings m_originalPageSettings;

    QList<StylePreset> m_presets;
    QString m_defaultPresetName = QStringLiteral("ACD/ChemSketch");
    QString m_pendingImportName;
    QString m_pendingImportProvenance;
    std::optional<DrawingStyle> m_pendingImportStyle;
    bool m_presetsLoaded = false;
    bool m_presetsDirty = false;
};

#endif // SETTINGSSERVICE_H
