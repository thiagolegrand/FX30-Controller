// =============================================================================
//  Display.h — HAL do LCD 240x135 ST7789 (via M5Cardputer/M5GFX).
//  Só encapsula acesso ao display; o LAYOUT das telas fica em ui/.
// =============================================================================
#pragma once
#include <M5Cardputer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace hal {

// Paleta (RGB565) — usada por ui/. ACCENT é runtime (tema configurável); os
// demais são fixos. `inline` = uma definição única entre TUs (C++17).
namespace color {
  constexpr uint16_t BG     = 0x0000;
  constexpr uint16_t TXT    = 0xFFFF;
  constexpr uint16_t DIM    = 0x8410;
  constexpr uint16_t REC    = 0xF800;
  constexpr uint16_t OK     = 0x07E0;
  inline    uint16_t ACCENT = 0xFD20;   // cor de destaque (Settings)
  constexpr uint16_t BAR    = 0x2104;
}

class Display {
public:
  void begin() {
    if (!_mtx) _mtx = xSemaphoreCreateMutex();
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Display.setTextSize(1);
    M5Cardputer.Display.setFont(&fonts::Font0);

    // v3.5: sprite off-screen (double buffer) — mata o flicker. Antes, cada
    // repaint fazia fillScreen(BG) DIRETO no painel ST7789 via SPI e só depois
    // desenhava o texto por cima: como a transferência SPI de 240x135 leva uns
    // ms, o preto ficava visível por um instante a cada redraw (visível toda
    // vez que o hash de snapshotSig() mudava — status a cada 2s, cronômetro de
    // REC a cada 1s, troca de tela). Agora TODO desenho (gfx()) vai pro sprite
    // em RAM; present() manda o frame PRONTO pro painel de uma vez só (um burst
    // SPI contínuo), sem nunca expor um frame parcialmente desenhado.
    // Sem PSRAM (ESP32-S3FN8): 240x135x16bpp = ~63KB de RAM interna — cabe
    // folgado (SRAM total 512KB); M5Canvas usa heap normal quando psram=false
    // (default do construtor sem parent).
    _canvas.setColorDepth(16);
    _canvas.createSprite(M5Cardputer.Display.width(), M5Cardputer.Display.height());
    _canvas.setTextSize(1);
    _canvas.setFont(&fonts::Font0);
  }

  // O display é acessado por DUAS tasks (UI desenha telas; rede desenha o Live
  // View e o Playback). Nem o M5GFX real nem o sprite compartilhado são
  // thread-safe: acesso simultâneo corrompe o desenho (deadlock observado no
  // HW em 2026-07-09: toast + drawJpg ao mesmo tempo). TODO desenho (inclusive
  // o present() final) deve estar entre lock()/unlock().
  void lock()   { if (_mtx) xSemaphoreTake(_mtx, portMAX_DELAY); }
  void unlock() { if (_mtx) xSemaphoreGive(_mtx); }

  // Alvo de desenho: o SPRITE em RAM (não o painel direto) — ver begin().
  // Mesma API de desenho do LGFX_Device real (fillRect/print/drawJpg/...):
  // LGFX_Sprite e LGFX_Device compartilham a base comum LGFXBase.
  lgfx::LGFXBase& gfx() { return _canvas; }

  // Envia o frame pronto do sprite pro painel físico, de uma vez (chamar ao
  // fim de CADA desenho — ver main.cpp render()/toast() e CameraController
  // lvTick()/pbDraw() — sempre dentro do lock()/unlock() do chamador).
  void present() { _canvas.pushSprite(&M5Cardputer.Display, 0, 0); }

  int width()  { return _canvas.width(); }
  int height() { return _canvas.height(); }

  // Brilho 0..100 (%) -> 0..255. 0 apaga o backlight (tela de descanso).
  void setBrightnessPct(int pct) {
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    M5Cardputer.Display.setBrightness(uint8_t(pct * 255 / 100));
  }

private:
  SemaphoreHandle_t _mtx = nullptr;
  M5Canvas _canvas;   // sprite 240x135 (double buffer) — ver begin()/present()
};

} // namespace hal
