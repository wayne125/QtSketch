// src/app/molecule/SettingsServicePresets.cpp
#include "SettingsService.h"
#include "ChemDrawStyleImporter.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QDebug>

namespace {
constexpr double kDefaultScale = 5.08 / 1.5;
constexpr double kPtPerModel = kDefaultScale * (72.0 / 25.4); // 9.6 pt per model unit

struct PresetSeed {
    const char* name;
    const char* provenance;
    double bondLengthPt;
    double lineWidthPt;
    double boldWidthPt;
    double bondSpacingPct;
    double hashSpacingPt;
    double marginWidthPt;
    const char* atomFontFamily;
    double atomFontSizePt;
    bool atomFontBold;
    const char* captionFontFamily;
    double captionFontSizePt;
    DrawingStyle::ColorMode colorMode;
    double pageW;
    double pageH;
    double marginL;
    double marginR;
    double marginT;
    double marginB;
};

StylePreset makePreset(const PresetSeed& seed) {
    StylePreset p;
    p.name = QString::fromUtf8(seed.name);
    p.provenance = QString::fromUtf8(seed.provenance);
    p.isBuiltIn = true;

    DrawingStyle ds = DrawingStyle::defaults();
    ds.modelToMmScale = kDefaultScale;
    ds.bondLength = seed.bondLengthPt / kPtPerModel;
    ds.lineWidth = seed.lineWidthPt;
    ds.boldWidthPt = seed.boldWidthPt;
    ds.bondSpacingPct = seed.bondSpacingPct;
    ds.hashSpacingPt = seed.hashSpacingPt;
    ds.marginWidthPt = seed.marginWidthPt;
    ds.chainAngleDeg = 120.0;
    ds.fontFamily = QString::fromUtf8(seed.atomFontFamily);
    ds.setAtomFontSizePt(seed.atomFontSizePt);
    ds.atomFontBold = seed.atomFontBold;
    ds.captionFontFamily = QString::fromUtf8(seed.captionFontFamily);
    ds.captionFontSizePt = seed.captionFontSizePt;
    ds.captionFontBold = false;
    ds.setColorMode(seed.colorMode);
    p.drawingStyle = ds;

    p.pageSettings = PageSettings(seed.pageW, seed.pageH, seed.marginL, seed.marginR, seed.marginT, seed.marginB);
    return p;
}

bool isLegacyBuiltInName(const QString& name) {
    return name.compare(QLatin1String("Default"), Qt::CaseInsensitive) == 0 ||
           name.compare(QLatin1String("Publication"), Qt::CaseInsensitive) == 0 ||
           name.compare(QLatin1String("Presentation"), Qt::CaseInsensitive) == 0;
}
} // namespace

