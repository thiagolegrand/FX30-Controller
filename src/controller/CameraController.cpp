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

  // Persiste as credenciais que FUNCIONARAM no NVS (só se mudaram — evita
  // desgaste). Assim um firmware futuro com placeholders continua conectando.
  {
    String ss, pw;
    bool have = _store.loadWifi(ss, pw);
    if (!have || ss != _ssid || pw != _pass) {
      _store.saveWifi(_ssid, _pass);
      Serial.println("[net] credenciais Wi-Fi salvas no NVS.");
    }
  }

  // ---- 2) Sanidade do IP da câmera -----------------------------------------
  // Se o gateway veio 0.0.0.0, o DHCP não entregou rota: o socket na 15740
  // falharia como "cmd:socket" sem causa aparente. Diagnostica direto.
  if (uint32_t(cam) == 0) {
    Serial.println("[net] FALHA: IP da câmera = 0.0.0.0 (DHCP não deu gateway). Reassocie o Wi-Fi.");
    _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Sem IP da camera"; });
    return false;
  }

  // ---- 3) Warm-up: PTP-IP connect + OpenSession numa só janela de retry -----
  // Depois que o Wi-Fi associa, a FX30 leva VÁRIOS segundos p/ subir os serviços
  // (listener 15740 e sessão PTP). Nesse meio-tempo QUALQUER etapa do warm-up
  // pode falhar transitoriamente: o socket (cmd:socket), o InitCommandAck
  // (cmd:init-ack), o canal de evento (evt:*) OU o OpenSession logo em seguida.
  // Histórico do bug "deu cmd erro de socket, mas depois conectou":
  //   v1: retry só de cmd:socket, 4×400ms ≈ 1,6s -> curto; dava ERRO e reconectava
  //       no ciclo seguinte do runLoop.
  //   v2: só cmd:socket, orçamento 15s -> quando o erro virava init-ack/OpenSession
  //       (o socket já subia), a tela de ERRO ainda aparecia.
  //   v3 (aqui): insiste em QUALQUER falha (connect + OpenSession) até o orçamento,
  //       mostrando "Aguardando camera... Ns" (fase CONNECT, nunca ERRO durante o
  //       warm-up). Só depois do orçamento é que mostra ERRO — e Autent. Acesso=ON
  //       (init-ack persistente) continua sendo detectado, com a dica no Serial.
  _state.update([](core::CameraSnapshot& s){ s.phase = Phase::CONNECT; s.status = "PTP-IP..."; });
  const uint32_t kBudgetMs = 20000;   // janela total de warm-up
  const uint32_t kPerTryMs = 2500;    // timeout curto por tentativa (cabe várias)
  const uint32_t tStart = millis();
  bool ready = false;
  int attempt = 0;
  const char* lastWhy = "sem tentativa";
  while (millis() - tStart <= kBudgetMs) {
    ++attempt;
    // toString() vive até o fim da expressão -> ponteiro válido durante connect().
    if (!_link.connect(cam.toString().c_str(), _guid, _hostName.c_str(), 15740, kPerTryMs)) {
      lastWhy = _link.lastError();
    } else if (!_cam.begin()) {          // OpenSession (+ handshake SDIO interno)
      lastWhy = "OpenSession";
      _link.close();                     // derruba p/ retomar do zero na próxima
    } else {
      ready = true; break;               // link + sessão de pé
    }
    Serial.printf("[net] warm-up tentativa %d falhou (%s, t=%lums)\n",
                  attempt, lastWhy, (unsigned long)(millis() - tStart));
    String st = String("Aguardando camera... ") + (millis() - tStart) / 1000 + "s";
    _state.update([st](core::CameraSnapshot& s){ s.status = st; });
    delay(400);
  }
  if (!ready) {
    if (strncmp(lastWhy, "cmd:init-ack", 12) == 0)
      Serial.println("[net] DICA: canal aberto mas sem InitCommandAck → provável Autent. Acesso = ON. Desligue em Rede→Opções.");
    Serial.printf("[net] FALHA warm-up após %d tentativas (%lums): %s\n",
                  attempt, (unsigned long)(millis() - tStart), lastWhy);
    String why = lastWhy;
    _state.update([why](core::CameraSnapshot& s){
      s.phase = Phase::ERROR;
      s.status = String("Falha conexao: ") + why;
    });
    return false;
  }
  Serial.printf("[net] PTP-IP + OpenSession OK  connNumber=%u (%d tentativa(s), %lums)\n",
                (unsigned)_link.connectionNumber(), attempt, (unsigned long)(millis() - tStart));

  // ---- 4) Handshake Sony (SDIO) — informativo, não-fatal -------------------
  const bool hs = _cam.handshakeOk();
  Serial.printf("[net] SDIO handshake: %s\n",
                hs ? "OK — câmera liberou props/controle"
                   : "FALHOU — meio-conectado (só DeviceInfo). Falta confirmar sequência/params na FX30 (captura).");
  if (hs && _cam.extInfo().valid) {
    Serial.printf("[net] capacidades (0x9202 v0x%04X): %u props, %u controls:",
                  _cam.extInfo().version,
                  (unsigned)_cam.extInfo().props.size(),
                  (unsigned)_cam.extInfo().controls.size());
    for (auto c : _cam.extInfo().controls) Serial.printf(" %04X", c);
    Serial.println();
  }

  // ---- 5) Smoke test: GetDeviceInfo padrão (vale mesmo sem o 2º handshake) --
  ptp::DeviceInfo info = _cam.getDeviceInfo();
  _deviceInfo = info;   // guardado inteiro p/ o Playback checar operationsSupported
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

