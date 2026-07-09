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
  // Não bloqueia (a UI chama a cada frame). Debounce: o scan da matriz gera
  // múltiplos isChange() por toque físico -> ignora repetição da mesma tecla
  // dentro de 250 ms (sem isso, 1 toque = 2-3 comandos na fila).
  bool poll(char& out) {
    if (!M5Cardputer.Keyboard.isChange()) return false;
    if (!M5Cardputer.Keyboard.isPressed()) return false;
    auto st = M5Cardputer.Keyboard.keysState();
    for (auto c : st.word) {
      uint32_t now = millis();
      if (c == _lastKey && now - _lastMs < 250) return false;
      _lastKey = c;
      _lastMs  = now;
      out = c;
      return true;
    }
    return false;
  }

private:
  char     _lastKey = 0;
  uint32_t _lastMs  = 0;
};

} // namespace hal
