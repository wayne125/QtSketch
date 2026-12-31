// src/app/ShortcutRegistryProfiles.cpp
#include "ShortcutRegistry.h"
#include <QJsonObject>
#include <QJsonValue>
#include <QKeyCombination>
#include <QKeySequence>
#include <QSet>

const QList<ShortcutActionDef>& ShortcutRegistry::actionCatalog() {
    static const QList<ShortcutActionDef> kCatalog = {
        // Window / application actions (scope: "app")
        // window_app: handled by MainWindow.qml Shortcut{} (NOT intercepted by ChemCanvas)
        // canvas_app: handled directly by ChemCanvas.qml Keys.onPressed
        {"app.new_doc",         "app", "App", "New Document",            "window_app", "", 0, 0, "Ctrl+N",       "Ctrl+N",       "Ctrl+N"},
        {"app.open",            "app", "App", "Open\u2026",              "window_app", "", 0, 0, "Ctrl+O",       "Ctrl+O",       "Ctrl+O"},
        {"app.save",            "app", "App", "Save",                    "window_app", "", 0, 0, "Ctrl+S",       "Ctrl+S",       "Ctrl+S"},
        {"app.save_as",         "app", "App", "Save As\u2026",           "window_app", "", 0, 0, "Ctrl+Shift+S", "Ctrl+Shift+S", "Ctrl+Shift+S"},
        {"app.close_tab",       "app", "App", "Close Current Tab",       "window_app", "", 0, 0, "Ctrl+W",       "Ctrl+W",       "Ctrl+W"},
        {"app.options",         "app", "App", "Application Options\u2026","window_app","", 0, 0, "Ctrl+,",       "Ctrl+,",       "Ctrl+,"},
        {"app.command_palette", "app", "App", "Command Palette",         "window_app", "", 0, 0, "Ctrl+K",       "Ctrl+K",       "Ctrl+K"},
        {"app.load_smiles",     "app", "App", "Load from SMILES\u2026",  "window_app", "", 0, 0, "Ctrl+I",       "Ctrl+I",       "Ctrl+I"},
        {"app.biopolymer",      "app", "App", "Biopolymer Workspace",    "window_app", "", 0, 0, "Ctrl+B",       "Ctrl+B",       "Ctrl+B"},
        {"app.rgroups",         "app", "App", "R-Groups\u2026",          "window_app", "", 0, 0, "Ctrl+R",       "Ctrl+R",       "Ctrl+R"},
        {"app.spectrum_viewer", "app", "App", "Toggle Spectrum Viewer",  "window_app", "", 0, 0, "Ctrl+M",       "Ctrl+M",       "Ctrl+M"},
        {"app.undo",            "app", "App", "Undo",                    "canvas_app", "", 0, 0, "Ctrl+Z",       "Ctrl+Z",       "Ctrl+Z"},
        {"app.redo",            "app", "App", "Redo",                    "canvas_app", "", 0, 0, "Ctrl+Y",       "Ctrl+Y",       "Ctrl+Y"},
        {"app.cut",             "app", "App", "Cut",                     "canvas_app", "", 0, 0, "Ctrl+X",       "Ctrl+X",       "Ctrl+X"},
        {"app.copy",            "app", "App", "Copy",                    "canvas_app", "", 0, 0, "Ctrl+C",       "Ctrl+C",       "Ctrl+C"},
        {"app.paste",           "app", "App", "Paste",                   "canvas_app", "", 0, 0, "Ctrl+V",       "Ctrl+V",       "Ctrl+V"},
        {"app.copy_image",      "app", "App", "Copy as Image",           "window_app", "", 0, 0, "Ctrl+Shift+C", "Ctrl+Shift+C", "Ctrl+Shift+C"},
        {"app.select_all",      "app", "App", "Select All",              "canvas_app", "", 0, 0, "Ctrl+A",       "Ctrl+A",       "Ctrl+A"},
        {"app.fit_screen",      "app", "App", "Fit to Screen",           "canvas_app", "", 0, 0, "Ctrl+0",       "Ctrl+0",       "Ctrl+0"},
        {"app.clean_2d",        "app", "App", "Clean 2D",                "window_app", "", 0, 0, "",             "Ctrl+Shift+K", "Ctrl+2"},
        {"app.validate",        "app", "App", "Validate Structure",      "window_app", "", 0, 0, "",             "Ctrl+Shift+Y", "Ctrl+Shift+Y"},

        // Single-key tool switches (scope: "app", actionKind: "tool"; yielded to hover hotkeys)
        {"tool.select",         "app", "Tool", "Selection Tool",          "tool", "SELECT",           0, 0, "S", "S", "S"},
        {"tool.lasso",          "app", "Tool", "Lasso Selection Tool",    "tool", "SELECT_LASSO",     0, 0, "",  "L", "L"},
        {"tool.erase",          "app", "Tool", "Erase Tool",              "tool", "ERASE",            0, 0, "E", "E", "E"},
        {"tool.hand",           "app", "Tool", "Hand / Pan Tool",         "tool", "HAND",             0, 0, "H", "H", "H"},
        {"tool.bond_1",         "app", "Tool", "Single Bond Tool",        "tool", "BOND_1",           0, 0, "B", "B", "B"},
        {"tool.chain",          "app", "Tool", "Chain Tool",              "tool", "CHAIN",            0, 0, "",  "A", "M"},
        {"tool.benzene",        "app", "Tool", "Benzene Ring Tool",       "tool", "TEMPLATE_BENZENE", 0, 0, "R", "R", "G"},
        {"tool.text",           "app", "Tool", "Text Annotation Tool",    "tool", "TEXT",             0, 0, "T", "T", "T"},
        {"tool.rxn_arrow",      "app", "Tool", "Reaction Arrow Tool",     "tool", "RXN_ARROW",        0, 0, "",  "",  ""},
        {"tool.rxn_plus",       "app", "Tool", "Reaction Plus Tool",      "tool", "RXN_PLUS",         0, 0, "",  "",  ""},

        // Hover-Atom hotkeys (20 total: 11 elements, 2 charges, 7 functional groups)
        {"atom.C",            "hover_atom", "Hover Atom", "Carbon (C)",       "atom_label",  "C",    0, 0, "C",       "C",       "C"},
        {"atom.N",            "hover_atom", "Hover Atom", "Nitrogen (N)",     "atom_label",  "N",    0, 0, "N",       "N",       "N"},
        {"atom.O",            "hover_atom", "Hover Atom", "Oxygen (O)",       "atom_label",  "O",    0, 0, "O",       "O",       "O"},
        {"atom.S",            "hover_atom", "Hover Atom", "Sulfur (S)",       "atom_label",  "S",    0, 0, "S",       "S",       "S"},
        {"atom.P",            "hover_atom", "Hover Atom", "Phosphorus (P)",   "atom_label",  "P",    0, 0, "P",       "P",       "P"},
        {"atom.F",            "hover_atom", "Hover Atom", "Fluorine (F)",     "atom_label",  "F",    0, 0, "F",       "F",       "F"},
        {"atom.Cl",           "hover_atom", "Hover Atom", "Chlorine (Cl)",    "atom_label",  "Cl",   0, 0, "Shift+C", "Shift+C", "Shift+C"},
        {"atom.Br",           "hover_atom", "Hover Atom", "Bromine (Br)",     "atom_label",  "Br",   0, 0, "Shift+B", "Shift+B", "Shift+B"},
        {"atom.I",            "hover_atom", "Hover Atom", "Iodine (I)",       "atom_label",  "I",    0, 0, "I",       "I",       "I"},
        {"atom.B",            "hover_atom", "Hover Atom", "Boron (B)",        "atom_label",  "B",    0, 0, "B",       "B",       "B"},
        {"atom.Si",           "hover_atom", "Hover Atom", "Silicon (Si)",     "atom_label",  "Si",   0, 0, "Shift+S", "Shift+S", "Shift+S"},
        {"atom.charge_plus",  "hover_atom", "Hover Atom", "Charge +1 (+)",    "atom_charge", "+1",   0, 0, "+",       "+",       "+"},
        {"atom.charge_minus", "hover_atom", "Hover Atom", "Charge -1 (-)",    "atom_charge", "-1",   0, 0, "-",       "-",       "-"},
        {"fg.Ac",             "hover_atom", "Hover Atom", "Acetyl (Ac)",      "atom_fg",     "Ac",   0, 0, "Alt+A",   "Alt+A",   "Alt+A"},
        {"fg.Boc",            "hover_atom", "Hover Atom", "Boc (Boc)",        "atom_fg",     "Boc",  0, 0, "Alt+B",   "Alt+B",   "Alt+B"},
        {"fg.OMe",            "hover_atom", "Hover Atom", "Methoxy (OMe)",    "atom_fg",     "OMe",  0, 0, "Alt+O",   "Alt+O",   "Alt+O"},
        {"fg.COOH",           "hover_atom", "Hover Atom", "Carboxyl (COOH)",  "atom_fg",     "CO2H", 0, 0, "Alt+C",   "Alt+C",   "Alt+C"},
        {"fg.NO2",            "hover_atom", "Hover Atom", "Nitro (NO2)",      "atom_fg",     "NO2",  0, 0, "Alt+N",   "Alt+N",   "Alt+N"},
        {"fg.Ph",             "hover_atom", "Hover Atom", "Phenyl (Ph)",      "atom_fg",     "Ph",   0, 0, "Alt+P",   "Alt+P",   "Alt+P"},
        {"fg.Ts",             "hover_atom", "Hover Atom", "Tosyl (Ts)",       "atom_fg",     "Ts",   0, 0, "Alt+T",   "Alt+T",   "Alt+T"},

        // Hover-Bond hotkeys (6 total)
        {"bond.single", "hover_bond", "Hover Bond", "Single Bond (1)",      "bond_type", "", 1, 0, "1", "1", "1"},
        {"bond.double", "hover_bond", "Hover Bond", "Double Bond (2)",      "bond_type", "", 2, 0, "2", "2", "2"},
        {"bond.triple", "hover_bond", "Hover Bond", "Triple Bond (3)",      "bond_type", "", 3, 0, "3", "3", "3"},
        {"bond.wedge",  "hover_bond", "Hover Bond", "Wedge Bond (W)",       "bond_type", "", 1, 1, "W", "W", "W"},
        {"bond.hash",   "hover_bond", "Hover Bond", "Hash / Dash Bond (H)", "bond_type", "", 1, 6, "H", "H", "H"},
        {"bond.wavy",   "hover_bond", "Hover Bond", "Wavy / Either Bond (E)","bond_type","", 1, 4, "E", "E", "E"},
    };
    return kCatalog;
}