void CameraController::dumpBlobToSerial(const char* tag,
                                        const std::vector<uint8_t>& data) {
  // RE: blob cru em hex na serial, linhas marcadas com OFFSET ("[X]<off>:<hex16>").
  // Emitido repetidamente, o parser offline remonta juntando as linhas boas de
  // várias emissões (tolerante a descarte de TX do CDC). len= valida o total.
  Serial.printf("[dump %s] BEGIN len=%u\n", tag, (unsigned)data.size());
  Serial.flush();
  for (size_t i = 0; i < data.size(); i += 16) {
    Serial.printf("[%s]%04u:", tag, (unsigned)i);
    for (size_t j = i; j < i + 16 && j < data.size(); ++j)
      Serial.printf("%02X", data[j]);
    Serial.print('\n');
    Serial.flush();
    delay(3);
  }
  Serial.printf("[dump %s] END\n", tag);
  Serial.flush();
}

void CameraController::dumpPropsToSerial() {
  // RE (M4/M5): props estendidas (0x9209) — tecla `h` (também salva no SD).
  ptpip::OpResult dump = _cam.dumpAllProps();
  Serial.printf("[dump] op=0x9209 ok=%d rc=0x%04X\n", int(dump.ok), dump.responseCode);
  dumpBlobToSerial("D", dump.data);
}

// Props cujo ENUM alimenta o menu Vídeo (ordem = ordem do menu na tela). Só os
// enums DESTES codes são guardados no parse — guardar os ~350 do dump inteiro a
// cada poll esgotava a heap junto com o sprite anti-flicker (bad_alloc no HW).
static const uint16_t kMenuProps[core::kMaxVideoItems] = {
  0xD286,  // Frame Rate
  0xD241,  // Formato (+codec)
  0xD242,  // Rec Setting
  0xD010,  // Shutter: modo Speed/Angle
  0xD00E,  // Shutter: ângulo
  0xD22C,  // LUT
  0xD0DA,  // SteadyShot
  0xD0D6,  // TC Run
};

// Codes cujo ENUM o parse deve GUARDAR: os do menu Vídeo + os de ajuste por
// passo do v300 (ISO/shutter-speed/íris andam no enum + set 0x9205 — o step
// 0x9207 do v200 é ignorado pela câmera sob v300).
static const uint16_t kEnumProps[] = {
  0xD286, 0xD241, 0xD242, 0xD010, 0xD00E, 0xD22C, 0xD0DA, 0xD0D6,
  0xD21E,  // ISO
  0xD20D,  // shutter speed
  0x5007,  // íris
};
static constexpr size_t kEnumPropsN = sizeof(kEnumProps) / sizeof(kEnumProps[0]);

