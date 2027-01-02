// tests/app_preferences_service_phase3_test_part.cpp
// Phase 3 ClipboardMimeBuilder & contracted S-group SVG tests split from app_preferences_service_test.cpp.
#include <cstdio>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QString>
#include "app/AppPreferencesService.h"
#include "app/ClipboardMimeBuilder.h"
#include "app/molecule/DocumentState.h"
#include "app/molecule/DrawingStyle.h"
#include "app/molecule/EditableMolecule.h"

void runAppPreferencesPhase3Tests(int& pass, int& fail) {
    auto check = [&](bool cond, const char* name) {
        if (cond) { ++pass; std::printf("[PASS] %s\n", name); }
        else { ++fail; std::printf("[FAIL] %s\n", name); }
    };

    // 15. ClipboardMimeBuilder multi-format MIME assembly
    {
        EditableMolecule mol(QStringLiteral("CCO"));
        check(mol.isValid(), "ethanol valid for ClipboardMimeBuilder test");
        const QString molfile = mol.toMolfile().value;

        ClipboardMimeBuilder::ClipboardMimeOptions opts;
        opts.docStyle = DrawingStyle::defaults();
        opts.docShowExplicitH = false;
        opts.formats = {true, true, true, true};
        opts.pngDpi = 150;
        opts.pngBackground = QStringLiteral("white");
        opts.cropMarginPt = 6.0;

        auto mimeAll = ClipboardMimeBuilder::buildFragmentMimeData(mol, molfile, QJsonObject(), opts);
        check(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kQtSketchFragmentMime)),
              "clipboard has internal QtSketch fragment MIME");
        check(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kPngMime)) && mimeAll->hasImage(),
              "clipboard has PNG MIME and QImage");
        check(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kSvgMime)),
              "clipboard has SVG MIME");
        check(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kMdlMolfileMime)),
              "clipboard has MDL Molfile MIME");
        check(mimeAll->hasFormat(QLatin1String(ClipboardMimeBuilder::kDaylightSmilesMime)),
              "clipboard has SMILES MIME");
        check(mimeAll->text() == QString::fromUtf8(mimeAll->data(QLatin1String(ClipboardMimeBuilder::kDaylightSmilesMime))),
              "clipboard plain text prefers SMILES when enabled");

        opts.formats = {false, false, true, false};
        auto mimeMol = ClipboardMimeBuilder::buildFragmentMimeData(mol, molfile, QJsonObject(), opts);
        check(mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kQtSketchFragmentMime)) &&
                  !mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kPngMime)) &&
                  !mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kSvgMime)) &&
                  !mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kDaylightSmilesMime)) &&
                  mimeMol->hasFormat(QLatin1String(ClipboardMimeBuilder::kMdlMolfileMime)) &&
                  mimeMol->text() == molfile,
              "clipboard respects per-format toggles and falls back text to molfile");

        opts.formats = {false, false, false, false};
        auto mimeNone = ClipboardMimeBuilder::buildFragmentMimeData(mol, molfile, QJsonObject(), opts);
        check(mimeNone->hasFormat(QLatin1String(ClipboardMimeBuilder::kQtSketchFragmentMime)) &&
                  !mimeNone->hasText(),
              "clipboard omits external text when molfile & smiles off but keeps lossless internal MIME");
    }

    // 16. Contracted COOH superatom cutSelection preserves sgroup display state in SVG export
    {
        DocumentState doc;
        AtomId c = doc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
        AtomId o1 = doc.molecule().addAtom(QStringLiteral("O"), 1.3, 0.75);
        AtomId o2 = doc.molecule().addAtom(QStringLiteral("O"), 1.3, -0.75);
        BondId b1 = doc.molecule().addBond(c, o1, 2);
        BondId b2 = doc.molecule().addBond(c, o2, 1);
        SGroupId sg = doc.molecule().createSuperatomFromAtoms({c, o1, o2});
        check(sg >= 0, "contracted COOH superatom created");
        doc.molecule().setSGroupLabel(sg, QStringLiteral("COOH"));
        doc.molecule().setSGroupExpanded(sg, false);
        doc.addAtomToSelection(c);
        doc.addAtomToSelection(o1);
        doc.addAtomToSelection(o2);
        doc.addBondToSelection(b1);
        doc.addBondToSelection(b2);

        QJsonObject extras;
        const QString cutMol = doc.cutSelection(&extras);
        check(!cutMol.isEmpty() && extras.contains(QStringLiteral("sgroups")),
              "cutSelection serializes sgroups display state into extras");

        EditableMolecule emptyPlaceholder;
        ClipboardMimeBuilder::ClipboardMimeOptions svgOpts;
        svgOpts.docStyle = doc.drawingStyle();
        svgOpts.formats = {false, true, true, false};
        svgOpts.pngDpi = 150;
        svgOpts.cropMarginPt = 6.0;
        auto cutMime = ClipboardMimeBuilder::buildFragmentMimeData(emptyPlaceholder, cutMol, extras, svgOpts);
        const QString svg = QString::fromUtf8(cutMime->data(QLatin1String(ClipboardMimeBuilder::kSvgMime)));
        check(svg.contains(QStringLiteral("COOH")),
              "cutSelection clipboard SVG renders contracted COOH superatom label from extras");
    }
}
