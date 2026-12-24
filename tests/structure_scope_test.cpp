// tests/structure_scope_test.cpp
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <QSet>
#include "app/molecule/DocumentState.h"
#include "app/molecule/EditableMolecule.h"
#include "app/molecule/SelectionState.h"
#include "app/molecule/StructureScope.h"
#include "app/molecule/TemplateLibrary.h"
#include "indigo.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

static bool near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}

static QList<AtomId> addHexRing(EditableMolecule& mol, double cx, double cy, double r = 1.5, bool aromatic = false) {
    QList<AtomId> ids;
    for (int i = 0; i < 6; ++i) {
        const double ang = i * (M_PI / 3.0);
        ids.append(mol.addAtom(QStringLiteral("C"), cx + r * std::cos(ang), cy + r * std::sin(ang)));
    }
    for (int i = 0; i < 6; ++i) {
        mol.addBond(ids[i], ids[(i + 1) % 6], aromatic ? (i % 2 == 0 ? 2 : 1) : 1);
    }
    return ids;
}

static void test_rawComponentsKeepsSingleAtoms() {
    EditableMolecule mol;
    AtomId c = mol.addAtom(QStringLiteral("C"), 0.0, 0.0);
    AtomId na = mol.addAtom(QStringLiteral("Na"), 10.0, 0.0);
    auto comps = StructureScope::rawComponents(mol);
    CHECK(comps.size() == 2, "rawComponentsKeepsSingleAtoms: 2 components");
    CHECK(comps[0].atomIds == QList<AtomId>({c}) && comps[1].atomIds == QList<AtomId>({na}),
          "rawComponentsKeepsSingleAtoms: order [C, Na]");
    CHECK(near(comps[0].bbox.center().x(), 0.0) && near(comps[1].bbox.center().x(), 10.0),
          "rawComponentsKeepsSingleAtoms: bbox centers");
}

static void test_rawComponentsSkipsHydrogenBond() {
    {
        EditableMolecule mol;
        AtomId a1 = mol.addAtom(QStringLiteral("O"), 0.0, 0.0);
        AtomId a2 = mol.addAtom(QStringLiteral("C"), 1.5, 0.0);
        mol.addBond(a1, a2, 1);
        AtomId b1 = mol.addAtom(QStringLiteral("N"), 4.0, 0.0);
        AtomId b2 = mol.addAtom(QStringLiteral("C"), 5.5, 0.0);
        mol.addBond(b1, b2, 1);
        BondId hb = mol.addBond(a1, b1, 10);
        CHECK(hb >= 0 && mol.bondOrder(hb) == 10, "rawComponentsSkipsHydrogenBond: order-10 bond stored");
        CHECK(StructureScope::rawComponents(mol).size() == 2,
              "rawComponentsSkipsHydrogenBond: order-10 splits into 2 components");
    }
    {
        EditableMolecule mol;
        AtomId m = mol.addAtom(QStringLiteral("Fe"), 0.0, 0.0);
        AtomId l = mol.addAtom(QStringLiteral("N"), 2.0, 0.0);
        BondId db = mol.addBond(m, l, 9);
        CHECK(db >= 0 && mol.bondOrder(db) == 9, "rawComponentsSkipsHydrogenBond: order-9 bond stored");
        CHECK(StructureScope::rawComponents(mol).size() == 1,
              "rawComponentsSkipsHydrogenBond: order-9 stays 1 component");
    }
}

static void test_saltMergeNaCl() {
    EditableMolecule mol;
    AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0);
    mol.setAtomCharge(na, 1);
    AtomId cl = mol.addAtom(QStringLiteral("Cl"), 2.0, 0.0);
    mol.setAtomCharge(cl, -1);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 1, "saltMergeNaCl: 1 structure");
    CHECK(structs[0].atomIds.size() == 2 && structs[0].netCharge == 0, "saltMergeNaCl: both atoms, net charge 0");
    CHECK(near(structs[0].bbox.left(), 0.0) && near(structs[0].bbox.right(), 2.0) && near(structs[0].bbox.width(), 2.0),
          "saltMergeNaCl: explicit bbox spans [0, 2] without QRectF::united bug");
}

