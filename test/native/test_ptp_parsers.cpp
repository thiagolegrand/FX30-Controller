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

static void test_object_info() {
  // v3.5 (Playback experimental): parser do ObjectInfo (GetObjectInfo 0x1008),
  // usado pra mostrar nome/dimensões dos arquivos já gravados na câmera.
  TEST_GROUP("ptp/object_info");
  ObjectInfo o = parseObjectInfo(objectInfoFixture());

  CHECK(o.valid);
  CHECK_EQ_INT(o.storageId, 0x00010001);
  CHECK_EQ_INT(o.objectFormat, 0x3801);
  CHECK_EQ_INT(o.compressedSize, 5242880);
  CHECK_EQ_INT(o.thumbPixWidth, 160);
  CHECK_EQ_INT(o.thumbPixHeight, 120);
  CHECK_EQ_INT(o.imagePixWidth, 3840);
  CHECK_EQ_INT(o.imagePixHeight, 2160);
  CHECK_EQ_STR(o.filename, "DSC00001.JPG");
  CHECK_EQ_STR(o.captureDate, "20260714T120000");

  // Truncado no meio: valid=false, sem estourar limites (mesma disciplina dos
  // outros parsers desta camada).
  std::vector<uint8_t> full = objectInfoFixture();
  std::vector<uint8_t> cut(full.begin(), full.begin() + full.size() / 2);
  ObjectInfo bad = parseObjectInfo(cut);
  CHECK(!bad.valid);

  ObjectInfo empty = parseObjectInfo({});
  CHECK(!empty.valid);
}

static void test_arr_u32() {
  // v3.5: array de handles (GetObjectHandles 0x1007) — u32 count + count*u32.
  TEST_GROUP("ptp/arr_u32");
  std::vector<uint8_t> d;
  nativetest::putPtpArrU32(d, {0x00000001, 0x00000002, 0xFFFFFFFE, 0x00000010});
  PtpReader r(d.data(), d.size());
  std::vector<uint32_t> handles = r.arrU32();

  CHECK(r.ok());
  CHECK_EQ_INT(handles.size(), 4);
  CHECK_EQ_INT(handles[0], 0x00000001);
  CHECK_EQ_INT(handles[2], 0xFFFFFFFE);
  CHECK_EQ_INT(handles[3], 0x00000010);

  // Truncado: PtpReader não deve estourar limites, e ok() vira false.
  std::vector<uint8_t> cut(d.begin(), d.begin() + d.size() - 1);
  PtpReader r2(cut.data(), cut.size());
  r2.arrU32();
  CHECK(!r2.ok());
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
  test_object_info();
  test_arr_u32();
  test_truncated_is_safe();
}
