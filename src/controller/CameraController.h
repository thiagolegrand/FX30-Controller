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
  uint32_t _lastKeepAliveMs = 0;   // último keep-alive PTP-IP (evita deauth ~30s)
  uint32_t _lastExtInfoMs = 0;     // última emissão do blob 0x9202 (RE)
  bool     _reMode = false;        // emissões de RE na serial (tecla `p`)
  uint16_t _lastWbK = 0;           // último WB Kelvin lido (base p/ WB±100)
  bool     _camRecPrev = false;    // estado REC reportado pela câmera (0xD215)

  // M6 Live View (experimental)
  hal::Display* _disp = nullptr;   // display p/ desenhar frames em modo LV
  bool     _lvMode = false;        // LV ativo (tecla `g`)
  uint8_t  _lvFails = 0;           // falhas consecutivas -> desiste sozinho
  bool     _lvTriedAltHandle = false;

  // Browser de props: valores do poll anterior p/ marcar `changed`
  uint32_t _prevPropVal[core::kMaxPropRows] = {0};
  uint16_t _prevPropCode[core::kMaxPropRows] = {0};
  uint8_t  _prevPropCount = 0;
};

} // namespace controller