QList<StylePreset> SettingsService::builtInPresets() {
    using CM = DrawingStyle::ColorMode;
    const double acdBondPt = (5.00 / kDefaultScale) * kPtPerModel; // 14.1732 pt = 5.00 mm
    const PresetSeed seeds[] = {
        { "ACD/ChemSketch",
          "5.00 mm ruler bond length; stroke/margin ratios scaled from JCE; 10 pt house default",
          acdBondPt, 0.69, 1.97, 18.0, 2.46, 1.57,
          "Arial", 10.0, false, "Arial", 10.0, CM::CPK,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "ACS Document 1996",
          "Published ACS 1996 Graphics Prep specification",
          14.40, 0.60, 2.00, 18.0, 2.50, 1.60,
          "Arial", 10.0, false, "Arial", 10.0, CM::Monochrome,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "RSC",
          "Verified binary dump: Journal Templates/chemdraw-for-pc/{single,double,ga}.cdx + readme.txt",
          12.15, 0.40, 1.55, 20.0, 1.75, 1.25,
          "Arial", 7.0, false, "Arial", 7.0, CM::Monochrome,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "JCE",
          "Verified binary dump: Journal Templates/JCE_2018_ChemDraw.cdx",
          14.40, 0.70, 2.00, 18.0, 2.50, 1.60,
          "Arial", 10.0, false, "Arial", 11.4, CM::Monochrome,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "Beilstein",
          "Verified binary dump: Journal Templates/Beilstein_ChemDraw_Template.cds",
          11.50, 0.50, 1.60, 18.0, 2.00, 1.30,
          "Arial", 8.0, false, "Arial", 8.0, CM::Monochrome,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "Synthesis / Synlett",
          "Verified PDF spec: CFZ-Synthesis-Authors-Instructions-2022.pdf p. 1",
          10.12, 0.57, 1.39, 18.0, 1.76, 0.91,
          "Arial", 6.0, false, "Arial", 6.0, CM::Monochrome,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "Wiley",
          "Derived from ChemDraw Wiley Document style sheet",
          17.00, 0.60, 2.00, 18.0, 2.50, 1.60,
          "Arial", 10.0, false, "Times New Roman", 10.0, CM::Monochrome,
          210.0, 297.0, 0.0, 0.0, 0.0, 0.0 },
        { "Presentation (16:9)",
          "QtSketch house preset for projector slides",
          24.00, 1.50, 4.00, 20.0, 3.50, 2.50,
          "Arial", 16.0, true, "Arial", 16.0, CM::CPK,
          338.67, 190.5, 10.0, 10.0, 10.0, 10.0 },
        { "Patent (USPTO)",
          "QtSketch house preset for patent figures",
          18.00, 0.80, 2.40, 20.0, 2.80, 1.80,
          "Arial", 12.0, false, "Arial", 12.0, CM::Monochrome,
          215.9, 279.4, 25.4, 15.9, 25.4, 10.0 }
    };

    QList<StylePreset> out;
    out.reserve(static_cast<int>(sizeof(seeds) / sizeof(seeds[0])));
    for (const PresetSeed& seed : seeds) {
        out.append(makePreset(seed));
    }
    return out;
}

QString SettingsService::defaultPresetsFilePath() {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return appData + QStringLiteral("/presets/drawing_style_presets.json");
}

QString SettingsService::getPresetsPath() const {
    return defaultPresetsFilePath();
}

void SettingsService::ensureBuiltInPresets() {
    const QList<StylePreset> builtins = builtInPresets();
    QList<StylePreset> merged = builtins;
    auto nameTaken = [&](const QString& candidate, int skipIdx) {
        for (const StylePreset& p : merged) {
            if (p.name.compare(candidate, Qt::CaseInsensitive) == 0) return true;
        }
        for (int i = skipIdx + 1; i < m_presets.size(); ++i) {
            if (!m_presets[i].isBuiltIn && m_presets[i].name.compare(candidate, Qt::CaseInsensitive) == 0) return true;
        }
        return false;
    };
    for (int i = 0; i < m_presets.size(); ++i) {
        const StylePreset& existing = m_presets[i];
        if (existing.isBuiltIn) continue;
        StylePreset kept = existing;
        if (nameTaken(kept.name, i)) {
            const QString baseName = kept.name + QStringLiteral(" (Custom)");
            kept.name = baseName;
            int suffix = 2;
            while (nameTaken(kept.name, i)) {
                kept.name = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
            }
            m_presetsDirty = true;
        }
        merged.append(kept);
    }
    m_presets = merged;
    if (findPresetIndex(m_defaultPresetName) < 0) {
        m_defaultPresetName = QStringLiteral("ACD/ChemSketch");
    }
}

