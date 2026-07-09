// =============================================================================
//  AppState.h — store de estado compartilhado entre a task de UI e a task de
//  rede/protocolo (§5: concorrência com FreeRTOS; a UI nunca bloqueia).
//
//  Acesso protegido por mutex. Campos sem valor confirmado na FX30 ficam como
//  "--" (política: não inventar). Só strings/estados leves aqui.
// =============================================================================
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace core {

enum class Phase { BOOT, WIFI, CONNECT, READY, ERROR };

// Linha do browser de props (RE no aparelho): código + valor + flag de mudança.
struct PropRow {
  uint16_t code = 0;
  uint32_t value = 0;      // todas as props da FX30 cabem em u32
  bool     changed = false; // mudou desde o poll anterior (destaque na UI)
};
static constexpr int kMaxPropRows = 26;

// Snapshot imutável entregue à UI (cópia sob lock).
struct CameraSnapshot {
  Phase   phase = Phase::BOOT;
  bool    recording = false;
  uint32_t recStartMs = 0;        // millis() do REC start (0 = parado)
  bool    liveView = false;       // M6: rede está desenhando LV na tela
  String  status;                 // mensagem de erro/estado
  // Identificação (M1/M2)
  String  model = "--";
  String  firmware = "--";
  uint32_t connectionNumber = 0;
  // Status (M4) — "--" até prop confirmada na FX30
  int     battery = -1;           // % (-1 = desconhecido)
  String  media = "--";
  String  fps = "--";
  String  iso = "--";
  String  wb = "--";
  String  shutter = "--";
  String  iris = "--";
  String  codec = "--";
  // Browser de props (tecla `m`): todas as ext props do último poll.
  PropRow props[kMaxPropRows];
  uint8_t propCount = 0;
};

class AppState {
public:
  void begin() { if (!_mtx) _mtx = xSemaphoreCreateMutex(); }

  // Atualiza sob lock via callback (mutação atômica).
  template <typename Fn>
  void update(Fn fn) {
    lock();
    fn(_s);
    unlock();
  }

  // Cópia consistente para renderização.
  CameraSnapshot snapshot() {
    lock();
    CameraSnapshot copy = _s;
    unlock();
    return copy;
  }

private:
  void lock()   { if (_mtx) xSemaphoreTake(_mtx, portMAX_DELAY); }
  void unlock() { if (_mtx) xSemaphoreGive(_mtx); }

  CameraSnapshot   _s;
  SemaphoreHandle_t _mtx = nullptr;
};

} // namespace core
