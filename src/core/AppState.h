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

// Item do menu Vídeo (v3.0): prop + valor atual + as opções VÁLIDAS AGORA
// (enum lido ao vivo do 0x9209 — mode-dependente, nunca hardcodado).
struct VideoItem {
  uint16_t code  = 0;      // prop (D286 fps, D241 formato, D242 rec set, ...)
  uint16_t type  = 0;      // DT_* (p/ encodar o set 0x9205)
  int64_t  current = 0;
  uint8_t  nOpts = 0;
  int64_t  opts[24] = {0}; // maior enum observado: D00E com 19 ângulos
};
static constexpr int kMaxVideoItems = 9;   // 8 props + TC Preset (sintético)

// Opção sintética do item "TC Preset": abre o EDITOR de digitação (hh:mm:ss:ff
// no teclado -> injeta via 0x9205). Tratada na UI, nunca chega ao controller.
// (A ideia anterior de "hora do dia" morreu: a FX30 não tem fonte de hora
// utilizável — 0x5011 derruba a sessão e D1D6 é um timestamp congelado.)
static constexpr int64_t kTcTypeIn = -3;

// Snapshot imutável entregue à UI (cópia sob lock).
struct CameraSnapshot {
  Phase   phase = Phase::BOOT;
  bool    recording = false;
  uint32_t recStartMs = 0;        // millis() do REC start (0 = parado)
  bool    liveView = false;       // M6: rede está desenhando LV na tela
  bool    playback = false;       // v3.5: rede está desenhando o browser de Playback
  String  status;                 // mensagem de erro/estado
  // Identificação (M1/M2)
  String  model = "--";
  String  firmware = "--";
  uint32_t connectionNumber = 0;
  // Status (M4) — "--" até prop confirmada na FX30
  int     battery = -1;           // % do CARDPUTER (-1 = desconhecido)
  int     camBattery = -1;        // % da CÂMERA (D218 [EX] libgphoto2; -1 = ?)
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
  // Menu Vídeo (v3.0) + readouts extras — preenchidos pelo poll sob v300.
  VideoItem video[kMaxVideoItems];
  uint8_t   videoCount = 0;
  uint32_t  recSeconds = 0xFFFFFFFF; // D24A: SEGUNDOS de gravação restantes no
                                     // cartão [CAP 2026-07-14: câmera 2min = 163s]
  uint32_t  zoomPos = 0;           // D25C: posição ×1000 (1000 = 1.0x; 0=?)
  uint32_t  zoomMin = 1000, zoomMax = 1000, zoomStep = 100;  // range ao vivo
  uint16_t  zoomType = 0;          // DT_* do D25C (p/ set)
  int64_t   fpsVal = -1;           // D286 (cru; UI dá o rótulo)
  int64_t   fmtVal = -1;           // D241
  int64_t   lutVal = -1;           // D22C
  uint32_t  tcVal = 0xFFFFFFFF;    // D0D3: TC hh<<24|mm<<16|ss<<8|ff (FFFFFFFF=?)
  // v3.6: TC "correndo" SINTETIZADO (a câmera não expõe o contador, só o
  // preset). base + (millis()-baseMs) quando TC Run = Free Run (tcRunVal==2).
  uint32_t  tcBaseVal = 0xFFFFFFFF;
  uint32_t  tcBaseMs = 0;
  int64_t   tcRunVal = -1;         // D0D6: 1=Rec Run, 2=Free Run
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

  // Cópia consistente para renderização. ATENÇÃO: o snapshot tem ~3KB (menu
  // Vídeo + props) e a cópia vive NA STACK do chamador — não acumule várias
  // por frame (estourou o loopTask de 8KB na v3.5). Para checagens pontuais,
  // use os acessores leves abaixo.
  CameraSnapshot snapshot() {
    lock();
    CameraSnapshot copy = _s;
    unlock();
    return copy;
  }

  // Acessores LEVES (sem copiar o snapshot inteiro) p/ os caminhos quentes.
  bool recordingNow() { lock(); bool r = _s.recording; unlock(); return r; }
  void displayOwner(bool& liveView, bool& playback) {
    lock(); liveView = _s.liveView; playback = _s.playback; unlock();
  }

  // Pedido de set do menu Vídeo (UI -> rede): a UI grava {code,type,valor} e
  // posta Command::VIDEO_SET; a task de rede consome e executa o 0x9205.
  void requestSet(uint16_t code, uint16_t type, int64_t v) {
    lock(); _setCode = code; _setType = type; _setVal = v; unlock();
  }
  bool takeSetRequest(uint16_t& code, uint16_t& type, int64_t& v) {
    lock();
    bool has = _setCode != 0;
    code = _setCode; type = _setType; v = _setVal;
    _setCode = 0;
    unlock();
    return has;
  }

private:
  void lock()   { if (_mtx) xSemaphoreTake(_mtx, portMAX_DELAY); }
  void unlock() { if (_mtx) xSemaphoreGive(_mtx); }

  CameraSnapshot   _s;
  SemaphoreHandle_t _mtx = nullptr;
  uint16_t _setCode = 0, _setType = 0;   // pedido pendente do menu Vídeo
  int64_t  _setVal  = 0;
};

} // namespace core