void CameraController::refreshStatus() {
  // Lê todas as props estendidas (0x9209), extrai os códigos confirmados da FX30
  // e publica formatado no AppState. Falha na leitura = link caiu -> reconecta.
  ptpip::OpResult r = _cam.dumpAllProps();
  if (!r.ok) { _link.close(); return; }
  const bool v300 = _cam.extInfo().version >= 0x012C;

  // ---- Coleta em UM PASSE (streaming, v3.5.2) -------------------------------
  // A versão anterior materializava um std::vector com as ~352 props (~30KB
  // CONTÍGUOS) a cada poll — com o sprite anti-flicker (63KB) a heap
  // fragmentada não entregava o bloco e o poll falhava SEMPRE (bad_alloc no
  // HW: 158/160 polls pulados -> tela congelada, zoom preso no clamp default).
  // forEachExtProp() entrega prop a prop num ExtProp reutilizado: as únicas
  // alocações por poll são os 9 enums do menu Vídeo (pequenos).
  int64_t vIris = -1, vShut = -1, vWbK = -1, vIso = -1;
  int64_t vShMode = -1, vShAngle = -1;
  int64_t fpsV = -1, fmtV = -1, lutV = -1;
  uint32_t recSec = 0xFFFFFFFF;   // D24A em SEGUNDOS [CAP 2026-07-14]
  uint32_t tcV = 0xFFFFFFFF; uint16_t tcType = 0x0006;
  int64_t tcRunV = -1;
  int camBat = -1;   // D218 = BatteryLevel da câmera ([EX] libgphoto2)
  uint32_t zPos = 0, zMin = 1000, zMax = 1000, zStep = 100;
  uint16_t zType = 0;
  bool bodyRec = false;
  core::VideoItem slots[core::kMaxVideoItems];   // por índice de kMenuProps
  bool gotSlot[core::kMaxVideoItems] = {false};  // (preserva a ordem do menu)
  core::PropRow rows[core::kMaxPropRows];
  uint8_t nRows = 0;
  uint16_t n = 0;
  if (_reMode) Serial.print("[props]");

  auto visit = [&](const sony::ExtProp& p) {
    const uint32_t v32 = uint32_t(p.current.i);
    // Diff de TODAS as props + browser das 26 primeiras (RE no aparelho).
    if (n < kMaxPrevProps) {
      bool changed = false;
      for (uint16_t k = 0; k < _prevPropCount; ++k) {
        if (_prevPropCode[k] == p.code) {
          changed = (_prevPropVal[k] != v32);
          if (changed && _reMode)
            Serial.printf("\n[diff] %04X: %lX -> %lX", p.code,
                          (unsigned long)_prevPropVal[k], (unsigned long)v32);
          break;
        }
      }
      _prevPropCode[n] = p.code;
      _prevPropVal[n]  = v32;
      ++n;
      if (nRows < core::kMaxPropRows) {
        rows[nRows].code = p.code;
        rows[nRows].value = v32;
        rows[nRows].changed = changed;
        ++nRows;
      }
    }
    if (_reMode) Serial.printf(" %04X=%llX", p.code,
                               (unsigned long long)(uint64_t)p.current.i);
    // Itens do menu Vídeo — slot por índice mantém a ordem de kMenuProps.
    for (uint8_t i = 0; i < core::kMaxVideoItems; ++i) {
      if (kMenuProps[i] != p.code) continue;
      core::VideoItem& it = slots[i];
      it.code = p.code; it.type = p.type; it.current = p.current.i;
      it.nOpts = 0;
      for (int64_t v : p.enumVals) {
        if (it.nOpts >= 24) break;
        it.opts[it.nOpts++] = v;
      }
      gotSlot[i] = true;
      break;
    }
    // Enums de ajuste por passo (v3.6): guardados p/ o enum-walk do 0x9205.
    auto fillStep = [&](StepEnum& se) {
      se.code = p.code; se.type = p.type; se.cur = p.current.i;
      se.n = 0;
      for (int64_t v : p.enumVals) {
        if (se.n >= 40) break;
        se.opts[se.n++] = v;
      }
      se.got = (se.n > 0);
    };
    // Valores pontuais (códigos [CAP] — docs/RE_FX30.md e RE_FX30_v300.md).
    switch (p.code) {
      case sony::FX_IRIS:      vIris = p.current.i; fillStep(_seIris); break;
      case sony::FX_SHUTTER:   vShut = p.current.i; fillStep(_seShut); break;
      case sony::FX_WB_KELVIN: vWbK = p.current.i;
                               _lastWbK = uint16_t(p.current.i); break;
      case sony::FX_ISO_BASE:  vIso = p.current.i; fillStep(_seIso); break;
      case sony::FX_REC_STATE: bodyRec = (v32 != 0);            break;
      case 0xD010: vShMode = p.current.i;                       break;
      case 0xD00E: vShAngle = p.current.i;                      break;
      case 0xD24A: recSec = v32;                                break;
      case 0xD286: fpsV = p.current.i;                          break;
      case 0xD241: fmtV = p.current.i;                          break;
      case 0xD22C: lutV = p.current.i;                          break;
      case 0xD0D6: tcRunV = p.current.i;                        break;
      case 0xD0D3: tcV = v32; tcType = p.type;                  break;
      case 0xD218: camBat = int(p.current.i);                   break;
      case 0xD1D6: _lastClockMs = uint64_t(p.current.i);
                   _lastClockReadMs = millis();                 break;
      case 0xD25C:
        zPos = v32; zType = p.type;
        if (p.formFlag == ptp::FORM_RANGE && p.rangeMax > p.rangeMin) {
          zMin = uint32_t(p.rangeMin); zMax = uint32_t(p.rangeMax);
          if (p.rangeStep > 0) zStep = uint32_t(p.rangeStep);
        }
        break;
      default: break;
    }
  };
  try {
    sony::forEachExtProp(r.data, v300, kEnumProps, kEnumPropsN, visit);
  } catch (const std::bad_alloc&) {
    if (_reMode) Serial.println();
    Serial.printf("[stat] AVISO: sem heap no parse (livre=%u) — poll pulado\n",
                  (unsigned)ESP.getFreeHeap());
    return;
  }
  if (_reMode) { Serial.println(); Serial.flush(); }
  _prevPropCount = n;

  // ---- Formatação p/ a UI ---------------------------------------------------
  String iris = "--", sh = "--", wb = "--", iso = "--";
  char buf[16];
  if (vIris >= 0) {
    long v = (long)vIris;                              // FNumber×100
    snprintf(buf, sizeof(buf), "f/%ld.%ld", v / 100, (v % 100) / 10);
    iris = buf;
  }
  if (vShut >= 0) {
    uint32_t v = uint32_t(vShut);                      // (num<<16)|den
    if (v != 0xFFFFFFFFu) {
      snprintf(buf, sizeof(buf), "%u/%u", unsigned(v >> 16), unsigned(v & 0xFFFF));
      sh = buf;
    } else {
      sh = "OFF";  // 0xFFFFFFFF = shutter OFF (confirmado por diff 2026-07-09)
    }
  }
  if (vWbK >= 0) { snprintf(buf, sizeof(buf), "%ldK", (long)vWbK); wb = buf; }
  if (vIso >= 0) {
    // Empacotamento Sony: bits 0-23 = valor; 0xFFFFFF = AUTO (byte alto = modo).
    uint32_t v = uint32_t(vIso) & 0xFFFFFFu;
    if (v == 0xFFFFFFu) iso = "AUTO";
    else { snprintf(buf, sizeof(buf), "%lu", (unsigned long)v); iso = buf; }
  }
  if (vShMode == 2 && vShAngle >= 0) {                 // modo ÂNGULO: graus
    long a = (long)vShAngle;                           // ex. 172800 = 172.8°
    snprintf(buf, sizeof(buf), "%ld.%ld", a / 1000, (a % 1000) / 100);
    sh = buf;                                          // D20D reporta OFF aqui
  }

  core::VideoItem vitems[core::kMaxVideoItems];
  uint8_t nv = 0;
  for (uint8_t i = 0; i < core::kMaxVideoItems; ++i)
    if (gotSlot[i]) vitems[nv++] = slots[i];
  // Item sintético do TC Preset: [00:00:00:00 zerar] e [Digitar TC...].
  if (tcV != 0xFFFFFFFFu && nv < core::kMaxVideoItems) {
    core::VideoItem& it = vitems[nv++];
    it.code = 0xD0D3;
    it.type = tcType;
    it.current = tcV;
    it.nOpts = 2;
    it.opts[0] = 0;
    it.opts[1] = core::kTcTypeIn;
  }

  bool rec = _cam.recording() || bodyRec;
  bool recRising = (rec && !_camRecPrev);
  uint32_t recT0 = recRising ? millis() : 0;
  _camRecPrev = rec;

  // v3.6.2: rebase da síntese do TC SÓ quando o preset MUDA DURANTE a sessão
  // (set nosso — exato, no VIDEO_SET — ou mudança na câmera, ±2s). A PRIMEIRA
  // leitura NÃO rebasa: após um reboot não há como saber há quanto tempo a
  // câmera corre — sintetizar de base velha mostrava um TC "errado" (feedback
  // ao vivo). Sem base, o topo mostra TCp parado até um "Digitar TC".
  bool tcRebase = false;
  if (tcV != 0xFFFFFFFFu) {
    if (_tcSeen == 0xFFFFFFFFu) _tcSeen = tcV;           // 1ª leitura: só anota
    else if (tcV != _tcSeen) { tcRebase = true; _tcSeen = tcV; }
  }

  _state.update([&](core::CameraSnapshot& s){
    s.iris = iris; s.shutter = sh; s.wb = wb; s.iso = iso;
    s.propCount = nRows;
    for (uint8_t k = 0; k < nRows; ++k) s.props[k] = rows[k];
    s.recording = rec;
    if (recRising)  s.recStartMs = recT0;
    else if (!rec)  s.recStartMs = 0;
    // v3.0: menu Vídeo + readouts
    s.videoCount = nv;
    for (uint8_t k = 0; k < nv; ++k) s.video[k] = vitems[k];
    s.recSeconds = recSec;
    s.zoomPos = zPos; s.zoomMin = zMin; s.zoomMax = zMax;
    s.zoomStep = zStep; s.zoomType = zType;
    s.fpsVal = fpsV; s.fmtVal = fmtV; s.lutVal = lutV;
    s.tcVal = tcV;
    s.tcRunVal = tcRunV;
    if (tcRebase) { s.tcBaseVal = tcV; s.tcBaseMs = millis(); }
    s.camBattery = camBat;
  });
  Serial.printf("[stat] iris=%s  sh=%s  wb=%s  iso=%s  tc=%08lX tcrun=%ld  heap=%u\n",
                iris.c_str(), sh.c_str(), wb.c_str(), iso.c_str(),
                (unsigned long)tcV, (long)tcRunV, (unsigned)ESP.getFreeHeap());

  // (A emissão [props] do modo RE acontece no visitor, prop a prop.)
}

