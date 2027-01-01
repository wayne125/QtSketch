// src/app/molecule/ExtensionData.h
#ifndef EXTENSIONDATA_H
#define EXTENSIONDATA_H

// Everything the app's document model carries that Indigo's molecule object
// does NOT represent. Mirrors the _struct.* members the JS worker uses today
// (audit list in the sub-project 1 design spec). Value type: snapshots copy
// it wholesale.
//
// ID design (sub-project 2): texts/rxnArrows/rxnPluses/multitailArrows/images
// use the same stable, monotonic, NEVER-reused-counter pattern as AtomId/BondId
// (see EditableMolecule.h) -- an undo-history entry holding a stale id must
// never later alias a different, newer entity after an earlier one is removed.

#include <cstddef>
#include <QString>
#include <QList>
#include <QPair>
#include <QPointF>
#include <QHash>
#include <QByteArray>

using TextId = int;
using RxnArrowId = int;
using RxnPlusId = int;
using MultitailArrowId = int;
using ImageId = int;

struct TextAnnotation {
    double x = 0, y = 0;
    QString content;
    bool bold = false, italic = false;
    bool underline = false;
    QString fontFamily;                      // "" = inherit DrawingStyle::fontFamily
    double fontSize = 0.0;                   // <= 0 = inherit DrawingStyle::fontSize (pt)
    QString color;                           // "" = default theme/black foreground
    QString align = QStringLiteral("left");  // "left" | "center" | "right"
};   // _struct.texts (plain string; Lexical-JSON conversion is serialization's job, sub-project 5)
struct RxnArrow {
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    QString mode = QStringLiteral("filled-triangle");   // buildRenderPrimitives' arr.mode || "filled-triangle"
    QString conditionsAbove, conditionsBelow;           // arr.conditionsText || {above:"", below:""}
    bool hasCurvature = false;
    double curvatureX = 0, curvatureY = 0;              // arr.curvature || null
};   // _struct.rxnArrows
struct RxnPlus       { double x = 0, y = 0; };                            // _struct.rxnPluses
struct MultitailArrow{ QList<double> headAndTails; };                     // _struct.multitailArrows (head x,y then tail x,y pairs)
struct ImageRef      { double x = 0, y = 0, w = 0, h = 0; QByteArray pngData; }; // _struct.images
struct AtomQueryList { QList<int> atomicNumbers; bool notList = false; };  // chem-core.js's atom.atomList sidecar (atom.label becomes the "L#" sentinel); NOT an Indigo concept -- plain molecule handles reject V2000 atom lists (sub-project 1 Test 6 finding)

struct RGroupEntry {   // _struct.rgroups entry (50-reactions.js's _makeRGroupEntry)
    QList<int> fragIds;     // member fragment indices; ordered, manually deduped (mirrors Pile.add())
    QString range;
    bool resth = false;
    int ifthen = 0;
    // Deliberately NO `index` field -- the real entry's `index` is always identical to the
    // `_struct.rgroups` map key it's stored under, pure redundancy, trivially recoverable from
    // the QHash<int, RGroupEntry> key below whenever sub-project 5 (serialization) needs it.
};
struct BracketBox { double minX = 0, minY = 0, maxX = 0, maxY = 0; };   // _struct.brackets entry

enum class StructureAnnotationKind { Name, Properties };
struct StructureAnnotationLink {
    TextId textId = -1;
    StructureAnnotationKind kind = StructureAnnotationKind::Name;
    QList<int> lastAtomIds;
    QPointF placedAt;
};

// Data fields of an SDF record (">  <NAME>" and its value), in the order of the file.
using SdfFields = QList<QPair<QString, QString>>;

// Implicitly shared (copy-on-write) buffers that undo history entries keep alive. A snapshot copies
// ExtensionData by value, so an embedded PNG or a long SDF value is one buffer however many
// snapshots hold it. History accounting counts each distinct buffer once (keyed by its data
// pointer), instead of once per snapshot. Holding the buffers here also keeps the key valid.
struct RetainedPayloads {
    QList<QByteArray> bytes;
    QList<QString> strings;

    bool isEmpty() const { return bytes.isEmpty() && strings.isEmpty(); }
    void append(const RetainedPayloads& other) {
        bytes.append(other.bytes);
        strings.append(other.strings);
    }
    void addBytes(const QByteArray& b) { if (!b.isEmpty()) bytes.append(b); }
    void addString(const QString& s) { if (!s.isEmpty()) strings.append(s); }
};

