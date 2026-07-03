// =============================================================================
//  test_props.cpp — leitura/escrita GENÉRICA de propriedades (M4/M5).
//    - unit: round-trip encode/parse de DevicePropValue (com sinal e string)
//    - integração: getPropDesc / getPropValue / setPropValue contra o mock,
//      incluindo reflexão Set -> Get (o mock guarda o valor setado).
//
//  Só o MECANISMO (PTP padrão ISO 15740) é validado aqui. QUAIS property codes
//  são ISO/WB/etc. na FX30 permanece TODO(FX30).
// =============================================================================
#include "test/native/mini_test.h"
#include "test/native/mock/MockCamera.h"
#include "test/native/mock/PosixTcpTransport.h"
#include "protocol/ptp/Ptp.h"
#include "protocol/ptpip/PtpIp.h"
#include "protocol/sony/SonyCamera.h"

using namespace nativetest;

static void test_value_roundtrip() {
  TEST_GROUP("props/value_roundtrip");
  // INT16 negativo
  {
    std::vector<uint8_t> b;
    ptp::encodePtpValue(b, ptp::makeIntValue(ptp::DT_INT16, -5));
    ptp::DevicePropValue pv = ptp::parseDevicePropValue(b, ptp::DT_INT16);
    CHECK(pv.ok);
    CHECK_EQ_INT(pv.value.i, -5);
  }
  // UINT32 grande
  {
    std::vector<uint8_t> b;
    ptp::encodePtpValue(b, ptp::makeIntValue(ptp::DT_UINT32, 123456));
    ptp::DevicePropValue pv = ptp::parseDevicePropValue(b, ptp::DT_UINT32);
    CHECK(pv.ok);
    CHECK_EQ_INT(pv.value.i, 123456);
  }
  // String
  {
    ptp::PtpValue s; s.type = ptp::DT_STR; s.isStr = true; s.s = "AWB";
    std::vector<uint8_t> b;
    ptp::encodePtpValue(b, s);
    ptp::DevicePropValue pv = ptp::parseDevicePropValue(b, ptp::DT_STR);
    CHECK(pv.ok);
    CHECK_EQ_STR(pv.value.s, "AWB");
  }
  // Bytes insuficientes -> ok=false (sem estouro)
  {
    std::vector<uint8_t> b = {0x01};  // 1 byte só, mas pede UINT32
    ptp::DevicePropValue pv = ptp::parseDevicePropValue(b, ptp::DT_UINT32);
    CHECK(!pv.ok);
  }
}

static void test_prop_desc_value_over_mock() {
  TEST_GROUP("props/desc_value_over_mock");

  MockCamera cam;
  CHECK(cam.start());
  if (cam.port() == 0) return;

  PosixTcpTransportFactory factory;
  ptpip::PtpIp link(factory);
  uint8_t guid[16] = {0};
  bool connected = link.connect("127.0.0.1", guid, "PropTest", cam.port());
  CHECK(connected);

  if (connected) {
    sony::SonyCamera camc(link);
    CHECK(camc.begin());

    // GetDevicePropDesc (0x1014) — enum UINT16.
    ptp::DevicePropDesc dEnum;
    CHECK(camc.getPropDesc(0x5003, dEnum));
    CHECK_EQ_INT(dEnum.dataType, ptp::DT_UINT16);
    CHECK_EQ_INT(dEnum.formFlag, ptp::FORM_ENUM);
    CHECK_EQ_INT(dEnum.enumValues.size(), 3);

    // GetDevicePropDesc — range INT16 (valores com sinal).
    ptp::DevicePropDesc dRange;
    CHECK(camc.getPropDesc(0x5010, dRange));
    CHECK_EQ_INT(dRange.formFlag, ptp::FORM_RANGE);
    CHECK_EQ_INT(dRange.rangeMin.i, -9);
    CHECK_EQ_INT(dRange.rangeMax.i, 9);

    // GetDevicePropValue (0x1015) — valor "de fábrica" do mock = 200.
    ptp::PtpValue v;
    CHECK(camc.getPropValue(0x5003, ptp::DT_UINT16, v));
    CHECK_EQ_INT(v.i, 200);

    // SetDevicePropValue (0x1016) -> reflete no próximo Get.
    CHECK(camc.setPropValue(0x5003, ptp::makeIntValue(ptp::DT_UINT16, 400)));
    ptp::PtpValue v2;
    CHECK(camc.getPropValue(0x5003, ptp::DT_UINT16, v2));
    CHECK_EQ_INT(v2.i, 400);
  }

  link.close();
  cam.stop();
}

void run_prop_tests() {
  test_value_roundtrip();
  test_prop_desc_value_over_mock();
}
