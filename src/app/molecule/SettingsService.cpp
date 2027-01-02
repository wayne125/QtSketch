// src/app/molecule/SettingsService.cpp
#include "SettingsService.h"
#include <QFontDatabase>
#include <cmath>

SettingsService* SettingsService::s_instance = nullptr;

SettingsService::SettingsService(QObject* parent) : QObject(parent) {
    if (!s_instance) s_instance = this;
    loadPresetsFromStorage();
    m_draftDrawingStyle = DrawingStyle::defaults();
    m_draftPageSettings = PageSettings::defaults();
    m_originalDrawingStyle = m_draftDrawingStyle;
    m_originalPageSettings = m_draftPageSettings;
}

SettingsService::~SettingsService() {
    if (m_presetsDirty) {
        savePresetsToStorage();
    }
    if (s_instance == this) s_instance = nullptr;
}

void SettingsService::initializeDraft(const DrawingStyle& style, const PageSettings& pageSettings) {
    m_originalDrawingStyle = style;
    m_originalPageSettings = pageSettings;
    m_draftDrawingStyle = style;
    m_draftPageSettings = pageSettings;
    emit draftChanged();
}

void SettingsService::initializeDraftFromJson(const QJsonObject& style, const QJsonObject& pageSettings) {
    const DrawingStyle ds = DrawingStyle::fromJson(style, DrawingStyle::defaults());
    const PageSettings ps = PageSettings::fromJson(pageSettings, PageSettings::defaults());
    initializeDraft(ds, ps);
}

QVariantMap SettingsService::draftStyleMap() const {
    return m_draftDrawingStyle.toJson().toVariantMap();
}

QVariantMap SettingsService::draftPageMap() const {
    return m_draftPageSettings.toJson().toVariantMap();
}

QStringList SettingsService::presetNames() const {
    QStringList names;
    names.reserve(m_presets.size());
    for (const StylePreset& p : m_presets) names.append(p.name);
    return names;
}

