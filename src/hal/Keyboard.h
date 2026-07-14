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
  // Retorna true e preenche `out` quando há tecla nova (borda) OU quando uma
  // tecla de AJUSTE é segurada (auto-repeat: 450 ms de espera, depois a cada
  // 180 ms — ergonomia p/ subir/descer ISO/shutter sem metralhar o teclado).
  // Detecção por borda (c != _lastKey) também elimina o jitter do scan da
  // matriz (que gerava 2-3 eventos por toque físico).
  bool poll(char& out) {
    uint32_t now = millis();
    if (!M5Cardputer.Keyboard.isPressed()) { _lastKey = 0; return false; }
    auto st = M5Cardputer.Keyboard.keysState();
    char c = 0;
    // Teclas especiais viram sentinelas ('\r' Enter, '\b' Backspace) p/ a UI de
    // digitação (setup de Wi-Fi). Espaço e chars normais vêm de .word.
    if (st.enter)      c = '\r';
    else if (st.del)   c = '\b';
    else if (st.space) c = ' ';
    else { for (auto ch : st.word) { c = ch; break; } }
    if (!c) return false;

    if (c != _lastKey) {                      // borda: tecla nova
      _lastKey = c; _pressMs = now; _lastMs = now;
      out = c;
      return true;
    }
    // Segurada: repete SÓ para teclas de ajuste (nunca REC/AF/still/toggles).
    if (isRepeatable(c) && now - _pressMs > 450 && now - _lastMs > 180) {
      _lastMs = now;
      out = c;
      return true;
    }
    return false;
  }

private:
  static bool isRepeatable(char c) {
    switch (c) {
      case 'b': case 'n':            // ISO ±
      case 'c': case 'v':            // shutter ±
      case 'd': case 'f':            // íris ±
      case 'w': case 'q':            // WB ±
      case '[': case ']':            // zoom ± (segurar = zoom contínuo)
      case 'y': case 't':            // D200 ± (experimento)
        return true;
      default:
        return false;
    }
  }

  char     _lastKey = 0;
  uint32_t _pressMs = 0;
  uint32_t _lastMs  = 0;
};

} // namespace hal