const ShortcutActionDef* ShortcutRegistry::findAction(const QString& actionId) {
    const QByteArray utf8 = actionId.toUtf8();
    const auto& catalog = actionCatalog();
    for (const ShortcutActionDef& def : catalog) {
        if (utf8 == def.id) return &def;
    }
    return nullptr;
}

QString ShortcutRegistry::builtInSequence(const ShortcutActionDef& def, const QString& profile) {
    if (profile == QLatin1String("chemdraw")) return QString::fromUtf8(def.chemdrawSeq);
    if (profile == QLatin1String("marvin")) return QString::fromUtf8(def.marvinSeq);
    return QString::fromUtf8(def.defaultSeq);
}

bool ShortcutRegistry::isReservedCanvasSequence(const QString& normSeq) {
    // Reject bare and modifier-qualified Delete/Backspace/Escape, plus Return/Enter/F2
    // without Ctrl, because ChemCanvas handles these keys prior to registry dispatch.
    const QString firstStroke = normSeq.section(QLatin1String(", "), 0, 0).trimmed();
    const QStringList parts = firstStroke.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    const QString base = parts.last().trimmed();
    if (base.compare(QLatin1String("Del"), Qt::CaseInsensitive) == 0 ||
        base.compare(QLatin1String("Delete"), Qt::CaseInsensitive) == 0 ||
        base.compare(QLatin1String("Backspace"), Qt::CaseInsensitive) == 0 ||
        base.compare(QLatin1String("Esc"), Qt::CaseInsensitive) == 0 ||
        base.compare(QLatin1String("Escape"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    const bool hasCtrl = parts.contains(QLatin1String("Ctrl"), Qt::CaseInsensitive);
    return !hasCtrl &&
           (base.compare(QLatin1String("Return"), Qt::CaseInsensitive) == 0 ||
            base.compare(QLatin1String("Enter"), Qt::CaseInsensitive) == 0 ||
            base.compare(QLatin1String("F2"), Qt::CaseInsensitive) == 0);
}

bool ShortcutRegistry::hasKeypadStroke(const QString& normSeq) {
    if (normSeq.isEmpty()) return false;
    const QKeySequence ks = QKeySequence::fromString(normSeq, QKeySequence::PortableText);
    for (int i = 0; i < ks.count(); ++i) {
        if ((ks[i].keyboardModifiers() & Qt::KeypadModifier) != 0) return true;
    }
    const QStringList strokes = normSeq.split(QLatin1String(", "), Qt::SkipEmptyParts);
    for (const QString& stroke : strokes) {
        const QStringList parts = stroke.split(QLatin1Char('+'), Qt::SkipEmptyParts);
        for (int j = 0; j + 1 < parts.size(); ++j) {
            if (parts[j].trimmed().compare(QLatin1String("Num"), Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
    }
    return false;
}

bool ShortcutRegistry::isTextFormatKeyAvailable(int key, int modifiers) const {
    const QString seq = formatKeyEvent(key, modifiers);
    if (seq.isEmpty()) return false;
    for (const ShortcutActionDef& def : actionCatalog()) {
        const QString id = QString::fromUtf8(def.id);
        const QString bound = sequenceFor(id);
        // A chord whose first stroke is this key also needs it (e.g. "Ctrl+U, Ctrl+J").
        if (sequencesConflict(bound, seq)) {
            // Ctrl+B / Ctrl+I default to Biopolymer / Load SMILES; allow Bold/Italic when text is selected unless rebound elsewhere.
            // Only the exact single-stroke binding is exempt, not a chord starting with it.
            if ((id == QLatin1String("app.biopolymer") && bound.compare(QLatin1String("Ctrl+B"), Qt::CaseInsensitive) == 0 &&
                 seq.compare(QLatin1String("Ctrl+B"), Qt::CaseInsensitive) == 0) ||
                (id == QLatin1String("app.load_smiles") && bound.compare(QLatin1String("Ctrl+I"), Qt::CaseInsensitive) == 0 &&
                 seq.compare(QLatin1String("Ctrl+I"), Qt::CaseInsensitive) == 0)) {
                continue;
            }
            return false;
        }
    }
    return true;
}

bool ShortcutRegistry::scopesOverlap(const ShortcutActionDef& a, const ShortcutActionDef& b) {
    const QString scopeA = QString::fromUtf8(a.scope);
    const QString scopeB = QString::fromUtf8(b.scope);
    if (scopeA == scopeB) return true;
    const bool isHoverA = (scopeA == QLatin1String("hover_atom") || scopeA == QLatin1String("hover_bond"));
    const bool isHoverB = (scopeB == QLatin1String("hover_atom") || scopeB == QLatin1String("hover_bond"));
    return (isWindowLevelAction(a) && isHoverB) || (isHoverA && isWindowLevelAction(b));
}

QString ShortcutRegistry::stripKeypadModifiers(const QString& normSeq) {
    if (normSeq.isEmpty()) return QString();
    const QStringList rawStrokes = normSeq.split(QLatin1String(", "), Qt::SkipEmptyParts);
    QStringList outStrokes;
    outStrokes.reserve(rawStrokes.size());
    for (const QString& rawStroke : rawStrokes) {
        QString s = rawStroke.trimmed();
        if (s.isEmpty()) continue;
        // Strip literal "Num+" prefix or "+Num+" infix while preserving trailing '+'/'-' keys
        // (e.g. "Num++" -> "+", "Num+-" -> "-", "Ctrl+Num+2" -> "Ctrl+2").
        while (s.startsWith(QLatin1String("Num+"), Qt::CaseInsensitive)) {
            s = s.mid(4);
        }
        for (;;) {
            const qsizetype idx = s.indexOf(QLatin1String("+Num+"), 0, Qt::CaseInsensitive);
            if (idx < 0) break;
            s.replace(idx, 5, QLatin1String("+"));
        }
        if (s == QLatin1String("+") || s == QLatin1String("-")) {
            outStrokes.append(s);
            continue;
        }
        const QKeySequence ks = QKeySequence::fromString(s, QKeySequence::PortableText);
        if (ks.count() == 1) {
            const QKeyCombination combo(ks[0].keyboardModifiers() & ~Qt::KeypadModifier, ks[0].key());
            const QString cleaned = QKeySequence(combo).toString(QKeySequence::PortableText);
            outStrokes.append(cleaned.isEmpty() ? s : cleaned);
        } else {
            outStrokes.append(s);
        }
    }
    return outStrokes.join(QLatin1String(", "));
}

namespace {

bool isModifierOnlyQtKey(int key) {
    return key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt ||
           key == Qt::Key_Meta || key == Qt::Key_AltGr || key == Qt::Key_CapsLock ||
           key == Qt::Key_Super_L || key == Qt::Key_Super_R ||
           key == Qt::Key_unknown || key == 0;
}

bool isModifierTokenName(const QString& token) {
    const QString lo = token.trimmed().toLower();
    return lo.isEmpty() || lo == QLatin1String("shift") || lo == QLatin1String("ctrl") ||
           lo == QLatin1String("control") || lo == QLatin1String("alt") ||
           lo == QLatin1String("meta") || lo == QLatin1String("altgr") ||
           lo == QLatin1String("capslock") || lo == QLatin1String("super");
}

bool isAsciiSymbolKey(int key) {
    if (key < 0x21 || key > 0x7E) return false;
    if (key >= Qt::Key_0 && key <= Qt::Key_9) return false;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) return false;
    return true;
}

bool isShiftedAsciiSymbolKey(int key) {
    switch (key) {
        case Qt::Key_Exclam: case Qt::Key_QuoteDbl: case Qt::Key_NumberSign:
        case Qt::Key_Dollar: case Qt::Key_Percent: case Qt::Key_Ampersand:
        case Qt::Key_ParenLeft: case Qt::Key_ParenRight: case Qt::Key_Asterisk:
        case Qt::Key_Plus: case Qt::Key_Colon: case Qt::Key_Less:
        case Qt::Key_Greater: case Qt::Key_Question: case Qt::Key_At:
        case Qt::Key_AsciiCircum: case Qt::Key_Underscore: case Qt::Key_BraceLeft:
        case Qt::Key_Bar: case Qt::Key_BraceRight: case Qt::Key_AsciiTilde:
            return true;
        default:
            return false;
    }
}

} // namespace

bool ShortcutRegistry::hasModifierOnlyStroke(const QString& raw) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) return false;
    if (trimmed == QLatin1String("+") || trimmed == QLatin1String("-") ||
        trimmed.compare(QLatin1String("Shift++"), Qt::CaseInsensitive) == 0 ||
        trimmed.compare(QLatin1String("Shift+="), Qt::CaseInsensitive) == 0) {
        return false;
    }
    const QKeySequence ks = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (ks.isEmpty()) return true;
    for (int i = 0; i < ks.count(); ++i) {
        if (isModifierOnlyQtKey(ks[i].key())) return true;
    }
    const QStringList strokes = trimmed.split(QLatin1Char(','), Qt::KeepEmptyParts);
    for (const QString& rawStroke : strokes) {
        const QString s = rawStroke.trimmed();
        if (s == QLatin1String("+") || s.endsWith(QLatin1String("++"))) continue;
        const qsizetype lastPlus = s.lastIndexOf(QLatin1Char('+'));
        const QString baseKey = (lastPlus >= 0) ? s.mid(lastPlus + 1) : s;
        if (isModifierTokenName(baseKey)) return true;
    }
    return false;
}

QString ShortcutRegistry::formatNormalizedCombo(int key, int modifiers) {
    int cleanMods = modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier |
                                 Qt::MetaModifier | Qt::KeypadModifier);
    const bool hasCtrlAltMeta = (cleanMods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) != 0;
    const bool hasShift = (cleanMods & Qt::ShiftModifier) != 0;
    const bool hasKeypad = (cleanMods & Qt::KeypadModifier) != 0;

    if (!hasCtrlAltMeta && !hasKeypad) {
        if (key == Qt::Key_Plus || (key == Qt::Key_Equal && hasShift)) return QStringLiteral("+");
        if (key == Qt::Key_Minus && !hasShift) return QStringLiteral("-");
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            const QChar ch(QLatin1Char('A').unicode() + (key - Qt::Key_A));
            return hasShift ? (QStringLiteral("Shift+") + ch) : QString(ch);
        }
        if (key >= Qt::Key_0 && key <= Qt::Key_9 && !hasShift) {
            return QString(QChar(QLatin1Char('0').unicode() + (key - Qt::Key_0)));
        }
        // Layout-consumed Shift on printable ASCII punctuation (e.g. Shift+2 -> '@'):
        // Qt matches physical Shift+2 against "@" or "Shift+2", never "Shift+@".
        if (hasShift && isAsciiSymbolKey(key)) {
            cleanMods &= ~Qt::ShiftModifier;
        }
    } else if (hasShift && isShiftedAsciiSymbolKey(key)) {
        cleanMods &= ~Qt::ShiftModifier;
    } else if (hasShift && key == Qt::Key_Equal && hasCtrlAltMeta) {
        key = Qt::Key_Plus;
        cleanMods &= ~Qt::ShiftModifier;
    }

    const QKeyCombination combo{Qt::KeyboardModifiers(cleanMods), Qt::Key(key)};
    return QKeySequence(combo).toString(QKeySequence::PortableText);
}

bool ShortcutRegistry::sequencesConflict(const QString& seqA, const QString& seqB) {
    if (seqA.isEmpty() || seqB.isEmpty()) return false;
    const QString effA = stripKeypadModifiers(normalizeSequenceString(seqA));
    const QString effB = stripKeypadModifiers(normalizeSequenceString(seqB));
    if (effA.isEmpty() || effB.isEmpty()) return false;
    if (effA.compare(effB, Qt::CaseInsensitive) == 0) return true;
    const QKeySequence ksA = QKeySequence::fromString(effA, QKeySequence::PortableText);
    const QKeySequence ksB = QKeySequence::fromString(effB, QKeySequence::PortableText);
    if (!ksA.isEmpty() && !ksB.isEmpty()) {
        if (ksA.matches(ksB) != QKeySequence::NoMatch || ksB.matches(ksA) != QKeySequence::NoMatch) {
            return true;
        }
    }
    const QString loA = effA.toLower();
    const QString loB = effB.toLower();
    return loB.startsWith(loA + QLatin1String(", ")) || loA.startsWith(loB + QLatin1String(", "));
}

bool ShortcutRegistry::validateKeymapHeader(const QJsonObject& obj, QString* outError) {
    const QJsonValue sv = obj.value(QStringLiteral("schemaVersion"));
    if (!sv.isDouble() || sv.toInt(-1) != kSchemaVersion) {
        if (outError) *outError = QStringLiteral("Unsupported or missing keymap schemaVersion (expected %1).").arg(kSchemaVersion);
        return false;
    }
    const QJsonValue profVal = obj.value(QStringLiteral("activeProfile"));
    if (!profVal.isString()) {
        if (outError) *outError = QStringLiteral("Keymap JSON missing string activeProfile field.");
        return false;
    }
    const QString prof = profVal.toString().trimmed().toLower();
    if (prof != QLatin1String("default") && prof != QLatin1String("chemdraw") && prof != QLatin1String("marvin")) {
        if (outError) *outError = QStringLiteral("Unknown activeProfile '%1'.").arg(profVal.toString());
        return false;
    }
    if (!obj.value(QStringLiteral("profiles")).isObject()) {
        if (outError) *outError = QStringLiteral("Keymap JSON missing object profiles field.");
        return false;
    }
    return true;
}

bool ShortcutRegistry::validateProfileMap(const QString& pName, const QJsonObject& mapObj,
                                          QHash<QString, QString>& mergedOut, QString* outError) {
    for (auto it = mapObj.constBegin(); it != mapObj.constEnd(); ++it) {
        if (!it.value().isString()) {
            if (outError) *outError = QStringLiteral("Shortcut binding for '%1' must be a string.").arg(it.key());
            return false;
        }
    }
    for (const ShortcutActionDef& def : actionCatalog()) {
        const QString id = QString::fromUtf8(def.id);
        const bool overridden = mapObj.contains(id);
        const QString norm = normalizeSequenceString(overridden ? mapObj.value(id).toString() : builtInSequence(def, pName));
        if (overridden) {
            if (!isValidSequenceString(mapObj.value(id).toString())) {
                if (outError) *outError = QStringLiteral("Binding '%1' for '%2' is not a valid key sequence.")
                                              .arg(mapObj.value(id).toString(), id);
                return false;
            }
            if (isReservedCanvasSequence(norm)) {
                if (outError) *outError = QStringLiteral("Binding '%1' for '%2' uses a reserved canvas key.").arg(norm, id);
                return false;
            }
            const bool isCanvasAction = QLatin1String(def.actionKind) != QLatin1String("window_app");
            if (isCanvasAction && norm.contains(QLatin1String(", "))) {
                if (outError) *outError = QStringLiteral("Multi-stroke binding '%1' is not supported for canvas action '%2'.").arg(norm, id);
                return false;
            }
            if (isCanvasAction && hasKeypadStroke(norm)) {
                if (outError) *outError = QStringLiteral("Keypad binding '%1' is not supported for canvas action '%2'.").arg(norm, id);
                return false;
            }
            if (isCanvasAction && !norm.isEmpty() &&
                (hasModifierOnlyStroke(mapObj.value(id).toString()) || hasModifierOnlyStroke(norm))) {
                if (outError) *outError = QStringLiteral("Modifier-only binding '%1' is not supported for canvas action '%2'.").arg(norm, id);
                return false;
            }
        }
        if (!norm.isEmpty()) mergedOut.insert(id, norm);
    }
    return true;
}

bool ShortcutRegistry::validateProfileConflicts(const QString& pName,
                                                const QHash<QString, QString>& merged, QString* outError) {
    for (const ShortcutActionDef& a : actionCatalog()) {
        const QString idA = QString::fromUtf8(a.id);
        const QString seqA = merged.value(idA);
        if (seqA.isEmpty()) continue;
        for (const ShortcutActionDef& b : actionCatalog()) {
            const QString idB = QString::fromUtf8(b.id);
            if (idB <= idA || !scopesOverlap(a, b)) continue;
            const QString seqB = merged.value(idB);
            if (sequencesConflict(seqA, seqB)) {
                if (outError) *outError = QStringLiteral("Conflicting shortcut '%1' between '%2' and '%3' in profile '%4'.").arg(seqA, idA, idB, pName);
                return false;
            }
        }
    }
    return true;
}

bool ShortcutRegistry::validateKeymapJson(const QJsonObject& obj, QString* outError) {
    if (!validateKeymapHeader(obj, outError)) return false;
    const QJsonObject profilesObj = obj.value(QStringLiteral("profiles")).toObject();
    QSet<QString> seenProfiles;
    for (auto pit = profilesObj.constBegin(); pit != profilesObj.constEnd(); ++pit) {
        const QString pName = pit.key().trimmed().toLower();
        if (pName != QLatin1String("default") && pName != QLatin1String("chemdraw") && pName != QLatin1String("marvin")) {
            if (outError) *outError = QStringLiteral("Unknown profile '%1' in keymap JSON.").arg(pit.key());
            return false;
        }
        if (seenProfiles.contains(pName)) {
            if (outError) *outError = QStringLiteral("Duplicate profile '%1' in keymap JSON.").arg(pit.key());
            return false;
        }
        seenProfiles.insert(pName);
        if (!pit.value().isObject()) {
            if (outError) *outError = QStringLiteral("Profile '%1' entries must be a JSON object.").arg(pit.key());
            return false;
        }
        QHash<QString, QString> mergedProfile;
        if (!validateProfileMap(pName, pit.value().toObject(), mergedProfile, outError)) return false;
        if (!validateProfileConflicts(pName, mergedProfile, outError)) return false;
    }
    return true;
}
