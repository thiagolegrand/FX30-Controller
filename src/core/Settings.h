// =============================================================================
//  Settings.h — preferências do usuário (persistidas em NVS via storage::Store).
//  Brilho da tela, cor de destaque (tema) e temporizador da tela de descanso.
// =============================================================================
#pragma once
#include <cstdint>

namespace core {

// Presets de cor de destaque (RGB565). Índice guardado no NVS.
struct AccentPreset { const char* name; uint16_t color; };
static const AccentPreset kAccents[] = {
  { "Ambar",  0xFD20 },   // padrão
  { "Verde",  0x07E0 },
  { "Ciano",  0x07FF },
  { "Rosa",   0xF81F },
  { "Branco", 0xFFFF },
};
static constexpr int kAccentCount = int(sizeof(kAccents) / sizeof(kAccents[0]));

// Opções do temporizador da tela de descanso (segundos; 0 = desligado).
static const uint16_t kSleepOptions[] = { 0, 30, 60, 120, 300, 600 };
static constexpr int kSleepCount = int(sizeof(kSleepOptions) / sizeof(kSleepOptions[0]));

struct Settings {
  uint8_t  brightness = 80;    // 10..100 (%)
  uint8_t  accentIdx  = 0;     // índice em kAccents
  uint8_t  sleepIdx   = 3;     // índice em kSleepOptions (120s por padrão)

  uint16_t sleepSec() const { return kSleepOptions[sleepIdx % kSleepCount]; }
  uint16_t accentColor() const { return kAccents[accentIdx % kAccentCount].color; }

  void clampAll() {
    if (brightness < 10) brightness = 10;
    if (brightness > 100) brightness = 100;
    accentIdx %= kAccentCount;
    sleepIdx  %= kSleepCount;
  }
};

} // namespace core
