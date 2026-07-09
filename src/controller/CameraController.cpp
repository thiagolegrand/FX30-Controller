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

void CameraController::refreshStatus() {
  // Lê todas as props estendidas (0x9209), extrai os códigos confirmados da FX30
  // e publica formatado no AppState. Falha na leitura = link caiu -> reconecta.
  ptpip::OpResult r = _cam.dumpAllProps();
  if (!r.ok) { _link.close(); return; }
  std::vector<sony::ExtProp> props = sony::parseAllExtProps(r.data);

  String iris = "--", sh = "--", wb = "--", iso = "--";
  char buf[16];
  if (const sony::ExtProp* p = sony::findExtProp(props, sony::FX_IRIS)) {
    long v = (long)p->current.i;                       // FNumber×100
    snprintf(buf, sizeof(buf), "f/%ld.%ld", v / 100, (v % 100) / 10);
    iris = buf;
  }
  if (const sony::ExtProp* p = sony::findExtProp(props, sony::FX_SHUTTER)) {
    uint32_t v = (uint32_t)p->current.i;               // (num<<16)|den
    if (v != 0xFFFFFFFFu) {
      snprintf(buf, sizeof(buf), "%u/%u", unsigned(v >> 16), unsigned(v & 0xFFFF));
      sh = buf;
    } else {
      sh = "ANG";  // câmera em modo ângulo: valor do ângulo = TODO(FX30) (diff)
    }
  }
  if (const sony::ExtProp* p = sony::findExtProp(props, sony::FX_WB_KELVIN)) {
    snprintf(buf, sizeof(buf), "%ldK", (long)p->current.i);
    wb = buf;
  }
  if (const sony::ExtProp* p = sony::findExtProp(props, sony::FX_ISO_BASE)) {
    snprintf(buf, sizeof(buf), "%ld", (long)p->current.i);
    iso = buf;
  }
  _state.update([&](core::CameraSnapshot& s){
    s.iris = iris; s.shutter = sh; s.wb = wb; s.iso = iso;
  });
  Serial.printf("[stat] iris=%s  sh=%s  wb=%s  iso=%s\n",
                iris.c_str(), sh.c_str(), wb.c_str(), iso.c_str());

  // RE ao vivo: todas as props num linha só — mude um parâmetro na câmera e o
  // código que se mover é ele. (Ferramenta de mapeamento; remover ao fechar M4.)
  Serial.print("[props]");
  for (const auto& p : props)
    Serial.printf(" %04X=%llX", p.code, (unsigned long long)(uint64_t)p.current.i);
  Serial.println();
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
      refreshStatus();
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

    // Poll de status (M4) + keep-alive: a FX30 desassocia o cliente (~30s) se a
    // sessão fica ociosa. Ler as props a cada 2s atualiza a tela E mantém o link
    // vivo (como o app oficial faz). Se a leitura falhar, o socket caiu.
    if (_link.isConnected() && millis() - _lastKeepAliveMs > 2000) {
      _lastKeepAliveMs = millis();
      refreshStatus();
    }

    if (!_link.isConnected()) {
      _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Conexao perdida"; });
    }
  }
}

} // namespace controller
