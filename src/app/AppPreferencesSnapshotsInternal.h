// src/app/AppPreferencesSnapshotsInternal.h
#ifndef APPPREFERENCESSNAPSHOTSINTERNAL_H
#define APPPREFERENCESSNAPSHOTSINTERNAL_H

#include "AppPreferencesService.h"
#include <QMutex>

namespace AppPrefsInternal {
struct ProcessSnapshots {
    int exportPngDpi = 600;
    QString exportPngBackground = QStringLiteral("white");
    double exportCropMarginPt = 6.0;
    QString customTemplatesDir;
    QString customMonomerKetPath;
    QString defaultStylePreset = QStringLiteral("ACD/ChemSketch");
    QString newDocColorModeOverride;
    bool defaultShowGrid = false;
    bool defaultShowPageFrame = true;

    int undoMaxSteps = 200;
    int undoMaxMemoryMiB = 64;
    AppPreferencesService::ValidationRulesSnapshot validationRules;
    AppPreferencesService::ClipboardFormatsSnapshot clipboardFormats;
};

QMutex& snapshotMutex();
ProcessSnapshots& processSnapshots();
} // namespace AppPrefsInternal

#endif // APPPREFERENCESSNAPSHOTSINTERNAL_H
