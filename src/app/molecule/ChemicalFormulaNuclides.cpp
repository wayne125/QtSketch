// src/app/molecule/ChemicalFormulaNuclides.cpp
#include "ChemicalFormulaTables.h"
#include "indigo.h"

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace ChemicalFormulaParser::detail {

namespace {

struct NuclideMassEntry {
    int z;
    int a;
    double mass;
};

// Sorted by (z, a). Exact atomic masses in Da (AME2020 / IUPAC) for common,
// NMR-active, radiopharmaceutical, lanthanide/actinide, and superheavy nuclides.
constexpr NuclideMassEntry kExactNuclideMasses[] = {
    {1, 1, 1.0078250322}, {1, 2, 2.0141017781}, {1, 3, 3.0160492813},
    {2, 3, 3.0160293220}, {2, 4, 4.0026032541},
    {3, 6, 6.0151228874}, {3, 7, 7.016003437},
    {5, 10, 10.012936862}, {5, 11, 11.009305167},
    {6, 11, 11.01143260}, {6, 12, 12.0000000000}, {6, 13, 13.0033548351}, {6, 14, 14.003241988},
    {7, 13, 13.00573861}, {7, 14, 14.0030740044}, {7, 15, 15.0001088989},
    {8, 15, 15.0030656}, {8, 16, 15.9949146196}, {8, 17, 16.9991317565}, {8, 18, 17.9991596129},
    {9, 18, 18.0009373}, {9, 19, 18.9984031627},
    {11, 22, 21.9944374}, {11, 23, 22.9897692820},
    {12, 24, 23.985041697}, {12, 25, 24.985836976}, {12, 26, 25.982592968},
    {13, 27, 26.98153841},
    {14, 28, 27.9769265346}, {14, 29, 28.9764946653}, {14, 30, 29.973770136},
    {15, 31, 30.9737619984}, {15, 32, 31.973907274}, {15, 33, 32.9717257},
    {16, 32, 31.9720711744}, {16, 33, 32.971458910}, {16, 34, 33.96786701},
    {16, 35, 34.96903232}, {16, 36, 35.96708071},
    {17, 35, 34.968852682}, {17, 37, 36.965902602},
    {19, 39, 38.9637064864}, {19, 40, 39.96399817}, {19, 41, 40.961825258},
    {20, 40, 39.962590863}, {20, 44, 43.9554815},
    {23, 51, 50.9439570}, {25, 55, 54.9380439},
    {26, 54, 53.9396082}, {26, 56, 55.9349363}, {26, 57, 56.9353928}, {26, 58, 57.9332744},
    {27, 59, 58.9331943}, {27, 60, 59.9338163},
    {28, 58, 57.9353424}, {28, 60, 59.9307858},
    {29, 63, 62.9295977}, {29, 64, 63.9297643}, {29, 65, 64.9277895},
    {30, 64, 63.9291420}, {31, 68, 67.9279801},
    {33, 75, 74.9215946}, {34, 77, 76.9199136},
    {35, 79, 78.9183376}, {35, 81, 80.9162897},
    {39, 89, 88.9058382}, {39, 90, 89.907142},
    {43, 99, 98.906250}, {45, 103, 102.9054980},
    {46, 106, 105.9034804}, {47, 107, 106.9050916}, {47, 109, 108.9047553},
    {48, 113, 112.9044081},
    {50, 117, 116.9029517}, {50, 119, 118.9033078},
    {53, 123, 122.905589}, {53, 125, 124.9046302}, {53, 127, 126.9044719}, {53, 131, 130.9061264},
    {54, 129, 128.9047809}, {55, 133, 132.9054520}, {55, 137, 136.9070895},
    {59, 141, 140.9076576}, {71, 177, 176.9437636},
    {78, 195, 194.9647917}, {79, 197, 196.9665687}, {80, 199, 198.9682806},
    {81, 205, 204.9744278}, {82, 207, 206.9758967}, {83, 209, 208.9803991},
    {89, 225, 225.023230}, {89, 227, 227.0277523},
    {90, 232, 232.0380558}, {92, 235, 235.0439282}, {92, 238, 238.0507884},
    {117, 294, 294.21046},
};

bool lookupStaticNuclide(int z, int a, double& outMass) {
    const auto* begin = std::begin(kExactNuclideMasses);
    const auto* end = std::end(kExactNuclideMasses);
    const auto* it = std::lower_bound(begin, end, NuclideMassEntry{z, a, 0.0},
        [](const NuclideMassEntry& lhs, const NuclideMassEntry& rhs) {
            return lhs.z != rhs.z ? lhs.z < rhs.z : lhs.a < rhs.a;
        });
    if (it != end && it->z == z && it->a == a) {
        outMass = it->mass;
        return true;
    }
    return false;
}

bool queryIndigoNuclideMass(int z, const QString& symbol, int a, double& outMass) {
    ScratchIndigoSession sess;
    const QByteArray smi = QStringLiteral("[%1%2]").arg(a).arg(symbol).toLatin1();
    const int mol = indigoLoadMoleculeFromString(smi.constData());
    if (mol < 0) return false;
    const double m = indigoMonoisotopicMass(mol);
    indigoFree(mol);
    if (!(m > 0.5) || !std::isfinite(m)) return false;
    const double diff = std::abs(m - static_cast<double>(a));
    if (diff >= 1.5) return false;
    // Only C-12 has an exact integer atomic mass; an exact integer return for any other
    // nuclide indicates Indigo had no tabulated nuclide mass and fell back to massNumber.
    if (diff < 1e-6 && !(z == 6 && a == 12)) return false;
    outMass = m;
    return true;
}

} // namespace

double exactNuclideMass(int atomicNumber, const QString& symbol, int massNumber, bool* outValid) {
    if (outValid) *outValid = false;
    if (atomicNumber < 1 || atomicNumber > 118 || symbol.isEmpty()) return 0.0;
    if (massNumber < atomicNumber || massNumber > 310) return 0.0;
    if (atomicNumber == 1 && massNumber > 3) return 0.0;
    if (atomicNumber > 1 && massNumber > 3 * atomicNumber + 12) return 0.0;

    double mass = 0.0;
    if (lookupStaticNuclide(atomicNumber, massNumber, mass)) {
        if (outValid) *outValid = true;
        return mass;
    }

    const int key = (atomicNumber << 10) | massNumber;
    static QMutex s_mutex;
    static QHash<int, double> s_cache;
    {
        QMutexLocker lock(&s_mutex);
        const auto it = s_cache.constFind(key);
        if (it != s_cache.constEnd()) {
            const double cached = it.value();
            if (cached > 0.0) {
                if (outValid) *outValid = true;
                return cached;
            }
            return 0.0;
        }
    }

    const bool ok = queryIndigoNuclideMass(atomicNumber, symbol, massNumber, mass);
    {
        QMutexLocker lock(&s_mutex);
        if (s_cache.size() >= 1024) s_cache.clear();
        s_cache.insert(key, ok ? mass : -1.0);
    }
    if (ok && outValid) *outValid = true;
    return ok ? mass : 0.0;
}

} // namespace ChemicalFormulaParser::detail