struct ExtensionData {
    QString name;                          // _struct.name (user-typed label)
    SdfFields sdfFields;                   // of the SDF record this structure was loaded from
    QHash<TextId, TextAnnotation> texts;
    QHash<RxnArrowId, RxnArrow> rxnArrows;
    QHash<RxnPlusId, RxnPlus> rxnPluses;
    QHash<MultitailArrowId, MultitailArrow> multitailArrows;
    QHash<ImageId, ImageRef> images;
    QHash<int, int> stereoFlags;           // fragmentIndex -> ABS/AND/OR flag (_struct.stereoFlags)
    QHash<int, int> atomAAM;               // AtomId -> atom-atom-mapping number
    QHash<int, bool> atomCheckWarnings;    // AtomId -> structure-check warning
    QString stereoFlagsType = QStringLiteral("abs");   // _struct.stereoFlags.type -- document-level,
    int stereoFlagsGroupId = 0;                        // NOT the same concept as the stereoFlags QHash above
    QHash<int, QString> atomCheckWarningTexts;         // AtomId -> real string warning type (see below)
    QHash<int, QString> bondCheckWarningTexts;         // BondId -> real string warning type
    QHash<int, QString> atomStereoCipLabels;   // AtomId -> external CIP-perception cipLabel (R/S/r/s),
                                                // DISTINCT from the live atomCipDescriptor accessor
    QHash<int, int> atomStereoTypes;           // AtomId -> external stereoType (INDIGO_ABS/OR/AND/EITHER)
    QHash<int, int> atomStereoGroups;          // AtomId -> external stereoGroup number
    QHash<int, QString> bondStereoCipLabels;   // BondId -> external CIP-perception cipLabel (E/Z)
    QHash<int, int> bondReactingCenters;       // BondId -> Indigo reacting-center flags
    QHash<int, int> atomRxnRoles;              // AtomId -> explicit reaction component role (0=reactant, 1=product, 2=catalyst)
    QHash<int, AtomQueryList> atomQueryLists;  // AtomId -> query list (keyed directly by the already-stable AtomId, no separate counter needed)
    QHash<int, RGroupEntry> rgroups;       // keyed by R-group NUMBER (e.g. 1 for R1), not a counter
    QList<BracketBox> brackets;            // push/pop-only stack, no id (matches _struct.brackets.push/.pop)

    TextId nextTextId = 1;
    RxnArrowId nextRxnArrowId = 1;
    RxnPlusId nextRxnPlusId = 1;
    MultitailArrowId nextMultitailArrowId = 1;
    ImageId nextImageId = 1;

    // Full estimate, shared payload buffers included (as if nothing were shared).
    size_t estimatedBytes() const {
        size_t total = estimatedUnsharedBytes();
        for (const auto& field : sdfFields) {
            total += static_cast<size_t>(field.first.size() + field.second.size()) * 2;
        }
        for (const auto& img : images) {
            total += static_cast<size_t>(img.pngData.size());
        }
        for (const auto& txt : texts) {
            total += static_cast<size_t>(txt.content.size()) * 2;
        }
        return total;
    }

    // The large implicitly shared payloads: PNG data, SDF field names and values, text content.
    void collectSharedPayloads(RetainedPayloads& out) const {
        for (const auto& field : sdfFields) {
            out.addString(field.first);
            out.addString(field.second);
        }
        for (const auto& img : images) out.addBytes(img.pngData);
        for (const auto& txt : texts) out.addString(txt.content);
    }

    // Estimate without the payloads collectSharedPayloads() reports.
    size_t estimatedUnsharedBytes() const {
        size_t total = sizeof(ExtensionData) + static_cast<size_t>(name.size()) * 2;
        total += static_cast<size_t>(sdfFields.size()) * sizeof(QPair<QString, QString>);
        total += static_cast<size_t>(images.size()) * sizeof(ImageRef);
        for (const auto& txt : texts) {
            total += sizeof(TextAnnotation)
                + static_cast<size_t>(txt.fontFamily.size() + txt.color.size() + txt.align.size()) * 2;
        }
        for (const auto& ar : rxnArrows) {
            total += sizeof(RxnArrow)
                + static_cast<size_t>(ar.mode.size() + ar.conditionsAbove.size() + ar.conditionsBelow.size()) * 2;
        }
        for (const auto& mta : multitailArrows) {
            total += sizeof(MultitailArrow) + static_cast<size_t>(mta.headAndTails.size()) * sizeof(double);
        }
        for (const auto& w : atomCheckWarningTexts) {
            total += 32 + static_cast<size_t>(w.size()) * 2;
        }
        for (const auto& w : bondCheckWarningTexts) {
            total += 32 + static_cast<size_t>(w.size()) * 2;
        }
        for (const auto& c : atomStereoCipLabels) {
            total += 32 + static_cast<size_t>(c.size()) * 2;
        }
        for (const auto& c : bondStereoCipLabels) {
            total += 32 + static_cast<size_t>(c.size()) * 2;
        }
        for (const auto& ql : atomQueryLists) {
            total += sizeof(AtomQueryList) + static_cast<size_t>(ql.atomicNumbers.size()) * sizeof(int);
        }
        for (const auto& rg : rgroups) {
            total += sizeof(RGroupEntry)
                + static_cast<size_t>(rg.fragIds.size()) * sizeof(int)
                + static_cast<size_t>(rg.range.size()) * 2;
        }
        total += static_cast<size_t>(rxnPluses.size() + brackets.size() + atomAAM.size()
                                     + stereoFlags.size() + atomCheckWarnings.size()
                                     + atomStereoTypes.size() + atomStereoGroups.size()
                                     + bondReactingCenters.size() + atomRxnRoles.size()) * 32;
        return total;
    }
};

#endif // EXTENSIONDATA_H
