// tests/indigo_service_test_common.h
#ifndef INDIGO_SERVICE_TEST_COMMON_H
#define INDIGO_SERVICE_TEST_COMMON_H

#include <cstdio>
#include <QPair>
#include <QString>

class IndigoService;

extern int g_pass;
extern int g_fail;
extern IndigoService* g_service;
extern unsigned long long g_testSession;

QPair<double, double> bondLengthAndAngle(const QString& molfile);

#define CHECK(cond, name) do { \
    if (cond) { ++g_pass; std::printf("[PASS] %s\n", name); } \
    else { ++g_fail; std::printf("[FAIL] %s (line %d)\n", name, __LINE__); } \
} while (0)

void runTier1IndigoServiceTests();
void runFormulaIndigoServiceTests();

#endif // INDIGO_SERVICE_TEST_COMMON_H