bool CameraController::stepViaEnum(StepEnum& se, int dir, const char* name) {
  // v3.6: acha o valor ATUAL no enum ao vivo e anda ±1 posição, set absoluto
  // via 0x9205. Convenção de direção: os enums da Sony vieram DECRESCENTES nas
  // amostras [CAP] (ângulo 360..5.6; fps 60,30,24,120*) — dir=+1 anda ADIANTE
  // na lista. Se no teste ao vivo a direção sair invertida p/ algum code, é
  // só trocar o sinal aqui. (*fps não é steppado por aqui; fica no menu.)
  if (!se.got || se.n == 0) {
    Serial.printf("[ctrl] %s: sem enum ao vivo (n=%u)\n", name, se.n);
    return false;
  }
  int idx = -1;
  for (int i = 0; i < se.n; ++i)
    if (se.opts[i] == se.cur) { idx = i; break; }
  if (idx < 0) {
    // valor atual fora da lista (ex. ISO AUTO empacotado): entra pelo começo.
    Serial.printf("[ctrl] %s: atual 0x%llX fora do enum — indo pro 1º da lista\n",
                  name, (unsigned long long)se.cur);
    idx = 0;
  } else {
    idx += dir;
    if (idx < 0) idx = 0;
    if (idx >= se.n) idx = se.n - 1;
  }
  bool ok = _cam.setExtProp(se.code, ptp::makeIntValue(se.type, se.opts[idx]));
  Serial.printf("[ctrl] %s -> 0x%llX (%d/%u) via 0x9205/0x%04X: %s\n",
                name, (unsigned long long)se.opts[idx], idx, se.n, se.code,
                ok ? "aceito" : "RECUSADO");
  if (ok) se.cur = se.opts[idx];   // otimista: evita re-ler antes do poll
  return ok;
}

