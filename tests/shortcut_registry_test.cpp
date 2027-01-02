// tests/shortcut_registry_test.cpp
#include "ShortcutRegistry.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <cstdio>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

static void testProfilesAndCatalog() {
    QTemporaryDir dir;
    CHECK(dir.isValid(), "temp dir valid");
    ShortcutRegistry reg(dir.filePath(QStringLiteral("shortcuts.json")));

    CHECK(reg.activeProfile() == QLatin1String("default"), "initial profile is default");
    CHECK(reg.sequenceFor(QStringLiteral("app.save")) == QLatin1String("Ctrl+S"), "default save is Ctrl+S");
    CHECK(reg.sequenceFor(QStringLiteral("tool.select")) == QLatin1String("S"), "default select tool is S");
    CHECK(reg.sequenceFor(QStringLiteral("tool.bond_1")) == QLatin1String("B"), "default bond tool is B");
    CHECK(reg.sequenceFor(QStringLiteral("tool.erase")) == QLatin1String("E"), "default erase tool is E");
    CHECK(reg.sequenceFor(QStringLiteral("tool.hand")) == QLatin1String("H"), "default hand tool is H");

    const QVariantList chemRows = reg.entriesForTable(QStringLiteral("chem"));
    CHECK(chemRows.size() == 26, "20 hover_atom + 6 hover_bond entries");
    CHECK(reg.resolveCanvasKey(Qt::Key_C, Qt::AltModifier, true, false).value(QStringLiteral("payload")).toString()
              == QLatin1String("CO2H"),
          "fg.COOH maps to CO2H template name");

    reg.setActiveProfile(QStringLiteral("chemdraw"));
    CHECK(reg.sequenceFor(QStringLiteral("app.clean_2d")) == QLatin1String("Ctrl+Shift+K"), "chemdraw clean2d binding");
    CHECK(reg.sequenceFor(QStringLiteral("tool.chain")) == QLatin1String("A"), "chemdraw chain binding");

    reg.setActiveProfile(QStringLiteral("marvin"));
    CHECK(reg.sequenceFor(QStringLiteral("app.clean_2d")) == QLatin1String("Ctrl+2"), "marvin clean2d binding");
    CHECK(reg.sequenceFor(QStringLiteral("tool.benzene")) == QLatin1String("G"), "marvin benzene binding");
}

