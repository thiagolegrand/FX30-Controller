// =============================================================================
//  CameraController.h — cola UI <-> protocolo (roda na TASK DE REDE).
//
//  Responsabilidades:
//    - manter a máquina de estados de conexão (Wi-Fi -> PTP-IP -> sessão),
//    - consumir core::Command da fila e chamar SonyCamera,
//    - publicar o resultado em core::AppState (lido pela UI).
//  A UI NUNCA chama a câmera diretamente — só enfileira comandos (§5).
// =============================================================================
#pragma once
#include <Arduino.h>
#include "core/AppState.h"
#include "core/Events.h"
#include "hal/Display.h"
#include "net/WiFiManager.h"
#include "net/WiFiTransport.h"
#include "net/LiveStream.h"
#include "protocol/ptpip/PtpIp.h"
#include "protocol/sony/SonyCamera.h"
#include "storage/Store.h"

namespace controller {

class CameraController {
public:
  CameraController(core::AppState& state, core::CommandQueue& queue,
                   storage::Store& store)
      : _state(state), _queue(queue), _store(store),
        _link(_factory), _cam(_link) {}

  // Credenciais + identidade do host (GUID estável via MAC recomendado).
  void configure(const String& ssid, const String& pass,
                 const uint8_t guid[16], const char* hostName) {
    _ssid = ssid; _pass = pass;
    memcpy(_guid, guid, 16);
    _hostName = hostName;
  }

  // Liga/desliga o laço de conexão. Enquanto false (ex.: setup de Wi-Fi em
  // curso), a task de rede fica ociosa e NÃO tenta conectar. Trocar as
  // credenciais em modo desligado é seguro (a task não está usando o link).
  void setEnabled(bool on) { _enabled = on; if (!on) _link.close(); }

  // Ponto de entrada da task de rede (loop infinito). Cria com xTaskCreate.
  static void taskEntry(void* self) {
    static_cast<CameraController*>(self)->runLoop();
  }

  // M6 (Live View): EXCEÇÃO à regra "UI desenha, rede não" — em modo LV a task
  // de rede desenha os frames JPEG direto no display, e a UI (que vê s.liveView)
  // PARA de desenhar. Sem sobreposição de acesso -> sem corrida.
  void setDisplay(hal::Display* d) { _disp = d; }

private:
  void runLoop();
  bool connectFlow();
  void handle(core::Command cmd);
  void dumpPropsToSerial();   // RE (M4/M5): blob 0x9209 em hex na serial
  void dumpBlobToSerial(const char* tag, const std::vector<uint8_t>& data);
  void lvTick();              // M6: busca+desenha um frame de Live View
  void refreshStatus();       // M4: lê props 0x9209 -> AppState (ISO/SH/Iris/WB)
  void pbOpen();              // v3.5: abre o Playback (GetObjectHandles) + desenha
  void pbShow();              // v3.5: busca ObjectInfo/Thumb do item atual + desenha
  void pbDraw();              // v3.5: desenha o frame atual do Playback (rede é dona do display, como o LV)

  core::AppState&       _state;
  core::CommandQueue&   _queue;
  storage::Store&       _store;

  net::WiFiManager           _wifi;
  net::WiFiTransportFactory  _factory;
  ptpip::PtpIp               _link;
  sony::SonyCamera           _cam;