void CameraController::handle(Command cmd) {
  switch (cmd) {
    case Command::REC_TOGGLE: {
      bool wasRec = _cam.recording();
      bool ok = wasRec ? _cam.recStop() : _cam.recStart();
      Serial.printf("[ctrl] REC %s via 0xD2C8: %s\n",
                    wasRec ? "STOP" : "START", ok ? "aceito" : "RECUSADO");
      refreshStatus();   // atualiza banner/cronômetro sem esperar o poll
      break;
    }

    case Command::SHUTTER: {
      bool ok = _cam.triggerShutter();
      Serial.printf("[ctrl] STILL via 0xD2C2: %s\n", ok ? "aceito" : "RECUSADO");
      break;
    }

    case Command::AUTOFOCUS: {
      // Teste comportamental: segura o AF ~800ms e solta (meio-clique).
      bool a = _cam.autofocus(true);
      delay(800);
      bool b = _cam.autofocus(false);
      Serial.printf("[ctrl] AF via 0xD2C1: down=%s up=%s\n",
                    a ? "aceito" : "RECUSADO", b ? "aceito" : "RECUSADO");
      break;
    }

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

    case Command::ISO_UP:
    case Command::ISO_DOWN:
    case Command::SHUTTER_UP:
    case Command::SHUTTER_DOWN:
    case Command::IRIS_UP:
    case Command::IRIS_DOWN: {
      // v3.1: em modo ÂNGULO (D010=2), c/v andam pelo ENUM de ângulos do D00E
      // (lista ao vivo, DECRESCENTE: 360.0°..5.6°). c (UP) = ângulo MENOR =
      // mais escuro — mesma direção do speed+. O step do D20D não afeta o
      // ângulo (D20D reporta OFF nesse modo — docs/RE_FX30_v300.md).
      if (cmd == Command::SHUTTER_UP || cmd == Command::SHUTTER_DOWN) {
        core::CameraSnapshot snap = _state.snapshot();
        const core::VideoItem* md = nullptr; const core::VideoItem* an = nullptr;
        for (uint8_t i = 0; i < snap.videoCount; ++i) {
          if (snap.video[i].code == 0xD010) md = &snap.video[i];
          if (snap.video[i].code == 0xD00E) an = &snap.video[i];
        }
        if (md && md->current == 2 && an && an->nOpts > 0) {
          int idx = 0;
          for (int i = 0; i < an->nOpts; ++i)
            if (an->opts[i] == an->current) { idx = i; break; }
          // Enum decrescente (360°..5.6°): UP (tecla da direita) = índice MENOR
          // = ângulo MAIOR — "aumentar na direita" (feedback ao vivo 2026-07-14).
          idx += (cmd == Command::SHUTTER_UP) ? -1 : +1;
          if (idx < 0) idx = 0;
          if (idx >= an->nOpts) idx = an->nOpts - 1;
          bool ok = _cam.setExtProp(0xD00E, ptp::makeIntValue(an->type, an->opts[idx]));
          Serial.printf("[ctrl] ANGULO -> %lld/1000 via 0x9205/D00E: %s\n",
                        (long long)an->opts[idx], ok ? "aceito" : "RECUSADO");
          refreshStatus();
          break;
        }
      }
      // M5: ajuste por passo via 0x9207 + i8 ±1 (o absoluto via 0x9205 clampa
      // no máx/AUTO — ver docs/RE_FX30.md). Mesmo mecanismo p/ ISO/shutter/íris.
      uint16_t code; const char* name; int8_t d;
      switch (cmd) {
        case Command::ISO_UP:       code = 0xD21E; name = "ISO";     d = +1; break;
        case Command::ISO_DOWN:     code = 0xD21E; name = "ISO";     d = -1; break;
        case Command::SHUTTER_UP:   code = 0xD20D; name = "SHUTTER"; d = +1; break;
        case Command::SHUTTER_DOWN: code = 0xD20D; name = "SHUTTER"; d = -1; break;
        case Command::IRIS_UP:      code = 0x5007; name = "IRIS";    d = +1; break;
        default:                    code = 0x5007; name = "IRIS";    d = -1; break;
      }
      // v3.6: sob v300 esses codes NÃO estão nos controls — o step 0x9207 volta
      // OK mas a câmera IGNORA (visto no HW: ISO parado com "aceito"). O ajuste
      // real é andar no ENUM ao vivo + set absoluto 0x9205 (como o ângulo/fps).
      if (_cam.extInfo().version >= 0x012C) {
        StepEnum* se = (code == 0xD21E) ? &_seIso
                     : (code == 0xD20D) ? &_seShut : &_seIris;
        // (Direção do D20D em modo SPEED ainda não testada ao vivo — o
        // feedback de "invertido" era do modo ÂNGULO, corrigido acima.)
        if (stepViaEnum(*se, d, name)) { refreshStatus(); break; }
        // sem enum utilizável: cai no step antigo (melhor que nada; loga).
      }
      if (_cam.extInfo().valid && !_cam.extInfo().hasControl(code))
        Serial.printf("[ctrl] AVISO: 0x%04X não anunciado nos controls (0x9202)\n", code);
      bool ok = _cam.stepExtProp(code, d);
      Serial.printf("[ctrl] STEP %s %+d via 0x9207/0x%04X: %s\n",
                    name, d, code, ok ? "aceito" : "RECUSADO");
      break;
    }

    case Command::RE_TOGGLE:
      _reMode = !_reMode;
      Serial.printf("[ctrl] modo RE (emissoes [props]/[E]): %s\n", _reMode ? "ON" : "OFF");
      break;

    case Command::WB_UP:
    case Command::WB_DOWN: {
      // WB Kelvin NÃO está na lista de controls (0x9202) -> não é steppável via
      // 0x9207. EXPERIMENTO: set ABSOLUTO via 0x9205, current±100 (range da
      // câmera: 2500..9900 passo 100). Confirmar no display.
      if (_lastWbK == 0) { Serial.println("[ctrl] WB: sem leitura ainda"); break; }
      int wb = int(_lastWbK) + ((cmd == Command::WB_UP) ? 100 : -100);
      if (wb < 2500) wb = 2500;
      if (wb > 9900) wb = 9900;
      bool ok = _cam.setExtProp(0xD20F, ptp::makeIntValue(ptp::DT_UINT16, wb));
      Serial.printf("[ctrl] SET WB=%dK via 0x9205/0xD20F: %s\n", wb, ok ? "aceito" : "RECUSADO");
      break;
    }

    case Command::LV_TOGGLE: {
      _lvMode = !_lvMode;
      _lvFails = 0;
      _lvTriedAltHandle = false;
      if (!_lvMode) { _lvStream.close(); _lvStreamOk = false; }  // fecha o socket ao sair
      Serial.printf("[lv] Live View: %s\n", _lvMode ? "ON" : "OFF");
      bool lv = _lvMode;
      _state.update([&](core::CameraSnapshot& s){ s.liveView = lv; });
      break;
    }

    case Command::SDIO_VER_TOGGLE: {
      // Experimental: alterna o handshake SDIO v200<->v300 e força reconexão.
      // v300 (0x012C) anuncia 353 props / 55 controls (FPS/formato/áudio/codec);
      // se destabilizar, alternar de volta pra v200 restaura o fluxo conhecido.
      uint16_t nv = (_cam.sdioVersion() == 0x00C8) ? 0x012C : 0x00C8;
      _cam.setSdioVersion(nv);
      Serial.printf("[ctrl] SDIO version -> 0x%04X (%s); reconectando...\n",
                    nv, nv == 0x012C ? "v300 EXPERIMENTAL" : "v200");
      _link.close();   // próximo laço reconecta com a nova versão
      break;
    }

    case Command::VIDEO_SET: {
      // v3.0: aplica um valor escolhido no menu Vídeo — set ABSOLUTO via 0x9205
      // (as props de vídeo não estão nos 55 controls; mecanismo provado com o
      // D286/fps ao vivo). O tipo vem do próprio dump (VideoItem.type).
      uint16_t code, type; int64_t v;
      if (!_state.takeSetRequest(code, type, v)) break;
      // NOTA (v3.4): a tentativa de "jam com hora do dia" foi REMOVIDA — o
      // GetDevicePropValue padrão (0x5011) DERRUBAVA a sessão SDIO (RECUSADO +
      // reconexão, visto na serial 2026-07-13) e o D1D6 é um timestamp parado.
      // O TC agora é digitado no editor da UI, que manda o valor pronto.
      bool ok = _cam.setExtProp(code, ptp::makeIntValue(type, v));
      Serial.printf("[ctrl] SET 0x%04X = %lld (DT_%04X) via 0x9205: %s\n",
                    code, (long long)v, type, ok ? "aceito" : "RECUSADO");
      // v3.6: set de TC bem-sucedido rebasa a síntese NO INSTANTE exato.
      if (ok && code == 0xD0D3) {
        _tcSeen = uint32_t(v);
        _state.update([&](core::CameraSnapshot& s){
          s.tcBaseVal = uint32_t(v); s.tcBaseMs = millis();
        });
      }
      refreshStatus();   // relê: a tela mostra o valor que a câmera CONFIRMOU
      break;
    }

    case Command::SDIO_PROBE: {
      // RE (v3.7): sonda READ-ONLY dos opcodes SDIO nunca explorados — caça a
      // uma fonte REAL do TC correndo (o 0x9209 não tem: nenhum prop tica).
      // Sem data phase de saída; pior caso conhecido = sessão cai e o warm-up
      // reconecta. Aperte 2x com ~5s de intervalo: um campo que MUDAR entre as
      // duas rodadas é candidato a contador (TC!).
      static const uint16_t kProbe[] = {0x9203, 0x9204, 0x9206, 0x9208,
                                        0x920B, 0x920C, 0x920D};
      for (uint16_t op : kProbe) {
        ptpip::OpResult pr = _cam.probeOp(op);
        Serial.printf("[probe] op=0x%04X ok=%d rc=0x%04X len=%u data:",
                      op, int(pr.ok), pr.responseCode, (unsigned)pr.data.size());
        for (size_t i = 0; i < pr.data.size() && i < 32; ++i)
          Serial.printf("%02X", pr.data[i]);
        Serial.println();
        if (!_link.isConnected()) {
          Serial.printf("[probe] 0x%04X derrubou a sessao — parando a sonda\n", op);
          break;
        }
        delay(150);
      }
      Serial.println("[probe] fim");
      break;
    }

    case Command::ZOOM_IN:
    case Command::ZOOM_OUT: {
      // v3.0 (experimental): Clear Image Zoom por set absoluto do D25C
      // (posição ×1000, range lido ao vivo — 1000..1500 em 4K). Se a câmera
      // recusar o set direto, o caminho alternativo são os action controls
      // D2Dx (a mapear). O log diz.
      core::CameraSnapshot s = _state.snapshot();
      if (s.zoomPos == 0 || s.zoomType == 0) {
        Serial.println("[ctrl] zoom: sem leitura de D25C ainda");
        break;
      }
      // v3.3: acumula sobre um ALVO local. Ler s.zoomPos a cada aperto usava a
      // posição defasada do poll -> apertos rápidos brigavam entre si e o zoom
      // "ia e voltava" (visto na serial). Base renova após 1,5s parado.
      uint32_t now = millis();
      if (now - _lastZoomMs > 1500 || _zoomTarget == 0) _zoomTarget = s.zoomPos;
      _lastZoomMs = now;
      int64_t nz = int64_t(_zoomTarget) +
                   (cmd == Command::ZOOM_IN ? +int64_t(s.zoomStep)
                                            : -int64_t(s.zoomStep));
      if (nz < int64_t(s.zoomMin)) nz = s.zoomMin;
      if (nz > int64_t(s.zoomMax)) nz = s.zoomMax;
      _zoomTarget = uint32_t(nz);
      bool ok = _cam.setExtProp(0xD25C, ptp::makeIntValue(s.zoomType, nz));
      Serial.printf("[ctrl] ZOOM -> %lld/1000 via 0x9205/D25C: %s\n",
                    (long long)nz, ok ? "aceito" : "RECUSADO");
      // sem refreshStatus aqui: o poll de 2s atualiza a tela (e não atrapalha
      // a sequência de apertos).
      break;
    }

    case Command::PLAYBACK_TOGGLE: {
      _pbOpen = !_pbOpen;
      _state.update([&](core::CameraSnapshot& s){ s.playback = _pbOpen; });
      if (_pbOpen) pbOpen();
      break;
    }

    case Command::PLAYBACK_NEXT:
    case Command::PLAYBACK_PREV: {
      if (!_pbOpen || _pbHandles.empty()) break;
      int n = int(_pbHandles.size());
      _pbIndex = (_pbIndex + (cmd == Command::PLAYBACK_NEXT ? 1 : -1) + n) % n;
      pbShow();
      break;
    }

    case Command::CONNECT:
    case Command::NONE:
    default:
      break;
  }
}

