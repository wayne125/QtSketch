// src/app/AppPreferencesServicePhase3.cpp
#include "AppPreferencesService.h"
#include "AppPreferencesSnapshotsInternal.h"
#include <QJsonObject>
#include <QMutexLocker>
#include <algorithm>
#include <cmath>

namespace {
int clampUndoSteps(int steps) {
    return std::clamp(steps, 25, 500);
}

int clampUndoMemoryMiB(int mib) {
    return std::clamp(mib, 16, 256);
}

QString normWheelMode(const QString& raw) {
    return raw.trimmed().toLower() == QLatin1String("pan")
        ? QStringLiteral("pan")
        : QStringLiteral("zoom");
}

double clampZoomFactor(double factor) {
    return std::isfinite(factor) ? std::clamp(factor, 1.05, 1.35) : 1.15;
}

int clampSnapRadiusPx(int px) {
    return std::clamp(px, 6, 28);
}

QString normValidationMode(const QString& raw) {
    return raw.trimmed().toLower() == QLatin1String("on_demand")
        ? QStringLiteral("on_demand")
        : QStringLiteral("live");
}
} // namespace

int AppPreferencesService::undoMaxStepsSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().undoMaxSteps;
}

int AppPreferencesService::undoMaxMemoryMiBSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().undoMaxMemoryMiB;
}

AppPreferencesService::ValidationRulesSnapshot AppPreferencesService::validationRulesSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().validationRules;
}

AppPreferencesService::ClipboardFormatsSnapshot AppPreferencesService::clipboardFormatsSnapshot() {
    QMutexLocker lock(&AppPrefsInternal::snapshotMutex());
    return AppPrefsInternal::processSnapshots().clipboardFormats;
}

void AppPreferencesService::applyEditorJson(const QJsonObject& obj) {
    if (obj.contains(QLatin1String("defaultStylePreset"))) {
        const QString preset = obj.value(QLatin1String("defaultStylePreset")).toString().trimmed();
        if (!preset.isEmpty()) m_defaultStylePreset = preset;
    }
    if (obj.contains(QLatin1String("newDocColorModeOverride"))) {
        m_newDocColorModeOverride = normalizeColorModeOverride(obj.value(QLatin1String("newDocColorModeOverride")).toString());
    }
    if (obj.contains(QLatin1String("defaultFgExpanded"))) m_defaultFgExpanded = obj.value(QLatin1String("defaultFgExpanded")).toBool();
    if (obj.contains(QLatin1String("undoMaxSteps"))) m_undoMaxSteps = clampUndoSteps(obj.value(QLatin1String("undoMaxSteps")).toInt(200));
    if (obj.contains(QLatin1String("undoMaxMemoryMiB"))) m_undoMaxMemoryMiB = clampUndoMemoryMiB(obj.value(QLatin1String("undoMaxMemoryMiB")).toInt(64));
    if (obj.contains(QLatin1String("wheelMode"))) m_wheelMode = normWheelMode(obj.value(QLatin1String("wheelMode")).toString());
    if (obj.contains(QLatin1String("wheelZoomFactor"))) m_wheelZoomFactor = clampZoomFactor(obj.value(QLatin1String("wheelZoomFactor")).toDouble(1.15));
    if (obj.contains(QLatin1String("atomSnapRadiusPx"))) m_atomSnapRadiusPx = clampSnapRadiusPx(obj.value(QLatin1String("atomSnapRadiusPx")).toInt(14));
    if (obj.contains(QLatin1String("validationMode"))) m_validationMode = normValidationMode(obj.value(QLatin1String("validationMode")).toString());
    if (obj.contains(QLatin1String("checkValence"))) m_checkValence = obj.value(QLatin1String("checkValence")).toBool(true);
    if (obj.contains(QLatin1String("checkStereo"))) m_checkStereo = obj.value(QLatin1String("checkStereo")).toBool(true);
    if (obj.contains(QLatin1String("checkOverlapAtoms"))) m_checkOverlapAtoms = obj.value(QLatin1String("checkOverlapAtoms")).toBool(true);
    if (obj.contains(QLatin1String("checkOverlapBonds"))) m_checkOverlapBonds = obj.value(QLatin1String("checkOverlapBonds")).toBool(true);
    if (obj.contains(QLatin1String("checkRadicals"))) m_checkRadicals = obj.value(QLatin1String("checkRadicals")).toBool(true);
    if (obj.contains(QLatin1String("checkQueryRGroups"))) m_checkQueryRGroups = obj.value(QLatin1String("checkQueryRGroups")).toBool(true);
}

void AppPreferencesService::syncPhase3Snapshots() const {
    auto& s = AppPrefsInternal::processSnapshots();
    s.undoMaxSteps = m_undoMaxSteps;
    s.undoMaxMemoryMiB = m_undoMaxMemoryMiB;
    s.validationRules = {
        m_checkValence,
        m_checkStereo,
        m_checkOverlapAtoms,
        m_checkOverlapBonds,
        m_checkRadicals,
        m_checkQueryRGroups
    };
    s.clipboardFormats = {
        m_clipboardCopyPng,
        m_clipboardCopySvg,
        m_clipboardCopyMolfile,
        m_clipboardCopySmiles
    };
}

