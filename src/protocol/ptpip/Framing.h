// =============================================================================
//  Framing.h — primitivas puras do PTP-IP (sem dependência de hardware).
//
//  Estrutura de um pacote PTP-IP (tudo little-endian):
//    [uint32 length LE][uint32 packet_type LE][payload...]
//    'length' inclui os 8 bytes do cabeçalho.
//
//  NOTA: integridade é do TCP. Containers PTP NÃO usam CRC de aplicação
//  (fonte: CIPA DC-X005 / ISO 15740). Aqui só há framing e helpers LE.
//
//  Este header é compartilhado pelo cliente (PtpIp) e pelo mock server dos
//  testes, garantindo que encode e decode usem exatamente o mesmo layout.
// =============================================================================
#pragma once
#include <cstdint>
#include <cstddef>
#include <vector>

namespace ptpip {

// Tipos de pacote PTP-IP (fonte: CIPA DC-X005 / ISO 15740).
enum PacketType : uint32_t {
  INIT_COMMAND_REQUEST = 0x00000001,
  INIT_COMMAND_ACK     = 0x00000002,
  INIT_EVENT_REQUEST   = 0x00000003,
  INIT_EVENT_ACK       = 0x00000004,
  INIT_FAIL            = 0x00000005,
  OPERATION_REQUEST    = 0x00000006,
  OPERATION_RESPONSE   = 0x00000007,
  EVENT                = 0x00000008,
  START_DATA_PACKET    = 0x00000009,
  DATA_PACKET          = 0x0000000A,
  CANCEL_TRANSACTION   = 0x0000000B,
  END_DATA_PACKET      = 0x0000000C,
  PING                 = 0x0000000D,
  PONG                 = 0x0000000E,
};

// Códigos de resposta PTP padrão relevantes (fonte: ISO 15740).
enum ResponseCode : uint16_t {
  RSP_OK                   = 0x2001,
  RSP_SESSION_ALREADY_OPEN = 0x201E,
  RSP_DEVICE_BUSY          = 0x2019,
};

// Direção da data phase no OperationRequest (fonte: CIPA DC-X005).
enum DataPhaseInfo : uint32_t {
  DPI_NO_DATA_OR_IN = 1u,  // sem data phase, ou device->host
  DPI_DATA_OUT      = 2u,  // host->device
};

// ---- Helpers little-endian para montar payloads -----------------------------
inline void putU16(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(uint8_t(v & 0xFF));
  b.push_back(uint8_t((v >> 8) & 0xFF));
}
inline void putU32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t((v >> (8 * i)) & 0xFF));
}
inline void putU64(std::vector<uint8_t>& b, uint64_t v) {
  for (int i = 0; i < 8; ++i) b.push_back(uint8_t((v >> (8 * i)) & 0xFF));
}

// ---- Helpers little-endian para ler payloads --------------------------------
inline uint16_t getU16(const uint8_t* p) {
  return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}
inline uint32_t getU32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
         (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline uint64_t getU64(const uint8_t* p) {
  return uint64_t(getU32(p)) | (uint64_t(getU32(p + 4)) << 32);
}

// ---- Framing de um pacote PTP-IP completo -----------------------------------
// Monta [len LE][type LE][payload]; `len` já inclui os 8 bytes de cabeçalho.
inline std::vector<uint8_t> encodePacket(uint32_t type,
                                         const std::vector<uint8_t>& payload) {
  std::vector<uint8_t> pkt;
  pkt.reserve(8 + payload.size());
  putU32(pkt, uint32_t(8 + payload.size()));
  putU32(pkt, type);
  pkt.insert(pkt.end(), payload.begin(), payload.end());
  return pkt;
}

// Decodifica o cabeçalho de um pacote. Retorna false se `buf` não tem os 8
// bytes de cabeçalho ou se `length` é inconsistente. Em sucesso preenche
// type/payloadLen; o chamador então lê `payloadLen` bytes de corpo.
inline bool decodeHeader(const uint8_t* buf, size_t bufLen,
                         uint32_t& typeOut, uint32_t& payloadLenOut) {
  if (bufLen < 8) return false;
  uint32_t len = getU32(buf);
  if (len < 8) return false;
  typeOut = getU32(buf + 4);
  payloadLenOut = len - 8;
  return true;
}

} // namespace ptpip