  String   _ssid, _pass;
  String   _hostName = "Cardputer-FX30";
  uint8_t  _guid[16] = {0};
  volatile bool _enabled = false;  // laço de conexão ligado? (gate p/ setup)
  uint32_t _lastKeepAliveMs = 0;   // último keep-alive PTP-IP (evita deauth ~30s)
  uint32_t _lastExtInfoMs = 0;     // última emissão do blob 0x9202 (RE)
  bool     _reMode = false;        // emissões de RE na serial (tecla `p`)
  uint16_t _lastWbK = 0;           // último WB Kelvin lido (base p/ WB±100)
  bool     _camRecPrev = false;    // estado REC reportado pela câmera (0xD215)
  bool     _dumpedOnConnect = false; // auto-dump do 0x9209 1x/conexão (RE v300)
  // Relógio da câmera (D1D6, epoch ms) na última leitura + millis() local no
  // momento — fallback do jam sync (fonte primária: PTP DateTime 0x5011).
  uint64_t _lastClockMs = 0;
  uint32_t _lastClockReadMs = 0;
  // v3.6: sob v300 a FX30 NÃO anuncia 5007/D20D/D21E nos controls — o step via
  // 0x9207 devolve OK mas NÃO FAZ NADA (visto no HW: "aceito" e o ISO parado).
  // O ajuste vira "andar no ENUM ao vivo + set absoluto 0x9205" (o mesmo
  // mecanismo provado no ângulo/fps). Enums coletados a cada poll:
  struct StepEnum {
    uint16_t code = 0, type = 0;
    int64_t  cur = 0;
    uint8_t  n = 0;
    int64_t  opts[40];
    bool     got = false;
  };
  StepEnum _seIso, _seShut, _seIris;
  bool stepViaEnum(StepEnum& se, int dir, const char* name);
  // v3.6: base do TC sintetizado (o D0D3 é um registrador PARADO; o TC correndo
  // não é exposto). Rebase: no set exato (VIDEO_SET/editor) e quando o poll vê
  // o D0D3 mudar (±2s). A UI computa base + decorrido quando TC Run = Free Run.
  uint32_t _tcSeen = 0xFFFFFFFF;
  // Zoom (v3.3): alvo LOCAL acumulado — apertos em sequência somam sobre o
  // alvo, não sobre a leitura defasada do poll (que fazia o zoom "ir e voltar").
  uint32_t _zoomTarget = 0;
  uint32_t _lastZoomMs = 0;

  // M6 Live View (experimental)
  hal::Display* _disp = nullptr;   // display p/ desenhar frames em modo LV
  bool     _lvMode = false;        // LV ativo (tecla `g`)
  uint8_t  _lvFails = 0;           // falhas consecutivas -> desiste sozinho
  bool     _lvTriedAltHandle = false;
  uint32_t _lvFrames = 0;          // medição de fps do LV
  uint32_t _lvWindowMs = 0;
  uint32_t _lvFetchMs = 0;         // tempo acumulado de fetch (gargalo?)
  uint32_t _lvDrawMs = 0;          // tempo acumulado de decode+draw
  net::LiveStream _lvStream;       // stream HTTP dedicado (porta 60152)
  bool     _lvStreamOk = false;    // stream aberto e entregando frames
  bool     _lvUseHttp = false;     // LV via HTTP DESLIGADO (instabiliza PTP; RE futura)
  uint32_t _evtC203 = 0;           // contador do flood de PropertyChanged
  uint32_t _evtSummaryMs = 0;

  // Playback (v3.5, experimental): browser READ-ONLY dos objetos do cartão via
  // PTP padrão (GetObjectHandles/Info/Thumb) — ver comentário em Ptp.h.
  ptp::DeviceInfo _deviceInfo;     // GetDeviceInfo completo (p/ checar operationsSupported)
  bool     _pbOpen = false;        // Playback ativo (tecla `i`)
  std::vector<uint32_t> _pbHandles;// objetos encontrados no último GetObjectHandles
  int      _pbIndex = 0;           // item atual em _pbHandles
  String   _pbName;                // nome do arquivo atual (ObjectInfo.filename)
  String   _pbErr;                 // motivo do "sem objetos" p/ mostrar na tela
  uint32_t _pbImgW = 0, _pbImgH = 0;   // dimensões da imagem (ObjectInfo, RE)
  std::vector<uint8_t> _pbThumb;   // miniatura JPEG crua do item atual (best-effort)
  size_t   _pbThumbSoi = 0;        // offset do SOI (0xFFD8) dentro de _pbThumb
  bool     _pbThumbOk = false;     // achou um JPEG válido na miniatura

  // Diff de props: valores do poll anterior. Dimensionado p/ o catálogo v300
  // (a FX30 anuncia 353 props) — o [diff] cobre TODAS, não só as 26 da UI.
  static constexpr int kMaxPrevProps = 384;
  uint32_t _prevPropVal[kMaxPrevProps] = {0};
  uint16_t _prevPropCode[kMaxPrevProps] = {0};
  uint16_t _prevPropCount = 0;
};

} // namespace controller