static void testHoverPrecedence() {
    QTemporaryDir dir;
    ShortcutRegistry reg(dir.filePath(QStringLiteral("shortcuts.json")));

    // Hover atom beats tool switches on S and B.
    const QVariantMap sAtom = reg.resolveCanvasKey(Qt::Key_S, Qt::NoModifier, true, false);
    CHECK(sAtom.value(QStringLiteral("kind")).toString() == QLatin1String("atom_label") &&
              sAtom.value(QStringLiteral("payload")).toString() == QLatin1String("S"),
          "S over atom resolves to Sulfur");
    const QVariantMap sEmpty = reg.resolveCanvasKey(Qt::Key_S, Qt::NoModifier, false, false);
    CHECK(sEmpty.value(QStringLiteral("kind")).toString() == QLatin1String("tool") &&
              sEmpty.value(QStringLiteral("payload")).toString() == QLatin1String("SELECT"),
          "S over empty canvas resolves to SELECT tool");

    const QVariantMap bAtom = reg.resolveCanvasKey(Qt::Key_B, Qt::NoModifier, true, false);
    CHECK(bAtom.value(QStringLiteral("kind")).toString() == QLatin1String("atom_label") &&
              bAtom.value(QStringLiteral("payload")).toString() == QLatin1String("B"),
          "B over atom resolves to Boron");
    const QVariantMap bEmpty = reg.resolveCanvasKey(Qt::Key_B, Qt::NoModifier, false, false);
    CHECK(bEmpty.value(QStringLiteral("payload")).toString() == QLatin1String("BOND_1"),
          "B over empty canvas resolves to BOND_1");

    // Hover bond beats tool switches on H and E.
    const QVariantMap hBond = reg.resolveCanvasKey(Qt::Key_H, Qt::NoModifier, false, true);
    CHECK(hBond.value(QStringLiteral("kind")).toString() == QLatin1String("bond_type") &&
              hBond.value(QStringLiteral("bondStereo")).toInt() == 6,
          "H over bond resolves to Hash (stereo 6)");
    const QVariantMap eBond = reg.resolveCanvasKey(Qt::Key_E, Qt::NoModifier, false, true);
    CHECK(eBond.value(QStringLiteral("kind")).toString() == QLatin1String("bond_type") &&
              eBond.value(QStringLiteral("bondStereo")).toInt() == 4,
          "E over bond resolves to Wavy/Either (stereo 4)");
    const QVariantMap hEmpty = reg.resolveCanvasKey(Qt::Key_H, Qt::NoModifier, false, false);
    CHECK(hEmpty.value(QStringLiteral("payload")).toString() == QLatin1String("HAND"),
          "H over empty canvas resolves to HAND tool");

    // Window-level app shortcuts pass through ChemCanvas; canvas_app shortcuts are claimed.
    CHECK(!reg.resolveCanvasKey(Qt::Key_S, Qt::ControlModifier, false, false).value(QStringLiteral("matched")).toBool(),
          "Ctrl+S is not intercepted by resolveCanvasKey (passes through to window Shortcut)");
    CHECK(reg.resolveCanvasKey(Qt::Key_C, Qt::ControlModifier, false, false).value(QStringLiteral("id")).toString()
              == QLatin1String("app.copy"),
          "Ctrl+C is claimed by resolveCanvasKey as canvas_app");

    // Shifted + and - on hovered atom.
    CHECK(reg.formatKeyEvent(Qt::Key_Equal, Qt::ShiftModifier) == QLatin1String("+"), "Shift+= normalizes to +");
    CHECK(reg.formatKeyEvent(Qt::Key_Plus, Qt::ShiftModifier) == QLatin1String("+"), "Shift+Plus normalizes to +");
    CHECK(reg.formatKeyEvent(Qt::Key_Minus, Qt::NoModifier) == QLatin1String("-"), "Minus normalizes to -");
    CHECK(reg.formatKeyEvent(Qt::Key_Shift, Qt::ShiftModifier).isEmpty(), "bare Shift ignored");
    CHECK(reg.resolveCanvasKey(Qt::Key_Equal, Qt::ShiftModifier, true, false).value(QStringLiteral("payload")).toString()
              == QLatin1String("+1"),
          "Shift+= over atom increments charge");
    CHECK(reg.resolveCanvasKey(Qt::Key_C, Qt::ShiftModifier, true, false).value(QStringLiteral("payload")).toString()
              == QLatin1String("Cl"),
          "Shift+C over atom sets Cl");
}

