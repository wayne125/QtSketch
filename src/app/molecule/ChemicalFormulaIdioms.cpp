// src/app/molecule/ChemicalFormulaIdioms.cpp
#include "ChemicalFormulaCondensedInternal.h"
#include "ElementData.h"
#include "indigo.h"

namespace ChemicalFormulaParser::detail::condensed {

namespace {

SubFrag makePhenylFrag() {
    SubFrag f;
    int c[6];
    for (int i = 0; i < 6; ++i) c[i] = f.graph.addAtom(QStringLiteral("C"), 4, i == 0 ? 0 : 1);
    f.graph.addBond(c[0], c[1], 2, true);
    f.graph.addBond(c[1], c[2], 1, true);
    f.graph.addBond(c[2], c[3], 2, true);
    f.graph.addBond(c[3], c[4], 1, true);
    f.graph.addBond(c[4], c[5], 2, true);
    f.graph.addBond(c[5], c[0], 1, true);
    f.head = c[0];
    f.tail = c[0];
    f.valid = true;
    return f;
}

SubFrag makeSimpleAlkylFrag(int nC) {
    SubFrag f;
    int prev = -1;
    for (int i = 0; i < nC; ++i) {
        const int h = (i == nC - 1) ? 3 : 2;
        const int cur = f.graph.addAtom(QStringLiteral("C"), 4, h);
        if (prev >= 0) f.graph.addBond(prev, cur, 1, true);
        else f.head = cur;
        prev = cur;
    }
    f.tail = f.head;
    f.valid = (f.head >= 0);
    return f;
}

bool matchAlphaShorthand(const QString& s, int pos, const char* lit) {
    const QLatin1StringView view(lit);
    if (!matchAt(s, pos, lit)) return false;
    const int endPos = pos + static_cast<int>(view.size());
    return endPos >= s.size() || !s[endPos].isLower();
}

bool matchFormulaShorthand(const QString& s, int pos, const char* lit) {
    const QLatin1StringView view(lit);
    if (!matchAt(s, pos, lit)) return false;
    const int endPos = pos + static_cast<int>(view.size());
    return endPos >= s.size() || !s[endPos].isDigit();
}

} // namespace

int readInt(const QString& s, int& pos) {
    const int start = pos;
    while (pos < s.size() && s[pos].isDigit()) ++pos;
    if (pos == start) return 1;
    bool ok = false;
    const int val = s.mid(start, pos - start).toInt(&ok);
    return (ok && val >= 1 && val <= 40) ? val : -1;
}

bool matchAt(const QString& s, int pos, const char* lit) {
    const QLatin1StringView view(lit);
    return pos + view.size() <= s.size() && QStringView(s).mid(pos, view.size()) == view;
}

QString readElementSymbol(const QString& s, int& pos) {
    if (pos >= s.size() || !s[pos].isUpper()) return {};
    if (pos + 1 < s.size() && s[pos + 1].isLower()) {
        const QString two = s.mid(pos, 2);
        if (ElementData::infoFor(two)) { pos += 2; return two; }
    }
    const QString one = s.mid(pos, 1);
    if (ElementData::infoFor(one)) { pos += 1; return one; }
    return {};
}

bool isHalogen(const QString& sym) {
    return sym == QLatin1String("F") || sym == QLatin1String("Cl") ||
           sym == QLatin1String("Br") || sym == QLatin1String("I");
}

SubFrag makeBranchedShorthand(const QString& s, int& pos) {
    SubFrag f;
    if (matchFormulaShorthand(s, pos, "C6H5") || matchAlphaShorthand(s, pos, "Ph")) {
        pos += matchFormulaShorthand(s, pos, "C6H5") ? 4 : 2;
        return makePhenylFrag();
    }
    if (matchAlphaShorthand(s, pos, "Bn")) {
        pos += 2;
        SubFrag ph = makePhenylFrag();
        const int ch2 = ph.graph.addAtom(QStringLiteral("C"), 4, 2);
        ph.graph.addBond(ch2, ph.head, 1, true);
        ph.head = ph.tail = ch2;
        return ph;
    }
    if (matchAlphaShorthand(s, pos, "tBu")) {
        pos += 3;
        const int c0 = f.graph.addAtom(QStringLiteral("C"), 4, 0);
        for (int i = 0; i < 3; ++i) f.graph.addBond(c0, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.head = f.tail = c0;
        f.valid = true;
        return f;
    }
    if (matchAlphaShorthand(s, pos, "iBu")) {
        pos += 3;
        const int c0 = f.graph.addAtom(QStringLiteral("C"), 4, 2);
        const int c1 = f.graph.addAtom(QStringLiteral("C"), 4, 1);
        f.graph.addBond(c0, c1, 1, true);
        f.graph.addBond(c1, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.graph.addBond(c1, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.head = f.tail = c0;
        f.valid = true;
        return f;
    }
    if (matchAlphaShorthand(s, pos, "sBu")) {
        pos += 3;
        const int c0 = f.graph.addAtom(QStringLiteral("C"), 4, 1);
        const int c1 = f.graph.addAtom(QStringLiteral("C"), 4, 2);
        f.graph.addBond(c0, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.graph.addBond(c0, c1, 1, true);
        f.graph.addBond(c1, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.head = f.tail = c0;
        f.valid = true;
        return f;
    }
    if (matchAlphaShorthand(s, pos, "iPr")) {
        pos += 3;
        const int c0 = f.graph.addAtom(QStringLiteral("C"), 4, 1);
        for (int i = 0; i < 2; ++i) f.graph.addBond(c0, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.head = f.tail = c0;
        f.valid = true;
        return f;
    }
    if (matchAlphaShorthand(s, pos, "Me")) { pos += 2; return makeSimpleAlkylFrag(1); }
    if (matchAlphaShorthand(s, pos, "Et") || matchFormulaShorthand(s, pos, "C2H5")) {
        pos += matchFormulaShorthand(s, pos, "C2H5") ? 4 : 2;
        return makeSimpleAlkylFrag(2);
    }
    if (matchAlphaShorthand(s, pos, "Pr") || matchFormulaShorthand(s, pos, "C3H7")) {
        pos += matchFormulaShorthand(s, pos, "C3H7") ? 4 : 2;
        return makeSimpleAlkylFrag(3);
    }
    if (matchAlphaShorthand(s, pos, "Bu") || matchFormulaShorthand(s, pos, "C4H9")) {
        pos += matchFormulaShorthand(s, pos, "C4H9") ? 4 : 2;
        return makeSimpleAlkylFrag(4);
    }
    if (matchAlphaShorthand(s, pos, "Ac")) {
        pos += 2;
        const int c0 = f.graph.addAtom(QStringLiteral("C"), 4, 0);
        f.graph.addBond(c0, f.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        f.graph.addBond(c0, f.graph.addAtom(QStringLiteral("C"), 4, 3), 1, true);
        f.head = f.tail = c0;
        f.valid = true;
        return f;
    }
    return f;
}

bool tryMatchIdiom(const QString& s, int& pos, SubFrag& out) {
    if (matchAt(s, pos, "COOH") || matchAt(s, pos, "CO2H") ||
        matchAt(s, pos, "HOOC") || matchAt(s, pos, "HO2C")) {
        pos += 4;
        const int c = out.graph.addAtom(QStringLiteral("C"), 4, 0);
        out.graph.addBond(c, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.graph.addBond(c, out.graph.addAtom(QStringLiteral("O"), 2, 1), 1, true);
        out.head = out.tail = c;
        out.valid = true;
        return true;
    }
    if ((matchAt(s, pos, "COO") || matchAt(s, pos, "CO2")) && pos + 3 < s.size() && s[pos + 3] != QLatin1Char('H')) {
        pos += 3;
        const int c = out.graph.addAtom(QStringLiteral("C"), 4, 0);
        const int o = out.graph.addAtom(QStringLiteral("O"), 2, 0);
        out.graph.addBond(c, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.graph.addBond(c, o, 1, true);
        out.head = c;
        out.tail = o;
        out.valid = true;
        return true;
    }
    if (matchAt(s, pos, "CHO") || matchAt(s, pos, "OHC")) {
        pos += 3;
        const int c = out.graph.addAtom(QStringLiteral("C"), 4, 1);
        out.graph.addBond(c, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.head = out.tail = c;
        out.valid = true;
        return true;
    }
    if (matchAt(s, pos, "SO3H")) {
        pos += 4;
        const int sv = out.graph.addAtom(QStringLiteral("S"), 6, 0);
        out.graph.addBond(sv, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.graph.addBond(sv, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.graph.addBond(sv, out.graph.addAtom(QStringLiteral("O"), 2, 1), 1, true);
        out.head = out.tail = sv;
        out.valid = true;
        return true;
    }
    if (matchAt(s, pos, "SO2")) {
        pos += 3;
        const int sv = out.graph.addAtom(QStringLiteral("S"), 6, 0);
        out.graph.addBond(sv, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.graph.addBond(sv, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.head = out.tail = sv;
        out.valid = true;
        return true;
    }
    if (matchAt(s, pos, "NO2") || matchAt(s, pos, "O2N")) {
        pos += 3;
        const int n = out.graph.addAtom(QStringLiteral("N"), 4, 0, 1);
        out.graph.addBond(n, out.graph.addAtom(QStringLiteral("O"), 2, 0, 0), 2, true);
        out.graph.addBond(n, out.graph.addAtom(QStringLiteral("O"), 1, 0, -1), 1, true);
        out.head = out.tail = n;
        out.valid = true;
        return true;
    }
    if (matchAt(s, pos, "CN") && (pos + 2 == s.size() || s[pos + 2] == QLatin1Char(')'))) {
        pos += 2;
        const int c = out.graph.addAtom(QStringLiteral("C"), 4, 0);
        out.graph.addBond(c, out.graph.addAtom(QStringLiteral("N"), 3, 0), 3, true);
        out.head = out.tail = c;
        out.valid = true;
        return true;
    }
    if (matchAt(s, pos, "CO") && pos + 2 < s.size() &&
        !s[pos + 2].isLower() && !s[pos + 2].isDigit()) {
        pos += 2;
        const int c = out.graph.addAtom(QStringLiteral("C"), 4, 0);
        out.graph.addBond(c, out.graph.addAtom(QStringLiteral("O"), 2, 0), 2, true);
        out.head = out.tail = c;
        out.valid = true;
        return true;
    }
    return false;
}

int buildIndigoMolFromGraph(const CGraph& g) {
    const int mol = indigoCreateMolecule();
    if (mol < 0) return -1;
    QVector<int> handles(g.atoms.size(), -1);
    for (int i = 0; i < g.atoms.size(); ++i) {
        const QByteArray symBytes = g.atoms[i].sym.toLatin1();
        handles[i] = indigoAddAtom(mol, symBytes.constData());
        if (handles[i] < 0) { indigoFree(mol); return -1; }
        if (g.atoms[i].charge != 0) indigoSetCharge(handles[i], g.atoms[i].charge);
    }
    for (const CBond& b : g.bonds) {
        const int bh = indigoAddBond(handles[b.u], handles[b.v], b.order);
        if (bh >= 0) indigoFree(bh);
    }
    for (int h : handles) if (h >= 0) indigoFree(h);
    return mol;
}

} // namespace ChemicalFormulaParser::detail::condensed
