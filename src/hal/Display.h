// =============================================================================
//  Display.h — HAL do LCD 240x135 ST7789 (via M5Cardputer/M5GFX).
//  Só encapsula acesso ao display; o LAYOUT das telas fica em ui/.
// =============================================================================
#pragma once
#include <M5Cardputer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace hal {

// Paleta (RGB565) — usada por ui/.
namespace color {
  constexpr uint16_t BG     = 0x0000;
  constexpr uint16_t TXT    = 0xFFFF;
  constexpr uint16_t DIM    = 0x8410;
  constexpr uint16_t REC    = 0xF800;
  constexpr uint16_t OK     = 0x07E0;
  constexpr uint16_t ACCENT = 0xFD20;
  constexpr uint16_t BAR    = 0x2104;
}

class Display {
public:
  void begin() {
    if (!_mtx) _mtx = xSemaphoreCreateMutex();
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Display.setTextSize(1);
    M5Cardputer.Display.setFont(&fonts::Font0);
  }

  // O display é acessado por DUAS tasks (UI desenha telas; rede desenha o Live
  // View). O M5GFX NÃO é thread-safe: acesso simultâneo trava o barramento SPI
  // (deadlock observado no HW em 2026-07-09: toast + drawJpg ao mesmo tempo).
  // TODO desenho deve estar entre lock()/unlock().
  void lock()   { if (_mtx) xSemaphoreTake(_mtx, portMAX_DELAY); }
  void unlock() { if (_mtx) xSemaphoreGive(_mtx); }

  LGFX_Device& gfx() { return M5Cardputer.Display; }
  int width()  { return M5Cardputer.Display.width(); }
  int height() { return M5Cardputer.Display.height(); }

private:
  SemaphoreHandle_t _mtx = nullptr;
};

} // namespace hal