void CameraController::pbOpen() {
  // v3.5 (experimental): antes de tentar, checa se a câmera ANUNCIA os opcodes
  // padrão de navegação de objetos no GetDeviceInfo (operationsSupported) —
  // evita um transact() cego contra uma sessão que pode não liberar isso
  // (o handshake SDIO é proprietário Sony; PC Remote pode restringir conteúdo).
  _pbHandles.clear(); _pbIndex = 0; _pbName = ""; _pbErr = "";
  _pbThumbOk = false; _pbThumb.clear();
  bool announced = _deviceInfo.valid &&
                   _deviceInfo.supportsOperation(sony::OP_GET_OBJECT_HANDLES);
  if (_deviceInfo.valid && !announced) {
    _pbErr = "Camera nao anuncia GetObjectHandles (0x1007)";
    Serial.println("[pb] AVISO: 0x1007 fora de operationsSupported — tentando mesmo assim");
  }
  Serial.println("[pb] abrindo playback: GetObjectHandles...");
  _pbHandles = _cam.getObjectHandles();
  Serial.printf("[pb] %u objeto(s) encontrado(s)\n", (unsigned)_pbHandles.size());
  if (_pbHandles.empty() && _pbErr.length() == 0)
    _pbErr = "0 objetos (cartao vazio, ou operacao nao suportada nesta sessao)";
  // Mais recente primeiro é só um palpite razoável (handles costumam crescer
  // na ordem de captura) — sem [CAP] pra confirmar a ordem real na FX30.
  if (!_pbHandles.empty()) _pbIndex = int(_pbHandles.size()) - 1;
  pbShow();
}

