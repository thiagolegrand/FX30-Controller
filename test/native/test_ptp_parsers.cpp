// =============================================================================
//  test_ptp_parsers.cpp — testes dos parsers PTP (ISO 15740).
//    (c) parser de DeviceInfo (strings + arrays)
//    (d) parser de DevicePropDesc (ENUM e RANGE, com valores com sinal)
//    (e) robustez: dataset truncado não estoura limites (valid=false)
// =============================================================================
#include "test/native/mini_test.h"
#include "test/native/mock/Fixtures.h"
#include "protocol/ptp/Ptp.h"

using namespace ptp;
using namespace nativetest;

static void test_device_info() {
  TEST_GROUP("ptp/device_info");
  DeviceInfo di = parseDeviceInfo(deviceInfoFixture());

  CHECK(di.valid);
  CHECK_EQ_STR(di.manufacturer, "Sony");
  CHECK_EQ_STR(di.model, "ILME-FX30");
  CHECK_EQ_STR(di.deviceVersion, "3.00");
  CHECK_EQ_STR(di.serial, "SYNTH-0001");
  CHECK_EQ_INT(di.standardVersion, 100);

  // Arrays parseados corretamente.
  CHECK_EQ_INT(di.operationsSupported.size(), 11);
  CHECK(di.supportsOperation(0x1001));   // GetDeviceInfo
  CHECK(di.supportsOperation(0x9209));   // SDIO_GetAllExtDevicePropInfo
  CHECK(!di.supportsOperation(0x1234));  // ausente
  CHECK(di.supportsProperty(0xD200));
  CHECK_EQ_INT(di.imageFormats.size(), 1);
  CHECK_EQ_INT(di.captureFormats.size(), 0);
}

static void test_device_prop_desc_enum() {
  TEST_GROUP("ptp/device_prop_desc_enum");
  DevicePropDesc d = parseDevicePropDesc(devicePropDescEnumFixture());

  CHECK(d.valid);
  CHECK_EQ_INT(d.propCode, 0x5003);
  CHECK_EQ_INT(d.dataType, DT_UINT16);
  CHECK_EQ_INT(d.getSet, 1);
  CHECK_EQ_INT(d.defaultValue.i, 100);
  CHECK_EQ_INT(d.currentValue.i, 200);
  CHECK_EQ_INT(d.formFlag, FORM_ENUM);
  CHECK_EQ_INT(d.enumValues.size(), 3);
  CHECK_EQ_INT(d.enumValues[0].i, 100);
  CHECK_EQ_INT(d.enumValues[2].i, 400);
}

static void test_device_prop_desc_range_signed() {
  TEST_GROUP("ptp/device_prop_desc_range_signed");
  DevicePropDesc d = parseDevicePropDesc(devicePropDescRangeFixture());

  CHECK(d.valid);
  CHECK_EQ_INT(d.propCode, 0x5010);
  CHECK_EQ_INT(d.dataType, DT_INT16);
  CHECK_EQ_INT(d.formFlag, FORM_RANGE);
  // Sinal estendido corretamente (INT16 negativo).
  CHECK_EQ_INT(d.currentValue.i, -3);
  CHECK_EQ_INT(d.rangeMin.i, -9);
  CHECK_EQ_INT(d.rangeMax.i, 9);
  CHECK_EQ_INT(d.rangeStep.i, 3);
}

static void test_truncated_is_safe() {
  TEST_GROUP("ptp/truncated_is_safe");
  // Trunca o dataset de DeviceInfo no meio: não deve estourar limites e
  // valid deve ser false (leitura fora dos limites marca ok=false).
  std::vector<uint8_t> full = deviceInfoFixture();
  std::vector<uint8_t> cut(full.begin(), full.begin() + full.size() / 2);
  DeviceInfo di = parseDeviceInfo(cut);
  CHECK(!di.valid);

  // Buffer vazio também é seguro.
  DeviceInfo empty = parseDeviceInfo({});
  CHECK(!empty.valid);

  DevicePropDesc pd = parseDevicePropDesc({});
  CHECK(!pd.valid);
}

void run_ptp_parser_tests() {
  test_device_info();
  test_device_prop_desc_enum();
  test_device_prop_desc_range_signed();
  test_truncated_is_safe();
}
