// =============================================================================
//  CameraController.cpp — máquina de estados + laço de comandos (task de rede).
//
//  DIAGNÓSTICO (v1.2): todo o caminho de conexão loga no Serial (prefixo [net]).
//  Abra o monitor serial a 115200 e tente conectar — cada linha diz o estágio e,
//  em falha, o motivo exato via PtpIp::lastError() (ex.: "cmd:socket",
//  "cmd:init-ack-timeout"). É o artefato para depurar problemas de conectividade.
// =============================================================================
#include "controller/CameraController.h"
#include "protocol/ptp/Ptp.h"
#include <string.h>

namespace controller {

using core::Phase;
using core::Command;

bool CameraController::connectFlow() {
  // ---- 1) Wi-Fi (câmera = AP Wi-Fi Direct) ---------------------------------
  _state.update([](core::CameraSnapshot& s){ s.phase = Phase::WIFI; s.status = "Wi-Fi..."; });
  Serial.printf("[net] Wi-Fi join SSID='%s' ...\n", _ssid.c_str());
  if (!_wifi.join(_ssid.c_str(), _pass.c_str())) {
    Serial.println("[net] FALHA Wi-Fi: SSID/senha errados, ou câmera não está em PC Remote/Wi-Fi Direct.");
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Falha no Wi-Fi join"; });
    return false;
  }
  IPAddress local = _wifi.localIP();
  IPAddress cam   = _wifi.cameraIP();   // no Wi-Fi Direct, gateway = câmera
  Serial.printf("[net] Wi-Fi OK  rssi=%d dBm  local=%s  camera(gw)=%s\n",
                _wifi.rssi(), local.toString().c_str(), cam.toString().c_str());

  // ---- 2) Sanidade do IP da câmera -----------------------------------------
  // Se o gateway veio 0.0.0.0, o DHCP não entregou rota: o socket na 15740
  // falharia como "cmd:socket" sem causa aparente. Diagnostica direto.
  if (uint32_t(cam) == 0) {
    Serial.println("[net] FALHA: IP da câmera = 0.0.0.0 (DHCP não deu gateway). Reassocie o Wi-Fi.");
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Sem IP da camera"; });
    return false;
  }

  // ---- 3) Handshake PTP-IP (com retry só no socket) ------------------------
  // A câmera pode levar ~1 s para subir o listener 15740 após associar. Um
  // "cmd:socket" transitório merece retry; já "cmd:init-ack-timeout" (típico de
  // Autent. Acesso = ON, canal cifrado) NÃO melhora repetindo — falha na hora.
  _state.update([](core::CameraSnapshot& s){ s.phase = Phase::CONNECT; s.status = "PTP-IP..."; });
  const int kAttempts = 4;
  bool linked = false;
  for (int i = 1; i <= kAttempts; ++i) {
    // toString() vive até o fim da expressão -> ponteiro válido durante connect().
    linked = _link.connect(cam.toString().c_str(), _guid, _hostName.c_str());
    if (linked) break;
    const char* err = _link.lastError();
    Serial.printf("[net] PTP-IP tentativa %d/%d falhou em %s:15740 (lastError=%s)\n",
                  i, kAttempts, cam.toString().c_str(), err);
    if (strcmp(err, "cmd:socket") != 0) break;  // não-transitório: não insista
    delay(400);
  }
  if (!linked) {
    const char* err = _link.lastError();
    if (strncmp(err, "cmd:init-ack", 12) == 0)
      Serial.println("[net] DICA: canal aberto mas sem InitCommandAck → provável Autent. Acesso = ON. Desligue em Rede→Opções.");
    _state.update([this](core::CameraSnapshot& s){
      s.phase = Phase::ERROR;
      s.status = String("Falha PTP-IP: ") + _link.lastError();
    });
    return false;
  }
  Serial.printf("[net] PTP-IP OK  connNumber=%u\n", (unsigned)_link.connectionNumber());

  // ---- 4) OpenSession + 2º handshake Sony (SDIO) ---------------------------
  if (!_cam.begin()) {
    Serial.println("[net] FALHA: OpenSession recusada.");
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "OpenSession falhou"; });
    return false;
  }
  const bool hs = _cam.handshakeOk();
  Serial.printf("[net] SDIO handshake: %s\n",
                hs ? "OK — câmera liberou props/controle"
                   : "FALHOU — meio-conectado (só DeviceInfo). Falta confirmar sequência/params na FX30 (captura).");

  // ---- 5) Smoke test: GetDeviceInfo padrão (vale mesmo sem o 2º handshake) --
  ptp::DeviceInfo info = _cam.getDeviceInfo();
  uint32_t conn = _link.connectionNumber();
  Serial.printf("[net] DeviceInfo valid=%d  model='%s'  fw='%s'\n",
                int(info.valid), info.model.c_str(), info.deviceVersion.c_str());
  _state.update([&](core::CameraSnapshot& s){
    s.phase = Phase::READY;
    s.status = hs ? "" : "meio-conectado";
    s.connectionNumber = conn;
    if (info.valid) {
      s.model = String(info.model.c_str());
      s.firmware = String(info.deviceVersion.c_str());
    }
  });

  return true;
}

void CameraController::dumpPropsToSerial() {
  // RE (M4/M5): blob cru das props estendidas (Sony 0x9209) em hex, emoldurado,
  // p/ capturar com `cat` e decodificar com tools/parse_prop_dump.py.
  ptpip::OpResult dump = _cam.dumpAllProps();
  // Cada linha é marcada com seu OFFSET: "[D]<off>:<hex16>". Como o dump repete,
  // o parser remonta o blob juntando as linhas boas de vários dumps (tolerante a
  // descarte de TX do CDC). len= permite validar o total.
  Serial.printf("[dump] BEGIN op=0x9209 ok=%d rc=0x%04X len=%u\n",
                int(dump.ok), dump.responseCode, (unsigned)dump.data.size());
  Serial.flush();
  for (size_t i = 0; i < dump.data.size(); i += 16) {
    Serial.printf("[D]%04u:", (unsigned)i);
    for (size_t j = i; j < i + 16 && j < dump.data.size(); ++j)
      Serial.printf("%02X", dump.data[j]);
    Serial.print('\n');
    Serial.flush();
    delay(3);
  }
  Serial.println("[dump] END");
  Serial.flush();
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
      // RE (M4/M5): dump das props estendidas. Salva cru no SD (lossless) E
      // emite na serial (formato tolerante a perda) p/ decifrar offline.
      dumpPropsToSerial();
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

    // Keep-alive: a FX30 desassocia o cliente (~30s) se a sessão PTP-IP fica
    // ociosa. Uma operação leve periódica (GetDeviceInfo) mantém o link vivo,
    // como o app oficial faz pollando propriedades. Se falhar, o socket caiu:
    // fecha p/ reconectar no próximo laço.
    if (_link.isConnected() && millis() - _lastKeepAliveMs > 2000) {
      _lastKeepAliveMs = millis();
      if (!_cam.getDeviceInfo().valid) _link.close();
    }

    if (!_link.isConnected()) {
      _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Conexao perdida"; });
    }
  }
}

} // namespace controller