void CameraController::pbShow() {
  _pbThumbOk = false; _pbThumb.clear();
  if (_pbHandles.empty()) { pbDraw(); return; }

  uint32_t h = _pbHandles[_pbIndex];
  ptp::ObjectInfo info = _cam.getObjectInfo(h);
  _pbName = info.valid && !info.filename.empty() ? String(info.filename.c_str())
                                                  : String("(sem nome)");
  _pbImgW = info.imagePixWidth; _pbImgH = info.imagePixHeight;
  Serial.printf("[pb] #%d/%d handle=0x%08lX name=%s %ux%u fmt=0x%04X\n",
                _pbIndex + 1, int(_pbHandles.size()), (unsigned long)h,
                _pbName.c_str(), (unsigned)info.imagePixWidth,
                (unsigned)info.imagePixHeight, info.objectFormat);

  // Miniatura best-effort: mesma técnica de achar o SOI (0xFFD8) do Live View,
  // já que não sabemos se a miniatura vem com preâmbulo. Falha = mostra só o
  // nome (sem imagem), nunca trava a navegação.
  ptpip::OpResult th = _cam.getThumb(h);
  if (th.ok && !th.data.empty()) {
    size_t lim = th.data.size() < 512 ? th.data.size() : 512;
    for (size_t i = 0; i + 1 < lim; ++i) {
      if (th.data[i] == 0xFF && th.data[i + 1] == 0xD8) {
        _pbThumb = std::move(th.data);
        _pbThumbSoi = i;
        _pbThumbOk = true;
        break;
      }
    }
    if (!_pbThumbOk)
      Serial.printf("[pb] miniatura sem SOI JPEG (len=%u) — mostrando so o nome\n",
                    (unsigned)th.data.size());
  } else {
    Serial.printf("[pb] GetThumb falhou rc=0x%04X\n", th.responseCode);
  }
  pbDraw();
}

void CameraController::pbDraw() {
  // Mesma exceção do Live View: enquanto o Playback está aberto, a task de
  // REDE é dona do display (a UI vê s.playback e não desenha — main.cpp).
  if (!_disp) return;
  using namespace hal::color;
  _disp->lock();
  auto& d = _disp->gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3);
  if (_pbHandles.empty()) d.print("PLAYBACK (experimental)");
  else d.printf("PLAYBACK  %d/%d", _pbIndex + 1, int(_pbHandles.size()));

  if (_pbHandles.empty()) {
    d.setTextColor(DIM, BG);
    d.setCursor(6, 40);
    d.print(_pbErr.length() ? _pbErr.c_str() : "Nenhum objeto.");
    d.setCursor(6, 56);
    d.print("Sem captura [CAP] contra a FX30 real ainda --");
    d.setCursor(6, 66);
    d.print("reporte no serial ([pb]) o que aconteceu.");
  } else {
    if (_pbThumbOk) {
      // Escala pra caber numa caixa central ~180x90 a partir das dimensões da
      // IMAGEM cheia (ObjectInfo) — a miniatura normalmente segue a mesma
      // proporção. Sem info de tamanho -> desenha 1:1 (pode cortar).
      float scale = 1.0f;
      if (_pbImgW && _pbImgH) {
        float sx = 180.0f / float(_pbImgW), sy = 90.0f / float(_pbImgH);
        scale = sx < sy ? sx : sy;
        if (scale <= 0.0f || scale > 4.0f) scale = 1.0f;
      }
      d.drawJpg(_pbThumb.data() + _pbThumbSoi, _pbThumb.size() - _pbThumbSoi,
                30, 16, 180, 90, 0, 0, scale);
    } else {
      d.setTextColor(DIM, BG);
      d.setCursor(6, 50); d.print("(sem miniatura)");
    }
    d.setTextColor(TXT, BG);
    d.setCursor(4, 112);
    d.print(_pbName.c_str());
  }

  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("setas: navega   ` = sair");
  _disp->present();
  _disp->unlock();
}