static void test_saltMergeSodiumSulfate() {
    EditableMolecule mol;
    AtomId s = mol.addAtom(QStringLiteral("S"), 0.0, 0.0);
    AtomId o1 = mol.addAtom(QStringLiteral("O"), 0.0, 1.5);
    AtomId o2 = mol.addAtom(QStringLiteral("O"), 0.0, -1.5);
    AtomId o3 = mol.addAtom(QStringLiteral("O"), 1.5, 0.0);
    AtomId o4 = mol.addAtom(QStringLiteral("O"), -1.5, 0.0);
    mol.addBond(s, o1, 2);
    mol.addBond(s, o2, 2);
    mol.addBond(s, o3, 1);
    mol.addBond(s, o4, 1);
    mol.setAtomCharge(o3, -1);
    mol.setAtomCharge(o4, -1);
    AtomId na1 = mol.addAtom(QStringLiteral("Na"), 3.0, 0.0);
    AtomId na2 = mol.addAtom(QStringLiteral("Na"), -3.0, 0.0);
    mol.setAtomCharge(na1, 1);
    mol.setAtomCharge(na2, 1);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 1 && structs[0].atomIds.size() == 7 && structs[0].netCharge == 0,
          "saltMergeSodiumSulfate: 1 structure of 7 atoms");
}

static void test_saltMergeMultivalentAl2SO43() {
    // Regression for single-pass greedy deadlock:
    // A1(+3) near S1(-2) d=1.8, S2(-2) d=1.9, S3(-2) d=2.0; A2(+3) near S3 d=2.5 (far from S1, S2).
    EditableMolecule mol;
    AtomId a1 = mol.addAtom(QStringLiteral("Al"), 0.0, 0.0);
    mol.setAtomCharge(a1, 3);
    AtomId s1 = mol.addAtom(QStringLiteral("S"), -1.8, 0.0);
    mol.setAtomCharge(s1, -2);
    AtomId s2 = mol.addAtom(QStringLiteral("S"), 0.0, -1.9);
    mol.setAtomCharge(s2, -2);
    AtomId s3 = mol.addAtom(QStringLiteral("S"), 2.0, 0.0);
    mol.setAtomCharge(s3, -2);
    AtomId a2 = mol.addAtom(QStringLiteral("Al"), 4.5, 0.0);
    mol.setAtomCharge(a2, 3);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 1 && structs[0].atomIds.size() == 5 && structs[0].netCharge == 0,
          "saltMergeMultivalentAl2SO43: fixpoint loop merges all 5 ions");
}

static void test_chargeBalanceStopsAtZero() {
    EditableMolecule mol;
    AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na, 1);
    AtomId cl = mol.addAtom(QStringLiteral("Cl"), 2.0, 0.0); mol.setAtomCharge(cl, -1);
    AtomId k = mol.addAtom(QStringLiteral("K"), 4.0, 0.0); mol.setAtomCharge(k, 1);
    AtomId br = mol.addAtom(QStringLiteral("Br"), 6.0, 0.0); mol.setAtomCharge(br, -1);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 2, "chargeBalanceStopsAtZero: 2 structures");
    CHECK(structs[0].atomIds == QList<AtomId>({na, cl}) && structs[1].atomIds == QList<AtomId>({k, br}),
          "chargeBalanceStopsAtZero: [{Na,Cl},{K,Br}]");
}

static void test_twoNaClStaySeparate() {
    EditableMolecule mol;
    AtomId na1 = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na1, 1);
    AtomId cl1 = mol.addAtom(QStringLiteral("Cl"), 2.0, 0.0); mol.setAtomCharge(cl1, -1);
    AtomId na2 = mol.addAtom(QStringLiteral("Na"), 4.0, 0.0); mol.setAtomCharge(na2, 1);
    AtomId cl2 = mol.addAtom(QStringLiteral("Cl"), 6.0, 0.0); mol.setAtomCharge(cl2, -1);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 2, "twoNaClStaySeparate: 2 structures");
}