void AppPreferencesService::emitPhase3Changed() {
    emit undoMaxStepsChanged();
    emit undoMaxMemoryMiBChanged();
    emit wheelModeChanged();
    emit wheelZoomFactorChanged();
    emit atomSnapRadiusPxChanged();
    emit validationModeChanged();
    emit checkValenceChanged();
    emit checkStereoChanged();
    emit checkOverlapAtomsChanged();
    emit checkOverlapBondsChanged();
    emit checkRadicalsChanged();
    emit checkQueryRGroupsChanged();
    emit clipboardCopyPngChanged();
    emit clipboardCopySvgChanged();
    emit clipboardCopyMolfileChanged();
    emit clipboardCopySmilesChanged();
}

void AppPreferencesService::setUndoMaxSteps(int value) {
    const int norm = clampUndoSteps(value);
    if (m_undoMaxSteps == norm) return;
    m_undoMaxSteps = norm;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit undoMaxStepsChanged();
}

void AppPreferencesService::setUndoMaxMemoryMiB(int value) {
    const int norm = clampUndoMemoryMiB(value);
    if (m_undoMaxMemoryMiB == norm) return;
    m_undoMaxMemoryMiB = norm;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit undoMaxMemoryMiBChanged();
}

void AppPreferencesService::setWheelMode(const QString& value) {
    const QString norm = normWheelMode(value);
    if (m_wheelMode == norm) return;
    m_wheelMode = norm;
    saveToDisk(m_filePath);
    emit wheelModeChanged();
}

void AppPreferencesService::setWheelZoomFactor(double value) {
    const double clamped = clampZoomFactor(value);
    if (std::abs(m_wheelZoomFactor - clamped) < 1e-6) return;
    m_wheelZoomFactor = clamped;
    saveToDisk(m_filePath);
    emit wheelZoomFactorChanged();
}

void AppPreferencesService::setAtomSnapRadiusPx(int value) {
    const int norm = clampSnapRadiusPx(value);
    if (m_atomSnapRadiusPx == norm) return;
    m_atomSnapRadiusPx = norm;
    saveToDisk(m_filePath);
    emit atomSnapRadiusPxChanged();
}

void AppPreferencesService::setValidationMode(const QString& value) {
    const QString norm = normValidationMode(value);
    if (m_validationMode == norm) return;
    m_validationMode = norm;
    saveToDisk(m_filePath);
    emit validationModeChanged();
}

void AppPreferencesService::setCheckValence(bool value) {
    if (m_checkValence == value) return;
    m_checkValence = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit checkValenceChanged();
}

void AppPreferencesService::setCheckStereo(bool value) {
    if (m_checkStereo == value) return;
    m_checkStereo = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit checkStereoChanged();
}

void AppPreferencesService::setCheckOverlapAtoms(bool value) {
    if (m_checkOverlapAtoms == value) return;
    m_checkOverlapAtoms = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit checkOverlapAtomsChanged();
}

void AppPreferencesService::setCheckOverlapBonds(bool value) {
    if (m_checkOverlapBonds == value) return;
    m_checkOverlapBonds = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit checkOverlapBondsChanged();
}

void AppPreferencesService::setCheckRadicals(bool value) {
    if (m_checkRadicals == value) return;
    m_checkRadicals = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit checkRadicalsChanged();
}

void AppPreferencesService::setCheckQueryRGroups(bool value) {
    if (m_checkQueryRGroups == value) return;
    m_checkQueryRGroups = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit checkQueryRGroupsChanged();
}

void AppPreferencesService::setClipboardCopyPng(bool value) {
    if (m_clipboardCopyPng == value) return;
    m_clipboardCopyPng = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit clipboardCopyPngChanged();
}

void AppPreferencesService::setClipboardCopySvg(bool value) {
    if (m_clipboardCopySvg == value) return;
    m_clipboardCopySvg = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit clipboardCopySvgChanged();
}

void AppPreferencesService::setClipboardCopyMolfile(bool value) {
    if (m_clipboardCopyMolfile == value) return;
    m_clipboardCopyMolfile = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit clipboardCopyMolfileChanged();
}

void AppPreferencesService::setClipboardCopySmiles(bool value) {
    if (m_clipboardCopySmiles == value) return;
    m_clipboardCopySmiles = value;
    syncProcessSnapshots();
    saveToDisk(m_filePath);
    emit clipboardCopySmilesChanged();
}

int AppPreferencesService::normalizeUndoMaxSteps(int value) {
    return clampUndoSteps(value);
}
int AppPreferencesService::normalizeUndoMaxMemoryMiB(int value) {
    return clampUndoMemoryMiB(value);
}
QString AppPreferencesService::normalizeWheelMode(const QString& raw) {
    return normWheelMode(raw);
}
double AppPreferencesService::clampWheelZoomFactor(double value) {
    return clampZoomFactor(value);
}
int AppPreferencesService::normalizeAtomSnapRadiusPx(int value) {
    return clampSnapRadiusPx(value);
}
QString AppPreferencesService::normalizeValidationMode(const QString& raw) {
    return normValidationMode(raw);
}
