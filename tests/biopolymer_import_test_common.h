// tests/biopolymer_import_test_common.h
#ifndef BIOPOLYMER_IMPORT_TEST_COMMON_H
#define BIOPOLYMER_IMPORT_TEST_COMMON_H

#include <cstdio>

extern int g_pass;
extern int g_fail;

#define CHECK(cond, msg)                                                                 \
    do {                                                                                 \
        if (cond) {                                                                      \
            ++g_pass;                                                                    \
            std::printf("[PASS] %s\n", (msg));                                           \
        } else {                                                                         \
            ++g_fail;                                                                    \
            std::printf("[FAIL] %s (line %d)\n", (msg), __LINE__);                       \
        }                                                                                \
    } while (0)

void runBiopolymerImportTabTests();

#endif // BIOPOLYMER_IMPORT_TEST_COMMON_H