void SettingsService::setDraftBondLength(double value) {
    if (!std::isfinite(value) || value <= 0.0) return;
    if (m_draftDrawingStyle.bondLength != value) {
        m_draftDrawingStyle.bondLength = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftLineWidth(double value) {
    if (!std::isfinite(value) || value <= 0.0) return;
    if (m_draftDrawingStyle.lineWidth != value) {
        m_draftDrawingStyle.lineWidth = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftFontFamily(const QString& value) {
    if (value.trimmed().isEmpty()) return;
    if (m_draftDrawingStyle.fontFamily != value) {
        m_draftDrawingStyle.fontFamily = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftFontSize(int value) {
    if (value <= 0) return;
    const double nextPt = static_cast<double>(value);
    if (m_draftDrawingStyle.effectiveAtomFontSizePt() != nextPt) {
        m_draftDrawingStyle.setAtomFontSizePt(nextPt);
        emit draftChanged();
    }
}

void SettingsService::setDraftMonochrome(bool value) {
    const DrawingStyle::ColorMode target = value ? DrawingStyle::ColorMode::Monochrome
                                                 : DrawingStyle::ColorMode::CPK;
    if (m_draftDrawingStyle.effectiveColorMode() != target) {
        m_draftDrawingStyle.setColorMode(target);
        emit draftChanged();
    }
}

void SettingsService::setDraftPageWidth(double value) {
    if (!std::isfinite(value) || value <= 0.0) return;
    if (m_draftPageSettings.widthMm != value) {
        m_draftPageSettings.widthMm = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftPageHeight(double value) {
    if (!std::isfinite(value) || value <= 0.0) return;
    if (m_draftPageSettings.heightMm != value) {
        m_draftPageSettings.heightMm = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftMarginLeft(double value) {
    if (!std::isfinite(value) || value < 0.0) return;
    if (m_draftPageSettings.marginLeftMm != value) {
        m_draftPageSettings.marginLeftMm = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftMarginRight(double value) {
    if (!std::isfinite(value) || value < 0.0) return;
    if (m_draftPageSettings.marginRightMm != value) {
        m_draftPageSettings.marginRightMm = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftMarginTop(double value) {
    if (!std::isfinite(value) || value < 0.0) return;
    if (m_draftPageSettings.marginTopMm != value) {
        m_draftPageSettings.marginTopMm = value;
        emit draftChanged();
    }
}

void SettingsService::setDraftMarginBottom(double value) {
    if (!std::isfinite(value) || value < 0.0) return;
    if (m_draftPageSettings.marginBottomMm != value) {
        m_draftPageSettings.marginBottomMm = value;
        emit draftChanged();
    }
}

void SettingsService::setDefaultNewDocumentPreset(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;
    const int idx = findPresetIndex(trimmed);
    const QString canonical = idx >= 0 ? m_presets[idx].name : QStringLiteral("ACD/ChemSketch");
    if (m_defaultPresetName == canonical) return;
    m_defaultPresetName = canonical;
    m_presetsDirty = !savePresetsToStorage();
    if (m_presetsDirty) {
        emit presetError(QStringLiteral("Could not persist default preset '%1' to disk").arg(canonical));
    }
    emit defaultPresetChanged();
}

void SettingsService::patchDraftStyle(const QVariantMap& patch) {
    const QJsonObject patchObj = QJsonObject::fromVariantMap(patch);
    const DrawingStyle next = DrawingStyle::fromJson(
        patchObj, m_draftDrawingStyle,
        /*allowLegacyCaptionFallback=*/false,
        /*clampFontSizes=*/true);
    if (next != m_draftDrawingStyle) {
        m_draftDrawingStyle = next;
        emit draftChanged();
    }
}

void SettingsService::patchDraftPage(const QVariantMap& patch) {
    const QJsonObject patchObj = QJsonObject::fromVariantMap(patch);
    const PageSettings next = PageSettings::fromJson(patchObj, m_draftPageSettings);
    if (next != m_draftPageSettings) {
        m_draftPageSettings = next;
        emit draftChanged();
    }
}

double SettingsService::draftBondLengthInUnit(const QString& unit) const {
    return m_draftDrawingStyle.bondLengthInUnit(unit);
}

void SettingsService::setDraftBondLengthInUnit(double value, const QString& unit) {
    const double prev = m_draftDrawingStyle.bondLength;
    m_draftDrawingStyle.setBondLengthFromUnit(value, unit);
    if (m_draftDrawingStyle.bondLength != prev) {
        emit draftChanged();
    }
}

double SettingsService::convertLength(double value, const QString& fromUnit, const QString& toUnit) const {
    if (!std::isfinite(value)) return 0.0;
    return DrawingStyle::mmToUnit(DrawingStyle::unitToMm(value, fromUnit), toUnit);
}

DrawingStyle SettingsService::getDraftDrawingStyle() const {
    return m_draftDrawingStyle;
}

PageSettings SettingsService::getDraftPageSettings() const {
    return m_draftPageSettings;
}

QJsonObject SettingsService::getDraftDrawingStyleJson() const {
    return m_draftDrawingStyle.toJson();
}

QJsonObject SettingsService::getDraftPageSettingsJson() const {
    return m_draftPageSettings.toJson();
}

QVariantList SettingsService::getPresets() const {
    QVariantList result;
    result.reserve(m_presets.size());
    for (const StylePreset& preset : m_presets) {
        QVariantMap map;
        map[QStringLiteral("name")] = preset.name;
        map[QStringLiteral("provenance")] = preset.provenance;
        map[QStringLiteral("isBuiltIn")] = preset.isBuiltIn;
        map[QStringLiteral("bondLength")] = preset.drawingStyle.bondLength;
        map[QStringLiteral("bondLengthPt")] = preset.drawingStyle.bondLengthInUnit(QStringLiteral("pt"));
        map[QStringLiteral("lineWidth")] = preset.drawingStyle.lineWidth;
        map[QStringLiteral("boldWidthPt")] = preset.drawingStyle.boldWidthPt;
        map[QStringLiteral("bondSpacingPct")] = preset.drawingStyle.bondSpacingPct;
        map[QStringLiteral("hashSpacingPt")] = preset.drawingStyle.hashSpacingPt;
        map[QStringLiteral("marginWidthPt")] = preset.drawingStyle.marginWidthPt;
        map[QStringLiteral("fontFamily")] = preset.drawingStyle.fontFamily;
        map[QStringLiteral("fontSize")] = qRound(preset.drawingStyle.effectiveAtomFontSizePt());
        map[QStringLiteral("atomFontSizePt")] = preset.drawingStyle.effectiveAtomFontSizePt();
        map[QStringLiteral("atomFontBold")] = preset.drawingStyle.atomFontBold;
        map[QStringLiteral("captionFontFamily")] = preset.drawingStyle.captionFontFamily;
        map[QStringLiteral("captionFontSizePt")] = preset.drawingStyle.captionFontSizePt;
        map[QStringLiteral("monochrome")] = preset.drawingStyle.effectiveColorMode() == DrawingStyle::ColorMode::Monochrome;
        map[QStringLiteral("colorMode")] = DrawingStyle::colorModeToString(preset.drawingStyle.effectiveColorMode());
        map[QStringLiteral("pageWidth")] = preset.pageSettings.widthMm;
        map[QStringLiteral("pageHeight")] = preset.pageSettings.heightMm;
        map[QStringLiteral("marginLeft")] = preset.pageSettings.marginLeftMm;
        map[QStringLiteral("marginRight")] = preset.pageSettings.marginRightMm;
        map[QStringLiteral("marginTop")] = preset.pageSettings.marginTopMm;
        map[QStringLiteral("marginBottom")] = preset.pageSettings.marginBottomMm;
        map[QStringLiteral("isDefault")] = (preset.name.compare(m_defaultPresetName, Qt::CaseInsensitive) == 0);
        result.append(map);
    }
    return result;
}

int SettingsService::findPresetIndex(const QString& name) const {
    const QString trimmed = name.trimmed();
    for (int i = 0; i < m_presets.size(); ++i) {
        if (m_presets[i].name.compare(trimmed, Qt::CaseInsensitive) == 0) return i;
    }
    return -1;
}

bool SettingsService::loadPreset(int index) {
    if (index < 0 || index >= m_presets.size()) return false;
    const StylePreset& preset = m_presets[index];
    DrawingStyle adapted = preset.drawingStyle;
    if (!adapted.adaptToModelToMmScale(m_originalDrawingStyle.modelToMmScale)) {
        emit presetError(QStringLiteral("Invalid document scale while loading preset '%1'").arg(preset.name));
        return false;
    }
    m_draftDrawingStyle = adapted;
    m_draftPageSettings = preset.pageSettings;
    emit draftChanged();
    return true;
}

bool SettingsService::loadPresetByName(const QString& name) {
    return loadPreset(findPresetIndex(name));
}

bool SettingsService::savePreset(const QString& name, bool allowOverwrite) {
    QString provenance;
    const QString trimmed = name.trimmed();
    if (allowOverwrite && !m_pendingImportName.isEmpty() &&
        m_pendingImportName.compare(trimmed, Qt::CaseInsensitive) == 0) {
        provenance = m_pendingImportProvenance;
        m_pendingImportName.clear();
        m_pendingImportProvenance.clear();
        if (m_pendingImportStyle) {
            m_draftDrawingStyle = *m_pendingImportStyle;
            m_pendingImportStyle.reset();
            emit draftChanged();
        }
    } else {
        m_pendingImportStyle.reset();
    }
    return savePresetWithProvenance(trimmed, provenance, allowOverwrite);
}

bool SettingsService::savePresetWithProvenance(const QString& name,
                                               const QString& provenance,
                                               bool allowOverwrite) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return false;

    const int existingIdx = findPresetIndex(trimmed);
    if (existingIdx >= 0) {
        if (m_presets[existingIdx].isBuiltIn) {
            emit presetError(QStringLiteral("Cannot overwrite built-in preset '%1'").arg(m_presets[existingIdx].name));
            return false;
        }
        if (!allowOverwrite) {
            m_pendingImportName = provenance.isEmpty() ? QString() : m_presets[existingIdx].name;
            m_pendingImportProvenance = provenance;
            m_pendingImportStyle.reset();
            emit presetOverwritePrompt(m_presets[existingIdx].name);
            return false;
        }
        m_presets[existingIdx].drawingStyle = m_draftDrawingStyle;
        m_presets[existingIdx].pageSettings = m_draftPageSettings;
        if (!provenance.isEmpty()) m_presets[existingIdx].provenance = provenance;
        m_presetsDirty = !savePresetsToStorage();
        if (m_presetsDirty) emit presetError(QStringLiteral("Could not save preset '%1' to disk").arg(trimmed));
        emit presetsChanged();
        return !m_presetsDirty;
    }

    StylePreset preset;
    preset.name = trimmed;
    preset.provenance = provenance.isEmpty() ? QStringLiteral("Custom user preset") : provenance;
    preset.isBuiltIn = false;
    preset.drawingStyle = m_draftDrawingStyle;
    preset.pageSettings = m_draftPageSettings;
    m_presets.append(preset);
    m_presetsDirty = !savePresetsToStorage();
    if (m_presetsDirty) emit presetError(QStringLiteral("Could not save preset '%1' to disk").arg(trimmed));
    emit presetsChanged();
    return !m_presetsDirty;
}

bool SettingsService::renamePreset(int index, const QString& newName) {
    const QString trimmed = newName.trimmed();
    if (index < 0 || index >= m_presets.size() || trimmed.isEmpty()) return false;
    if (m_presets[index].isBuiltIn) {
        emit presetError(QStringLiteral("Cannot rename built-in preset '%1'").arg(m_presets[index].name));
        return false;
    }
    const int collide = findPresetIndex(trimmed);
    if (collide >= 0 && collide != index) {
        emit presetError(QStringLiteral("Preset '%1' already exists").arg(trimmed));
        return false;
    }
    const bool wasDefault = (m_presets[index].name.compare(m_defaultPresetName, Qt::CaseInsensitive) == 0);
    m_presets[index].name = trimmed;
    if (wasDefault) m_defaultPresetName = trimmed;
    m_presetsDirty = !savePresetsToStorage();
    if (m_presetsDirty) emit presetError(QStringLiteral("Could not save renamed preset '%1' to disk").arg(trimmed));
    emit presetsChanged();
    if (wasDefault) emit defaultPresetChanged();
    return !m_presetsDirty;
}

bool SettingsService::deletePreset(int index) {
    if (index < 0 || index >= m_presets.size()) return false;
    if (m_presets[index].isBuiltIn) {
        emit presetError(QStringLiteral("Cannot delete built-in preset '%1'").arg(m_presets[index].name));
        return false;
    }
    const bool wasDefault = (m_presets[index].name.compare(m_defaultPresetName, Qt::CaseInsensitive) == 0);
    m_presets.removeAt(index);
    if (wasDefault) m_defaultPresetName = QStringLiteral("ACD/ChemSketch");
    m_presetsDirty = !savePresetsToStorage();
    if (m_presetsDirty) emit presetError(QStringLiteral("Could not save the preset list to disk"));
    emit presetsChanged();
    if (wasDefault) emit defaultPresetChanged();
    return !m_presetsDirty;
}

bool SettingsService::hasPreset(const QString& name) const {
    return findPresetIndex(name) >= 0;
}

bool SettingsService::isBuiltInPreset(int index) const {
    if (index < 0 || index >= m_presets.size()) return false;
    return m_presets[index].isBuiltIn;
}

QString SettingsService::matchingPresetName(const QJsonObject& styleJson) const {
    const DrawingStyle probe = DrawingStyle::fromJson(styleJson, DrawingStyle::defaults());
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-2; };
    for (const StylePreset& p : m_presets) {
        const DrawingStyle& s = p.drawingStyle;
        // Bond length compared physically: the probe (a document) and the preset may each
        // carry a different modelToMmScale.
        if (near(probe.bondLengthInUnit(QStringLiteral("mm")), s.bondLengthInUnit(QStringLiteral("mm"))) &&
            near(probe.lineWidth, s.lineWidth) &&
            near(probe.boldWidthPt, s.boldWidthPt) &&
            near(probe.bondSpacingPct, s.bondSpacingPct) &&
            near(probe.hashSpacingPt, s.hashSpacingPt) &&
            near(probe.marginWidthPt, s.marginWidthPt) &&
            near(probe.chainAngleDeg, s.chainAngleDeg) &&
            near(probe.fixedAngleSnapDeg, s.fixedAngleSnapDeg) &&
            near(probe.effectiveAtomFontSizePt(), s.effectiveAtomFontSizePt()) &&
            probe.atomFontBold == s.atomFontBold &&
            probe.fontFamily.compare(s.fontFamily, Qt::CaseInsensitive) == 0 &&
            probe.captionFontFamily.compare(s.captionFontFamily, Qt::CaseInsensitive) == 0 &&
            near(probe.captionFontSizePt, s.captionFontSizePt) &&
            probe.captionFontBold == s.captionFontBold &&
            probe.effectiveColorMode() == s.effectiveColorMode() &&
            (probe.effectiveColorMode() != DrawingStyle::ColorMode::CustomForeground ||
             probe.customForegroundHex.compare(s.customForegroundHex, Qt::CaseInsensitive) == 0) &&
            probe.carbonDisplay == s.carbonDisplay &&
            probe.showExplicitH == s.showExplicitH &&
            probe.showStereoLabels == s.showStereoLabels &&
            probe.showCheckWarningBadges == s.showCheckWarningBadges &&
            near(probe.arrowHeadLengthPt, s.arrowHeadLengthPt) &&
            near(probe.arrowHeadWidthPt, s.arrowHeadWidthPt) &&
            probe.arrowHeadStyle == s.arrowHeadStyle &&
            near(probe.rxnPlusSizePt, s.rxnPlusSizePt) &&
            near(probe.bracketLipRatio, s.bracketLipRatio) &&
            near(probe.bracketPaddingPt, s.bracketPaddingPt)) {
            return p.name;
        }
    }
    return QString();
}

QJsonObject SettingsService::presetDrawingStyleJson(const QString& name) const {
    const int idx = findPresetIndex(name);
    return idx >= 0 ? m_presets[idx].drawingStyle.toJson() : QJsonObject();
}

QJsonObject SettingsService::presetPageSettingsJson(const QString& name) const {
    const int idx = findPresetIndex(name);
    return idx >= 0 ? m_presets[idx].pageSettings.toJson() : QJsonObject();
}

QStringList SettingsService::getAvailableFonts() const {
    return QFontDatabase::families();
}

void SettingsService::applyToDocument(int docId) {
    emit applyRequested(docId);
}

void SettingsService::cancel() {
    m_draftDrawingStyle = m_originalDrawingStyle;
    m_draftPageSettings = m_originalPageSettings;
    emit draftChanged();
    emit cancelRequested();
}

bool SettingsService::hasChanges() const {
    return m_draftDrawingStyle != m_originalDrawingStyle ||
           m_draftPageSettings != m_originalPageSettings;
}

void SettingsService::resetDraftToDefaults() {
    m_draftDrawingStyle = DrawingStyle::defaults().rebasedToScale(m_originalDrawingStyle.modelToMmScale);
    m_draftPageSettings = PageSettings::defaults();
    emit draftChanged();
}