static void test_zwitterionNeverMerges() {
    EditableMolecule mol;
    AtomId c = mol.addAtom(QStringLiteral("C"), 0.0, 0.0);
    AtomId n = mol.addAtom(QStringLiteral("N"), 1.5, 0.0); mol.setAtomCharge(n, 1);
    AtomId o1 = mol.addAtom(QStringLiteral("O"), 2.25, 1.3);
    AtomId o2 = mol.addAtom(QStringLiteral("O"), 2.25, -1.3); mol.setAtomCharge(o2, -1);
    mol.addBond(c, n, 1);
    mol.addBond(n, o1, 2);
    mol.addBond(n, o2, 1);
    AtomId na = mol.addAtom(QStringLiteral("Na"), 4.25, -1.3); mol.setAtomCharge(na, 1);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 2, "zwitterionNeverMerges: net-0 dipolar stays separate");
}

static void test_sameSignIonsDoNotMerge() {
    EditableMolecule mol;
    AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na, 1);
    AtomId k = mol.addAtom(QStringLiteral("K"), 2.0, 0.0); mol.setAtomCharge(k, 1);
    CHECK(StructureScope::structures(mol, 1.5).size() == 2, "sameSignIonsDoNotMerge: 2 structures");
}

static void test_counterionBeyondThreshold() {
    {
        EditableMolecule mol;
        AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na, 1);
        AtomId cl = mol.addAtom(QStringLiteral("Cl"), 4.6, 0.0); mol.setAtomCharge(cl, -1);
        CHECK(StructureScope::structures(mol, 1.5).size() == 2, "counterionBeyondThreshold: 4.6 > 4.5 stays 2");
    }
    {
        EditableMolecule mol;
        AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na, 1);
        AtomId cl = mol.addAtom(QStringLiteral("Cl"), 4.4, 0.0); mol.setAtomCharge(cl, -1);
        CHECK(StructureScope::structures(mol, 1.5).size() == 1, "counterionBeyondThreshold: 4.4 <= 4.5 merges");
    }
}

static void test_neutralWaterStaysSeparate() {
    EditableMolecule mol;
    AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na, 1);
    AtomId cl = mol.addAtom(QStringLiteral("Cl"), 2.0, 0.0); mol.setAtomCharge(cl, -1);
    mol.addAtom(QStringLiteral("O"), 1.0, 1.0);
    CHECK(StructureScope::structures(mol, 1.5).size() == 2, "neutralWaterStaysSeparate: 2 structures");
}

static void test_orderingLeftToRightThenTopToBottom() {
    EditableMolecule mol;
    AtomId a = mol.addAtom(QStringLiteral("C"), 5.0, 0.0);
    AtomId b = mol.addAtom(QStringLiteral("C"), 0.0, 3.0);
    AtomId c = mol.addAtom(QStringLiteral("C"), 0.0, 0.0);
    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 3, "ordering: 3 structures");
    CHECK(structs[0].atomIds == QList<AtomId>({c}) &&
          structs[1].atomIds == QList<AtomId>({b}) &&
          structs[2].atomIds == QList<AtomId>({a}),
          "ordering: (0,0), (0,3), (5,0)");
}

static void test_emptyDocument() {
    EditableMolecule mol;
    SelectionState sel;
    bool isSel = true;
    CHECK(StructureScope::structures(mol, 1.5).isEmpty(), "emptyDocument: structures empty");
    CHECK(StructureScope::scopeStructures(mol, sel, 1.5, &isSel).isEmpty() && !isSel,
          "emptyDocument: scopeStructures empty, isSelectionScope false");
}

static void test_scopeExpandsPartialSelection() {
    EditableMolecule mol;
    addHexRing(mol, 0.0, 0.0, 1.5, true);
    QList<AtomId> b2 = addHexRing(mol, 10.0, 0.0, 1.5, true);
    BondId b = mol.findBond(b2[0], b2[1]);
    SelectionState sel;
    sel.bonds.insert(b);
    bool isSel = false;
    auto scope = StructureScope::scopeStructures(mol, sel, 1.5, &isSel);
    CHECK(isSel && scope.size() == 1, "scopeExpandsPartialSelection: 1 selected structure");
    QList<AtomId> expected = b2;
    std::sort(expected.begin(), expected.end());
    CHECK(scope[0].atomIds == expected, "scopeExpandsPartialSelection: exact second benzene");
}

