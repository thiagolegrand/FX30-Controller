// =============================================================================
//  test_framing.cpp — testes de framing PTP-IP e helpers little-endian.
//    (a) round-trip encode->decode de pacote PTP-IP
//    (b) put/get LE (16/32/64) round-trip
// =============================================================================
#include "test/native/mini_test.h"
#include "protocol/ptpip/Framing.h"

using namespace ptpip;

static void test_le_helpers() {
  TEST_GROUP("framing/le_helpers");
  std::vector<uint8_t> b;
  putU16(b, 0x1234);
  putU32(b, 0x89ABCDEF);
  putU64(b, 0x0102030405060708ULL);

  // Ordem little-endian correta no buffer.
  CHECK_EQ_INT(b[0], 0x34);
  CHECK_EQ_INT(b[1], 0x12);
  CHECK_EQ_INT(b[2], 0xEF);
  CHECK_EQ_INT(b[5], 0x89);

  CHECK_EQ_INT(getU16(b.data()), 0x1234);
  CHECK_EQ_INT(getU32(b.data() + 2), 0x89ABCDEF);
  CHECK(getU64(b.data() + 6) == 0x0102030405060708ULL);
}

static void test_packet_roundtrip() {
  TEST_GROUP("framing/packet_roundtrip");
  std::vector<uint8_t> payload = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x42};
  std::vector<uint8_t> pkt = encodePacket(OPERATION_REQUEST, payload);

  // length inclui os 8 bytes de cabeçalho.
  CHECK_EQ_INT(getU32(pkt.data()), 8 + payload.size());
  CHECK_EQ_INT(getU32(pkt.data() + 4), OPERATION_REQUEST);

  uint32_t type = 0, plen = 0;
  CHECK(decodeHeader(pkt.data(), pkt.size(), type, plen));
  CHECK_EQ_INT(type, OPERATION_REQUEST);
  CHECK_EQ_INT(plen, payload.size());

  // corpo idêntico
  bool bodyOk = true;
  for (size_t i = 0; i < payload.size(); ++i)
    if (pkt[8 + i] != payload[i]) bodyOk = false;
  CHECK(bodyOk);
}

static void test_decode_header_guards() {
  TEST_GROUP("framing/decode_header_guards");
  uint32_t type = 0, plen = 0;
  // Buffer curto demais (<8 bytes) -> false.
  uint8_t tiny[4] = {1, 2, 3, 4};
  CHECK(!decodeHeader(tiny, sizeof(tiny), type, plen));

  // length < 8 (inconsistente) -> false.
  std::vector<uint8_t> bad;
  putU32(bad, 4);                 // length inválido
  putU32(bad, OPERATION_RESPONSE);
  CHECK(!decodeHeader(bad.data(), bad.size(), type, plen));
}

void run_framing_tests() {
  test_le_helpers();
  test_packet_roundtrip();
  test_decode_header_guards();
}
