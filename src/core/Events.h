// =============================================================================
//  Events.h — fila de comandos UI -> rede (§5: UI e rede em tasks separadas).
//
//  A task de UI apenas ENFILEIRA comandos; a task de rede os consome e fala
//  com a câmera. Assim a UI nunca bloqueia esperando a câmera.
// =============================================================================
#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace core {

// Comandos que a UI pode pedir à task de rede.
enum class Command : uint8_t {
  NONE = 0,
  CONNECT,        // (re)conectar à câmera
  REC_TOGGLE,     // REC start/stop
  SHUTTER,        // disparo (still)
  AUTOFOCUS,      // AF meio-clique
  DUMP_PROPS,     // M2: SDIO_GET_ALL_EXT_DEV_PROP -> SD
  REFRESH_STATUS, // M4: poll de status
  ISO_UP,         // M5: ISO +1 passo (0xD21E via 0x9207, payload i8)
  ISO_DOWN,       // M5: ISO -1 passo
  SHUTTER_UP,     // M5: shutter +1 passo (0xD20D)
  SHUTTER_DOWN,   // M5: shutter -1 passo
  IRIS_UP,        // M5: íris +1 passo (0x5007, fecha)
  IRIS_DOWN,      // M5: íris -1 passo (abre)
  RE_TOGGLE,      // liga/desliga as emissões de RE na serial ([props]/[E])
  WB_UP,          // WB Kelvin +100 (0xD20F via 0x9205, absoluto)
  WB_DOWN,        // WB Kelvin -100
  LV_TOGGLE,      // M6: liga/desliga Live View (experimental)
  SDIO_VER_TOGGLE,// fallback: alterna handshake SDIO v300<->v200 e reconecta
  VIDEO_SET,      // v3.0: aplica o set pendente do menu Vídeo (AppState::takeSetRequest)
  SDIO_PROBE,     // RE (tecla o): sonda READ-ONLY dos opcodes SDIO inexplorados
                  // (0x9203/04/06/08/0B..) — caça a uma fonte REAL do TC correndo
  ZOOM_IN,        // v3.0: Clear Image Zoom +0.1x (D25C absoluto, clamp no range)
  ZOOM_OUT,       // v3.0: Clear Image Zoom -0.1x
  PLAYBACK_TOGGLE,// v3.5: abre/fecha o browser de fotos/vídeos (PTP padrão, experimental)
  PLAYBACK_NEXT,  // v3.5: próximo objeto da lista
  PLAYBACK_PREV,  // v3.5: objeto anterior da lista
};

class CommandQueue {
public:
  void begin(size_t depth = 8) {
    if (!_q) _q = xQueueCreate(depth, sizeof(Command));
  }

  // Chamado pela UI (não bloqueia).
  bool post(Command c) {
    if (!_q) return false;
    return xQueueSend(_q, &c, 0) == pdTRUE;
  }

  // Chamado pela task de rede; espera até `waitMs` por um comando.
  bool receive(Command& out, uint32_t waitMs) {
    if (!_q) return false;
    return xQueueReceive(_q, &out, pdMS_TO_TICKS(waitMs)) == pdTRUE;
  }

private:
  QueueHandle_t _q = nullptr;
};

} // namespace core
