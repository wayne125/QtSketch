// src/app/molecule/ChemicalFormulaCondensedInternal.h
#ifndef CHEMICALFORMULACONDENSEDINTERNAL_H
#define CHEMICALFORMULACONDENSEDINTERNAL_H

#include <QPair>
#include <QString>
#include <QVector>
#include <algorithm>

namespace ChemicalFormulaParser::detail::condensed {

struct CAtom {
    QString sym;
    int charge = 0;
    int explicitH = 0;
    int targetVal = 4;
    int usedOrder = 0;
};

struct CBond {
    int u = -1;
    int v = -1;
    int order = 1;
    bool explicitOrder = false;
};

struct CGraph {
    QVector<CAtom> atoms;
    QVector<CBond> bonds;

    int addAtom(const QString& sym, int targetVal, int explicitH = 0, int charge = 0) {
        atoms.push_back({sym, charge, explicitH, targetVal, explicitH});
        return atoms.size() - 1;
    }

    void addBond(int u, int v, int order = 1, bool explicitOrder = false) {
        if (u < 0 || v < 0 || u >= atoms.size() || v >= atoms.size() || u == v) return;
        bonds.push_back({u, v, order, explicitOrder});
        atoms[u].usedOrder += order;
        atoms[v].usedOrder += order;
    }

    int freeVal(int idx) const {
        if (idx < 0 || idx >= atoms.size()) return 0;
        return atoms[idx].targetVal - atoms[idx].usedOrder;
    }

    int totalFreeVal() const {
        int sum = 0;
        for (int i = 0; i < atoms.size(); ++i) sum += std::max(0, freeVal(i));
        return sum;
    }

    bool anyOverValence() const {
        for (int i = 0; i < atoms.size(); ++i) {
            if (atoms[i].usedOrder > atoms[i].targetVal) return true;
        }
        return false;
    }

    QPair<int, int> mergeSub(const CGraph& sub, int subHead, int subTail) {
        const int off = atoms.size();
        for (const CAtom& a : sub.atoms) atoms.push_back(a);
        for (const CBond& b : sub.bonds) bonds.push_back({b.u + off, b.v + off, b.order, b.explicitOrder});
        return {subHead >= 0 ? subHead + off : -1, subTail >= 0 ? subTail + off : -1};
    }
};

struct SubFrag {
    CGraph graph;
    int head = -1;
    int tail = -1;
    int leadingBondOrder = 0;
    bool valid = false;
};

int readInt(const QString& s, int& pos);
bool matchAt(const QString& s, int pos, const char* lit);
QString readElementSymbol(const QString& s, int& pos);
bool isHalogen(const QString& sym);

SubFrag makeBranchedShorthand(const QString& s, int& pos);
bool tryMatchIdiom(const QString& s, int& pos, SubFrag& out);
int buildIndigoMolFromGraph(const CGraph& g);

} // namespace ChemicalFormulaParser::detail::condensed

#endif // CHEMICALFORMULACONDENSEDINTERNAL_H