static void test_scopeTextOnlySelectionIsWholeDocument() {
    EditableMolecule mol;
    addHexRing(mol, 0.0, 0.0, 1.5, true);
    addHexRing(mol, 10.0, 0.0, 1.5, true);
    mol.addTextAnnotation(0.0, 5.0, QStringLiteral("note"));
    SelectionState sel;
    bool isSel = true;
    auto scope = StructureScope::scopeStructures(mol, sel, 1.5, &isSel);
    CHECK(!isSel && scope.size() == 2, "scopeTextOnlySelectionIsWholeDocument: whole doc");
}

static void test_scopeIncludesSaltPartner() {
    EditableMolecule mol;
    AtomId na = mol.addAtom(QStringLiteral("Na"), 0.0, 0.0); mol.setAtomCharge(na, 1);
    AtomId cl = mol.addAtom(QStringLiteral("Cl"), 2.0, 0.0); mol.setAtomCharge(cl, -1);
    mol.addAtom(QStringLiteral("C"), 12.0, 0.0);
    SelectionState sel;
    sel.atoms.insert(na);
    bool isSel = false;
    auto scope = StructureScope::scopeStructures(mol, sel, 1.5, &isSel);
    CHECK(isSel && scope.size() == 1, "scopeIncludesSaltPartner: 1 salt structure");
    CHECK(QSet<AtomId>(scope[0].atomIds.begin(), scope[0].atomIds.end()) == QSet<AtomId>({na, cl}),
          "scopeIncludesSaltPartner: includes Cl-");
}

