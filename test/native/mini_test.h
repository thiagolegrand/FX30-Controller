// =============================================================================
//  mini_test.h — micro-framework de teste (header-only, sem dependências).
//
//  Justificativa (§5 "sem libs desnecessárias"): evita puxar Unity/GoogleTest.
//  Funciona standalone (Makefile + clang++) E como `test_framework = custom`
//  no PlatformIO env `native`. Contadores globais compartilhados entre TUs via
//  funções inline com static local.
// =============================================================================
#pragma once
#include <cstdio>
#include <cstdint>
#include <string>

namespace minitest {
inline int& checks()   { static int v = 0; return v; }
inline int& failures() { static int v = 0; return v; }
}

// Condição booleana genérica.
#define CHECK(cond)                                                            \
  do {                                                                         \
    ++minitest::checks();                                                      \
    if (!(cond)) {                                                             \
      ++minitest::failures();                                                  \
      std::printf("  [FAIL] %s:%d  CHECK(%s)\n", __FILE__, __LINE__, #cond);   \
    }                                                                          \
  } while (0)

// Igualdade de inteiros (imprime os valores em caso de falha).
#define CHECK_EQ_INT(a, b)                                                     \
  do {                                                                         \
    ++minitest::checks();                                                      \
    long long _a = (long long)(a);                                            \
    long long _b = (long long)(b);                                            \
    if (_a != _b) {                                                            \
      ++minitest::failures();                                                  \
      std::printf("  [FAIL] %s:%d  CHECK_EQ(%s, %s)  got %lld, want %lld\n",   \
                  __FILE__, __LINE__, #a, #b, _a, _b);                         \
    }                                                                          \
  } while (0)

// Igualdade de strings.
#define CHECK_EQ_STR(a, b)                                                     \
  do {                                                                         \
    ++minitest::checks();                                                      \
    std::string _a = (a);                                                      \
    std::string _b = (b);                                                      \
    if (_a != _b) {                                                            \
      ++minitest::failures();                                                  \
      std::printf("  [FAIL] %s:%d  CHECK_EQ_STR(%s, %s)  got \"%s\", want \"%s\"\n", \
                  __FILE__, __LINE__, #a, #b, _a.c_str(), _b.c_str());         \
    }                                                                          \
  } while (0)

#define TEST_GROUP(name) std::printf("[ RUN ] %s\n", name)