void SettingsService::loadPresetsFromStorage() {
    if (m_presetsLoaded) return;

    const QString path = getPresetsPath();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ensureBuiltInPresets();
        m_presetsLoaded = true;
        return;
    }

    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseErr);
    QJsonArray array;
    if (parseErr.error == QJsonParseError::NoError && doc.isArray()) {
        array = doc.array();
    } else if (parseErr.error == QJsonParseError::NoError && doc.isObject() &&
               doc.object().contains(QLatin1String("presets")) &&
               doc.object()[QLatin1String("presets")].isArray()) {
        const QJsonObject root = doc.object();
        const QString defName = root[QLatin1String("defaultNewDocumentPreset")].toString().trimmed();
        if (!defName.isEmpty()) m_defaultPresetName = defName;
        array = root[QLatin1String("presets")].toArray();
    } else {
        qWarning() << "SettingsService: Invalid presets format, using defaults";
        QFile::remove(path + QStringLiteral(".corrupt"));
        QFile::copy(path, path + QStringLiteral(".corrupt"));
        ensureBuiltInPresets();
        m_presetsDirty = true;
        m_presetsLoaded = true;
        return;
    }

    for (const QJsonValue& value : array) {
        if (!value.isObject()) continue;
        const QJsonObject obj = value.toObject();
        StylePreset preset;
        preset.name = obj[QLatin1String("name")].toString().trimmed();
        if (preset.name.isEmpty()) continue;
        const bool markedBuiltIn = obj.contains(QLatin1String("isBuiltIn"))
            ? obj[QLatin1String("isBuiltIn")].toBool()
            : isLegacyBuiltInName(preset.name);
        if (markedBuiltIn) continue;

        preset.isBuiltIn = false;
        preset.provenance = obj[QLatin1String("provenance")].toString(QStringLiteral("Custom user preset"));
        preset.drawingStyle = DrawingStyle::fromJson(obj[QLatin1String("drawingStyle")].toObject(), DrawingStyle::defaults());
        preset.pageSettings = PageSettings::fromJson(obj[QLatin1String("pageSettings")].toObject(), PageSettings::defaults());
        m_presets.append(preset);
    }
    ensureBuiltInPresets();
    m_presetsLoaded = true;
}

bool SettingsService::savePresetsToStorage() {
    if (!m_presetsLoaded) return true;

    const QString path = getPresetsPath();
    QDir().mkpath(QFileInfo(path).dir().path());

    QJsonArray array;
    for (const StylePreset& preset : std::as_const(m_presets)) {
        if (preset.isBuiltIn) continue;
        QJsonObject obj;
        obj[QStringLiteral("name")] = preset.name;
        obj[QStringLiteral("provenance")] = preset.provenance;
        obj[QStringLiteral("isBuiltIn")] = false;
        obj[QStringLiteral("drawingStyle")] = preset.drawingStyle.toJson();
        obj[QStringLiteral("pageSettings")] = preset.pageSettings.toJson();
        array.append(obj);
    }

    QJsonObject root;
    root[QStringLiteral("schemaVersion")] = 2;
    root[QStringLiteral("defaultNewDocumentPreset")] = m_defaultPresetName;
    root[QStringLiteral("presets")] = array;

    const QByteArray bytes = QJsonDocument(root).toJson();
    QSaveFile file(path);
    if (!(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())) {
        qWarning() << "SettingsService: Failed to save presets to" << path;
        return false;
    }
    return true;
}

bool SettingsService::exportStyleToFile(const QUrl& fileUrl, const QString& presetName) {
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (path.isEmpty()) {
        emit presetError(QStringLiteral("Invalid export file path"));
        return false;
    }

    QString name = presetName.trimmed();
    DrawingStyle ds = m_draftDrawingStyle;
    PageSettings ps = m_draftPageSettings;
    if (!name.isEmpty()) {
        const int idx = findPresetIndex(name);
        if (idx >= 0) {
            name = m_presets[idx].name;
            ds = m_presets[idx].drawingStyle;
            ps = m_presets[idx].pageSettings;
        }
    } else {
        name = QFileInfo(path).completeBaseName();
        if (name.endsWith(QLatin1String(".qtsstyle"), Qt::CaseInsensitive)) {
            name.chop(9);
        }
        if (name.isEmpty()) name = QStringLiteral("Exported Style");
    }

    QJsonObject root;
    root[QStringLiteral("schemaVersion")] = 1;
    root[QStringLiteral("name")] = name;
    root[QStringLiteral("drawingStyle")] = ds.toJson();
    root[QStringLiteral("pageSettings")] = ps.toJson();

    QDir().mkpath(QFileInfo(path).dir().path());
    const QByteArray bytes = QJsonDocument(root).toJson();
    QSaveFile file(path);
    if (!(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())) {
        emit presetError(QStringLiteral("Failed to write style file '%1'").arg(path));
        return false;
    }
    return true;
}