static void test_scopeSelectsContractedSuperatomBySGroupId() {
    TemplateLibrary lib(
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/fg.sdf"),
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/library.sdf"),
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/salts-and-solvents.sdf"));
    DocumentState doc;
    AtomId c0 = doc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
    doc.insertFunctionalGroup(lib, QStringLiteral("Boc"), 1.5, 0.0, c0, /*fullStructure=*/false);
    // Add a second unrelated benzene far away
    QList<AtomId> b2 = addHexRing(doc.molecule(), 20.0, 0.0, 1.5, true);

    const QList<SGroupId> sgs = doc.molecule().sgroupIds();
    CHECK(sgs.size() == 1 && !doc.molecule().sgroupExpanded(sgs[0]),
          "scopeSelectsContractedSuperatomBySGroupId: contracted Boc S-group exists");
    SelectionState sel;
    sel.atoms.insert(sgs[0]); // synthetic SGroupId directly in SelectionState::atoms
    bool isSel = false;
    auto scope = StructureScope::scopeStructures(doc.molecule(), sel, 1.5, &isSel);
    CHECK(isSel && scope.size() == 1, "scopeSelectsContractedSuperatomBySGroupId: scoped to Boc molecule");
    QSet<AtomId> scopeSet(scope[0].atomIds.begin(), scope[0].atomIds.end());
    CHECK(scopeSet.contains(c0) && !scopeSet.contains(b2[0]),
          "scopeSelectsContractedSuperatomBySGroupId: contains attach atom, excludes second benzene");

    // Verify visible bbox collapses hidden member coords to pill anchor position.
    AtomId attach = -1;
    doc.molecule().superatomAttachAtom(sgs[0], attach);
    double ax = 0.0, ay = 0.0;
    doc.molecule().atomPos(attach, ax, ay);
    QRectF rawBox = StructureScope::rawAtomBBox(doc.molecule(), scope[0].atomIds);
    CHECK(scope[0].bbox.width() < rawBox.width() || scope[0].bbox.height() < rawBox.height(),
          "scopeSelectsContractedSuperatomBySGroupId: visible bbox smaller than expanded raw bbox");
    CHECK(ax >= scope[0].bbox.left() - 1e-9 && ax <= scope[0].bbox.right() + 1e-9 &&
          ay >= scope[0].bbox.top() - 1e-9 && ay <= scope[0].bbox.bottom() + 1e-9,
          "scopeSelectsContractedSuperatomBySGroupId: visible bbox contains pill anchor");
}

static void test_structureMolfileRemapsAndMaps() {
    EditableMolecule mol;
    // Ethanol 1 at x=0
    AtomId a0 = mol.addAtom(QStringLiteral("C"), 0.0, 0.0);
    AtomId a1 = mol.addAtom(QStringLiteral("C"), 1.5, 0.0);
    AtomId a2 = mol.addAtom(QStringLiteral("O"), 3.0, 0.0);
    mol.addBond(a0, a1, 1);
    mol.addBond(a1, a2, 1);
    // Ethanol 2 at x=10
    AtomId b0 = mol.addAtom(QStringLiteral("C"), 10.0, 0.0);
    AtomId b1 = mol.addAtom(QStringLiteral("C"), 11.5, 0.0);
    AtomId b2 = mol.addAtom(QStringLiteral("O"), 13.0, 0.0);
    BondId bb0 = mol.addBond(b0, b1, 1);
    BondId bb1 = mol.addBond(b1, b2, 1);

    QList<AtomId> atomOrder = {999};
    QList<BondId> bondOrder = {888};
    StringResult res = StructureScope::structureMolfile(mol, {b0, b1, b2}, false, &atomOrder, &bondOrder);
    CHECK(res.success, "structureMolfileRemapsAndMaps: succeeded");
    EditableMolecule reloaded(res.value);
    CHECK(reloaded.atomCount() == 3 && reloaded.bondCount() == 2,
          "structureMolfileRemapsAndMaps: reloaded 3 atoms, 2 bonds");
    CHECK(atomOrder.size() == 3 &&
          QSet<AtomId>(atomOrder.begin(), atomOrder.end()) == QSet<AtomId>({b0, b1, b2}),
          "structureMolfileRemapsAndMaps: atomOrder cleared and matches requested atoms");
    CHECK(bondOrder.size() == 2 &&
          QSet<BondId>(bondOrder.begin(), bondOrder.end()) == QSet<BondId>({bb0, bb1}),
          "structureMolfileRemapsAndMaps: bondOrder cleared and matches requested bonds");
}

static void test_structureMolfilePreservesAtomData() {
    EditableMolecule mol;
    AtomId c = mol.addAtom(QStringLiteral("C"), 0.0, 0.0);
    AtomId n = mol.addAtom(QStringLiteral("N"), 1.5, 0.0);
    AtomId o = mol.addAtom(QStringLiteral("O"), -1.0, 1.0);
    AtomId f = mol.addAtom(QStringLiteral("F"), -1.0, -1.0);
    mol.setAtomIsotope(c, 13);
    mol.setAtomCharge(n, 1);
    mol.setAtomRadical(o, INDIGO_DOUBLET);
    BondId b1 = mol.addBond(c, n, 1);
    mol.addBond(c, o, 1);
    mol.addBond(c, f, 1);
    CHECK(mol.setBondStereo(b1, EditableMolecule::Direction::Up),
          "structureMolfilePreservesAtomData: setBondStereo(Up) succeeds");

    QList<AtomId> atomOrder;
    QList<BondId> bondOrder;
    StringResult res = StructureScope::structureMolfile(mol, {c, n, o, f}, false, &atomOrder, &bondOrder);
    CHECK(res.success, "structureMolfilePreservesAtomData: succeeded");
    EditableMolecule reloaded(res.value);
    QList<AtomId> rAtoms = reloaded.atomIdsInIndigoOrder();
    QList<BondId> rBonds = reloaded.bondIdsInIndigoOrder();
    int ci = atomOrder.indexOf(c), ni = atomOrder.indexOf(n), oi = atomOrder.indexOf(o);
    int b1i = bondOrder.indexOf(b1);
    CHECK(ci >= 0 && reloaded.atomIsotope(rAtoms[ci]) == 13, "preserves isotope 13C");
    CHECK(ni >= 0 && reloaded.atomCharge(rAtoms[ni]) == 1, "preserves charge +1");
    CHECK(oi >= 0 && reloaded.atomRadical(rAtoms[oi]) == INDIGO_DOUBLET, "preserves radical");
    CHECK(b1i >= 0 && reloaded.bondStereoDirectionEnum(rBonds[b1i]) == EditableMolecule::Direction::Up,
          "preserves up-wedge stereo");
}

static void test_saltMergeCollinearDianionAndTwoCations() {
    EditableMolecule mol;
    AtomId s = mol.addAtom(QStringLiteral("S"), 0.0, 0.0);
    AtomId na1 = mol.addAtom(QStringLiteral("Na"), 2.0, 0.0);
    AtomId na2 = mol.addAtom(QStringLiteral("Na"), 4.0, 0.0);
    mol.setAtomCharge(s, -2);
    mol.setAtomCharge(na1, 1);
    mol.setAtomCharge(na2, 1);

    auto structs = StructureScope::structures(mol, 1.0);
    CHECK(structs.size() == 1, "saltMergeCollinearDianionAndTwoCations: merged into 1 structure");
    CHECK(structs[0].atomIds.size() == 3, "saltMergeCollinearDianionAndTwoCations: contains all 3 ions");
    CHECK(structs[0].netCharge == 0, "saltMergeCollinearDianionAndTwoCations: net charge is 0");
}

static void test_orderingStrictWeakOrderingNearTie() {
    EditableMolecule mol;
    AtomId a = mol.addAtom(QStringLiteral("C"), 0.0, 2.0);
    AtomId b = mol.addAtom(QStringLiteral("N"), 7.5e-7, 1.0);
    AtomId c = mol.addAtom(QStringLiteral("O"), 1.5e-6, 0.0);

    auto structs = StructureScope::structures(mol, 1.5);
    CHECK(structs.size() == 3, "orderingStrictWeakOrderingNearTie: 3 structures");
    // Quantized at 1e6: a -> (0, 2e6), b -> (1, 1e6), c -> (2, 0).
    CHECK(structs[0].atomIds == QList<AtomId>({a}) &&
          structs[1].atomIds == QList<AtomId>({b}) &&
          structs[2].atomIds == QList<AtomId>({c}),
          "orderingStrictWeakOrderingNearTie: deterministic transitive order");
}

static void test_structureMolfileKeepsSuperatom() {
    TemplateLibrary lib(
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/fg.sdf"),
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/library.sdf"),
        QStringLiteral(SKETCH_SOURCE_DIR "/templates/salts-and-solvents.sdf"));
    DocumentState doc;
    AtomId c0 = doc.molecule().addAtom(QStringLiteral("C"), 0.0, 0.0);
    doc.insertFunctionalGroup(lib, QStringLiteral("Ac"), 1.5, 0.0, c0, /*fullStructure=*/false);
    auto structs = StructureScope::structures(doc.molecule(), 1.5);
    CHECK(structs.size() == 1, "structureMolfileKeepsSuperatom: 1 structure");
    QList<AtomId> atomOrder;
    StringResult res = StructureScope::structureMolfile(doc.molecule(), structs[0].atomIds, false, &atomOrder);
    CHECK(res.success && res.value.contains(QStringLiteral("SUP")),
          "structureMolfileKeepsSuperatom: molfile contains SUP");
    EditableMolecule reloaded(res.value);
    CHECK(reloaded.sgroupIds().size() == 1, "structureMolfileKeepsSuperatom: reloaded with 1 S-group");
}

static void test_movableCleanAtomsRingRule() {
    EditableMolecule mol;
    QList<AtomId> ring = addHexRing(mol, 0.0, 0.0, 1.5, false);
    AtomId me = mol.addAtom(QStringLiteral("C"), 3.0, 0.0);
    mol.addBond(ring[0], me, 1);

    // Select 5 of 6 ring atoms + methyl -> ring atoms fixed, only methyl movable
    SelectionState sel1;
    for (int i = 0; i < 5; ++i) sel1.atoms.insert(ring[i]);
    sel1.atoms.insert(me);
    auto m1 = StructureScope::movableCleanAtoms(mol, sel1);
    CHECK(m1 == QSet<AtomId>({me}), "movableCleanAtomsRingRule: partial ring stays fixed");

    // Select all 6 ring atoms + methyl -> all 7 movable
    SelectionState sel2 = sel1;
    sel2.atoms.insert(ring[5]);
    auto m2 = StructureScope::movableCleanAtoms(mol, sel2);
    CHECK(m2.size() == 7, "movableCleanAtomsRingRule: full ring + methyl all movable");
}

static void test_movableCleanAtomsFusedBridgehead() {
    EditableMolecule mol;
    // Naphthalene: ring1 (0..5), ring2 shares (0, 5) + (6..9)
    QList<AtomId> r1 = addHexRing(mol, 0.0, 0.0, 1.5, true);
    AtomId a6 = mol.addAtom(QStringLiteral("C"), 3.0, 1.5);
    AtomId a7 = mol.addAtom(QStringLiteral("C"), 4.5, 0.75);
    AtomId a8 = mol.addAtom(QStringLiteral("C"), 4.5, -0.75);
    AtomId a9 = mol.addAtom(QStringLiteral("C"), 3.0, -1.5);
    // Bridgeheads: r1[5] and r1[0] (bond already exists between r1[5] and r1[0])
    mol.addBond(r1[0], a6, 1);
    mol.addBond(a6, a7, 2);
    mol.addBond(a7, a8, 1);
    mol.addBond(a8, a9, 2);
    mol.addBond(a9, r1[5], 1);

    SelectionState sel;
    for (AtomId id : r1) sel.atoms.insert(id);
    auto movable = StructureScope::movableCleanAtoms(mol, sel);
    QSet<AtomId> expected({r1[1], r1[2], r1[3], r1[4]});
    CHECK(movable == expected, "movableCleanAtomsFusedBridgehead: bridgeheads stay fixed");
}

static void test_movableCleanAtomsAlternatingBondsStayFixed() {
    EditableMolecule mol;
    QList<AtomId> ring = addHexRing(mol, 0.0, 0.0, 1.5, false);
    QList<BondId> ringBonds = mol.bondIds();
    CHECK(ringBonds.size() == 6, "movableCleanAtomsAlternatingBondsStayFixed: 6 ring bonds");

    SelectionState sel;
    for (int i = 0; i < 6; i += 2) {
        BondId chosen = -1;
        for (BondId bid : ringBonds) {
            AtomId a = -1, b = -1;
            if (mol.bondEndpoints(bid, a, b) &&
                ((a == ring[i] && b == ring[(i + 1) % 6]) ||
                 (b == ring[i] && a == ring[(i + 1) % 6]))) {
                chosen = bid;
                break;
            }
        }
        CHECK(chosen >= 0, "movableCleanAtomsAlternatingBondsStayFixed: found alternating bond");
        sel.bonds.insert(chosen);
    }
    auto movable = StructureScope::movableCleanAtoms(mol, sel);
    CHECK(movable.isEmpty(), "movableCleanAtomsAlternatingBondsStayFixed: ring stays fixed");
}

int main() {
    unsigned long long session = indigoAllocSessionId();
    indigoSetSessionId(session);

    test_rawComponentsKeepsSingleAtoms();
    test_rawComponentsSkipsHydrogenBond();
    test_saltMergeNaCl();
    test_saltMergeSodiumSulfate();
    test_saltMergeMultivalentAl2SO43();
    test_chargeBalanceStopsAtZero();
    test_twoNaClStaySeparate();
    test_zwitterionNeverMerges();
    test_sameSignIonsDoNotMerge();
    test_counterionBeyondThreshold();
    test_neutralWaterStaysSeparate();
    test_orderingLeftToRightThenTopToBottom();
    test_emptyDocument();
    test_scopeExpandsPartialSelection();
    test_scopeTextOnlySelectionIsWholeDocument();
    test_scopeIncludesSaltPartner();
    test_scopeSelectsContractedSuperatomBySGroupId();
    test_structureMolfileRemapsAndMaps();
    test_saltMergeCollinearDianionAndTwoCations();
    test_orderingStrictWeakOrderingNearTie();
    test_structureMolfilePreservesAtomData();
    test_structureMolfileKeepsSuperatom();
    test_movableCleanAtomsRingRule();
    test_movableCleanAtomsFusedBridgehead();
    test_movableCleanAtomsAlternatingBondsStayFixed();

    indigoReleaseSessionId(session);
    std::printf("Summary: %d passed, %d failed.\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
