// =============================================================================
//  Menus.h — menus de parâmetros (ISO/WB/FPS/MEDIA/STATUS).
//  STUB do M0/M5: a estrutura existe; as OPÇÕES reais dependem das props
//  confirmadas na FX30 (M2/M5). Nada de valores inventados aqui.
// =============================================================================
#pragma once
#include "hal/Display.h"

namespace ui {

// Placeholder de menu. No M5 cada menu vira uma lista de opções obtidas do
// DevicePropDesc correspondente (enum/range) lido da câmera.
class Menus {
public:
  explicit Menus(hal::Display& disp) : _d(disp) {}

  // Desenha um menu "em construção" — evita prometer o que ainda não existe.
  void drawPlaceholder(const char* title) {
    auto& d = _d.gfx();
    d.fillScreen(hal::color::BG);
    d.setTextColor(hal::color::ACCENT, hal::color::BG);
    d.setCursor(6, 8);  d.print(title);
    d.setTextColor(hal::color::DIM, hal::color::BG);
    d.setCursor(6, 40); d.print("Opcoes vem do DevicePropDesc");
    d.setCursor(6, 54); d.print("da FX30 (M5). Aguardando M2.");
    d.setCursor(6, 80); d.print("` = voltar");
  }

private:
  hal::Display& _d;
};

} // namespace ui
