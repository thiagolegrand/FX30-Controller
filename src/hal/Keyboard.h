// =============================================================================
//  Keyboard.h — HAL do teclado do Cardputer (matriz 4x14, 56 teclas).
//  Mapeamento de teclas -> comandos conforme o relatório (§7):
//    a=REC  b=ISO  c=WB  d=FPS  e=MENU  f=MEDIA  g=LIVE  h=STATUS  `=retry
//  Só detecta borda de tecla; a tradução p/ Command fica na UI.
// =============================================================================
#pragma once
#include <M5Cardputer.h>

namespace hal {

class Keyboard {
public:
  // Retorna true e preenche `out` se houve uma tecla recém-pressionada.
  // Não bloqueia (a UI chama a cada frame).
  bool poll(char& out) {
    if (!M5Cardputer.Keyboard.isChange()) return false;
    if (!M5Cardputer.Keyboard.isPressed()) return false;
    auto st = M5Cardputer.Keyboard.keysState();
    for (auto c : st.word) { out = c; return true; }
    return false;
  }
};

} // namespace hal