void CameraController::lvTick() {
  // M6: o caminho HTTP :60152 (net::LiveStream) ENTREGA JPEG mas: (1) o parser
  // do corpo (HTTP chunked + header de frame Sony) ainda não está pronto e (2)
  // a churn de um 2º socket TCP derruba a sessão PTP no Wi-Fi Direct. DESLIGADO
  // até uma sessão dedicada (ver docs/RE_FX30). Por ora, GetObject (estável).
  if (_lvUseHttp) { /* código do stream preservado em net/LiveStream.h */ }

  // GetObject por PTP (funciona, mas ~3 fps).
  uint32_t tFetch0 = millis();
  ptpip::OpResult r = _cam.fetchLiveViewFrame(sony::SONY_LV_HANDLE);
  uint32_t tFetch = millis() - tFetch0;
  if (!r.ok || r.data.empty()) {
    ++_lvFails;
    Serial.printf("[lv] frame falhou rc=0x%04X len=%u trunc=%d (falhas=%u)\n",
                  r.responseCode, (unsigned)r.data.size(),
                  int(r.dataTruncated), _lvFails);
    // Uma vez, tenta o handle alternativo visto em modelos antigos.
    if (!_lvTriedAltHandle) {
      _lvTriedAltHandle = true;
      ptpip::OpResult r2 = _cam.fetchLiveViewFrame(0xFFFFC001u);
      Serial.printf("[lv] handle alt 0xFFFFC001: rc=0x%04X len=%u\n",
                    r2.responseCode, (unsigned)r2.data.size());
      if (r2.ok && !r2.data.empty()) { r = r2; _lvFails = 0; }
    }
    if (_lvFails >= 5) {
      // Desiste sozinho: devolve a tela pra UI e loga o motivo p/ RE.
      _lvMode = false;
      _state.update([](core::CameraSnapshot& s){ s.liveView = false; });
      Serial.println("[lv] 5 falhas seguidas — LV desativado (ver rc acima; talvez precise habilitar por prop).");
      return;
    }
    if (!r.ok || r.data.empty()) return;
  }
  _lvFails = 0;

  // Acha o início do JPEG (FFD8) nos primeiros 512 bytes (preâmbulo Sony).
  size_t soi = 0; bool found = false;
  size_t lim = r.data.size() < 512 ? r.data.size() : 512;
  for (size_t i = 0; i + 1 < lim; ++i) {
    if (r.data[i] == 0xFF && r.data[i + 1] == 0xD8) { soi = i; found = true; break; }
  }
  if (!found) {
    Serial.printf("[lv] sem SOI JPEG no frame (len=%u) — hexdump inicial p/ RE:\n", (unsigned)r.data.size());
    for (size_t i = 0; i < lim && i < 48; ++i) Serial.printf("%02X", r.data[i]);
    Serial.println();
    return;
  }

  uint32_t tDraw0 = millis();
  if (_disp) {
    // 640x360 (LV 16:9 da Sony) * 0.375 = 240x135 -> tela exata.
    // lock(): o sprite compartilhado não é thread-safe (deadlock com toast da
    // UI, visto no HW). present() manda o frame decodificado pro painel de uma
    // vez (v3.5: elimina o tearing que dava pra ver com o draw direto no SPI).
    _disp->lock();
    _disp->gfx().drawJpg(r.data.data() + soi, r.data.size() - soi,
                         0, 0, 240, 135, 0, 0, 0.375f);
    _disp->present();
    _disp->unlock();
  }
  uint32_t tDraw = millis() - tDraw0;

  // Medição de fps real + separação do gargalo (fetch vs decode+draw).
  ++_lvFrames;
  _lvFetchMs += tFetch;
  _lvDrawMs  += tDraw;
  uint32_t now = millis();
  if (_lvWindowMs == 0) _lvWindowMs = now;
  if (now - _lvWindowMs >= 5000) {
    Serial.printf("[lv] fps=%.1f (fetch~%lums draw~%lums frame~%uB)\n",
                  _lvFrames * 1000.0f / (now - _lvWindowMs),
                  (unsigned long)(_lvFetchMs / _lvFrames),
                  (unsigned long)(_lvDrawMs / _lvFrames),
                  (unsigned)r.data.size());
    _lvFrames = 0; _lvFetchMs = 0; _lvDrawMs = 0;
    _lvWindowMs = now;
  }
}

void CameraController::runLoop() {
  for (;;) {
    // Gate de habilitação: durante o setup de Wi-Fi a rede fica ociosa.
    if (!_enabled) { delay(100); continue; }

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
    // Em LV o timeout cai p/ 5ms — os 200ms padrão limitavam o framerate
    // (confirmado no HW: LV funcionou mas a ~2-3fps por causa desta espera).
    Command cmd;
    if (_queue.receive(cmd, _lvMode ? 5 : 200)) {
      if (cmd == Command::CONNECT) {
        _link.close();     // força reconexão no próximo laço
        continue;
      }
      handle(cmd);
    }

    // M6: em modo LV, buscar/desenhar frames é a prioridade (e o próprio
    // tráfego de LV serve de keep-alive). Fora do LV, poll de status normal.
    if (_lvMode && _link.isConnected()) {
      lvTick();
      // Status/keep-alive mais espaçado durante o LV (a cada 5s).
      if (millis() - _lastKeepAliveMs > 5000) {
        _lastKeepAliveMs = millis();
        refreshStatus();
      }
      continue;   // volta pro topo: LV manda no ritmo do laço
    }

    // Poll de status (M4) + keep-alive: a FX30 desassocia o cliente (~30s) se a
    // sessão fica ociosa. Ler as props a cada 2s atualiza a tela E mantém o link
    // vivo (como o app oficial faz). Se a leitura falhar, o socket caiu.
    if (_link.isConnected() && millis() - _lastKeepAliveMs > 2000) {
      _lastKeepAliveMs = millis();
      refreshStatus();
    }

    // NOTA: o leitor do canal de eventos (pollEvent) foi REMOVIDO daqui —
    // causava desalinhamento do canal e crash (bad_alloc no resize) além de só
    // capturar o flood 0xC203 (ruído). Método mantido em PtpIp p/ RE futura, com
    // teto de sanidade no recvPacket. Reintroduzir só com leitura atômica de
    // pacote (header+body sem timeout no meio) e resync.

    // RE (0x9202, tecla `p` liga/desliga): emite o ExtDeviceInfo do handshake
    // a cada 10s p/ remontagem offline.
    if (_reMode && _link.isConnected() && !_cam.extDeviceInfo().empty() &&
        millis() - _lastExtInfoMs > 10000) {
      _lastExtInfoMs = millis();
      dumpBlobToSerial("E", _cam.extDeviceInfo());
    }

    if (!_link.isConnected()) {
      _state.update([](core::CameraSnapshot& s){ s.phase = Phase::ERROR; s.status = "Conexao perdida"; });
    }
  }
}

} // namespace controller