static void testConflictsPersistenceAndIO() {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("shortcuts.json"));
    {
        ShortcutRegistry reg(path);
        // Same-scope conflict: tool.lasso vs tool.select ("S")
        const QVariantMap toolConflict = reg.checkConflict(QStringLiteral("tool.lasso"), QStringLiteral("S"));
        CHECK(toolConflict.value(QStringLiteral("hasConflict")).toBool() &&
                  toolConflict.value(QStringLiteral("conflictId")).toString() == QLatin1String("tool.select"),
              "same-scope tool conflict detected");
        CHECK(!reg.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral("S"), false),
              "assign without reassign rejected on conflict");
        CHECK(reg.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral("S"), true),
              "assign with reassign succeeds");
        CHECK(reg.sequenceFor(QStringLiteral("tool.select")).isEmpty(), "conflicting tool cleared on reassign");
        CHECK(reg.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String("S"), "target tool bound to S");

        // Cross-scope: hover_atom vs window-level app.* is flagged; hover_atom vs tool.* is allowed!
        CHECK(reg.checkConflict(QStringLiteral("atom.S"), QStringLiteral("Ctrl+S")).value(QStringLiteral("hasConflict")).toBool(),
              "hover_atom vs window app.* conflict flagged");
        CHECK(!reg.checkConflict(QStringLiteral("atom.S"), QStringLiteral("E")).value(QStringLiteral("hasConflict")).toBool(),
              "hover_atom vs tool.* sharing bare letter allowed");

        // Cross-scope reverse: app.* vs hover_atom ("Alt+A") flagged
        CHECK(reg.checkConflict(QStringLiteral("app.clean_2d"), QStringLiteral("Alt+A")).value(QStringLiteral("hasConflict")).toBool(),
              "window app.* vs hover_atom Alt+A conflict flagged");

        const QString exportPath = dir.filePath(QStringLiteral("exported_keymap.json"));
        CHECK(reg.exportKeymapJson(exportPath), "exportKeymapJson succeeds");

        // Resetting tool.select while tool.lasso owns "S" must refuse conflict and leave both unchanged.
        CHECK(!reg.resetKey(QStringLiteral("tool.select")), "resetKey refuses conflicting default");
        CHECK(reg.sequenceFor(QStringLiteral("tool.select")).isEmpty() &&
                  reg.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String("S"),
              "conflicting resetKey preserves existing bindings");

        // Reserved canvas keys cannot be bound.
        CHECK(reg.checkConflict(QStringLiteral("app.undo"), QStringLiteral("Del")).value(QStringLiteral("hasConflict")).toBool(),
              "Delete key reported as reserved conflict");
        CHECK(!reg.assignBinding(QStringLiteral("app.undo"), QStringLiteral("Del"), true),
              "Delete key refused even with reassignOnConflict");
        CHECK(!reg.assignBinding(QStringLiteral("app.cut"), QStringLiteral("Shift+Del"), true),
              "Shift+Delete refused as reserved canvas key");
        CHECK(!reg.assignBinding(QStringLiteral("tool.hand"), QStringLiteral("Shift+F2"), true),
              "Shift+F2 refused as reserved canvas text-edit key");
        CHECK(!reg.assignBinding(QStringLiteral("tool.hand"), QStringLiteral("Alt+Return"), true),
              "Alt+Return refused as reserved canvas text-edit key");
        CHECK(!reg.assignBinding(QStringLiteral("tool.text"), QStringLiteral("Ctrl+K, Ctrl+T"), false),
              "multi-stroke binding refused for canvas-dispatched tool action");
        CHECK(reg.isTextFormatKeyAvailable(Qt::Key_B, Qt::ControlModifier),
              "Ctrl+B available for text bold when bound only to default app.biopolymer");
        CHECK(reg.isTextFormatKeyAvailable(Qt::Key_I, Qt::ControlModifier),
              "Ctrl+I available for text italic when bound only to default app.load_smiles");

        // Reject unrelated empty JSON object on import without wiping existing overrides.
        const QString emptyJsonPath = dir.filePath(QStringLiteral("empty.json"));
        {
            const QByteArray payload = "{}";
            QFile ef(emptyJsonPath);
            CHECK(ef.open(QIODevice::WriteOnly), "open empty.json fixture");
            CHECK(ef.write(payload) == payload.size(), "write empty.json fixture");
            ef.close();
        }
        CHECK(!reg.importKeymapJson(emptyJsonPath), "importKeymapJson rejects empty JSON object");
        CHECK(reg.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String("S"),
              "rejected import preserves overrides");

        // Reject conflicting merged profile on import (atom.C -> "O" clashes with default atom.O -> "O").
        const QString conflictJsonPath = dir.filePath(QStringLiteral("conflict.json"));
        {
            const QByteArray payload = "{\"schemaVersion\":1,\"activeProfile\":\"default\",\"profiles\":{\"default\":{\"atom.C\":\"O\"}}}";
            QFile cf(conflictJsonPath);
            CHECK(cf.open(QIODevice::WriteOnly), "open conflict.json fixture");
            CHECK(cf.write(payload) == payload.size(), "write conflict.json fixture");
            cf.close();
        }
        CHECK(!reg.importKeymapJson(conflictJsonPath), "importKeymapJson rejects conflicting effective bindings");

        // A misspelt key ("Ctr+S") parses to Qt::Key_unknown; import must refuse it instead of unbinding Save.
        const QString badSeqJsonPath = dir.filePath(QStringLiteral("badseq.json"));
        {
            const QByteArray payload = "{\"schemaVersion\":1,\"activeProfile\":\"default\",\"profiles\":{\"default\":{\"app.save\":\"Ctr+S\"}}}";
            QFile bsf(badSeqJsonPath);
            CHECK(bsf.open(QIODevice::WriteOnly), "open badseq.json fixture");
            CHECK(bsf.write(payload) == payload.size(), "write badseq.json fixture");
            bsf.close();
        }
        CHECK(!reg.importKeymapJson(badSeqJsonPath) && !reg.lastError().isEmpty(),
              "importKeymapJson rejects invalid key sequence 'Ctr+S'");
        CHECK(reg.sequenceFor(QStringLiteral("app.save")) == QLatin1String("Ctrl+S"),
              "rejected invalid-sequence import keeps Save bound to Ctrl+S");
        CHECK(!reg.assignBinding(QStringLiteral("app.save"), QStringLiteral("Ctr+S"), true) &&
                  reg.sequenceFor(QStringLiteral("app.save")) == QLatin1String("Ctrl+S"),
              "assignBinding rejects invalid key sequence 'Ctr+S'");

        // A window chord whose first stroke is Ctrl+U makes Ctrl+U unavailable for text underline.
        CHECK(reg.isTextFormatKeyAvailable(Qt::Key_U, Qt::ControlModifier),
              "Ctrl+U available for text underline when unbound");
        CHECK(reg.assignBinding(QStringLiteral("app.clean_2d"), QStringLiteral("Ctrl+U, Ctrl+J"), true),
              "bind app.clean_2d to chord Ctrl+U, Ctrl+J");
        CHECK(!reg.isTextFormatKeyAvailable(Qt::Key_U, Qt::ControlModifier),
              "Ctrl+U not available for underline when it starts a window chord");
        CHECK(reg.assignBinding(QStringLiteral("app.biopolymer"), QStringLiteral("Ctrl+B, Ctrl+P"), true),
              "bind app.biopolymer to chord Ctrl+B, Ctrl+P");
        CHECK(!reg.isTextFormatKeyAvailable(Qt::Key_B, Qt::ControlModifier),
              "Ctrl+B exemption covers only the exact single-stroke biopolymer binding, not a chord");

        CHECK(reg.resetProfile(), "resetProfile clears overrides");
        CHECK(reg.sequenceFor(QStringLiteral("tool.select")) == QLatin1String("S") &&
                  reg.sequenceFor(QStringLiteral("tool.lasso")).isEmpty(),
              "resetProfile restores defaults cleanly");

        CHECK(reg.importKeymapJson(exportPath), "importKeymapJson succeeds");
        CHECK(reg.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String("S"), "imported keymap restored tool.lasso");
    }

    // Failed save rolls back in-memory binding and records error.
    {
        const QString blocker = dir.filePath(QStringLiteral("unwritable_parent"));
        QFile bf(blocker);
        CHECK(bf.open(QIODevice::WriteOnly), "created blocker file");
        bf.write("x"); bf.close();
        ShortcutRegistry badReg(blocker + QStringLiteral("/shortcuts.json"));
        CHECK(!badReg.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral("L"), false),
              "assignBinding returns false on save failure");
        CHECK(badReg.sequenceFor(QStringLiteral("tool.lasso")).isEmpty() && !badReg.lastError().isEmpty(),
              "failed save rolls back binding and records lastError");
    }

    // Reload from disk verifies atomic persistence.
    {
        ShortcutRegistry reloaded(path);
        CHECK(reloaded.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String("S"), "reloaded from disk keeps override");
    }

    // Corrupt file recovery creates .corrupt backup and resets safely.
    {
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly), "write corrupt shortcuts.json");
        f.write("{ not valid json");
        f.close();
        ShortcutRegistry recovered(path);
        CHECK(QFile::exists(path + QStringLiteral(".corrupt")), "corrupt shortcuts backup created");
        CHECK(recovered.activeProfile() == QLatin1String("default"), "corrupt file recovers to default profile");
    }

    // resetKey rollback when saveToDisk fails (unwritable parent file blocks directory creation)
    {
        QTemporaryDir rbTmp;
        const QString blocker = rbTmp.filePath(QStringLiteral("blocker"));
        QFile bf(blocker);
        if (bf.open(QIODevice::WriteOnly)) { bf.write("x"); bf.close(); }
        ShortcutRegistry rb(blocker + QStringLiteral("/shortcuts.json"));
        // Seed an in-memory override by first writing to a writable path then switching? Use import on valid file:
        const QString okPath = rbTmp.filePath(QStringLiteral("ok/shortcuts.json"));
        ShortcutRegistry okReg(okPath);
        CHECK(okReg.assignBinding(QStringLiteral("app.new_doc"), QStringLiteral("Ctrl+Shift+N")),
              "assignBinding persists custom binding for resetKey rollback test");
        const QString dirBlocker = okPath + QStringLiteral(".lockdir");
        QDir().mkpath(dirBlocker);
        QFile::remove(okPath);
        QDir().mkpath(okPath); // turn target file path into a directory so QSaveFile::commit fails
        CHECK(!okReg.resetKey(QStringLiteral("app.new_doc")) &&
                  okReg.sequenceFor(QStringLiteral("app.new_doc")) == QLatin1String("Ctrl+Shift+N"),
              "resetKey rolls back override cleanly when saveToDisk fails");
    }

    // Multi-stroke prefix conflict vs sibling chords vs bare +/- keys
    {
        QTemporaryDir cfTmp;
        ShortcutRegistry cf(cfTmp.filePath(QStringLiteral("prefix/shortcuts.json")));
        // app.command_palette is default Ctrl+K; assigning Ctrl+K, Ctrl+C to app.clean_2d must conflict
        const QVariantMap prefixRes = cf.checkConflict(QStringLiteral("app.clean_2d"), QStringLiteral("Ctrl+K, Ctrl+C"));
        CHECK(prefixRes.value(QStringLiteral("hasConflict")).toBool(),
              "multi-stroke Ctrl+K, Ctrl+C conflicts with single-stroke Ctrl+K");
        CHECK(cf.assignBinding(QStringLiteral("app.command_palette"), QStringLiteral("Ctrl+K, Ctrl+D")),
              "rebind app.command_palette to Ctrl+K, Ctrl+D");
        const QVariantMap siblingRes = cf.checkConflict(QStringLiteral("app.clean_2d"), QStringLiteral("Ctrl+K, Ctrl+C"));
        CHECK(!siblingRes.value(QStringLiteral("hasConflict")).toBool(),
              "sibling multi-stroke chords Ctrl+K, Ctrl+C and Ctrl+K, Ctrl+D do not conflict");
        const QVariantMap plusMinusRes = cf.checkConflict(QStringLiteral("atom.charge_plus"), QStringLiteral("-"));
        CHECK(plusMinusRes.value(QStringLiteral("hasConflict")).toBool() &&
                  plusMinusRes.value(QStringLiteral("conflictId")).toString() == QLatin1String("atom.charge_minus"),
              "bare '-' conflicts only with atom.charge_minus, not via empty QKeySequence match");
        CHECK(!cf.checkConflict(QStringLiteral("atom.charge_plus"), QStringLiteral("+")).value(QStringLiteral("hasConflict")).toBool(),
              "bare '+' does not false-conflict with atom.charge_minus");

        // PR #35 Fix 9: Keypad (Num+) bindings are rejected for canvas actions but allowed for window_app actions.
        CHECK(!cf.assignBinding(QStringLiteral("bond.single"), QStringLiteral("Num+4"), true) &&
                  !cf.lastError().isEmpty(),
              "assignBinding rejects Num+4 keypad binding for canvas hover_bond action");
        const QString numJsonPath = cfTmp.filePath(QStringLiteral("num_canvas.json"));
        {
            const QByteArray payload = "{\"schemaVersion\":1,\"activeProfile\":\"default\",\"profiles\":{\"default\":{\"bond.single\":\"Num+4\"}}}";
            QFile nf(numJsonPath);
            CHECK(nf.open(QIODevice::WriteOnly), "open num_canvas.json fixture");
            CHECK(nf.write(payload) == payload.size(), "write num_canvas.json fixture");
            nf.close();
        }
        CHECK(!cf.importKeymapJson(numJsonPath) && !cf.lastError().isEmpty(),
              "importKeymapJson rejects Num+4 keypad binding for canvas action");
        CHECK(cf.assignBinding(QStringLiteral("app.clean_2d"), QStringLiteral("Ctrl+Num+2"), true),
              "window_app action still accepts Ctrl+Num+2 binding");

        // Keypad alias conflict detection: Num+2 on window_app conflicts with hover_bond "2" (bond.double)
        const QVariantMap numConflict = cf.checkConflict(QStringLiteral("app.clean_2d"), QStringLiteral("Num+2"));
        CHECK(numConflict.value(QStringLiteral("hasConflict")).toBool() &&
                  numConflict.value(QStringLiteral("conflictId")).toString() == QLatin1String("bond.double"),
              "Num+2 on app.clean_2d detects keypad-alias conflict with bond.double ('2')");
        CHECK(!cf.assignBinding(QStringLiteral("app.clean_2d"), QStringLiteral("Num+2"), false),
              "assignBinding rejects Num+2 without reassignOnConflict due to bond.double conflict");

        // Duplicate normalized profile names ("Default" and "default") are rejected on import
        const QString dupProfPath = cfTmp.filePath(QStringLiteral("dup_profiles.json"));
        {
            const QByteArray payload = "{\"schemaVersion\":1,\"activeProfile\":\"default\",\"profiles\":{\"Default\":{\"app.save\":\"F8\"},\"default\":{\"app.open\":\"F9\"}}}";
            QFile df(dupProfPath);
            CHECK(df.open(QIODevice::WriteOnly), "open dup_profiles.json fixture");
            CHECK(df.write(payload) == payload.size(), "write dup_profiles.json fixture");
            df.close();
        }
        CHECK(!cf.importKeymapJson(dupProfPath) &&
                  cf.lastError().contains(QLatin1String("Duplicate profile")),
              "importKeymapJson rejects duplicate normalized profile names ('Default' + 'default')");

        // Unbacked-up corrupt shortcuts.json blocks automatic overwrites while preserving export
        const QString blockedPath = cfTmp.filePath(QStringLiteral("blocked/shortcuts.json"));
        QDir().mkpath(blockedPath + QStringLiteral(".corrupt")); // directory blocks QFile::copy()
        const QByteArray rawCorrupt("{bad-shortcuts-json");
        {
            QFile bf(blockedPath);
            CHECK(bf.open(QIODevice::WriteOnly), "open blocked shortcuts.json fixture");
            CHECK(bf.write(rawCorrupt) == rawCorrupt.size(), "write blocked shortcuts.json fixture");
            bf.close();
        }
        ShortcutRegistry blockedReg(blockedPath);
        CHECK(!blockedReg.lastError().isEmpty(),
              "blocked shortcuts load records backup failure error");
        CHECK(!blockedReg.assignBinding(QStringLiteral("app.clean_2d"), QStringLiteral("Ctrl+Alt+K"), true),
              "assignBinding refuses to overwrite unbacked-up shortcuts.json");
        CHECK(!blockedReg.selectProfile(QStringLiteral("chemdraw")),
              "selectProfile refuses to overwrite unbacked-up shortcuts.json");
        {
            QFile check(blockedPath);
            CHECK(check.open(QIODevice::ReadOnly) && check.readAll() == rawCorrupt,
                  "original unbacked-up shortcuts.json remains untouched byte-for-byte");
        }
        const QString sideExport = cfTmp.filePath(QStringLiteral("blocked_export.json"));
        CHECK(blockedReg.exportKeymapJson(sideExport),
              "explicit exportKeymapJson to a separate path still works while persistence is blocked");

        // Layout-consumed Shift on shifted ASCII symbols normalizes consistently across
        // recording, assignment, conflict checks, and canvas dispatch while preserving Shift+letter.
        CHECK(cf.formatKeyEvent(Qt::Key_At, Qt::ShiftModifier) == QLatin1String("@"),
              "formatKeyEvent normalizes Shift+2 (Key_At + ShiftModifier) to '@'");
        CHECK(cf.formatKeyEvent(Qt::Key_Question, Qt::ShiftModifier) == QLatin1String("?"),
              "formatKeyEvent normalizes Shift+/ (Key_Question + ShiftModifier) to '?'");
        CHECK(cf.formatKeyEvent(Qt::Key_Slash, Qt::ShiftModifier) == QLatin1String("/"),
              "formatKeyEvent normalizes non-US shifted Key_Slash + ShiftModifier to '/'");
        CHECK(cf.formatKeyEvent(Qt::Key_At, Qt::ControlModifier | Qt::ShiftModifier) == QLatin1String("Ctrl+@"),
              "formatKeyEvent normalizes Ctrl+Shift+2 (Key_At) to 'Ctrl+@'");
        CHECK(cf.formatKeyEvent(Qt::Key_S, Qt::ShiftModifier) == QLatin1String("Shift+S"),
              "formatKeyEvent preserves Shift+S on letters");
        CHECK(cf.formatKeyEvent(Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier) == QLatin1String("Ctrl+Shift+S"),
              "formatKeyEvent preserves Ctrl+Shift+S on letters");
        CHECK(cf.formatKeyEvent(Qt::Key_Space, Qt::ShiftModifier) == QLatin1String("Shift+Space"),
              "formatKeyEvent preserves Shift+Space");

        CHECK(cf.assignBinding(QStringLiteral("app.save"), QStringLiteral("Shift+@"), true) &&
                  cf.sequenceFor(QStringLiteral("app.save")) == QLatin1String("@"),
              "assignBinding normalizes 'Shift+@' to '@' for window shortcuts");
        const QVariantMap shiftedConflict = cf.checkConflict(QStringLiteral("app.open"), QStringLiteral("Shift+@"));
        CHECK(shiftedConflict.value(QStringLiteral("hasConflict")).toBool() &&
                  shiftedConflict.value(QStringLiteral("conflictId")).toString() == QLatin1String("app.save"),
              "checkConflict detects 'Shift+@' conflict against normalized '@' binding");
        CHECK(cf.assignBinding(QStringLiteral("app.save"), QStringLiteral("Ctrl+S"), true) &&
                  cf.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral("@"), true),
              "rebind tool.lasso to '@'");
        const QVariantMap canvasAt = cf.resolveCanvasKey(Qt::Key_At, Qt::ShiftModifier, false, false);
        CHECK(canvasAt.value(QStringLiteral("matched")).toBool() &&
                  canvasAt.value(QStringLiteral("id")).toString() == QLatin1String("tool.lasso"),
              "resolveCanvasKey dispatches Shift+2 (Key_At + ShiftModifier) to '@' binding");

        // Modifier-only bindings are rejected for canvas actions in both assignBinding and import,
        // while empty string stays valid for intentional unbinding.
        CHECK(!cf.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral("Shift"), true) &&
                  !cf.lastError().isEmpty(),
              "assignBinding rejects bare 'Shift' modifier-only binding for canvas action");
        CHECK(!cf.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral("Ctrl+Shift"), true) &&
                  !cf.lastError().isEmpty(),
              "assignBinding rejects 'Ctrl+Shift' modifier-only binding for canvas action");
        const QString modImportPath = dir.filePath(QStringLiteral("modifier_only_canvas.json"));
        {
            QFile f(modImportPath);
            f.open(QIODevice::WriteOnly);
            f.write(R"({"schemaVersion":1,"activeProfile":"default","profiles":{"default":{"tool.lasso":"Shift"}}})");
        }
        CHECK(!cf.importKeymapJson(modImportPath) && !cf.lastError().isEmpty(),
              "importKeymapJson rejects modifier-only binding for canvas action");
        CHECK(cf.assignBinding(QStringLiteral("tool.lasso"), QString(), true) &&
                  cf.sequenceFor(QStringLiteral("tool.lasso")).isEmpty(),
              "assignBinding keeps empty string valid for unbinding canvas action");

        // Window actions also reject modifier-only bindings, keep empty string for unbinding,
        // and allow comma key bindings ("," and "Ctrl+,") in both assignBinding and import.
        CHECK(!cf.assignBinding(QStringLiteral("app.save"), QStringLiteral("Shift"), true) &&
                  !cf.lastError().isEmpty(),
              "assignBinding rejects bare 'Shift' modifier-only binding for window action");
        CHECK(!cf.assignBinding(QStringLiteral("app.save"), QStringLiteral("Ctrl+K,"), true) &&
                  !cf.lastError().isEmpty(),
              "assignBinding rejects dangling trailing comma 'Ctrl+K,'");
        const QString modWinImportPath = dir.filePath(QStringLiteral("modifier_only_window.json"));
        {
            QFile f(modWinImportPath);
            f.open(QIODevice::WriteOnly);
            f.write(R"({"schemaVersion":1,"activeProfile":"default","profiles":{"default":{"app.save":"Shift"}}})");
        }
        CHECK(!cf.importKeymapJson(modWinImportPath) && !cf.lastError().isEmpty(),
              "importKeymapJson rejects modifier-only binding for window action");
        CHECK(cf.assignBinding(QStringLiteral("app.save"), QString(), true) &&
                  cf.sequenceFor(QStringLiteral("app.save")).isEmpty(),
              "assignBinding keeps empty string valid for unbinding window action");
        CHECK(cf.assignBinding(QStringLiteral("tool.lasso"), QStringLiteral(","), true) &&
                  cf.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String(","),
              "assignBinding allows single-key comma ',' for canvas action");
        CHECK(cf.assignBinding(QStringLiteral("app.options"), QStringLiteral("Ctrl+,"), true) &&
                  cf.sequenceFor(QStringLiteral("app.options")) == QLatin1String("Ctrl+,"),
              "assignBinding allows 'Ctrl+,' for window action");
        const QString commaImportPath = dir.filePath(QStringLiteral("comma_bindings.json"));
        {
            QFile f(commaImportPath);
            f.open(QIODevice::WriteOnly);
            f.write(R"({"schemaVersion":1,"activeProfile":"default","profiles":{"default":{"tool.lasso":",","app.options":"Ctrl+,"}}})");
        }
        CHECK(cf.importKeymapJson(commaImportPath) &&
                  cf.sequenceFor(QStringLiteral("tool.lasso")) == QLatin1String(",") &&
                  cf.sequenceFor(QStringLiteral("app.options")) == QLatin1String("Ctrl+,"),
              "importKeymapJson accepts ',' and 'Ctrl+,' bindings");
    }
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    testProfilesAndCatalog();
    testHoverPrecedence();
    testConflictsPersistenceAndIO();
    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