bool SettingsService::importStyleFromFile(const QUrl& fileUrl, bool saveAsCustomPreset) {
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        emit presetError(QStringLiteral("Failed to open style file '%1'").arg(path));
        return false;
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        emit presetError(QStringLiteral("Invalid JSON in style file '%1'").arg(path));
        return false;
    }
    const QJsonObject root = doc.object();
    if (!root.contains(QLatin1String("drawingStyle")) || !root[QLatin1String("drawingStyle")].isObject()) {
        emit presetError(QStringLiteral("Style file is missing a 'drawingStyle' object"));
        return false;
    }

    DrawingStyle ds = DrawingStyle::fromJson(root[QLatin1String("drawingStyle")].toObject(), DrawingStyle::defaults());
    if (!ds.adaptToModelToMmScale(m_originalDrawingStyle.modelToMmScale)) {
        emit presetError(QStringLiteral("Invalid document scale while importing style file"));
        return false;
    }
    const PageSettings ps = root.contains(QLatin1String("pageSettings")) && root[QLatin1String("pageSettings")].isObject()
        ? PageSettings::fromJson(root[QLatin1String("pageSettings")].toObject(), PageSettings::defaults())
        : m_draftPageSettings;

    m_draftDrawingStyle = ds;
    m_draftPageSettings = ps;
    emit draftChanged();

    if (saveAsCustomPreset) {
        QString name = root[QLatin1String("name")].toString().trimmed();
        if (name.isEmpty()) {
            name = QFileInfo(path).completeBaseName();
            if (name.endsWith(QLatin1String(".qtsstyle"), Qt::CaseInsensitive)) name.chop(9);
        }
        if (name.isEmpty()) name = QStringLiteral("Imported Style");
        if (findPresetIndex(name) >= 0 && m_presets[findPresetIndex(name)].isBuiltIn) {
            name += QStringLiteral(" (Imported)");
        }
        int suffix = 2;
        const QString baseName = name;
        while (findPresetIndex(name) >= 0 && m_presets[findPresetIndex(name)].isBuiltIn) {
            name = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
        }
        return savePreset(name, false);
    }
    return true;
}

bool SettingsService::importChemDrawStyleFromFile(const QUrl& fileUrl, bool saveAsCustomPreset) {
    const QString path = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    const ChemDrawStyleImporter::ImportResult imported =
        ChemDrawStyleImporter::importFromFile(path, DrawingStyle::defaults());
    if (!imported.ok) {
        emit presetError(imported.errorMessage);
        return false;
    }

    DrawingStyle ds = imported.drawingStyle;
    if (!ds.adaptToModelToMmScale(m_originalDrawingStyle.modelToMmScale)) {
        emit presetError(QStringLiteral("Invalid document scale while importing ChemDraw style"));
        return false;
    }
    if (saveAsCustomPreset) {
        QString name = imported.name.trimmed();
        if (name.isEmpty()) name = QStringLiteral("Imported ChemDraw Style");
        const int firstIdx = findPresetIndex(name);
        if (firstIdx >= 0 && m_presets[firstIdx].isBuiltIn) {
            const QString baseName = name + QStringLiteral(" (ChemDraw)");
            name = baseName;
            int suffix = 2;
            while (findPresetIndex(name) >= 0 && m_presets[findPresetIndex(name)].isBuiltIn) {
                name = QStringLiteral("%1 %2").arg(baseName).arg(suffix++);
            }
        }
        const int existingIdx = findPresetIndex(name);
        if (existingIdx >= 0) {
            // Defer the draft change until the user accepts the overwrite; declining leaves the draft intact.
            m_pendingImportName = m_presets[existingIdx].name;
            m_pendingImportProvenance = imported.provenance;
            m_pendingImportStyle = ds;
            emit presetOverwritePrompt(m_presets[existingIdx].name);
            return false;
        }
        m_draftDrawingStyle = ds;
        emit draftChanged();
        return savePresetWithProvenance(name, imported.provenance, false);
    }
    m_draftDrawingStyle = ds;
    emit draftChanged();
    return true;
}

