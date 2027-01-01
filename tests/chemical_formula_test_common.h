// tests/chemical_formula_test_common.h
#ifndef CHEMICAL_FORMULA_TEST_COMMON_H
#define CHEMICAL_FORMULA_TEST_COMMON_H

#include <cstdio>
#include <cmath>
#include <QString>
#include "app/molecule/ChemicalFormulaParser.h"
#include "app/molecule/ChemicalFormulaTables.h"
#include "app/molecule/DocumentState.h"
#include "app/molecule/EditableMolecule.h"
#include "app/molecule/TemplateLibrary.h"
#include "indigo.h"

extern int g_pass;
extern int g_fail;

#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

QString docGrossFormula(const DocumentState& doc);
QString docCanonSmiles(const DocumentState& doc);
QString canonOfSmiles(const char* smi);

void test_textFormulaIdentificationAndExpansion(const TemplateLibrary& lib);
void test_pr37ReviewChemistryRegressions(const TemplateLibrary& lib);

#endif // CHEMICAL_FORMULA_TEST_COMMON_H
