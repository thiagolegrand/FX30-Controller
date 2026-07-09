// =============================================================================
//  MockCamera.cpp — implementação do servidor PTP-IP mock (env `native`).
// =============================================================================
#include "test/native/mock/MockCamera.h"
#include "test/native/mock/Fixtures.h"
#include "protocol/ptpip/Framing.h"
#include "protocol/sony/SonyCamera.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstring>
#include <map>
#include <mutex>

namespace nativetest {

using namespace ptpip;

// ---- Registro de fds ativos (para desligar no stop) -------------------------
static std::mutex g_fdMutex;

// ---- Helpers de socket (bloqueantes, lado do mock) --------------------------
static bool readExact(int fd, uint8_t* dst, size_t n) {
  size_t got = 0;
  while (got < n) {
    ssize_t r = ::recv(fd, dst + got, n - got, 0);
    if (r <= 0) return false;   // 0 = peer fechou; <0 = erro
    got += size_t(r);
  }
  return true;
}

static bool readPacket(int fd, uint32_t& type, std::vector<uint8_t>& body) {
  uint8_t hdr[8];
  if (!readExact(fd, hdr, 8)) return false;
  uint32_t len = 0;
  if (!decodeHeader(hdr, 8, type, len)) return false;
  body.resize(len);
  if (len && !readExact(fd, body.data(), len)) return false;
  return true;
}

static bool writePacket(int fd, uint32_t type, const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> pkt = encodePacket(type, payload);
  size_t sent = 0;
  while (sent < pkt.size()) {
    ssize_t w = ::send(fd, pkt.data() + sent, pkt.size() - sent, 0);
    if (w <= 0) return false;
    sent += size_t(w);
  }
  return true;
}

// Envia uma data phase device->host: START_DATA + END_DATA (com prefixo tid).
static bool sendDataPhase(int fd, uint32_t tid, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> start;
  putU32(start, tid);
  putU64(start, uint64_t(data.size()));
  if (!writePacket(fd, START_DATA_PACKET, start)) return false;

  std::vector<uint8_t> end;
  putU32(end, tid);
  end.insert(end.end(), data.begin(), data.end());
  return writePacket(fd, END_DATA_PACKET, end);
}

static bool sendResponse(int fd, uint16_t code, uint32_t tid) {
  std::vector<uint8_t> p;
  putU16(p, code);
  putU32(p, tid);
  return writePacket(fd, OPERATION_RESPONSE, p);
}

// DevicePropDesc sintético conforme o propCode pedido.
static std::vector<uint8_t> descBytesFor(uint16_t propCode) {
  if (propCode == 0x5010) return devicePropDescRangeFixture();
  return devicePropDescEnumFixture();   // default: enum (propCode 0x5003)
}

// Valor "de fábrica" sintético para um propCode (quando ainda não houve set).
static std::vector<uint8_t> defaultValueBytesFor(uint16_t propCode) {
  std::vector<uint8_t> v;
  if (propCode == 0x5010) putU16(v, uint16_t(int16_t(-3)));  // current do range fixture
  else                    putU16(v, 200);                    // current do enum fixture
  return v;
}

// ---- MockCamera -------------------------------------------------------------
MockCamera::~MockCamera() { stop(); }

bool MockCamera::start() {
  _listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (_listenFd < 0) return false;
  int yes = 1;
  ::setsockopt(_listenFd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;  // porta atribuída pelo SO
  if (::bind(_listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    ::close(_listenFd); _listenFd = -1; return false;
  }
  socklen_t alen = sizeof(addr);
  if (::getsockname(_listenFd, reinterpret_cast<sockaddr*>(&addr), &alen) != 0) {
    ::close(_listenFd); _listenFd = -1; return false;
  }
  _port = ntohs(addr.sin_port);

  if (::listen(_listenFd, 4) != 0) { ::close(_listenFd); _listenFd = -1; return false; }

  _running = true;
  _acceptThread = std::thread(&MockCamera::acceptLoop, this);
  return true;
}

void MockCamera::stop() {
  _running = false;
  if (_listenFd >= 0) { ::shutdown(_listenFd, SHUT_RDWR); ::close(_listenFd); _listenFd = -1; }
  if (_acceptThread.joinable()) _acceptThread.join();
  {
    std::lock_guard<std::mutex> lk(g_fdMutex);
    for (auto& w : _workers) if (w.joinable()) w.join();
    _workers.clear();
  }
}

void MockCamera::acceptLoop() {
  while (_running) {
    sockaddr_in cli{};
    socklen_t clen = sizeof(cli);
    int fd = ::accept(_listenFd, reinterpret_cast<sockaddr*>(&cli), &clen);
    if (fd < 0) break;  // listener fechado (stop) ou erro
    std::lock_guard<std::mutex> lk(g_fdMutex);
    _workers.emplace_back(&MockCamera::handleConnection, this, fd);
  }
}

void MockCamera::handleConnection(int fd) {
  uint32_t type; std::vector<uint8_t> body;
  if (!readPacket(fd, type, body)) { ::close(fd); return; }

  if (type == INIT_COMMAND_REQUEST) {
    serveCommandChannel(fd);
  } else if (type == INIT_EVENT_REQUEST) {
    serveEventChannel(fd);
  }
  ::close(fd);
}

void MockCamera::serveCommandChannel(int fd) {
  // InitCommandAck: connectionNumber(4) + cameraGUID(16) + name(UTF-16) + ver(4)
  std::vector<uint8_t> ack;
  putU32(ack, 1);                                   // connectionNumber sintético
  for (int i = 0; i < 16; ++i) ack.push_back(uint8_t(0xA0 + i)); // GUID sintético
  putPtpString(ack, "MockFX30");                    // cameraName
  putU32(ack, 0x00010000);                          // protocol version
  if (!writePacket(fd, INIT_COMMAND_ACK, ack)) return;

  // Store de props por conexão: permite round-trip Set -> Get nos testes.
  std::map<uint16_t, std::vector<uint8_t>> propStore;

  // Estado do 2º handshake SDIO Sony (modela a sequência de fases [EX]).
  // Exige ordem 1 -> 2 -> ExtDeviceInfo -> 3; fora de ordem = RSP_DEVICE_BUSY,
  // dando "dentes" ao teste do handshake do cliente.
  int  sdioPhase   = 0;
  bool gotExtInfo  = false;

  // Loop de operações no canal de comando.
  for (;;) {
    uint32_t type; std::vector<uint8_t> body;
    if (!readPacket(fd, type, body)) return;        // cliente fechou

    if (type != OPERATION_REQUEST) continue;        // ignore ruído
    if (body.size() < 10) continue;

    uint32_t dpi    = getU32(body.data());
    uint16_t opcode = getU16(body.data() + 4);
    uint32_t tid    = getU32(body.data() + 6);
    uint32_t p0u32  = body.size() >= 14 ? getU32(body.data() + 10) : 0;
    uint16_t p0     = uint16_t(p0u32);

    // Data phase host->device (se anunciada): consome START + END e coleta bytes.
    std::vector<uint8_t> outData;
    if (dpi == DPI_DATA_OUT) {
      uint32_t t2; std::vector<uint8_t> b2;
      if (!readPacket(fd, t2, b2)) return;          // START_DATA_PACKET
      if (t2 == START_DATA_PACKET) {
        for (;;) {
          if (!readPacket(fd, t2, b2)) return;
          if (t2 == DATA_PACKET && b2.size() > 4)
            outData.insert(outData.end(), b2.begin() + 4, b2.end());
          if (t2 == END_DATA_PACKET) {
            if (b2.size() > 4) outData.insert(outData.end(), b2.begin() + 4, b2.end());
            break;
          }
        }
      }
    }

    switch (opcode) {
      case sony::OP_GET_DEVICE_INFO:
        if (!sendDataPhase(fd, tid, deviceInfoFixture())) return;
        sendResponse(fd, RSP_OK, tid);
        break;

      case sony::OP_GET_DEVICE_PROP_DESC:
        if (!sendDataPhase(fd, tid, descBytesFor(p0))) return;
        sendResponse(fd, RSP_OK, tid);
        break;

      case sony::OP_GET_DEVICE_PROP_VAL: {
        auto it = propStore.find(p0);
        const std::vector<uint8_t>& val =
            (it != propStore.end()) ? it->second : defaultValueBytesFor(p0);
        if (!sendDataPhase(fd, tid, val)) return;
        sendResponse(fd, RSP_OK, tid);
        break;
      }

      case sony::OP_SET_DEVICE_PROP_VAL:
      case sony::SDIO_SET_EXT_DEVICE_PROP:   // set Sony (0x9205) — mesmo store
        propStore[p0] = outData;           // reflete no próximo Get
        sendResponse(fd, RSP_OK, tid);
        break;

      case sony::SDIO_CONNECT: {
        // p0 = fase (1,2,3). data-IN: devolve um pequeno blob sintético + OK.
        bool inOrder = (p0 == 1 && sdioPhase == 0) ||
                       (p0 == 2 && sdioPhase == 1) ||
                       (p0 == 3 && sdioPhase == 2 && gotExtInfo);
        if (!inOrder) { sendResponse(fd, RSP_DEVICE_BUSY, tid); break; }
        sdioPhase = int(p0);
        std::vector<uint8_t> blob = { 0xC8, 0x00, 0x00, 0x00 };  // sintético
        if (!sendDataPhase(fd, tid, blob)) return;
        sendResponse(fd, RSP_OK, tid);
        break;
      }

      case sony::SDIO_GET_EXT_DEVICE_INFO: {
        if (sdioPhase < 2) { sendResponse(fd, RSP_DEVICE_BUSY, tid); break; }
        gotExtInfo = true;
        // ExtDeviceInfo sintético no layout REAL da FX30 (ver RealCaptures.h):
        // u16 version + u32 n + n×u16 props + u32 n + n×u16 controls.
        std::vector<uint8_t> info;
        putU16(info, 0x00C8);                       // version
        putU32(info, 2);                            // 2 props
        putU16(info, 0x5007); putU16(info, 0xD21E);
        putU32(info, 2);                            // 2 controls
        putU16(info, 0xD2C8); putU16(info, 0xD21E);
        if (!sendDataPhase(fd, tid, info)) return;
        sendResponse(fd, RSP_OK, tid);
        break;
      }

      case sony::SDIO_GET_ALL_EXT_DEV_PROP:
        if (!sendDataPhase(fd, tid, allExtPropsFixture())) return;
        sendResponse(fd, RSP_OK, tid);
        break;

      case sony::OP_GET_OBJECT: {
        // "Frame de LV" sintético no handle Sony: preâmbulo + SOI JPEG + padrão
        // de 3000 bytes. Serve p/ testar fetch E o teto maxDataLen do cliente.
        if (p0u32 == sony::SONY_LV_HANDLE) {
          std::vector<uint8_t> frame;
          for (int i = 0; i < 16; ++i) frame.push_back(0xA5);   // preâmbulo
          frame.push_back(0xFF); frame.push_back(0xD8);         // SOI
          while (frame.size() < 3000) frame.push_back(uint8_t(frame.size() & 0xFF));
          if (!sendDataPhase(fd, tid, frame)) return;
          sendResponse(fd, RSP_OK, tid);
        } else {
          sendResponse(fd, 0x2009 /*InvalidObjectHandle*/, tid);
        }
        break;
      }

      case sony::OP_OPEN_SESSION:
      case sony::OP_CLOSE_SESSION:
      default:
        // Resposta OK genérica (sintética) para o restante.
        sendResponse(fd, RSP_OK, tid);
        break;
    }
  }
}

void MockCamera::serveEventChannel(int fd) {
  // InitEventAck (payload vazio basta ao cliente).
  writePacket(fd, INIT_EVENT_ACK, {});
  // Mantém o canal aberto; drena até o cliente fechar.
  uint32_t type; std::vector<uint8_t> body;
  while (readPacket(fd, type, body)) { /* nenhum evento assíncrono no mock */ }
}

} // namespace nativetest