StylePreset SettingsService::resolvePresetByName(const QString& name) const {
    const int idx = findPresetIndex(name);
    if (idx >= 0) return m_presets[idx];
    const int fallback = findPresetIndex(QStringLiteral("ACD/ChemSketch"));
    if (fallback >= 0) return m_presets[fallback];
    return builtInPresets().first();
}

StylePreset SettingsService::resolveDefaultNewDocumentPreset(const QString& preferredPresetName) {
    const QString preferred = preferredPresetName.trimmed();
    if (s_instance) {
        if (!preferred.isEmpty() && s_instance->findPresetIndex(preferred) >= 0) {
            return s_instance->resolvePresetByName(preferred);
        }
        return s_instance->resolvePresetByName(s_instance->m_defaultPresetName);
    }
    const QList<StylePreset> builtins = builtInPresets();
    QJsonObject root;
    QJsonArray presetsArray;
    QFile file(defaultPresetsFilePath());
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();
        if (doc.isArray()) {
            presetsArray = doc.array();
        } else if (doc.isObject()) {
            root = doc.object();
            presetsArray = root[QLatin1String("presets")].toArray();
        }
    }
    const auto findByName = [&](const QString& wanted, StylePreset& out) -> bool {
        if (wanted.isEmpty()) return false;
        for (const StylePreset& b : builtins) {
            if (b.name.compare(wanted, Qt::CaseInsensitive) == 0) { out = b; return true; }
        }
        for (const QJsonValue& v : presetsArray) {
            if (!v.isObject()) continue;
            const QJsonObject obj = v.toObject();
            const QString n = obj[QLatin1String("name")].toString().trimmed();
            if (n.isEmpty()) continue;
            const bool markedBuiltIn = obj.contains(QLatin1String("isBuiltIn"))
                ? obj[QLatin1String("isBuiltIn")].toBool()
                : isLegacyBuiltInName(n);
            if (markedBuiltIn) continue;
            if (n.compare(wanted, Qt::CaseInsensitive) == 0) {
                out.name = n;
                out.provenance = obj[QLatin1String("provenance")].toString(QStringLiteral("Custom user preset"));
                out.isBuiltIn = false;
                out.drawingStyle = DrawingStyle::fromJson(obj[QLatin1String("drawingStyle")].toObject(), DrawingStyle::defaults());
                out.pageSettings = PageSettings::fromJson(obj[QLatin1String("pageSettings")].toObject(), PageSettings::defaults());
                return true;
            }
        }
        return false;
    };
    // Precedence: AppPreferencesService::defaultStylePreset (migrated from stored
    // defaultNewDocumentPreset on first run and kept bidirectionally synced) wins when
    // non-empty; root["defaultNewDocumentPreset"] serves standalone callers/tests.
    StylePreset resolved;
    if (findByName(preferred, resolved)) return resolved;
    const QString defName = root[QLatin1String("defaultNewDocumentPreset")].toString().trimmed();
    if (findByName(defName, resolved)) return resolved;
    return builtins.first();
}
