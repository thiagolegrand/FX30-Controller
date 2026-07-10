// =============================================================================
//  PtpIp.cpp — implementação do transporte PTP-IP sobre core::ITransport.
//
//  Sem dependência de Arduino: usa apenas STL + a interface de transporte.
//  O tempo é injetado por platform_millis()/platform_delay() (core/Time), que
//  têm implementação Arduino (millis/delay) e nativa (chrono) — assim o mesmo
//  código roda no ESP32 e no PC de testes.
// =============================================================================
#include "protocol/ptpip/PtpIp.h"
#include "core/Time.h"
#include <cstring>

namespace ptpip {

bool PtpIp::readN(core::ITransport& t, uint8_t* dst, size_t n, uint32_t timeoutMs) {
  size_t got = 0;
  uint32_t t0 = core::platform_millis();
  while (got < n) {
    if (!t.connected()) return false;
    int r = t.read(dst + got, n - got);
    if (r > 0) {
      got += size_t(r);
      t0 = core::platform_millis();
    } else if (r < 0) {
      return false;
    } else {
      if (core::platform_millis() - t0 > timeoutMs) return false;
      core::platform_delay(2);
    }
  }
  return true;
}

bool PtpIp::sendPacket(core::ITransport& t, uint32_t type,
                       const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> pkt = encodePacket(type, payload);
  size_t w = t.write(pkt.data(), pkt.size());
  t.flush();
  return w == pkt.size();
}

bool PtpIp::recvPacket(core::ITransport& t, uint32_t& typeOut,
                       std::vector<uint8_t>& payloadOut, uint32_t timeoutMs) {
  uint8_t hdr[8];
  if (!readN(t, hdr, 8, timeoutMs)) return false;
  uint32_t bodyLen = 0;
  if (!decodeHeader(hdr, 8, typeOut, bodyLen)) return false;
  // TETO DE SANIDADE: nunca alocar cegamente o tamanho vindo da wire. Um campo
  // de tamanho grande/desalinhado (visto no canal de eventos) fazia o resize()
  // pedir MBs -> bad_alloc -> abort() -> reboot (crash-loop de 2026-07-10). Um
  // pacote PTP-IP legítimo cabe MUITO abaixo disto; acima = erro de framing.
  if (bodyLen > 512u * 1024u) return false;
  payloadOut.resize(bodyLen);
  if (bodyLen && !readN(t, payloadOut.data(), bodyLen, timeoutMs)) return false;
  return true;
}

bool PtpIp::connect(const char* host, const uint8_t guid[16],
                    const char* hostName, uint16_t port, uint32_t timeoutMs) {
  // Helper local: registra o estágio da falha, fecha e retorna false. O caller
  // lê lastError() para saber EXATAMENTE onde a conexão morreu (diagnóstico).
  auto fail = [this](const char* why) { _lastErr = why; close(); return false; };
  _lastErr = "";

  // --- Canal de comando -----------------------------------------------------
  _cmd = _factory.create();
  if (!_cmd) return fail("cmd:alloc");
  if (!_cmd->connect(host, port, timeoutMs)) return fail("cmd:socket");
  _cmd->setNoDelay(true);

  // InitCommandRequest payload: GUID(16) + hostName(UTF-16LE, null-terminated)
  //                           + protocol version (uint32, ex.: 0x00010000)
  std::vector<uint8_t> p;
  p.insert(p.end(), guid, guid + 16);
  for (const char* s = hostName; *s; ++s) { p.push_back(uint8_t(*s)); p.push_back(0); }
  p.push_back(0); p.push_back(0);            // terminador UTF-16
  putU32(p, 0x00010000);                     // protocol version
  if (!sendPacket(*_cmd, INIT_COMMAND_REQUEST, p)) return fail("cmd:init-send");

  uint32_t type; std::vector<uint8_t> body;
  // Sem resposta = câmera não falou PTP-IP (auth ON cifra o canal, ou IP errado).
  if (!recvPacket(*_cmd, type, body, timeoutMs)) return fail("cmd:init-ack-timeout");
  if (type == INIT_FAIL)                       return fail("cmd:init-fail");
  if (type != INIT_COMMAND_ACK || body.size() < 20) return fail("cmd:init-ack-bad");

  // InitCommandAck: connectionNumber(4) + cameraGUID(16) + cameraName(UTF-16)...
  _connNumber = getU32(body.data());
  memcpy(_cameraGuid, body.data() + 4, 16);

  // --- Canal de evento ------------------------------------------------------
  // InitEventRequest payload: connectionNumber(4)
  _evt = _factory.create();
  if (!_evt) return fail("evt:alloc");
  if (!_evt->connect(host, port, timeoutMs)) return fail("evt:socket");
  _evt->setNoDelay(true);
  {
    std::vector<uint8_t> ep; putU32(ep, _connNumber);
    if (!sendPacket(*_evt, INIT_EVENT_REQUEST, ep)) return fail("evt:init-send");
    // Lemos o InitEventAck para confirmar o canal de evento; eventos assíncronos
    // subsequentes ficam para o loop de eventos (TODO M4).
    uint32_t et; std::vector<uint8_t> eb;
    if (!recvPacket(*_evt, et, eb, timeoutMs)) return fail("evt:init-ack-timeout");
    if (et != INIT_EVENT_ACK)                  return fail("evt:init-ack-bad");
  }

  _transactionId = 0;
  return true;
}

bool PtpIp::pollEvent(uint16_t& codeOut, uint32_t params[3], uint32_t timeoutMs) {
  if (!_evt || !_evt->connected()) return false;
  uint32_t type; std::vector<uint8_t> body;
  if (!recvPacket(*_evt, type, body, timeoutMs)) return false;
  // Payload do EVENT (CIPA DC-X005): eventCode(2) + transactionId(4) + params(4*N)
  if (type != EVENT || body.size() < 6) return false;
  codeOut = getU16(body.data());
  for (int i = 0; i < 3; ++i)
    params[i] = (body.size() >= size_t(6 + 4 * (i + 1)))
                    ? getU32(body.data() + 6 + 4 * i) : 0;
  return true;
}

void PtpIp::close() {
  if (_cmd) { _cmd->close(); _cmd.reset(); }
  if (_evt) { _evt->close(); _evt.reset(); }
  _connNumber = 0;
}

OpResult PtpIp::transact(uint16_t opcode,
                         const std::vector<uint32_t>& params,
                         const std::vector<uint8_t>& sendData,
                         bool wantData, uint32_t timeoutMs, size_t maxDataLen) {
  OpResult res;
  if (!_cmd || !_cmd->connected()) return res;

  uint32_t tid = nextTransactionId();

  // ---- OperationRequest packet --------------------------------------------
  // payload: dataPhaseInfo(4) + opcode(2) + transactionId(4) + params(4*N)
  std::vector<uint8_t> op;
  putU32(op, sendData.empty() ? DPI_NO_DATA_OR_IN : DPI_DATA_OUT);
  putU16(op, opcode);
  putU32(op, tid);
  for (auto pr : params) putU32(op, pr);
  if (!sendPacket(*_cmd, OPERATION_REQUEST, op)) return res;

  // ---- Data phase host->device (se houver) --------------------------------
  if (!sendData.empty()) {
    std::vector<uint8_t> sd;
    putU32(sd, tid);
    putU64(sd, uint64_t(sendData.size()));   // total data length (64-bit LE)
    sendPacket(*_cmd, START_DATA_PACKET, sd); // START carrega o cabeçalho de tamanho
    std::vector<uint8_t> ed; putU32(ed, tid);
    ed.insert(ed.end(), sendData.begin(), sendData.end());
    sendPacket(*_cmd, END_DATA_PACKET, ed);   // END carrega os dados
  }

  // ---- Respostas: pode vir data phase (device->host) e/ou OperationResponse -
  uint32_t type; std::vector<uint8_t> body;
  std::vector<uint8_t> incoming;
  bool sawEnd = false;
  bool discard = false;   // payload maior que maxDataLen: drena sem guardar

  for (int guard = 0; guard < 4096; ++guard) {
    if (!recvPacket(*_cmd, type, body, timeoutMs)) break;

    if (type == START_DATA_PACKET) {
      // body: transactionId(4) + totalLen(8). Se exceder o teto, descartamos o
      // conteúdo (mantendo o protocolo em sincronia) em vez de alocar.
      if (maxDataLen && body.size() >= 12 && getU64(body.data() + 4) > maxDataLen) {
        discard = true;
        res.dataTruncated = true;
      }
      continue;
    } else if (type == DATA_PACKET) {
      if (!discard && body.size() > 4)
        incoming.insert(incoming.end(), body.begin() + 4, body.end());
      continue;
    } else if (type == END_DATA_PACKET) {
      if (!discard && body.size() > 4)
        incoming.insert(incoming.end(), body.begin() + 4, body.end());
      sawEnd = true;
      continue; // ainda esperamos a OperationResponse
    } else if (type == OPERATION_RESPONSE) {
      // body: responseCode(2) + transactionId(4) + respParams(4*N)
      if (body.size() >= 6) {
        res.responseCode = getU16(body.data());
        for (int i = 0; i < 5 && body.size() >= size_t(6 + 4 * (i + 1)); ++i)
          res.respParams[i] = getU32(body.data() + 6 + 4 * i);
      }
      res.ok = (res.responseCode == RSP_OK);
      if (sawEnd || wantData) res.data.swap(incoming);
      return res;
    } else {
      continue; // EVENT/PING/etc. no canal de comando: ignore e siga.
    }
  }
  if (!incoming.empty()) res.data.swap(incoming);
  return res;
}

} // namespace ptpip
