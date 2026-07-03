// =============================================================================
//  CameraController.cpp — máquina de estados + laço de comandos (task de rede).
// =============================================================================
#include "controller/CameraController.h"
#include "protocol/ptp/Ptp.h"

namespace controller {

using core::Phase;
using core::Command;

bool CameraController::connectFlow() {
  _state.update([](core::CameraSnapshot& s){ s.phase = Phase::WIFI; s.status = "Wi-Fi..."; });
  if (!_wifi.join(_ssid.c_str(), _pass.c_str())) {
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Falha no Wi-Fi join"; });
    return false;
  }

  _state.update([](core::CameraSnapshot& s){ s.phase = Phase::CONNECT; s.status = "PTP-IP..."; });
  // toString() vive até o fim da expressão -> ponteiro válido durante connect().
  if (!_link.connect(_wifi.cameraIP().toString().c_str(), _guid, _hostName.c_str())) {
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Falha PTP-IP (auth ON?)"; });
    return false;
  }

  if (!_cam.begin()) {
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "OpenSession falhou"; });
    return false;
  }

  // Smoke test: GetDeviceInfo padrão (funciona mesmo sem o 2º handshake).
  ptp::DeviceInfo info = _cam.getDeviceInfo();
  uint32_t conn = _link.connectionNumber();
  _state.update([&](core::CameraSnapshot& s){
    s.phase = Phase::READY;
    s.status = "";
    s.connectionNumber = conn;
    if (info.valid) {
      s.model = String(info.model.c_str());
      s.firmware = String(info.deviceVersion.c_str());
    }
  });
  return true;
}

void CameraController::handle(Command cmd) {
  switch (cmd) {
    case Command::REC_TOGGLE:
      if (_cam.recording()) _cam.recStop(); else _cam.recStart();
      { bool rec = _cam.recording();
        _state.update([&](core::CameraSnapshot& s){ s.recording = rec; }); }
      break;

    case Command::SHUTTER:
      _cam.triggerShutter();
      break;

    case Command::AUTOFOCUS:
      _cam.autofocus(true);
      break;

    case Command::DUMP_PROPS: {
      // M2: baixa todas as props e salva cru no SD para decifrar offline.
      ptpip::OpResult r = _cam.dumpAllProps();
      String path = _store.savePropDump(r.data);
      _state.update([&](core::CameraSnapshot& s){
        s.status = path.length() ? ("props->" + path) : "SD indisponivel";
      });
      break;
    }

    case Command::REFRESH_STATUS:
      // M4: aqui entrará o poll de props de status (ISO/WB/SH/IRIS/FPS/media).
      break;

    case Command::CONNECT:
    case Command::NONE:
    default:
      break;
  }
}

void CameraController::runLoop() {
  for (;;) {
    // (Re)conecta se necessário.
    if (!_link.isConnected()) {
      connectFlow();
      if (!_link.isConnected()) {
        // Espera um comando (ex.: CONNECT via retry) antes de tentar de novo.
        Command c;
        if (_queue.receive(c, 1000) && c == Command::CONNECT) { /* re-tenta */ }
        continue;
      }
    }

    // Conectado: processa comandos; timeout curto p/ detectar queda de link.
    Command cmd;
    if (_queue.receive(cmd, 200)) {
      if (cmd == Command::CONNECT) {
        _link.close();     // força reconexão no próximo laço
        continue;
      }
      handle(cmd);
    }

    if (!_link.isConnected()) {
      _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Conexao perdida"; });
    }
  }
}

} // namespace controller
