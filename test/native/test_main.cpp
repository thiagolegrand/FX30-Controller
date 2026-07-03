// =============================================================================
//  test_main.cpp — runner dos testes native.
//
//  Chama cada grupo de testes e reporta o total. Exit code != 0 se houve
//  qualquer falha (contrato esperado tanto pelo Makefile quanto pelo
//  `pio test -e native` com test_framework=custom).
// =============================================================================
#include "test/native/mini_test.h"

void run_framing_tests();
void run_ptp_parser_tests();
void run_integration_tests();
void run_prop_tests();

int main() {
  std::printf("==== FX30 Controller — native tests ====\n");

  run_framing_tests();
  run_ptp_parser_tests();
  run_integration_tests();
  run_prop_tests();

  int checks = minitest::checks();
  int fails  = minitest::failures();
  std::printf("========================================\n");
  std::printf("%s  %d checks, %d failures\n",
              fails == 0 ? "[ PASS ]" : "[ FAIL ]", checks, fails);
  return fails == 0 ? 0 : 1;
}
