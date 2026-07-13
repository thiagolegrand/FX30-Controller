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
#include "test/native/mock/RealCaptures.h"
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

// Parser do dump 0x9209 (formato Sony: u64 count + byte extra isEnabled + form).
static void test_sony_ext_props() {
  TEST_GROUP("props/sony_ext_props");

  std::vector<uint8_t> b;
  ptpip::putU64(b, 2);  // count (u64!)
  // prop 1: Iris 0x5007 u16, getSet=1, isEnabled=1, default=0, current=450, form=NONE
  ptpip::putU16(b, sony::FX_IRIS); ptpip::putU16(b, ptp::DT_UINT16);
  b.push_back(1); b.push_back(1);
  ptpip::putU16(b, 0); ptpip::putU16(b, 450);
  b.push_back(ptp::FORM_NONE);
  // prop 2: Shutter 0xD20D u32, isEnabled=1, current=65636 (1/100), form=RANGE
  ptpip::putU16(b, sony::FX_SHUTTER); ptpip::putU16(b, ptp::DT_UINT32);
  b.push_back(0); b.push_back(1);
  ptpip::putU32(b, 0); ptpip::putU32(b, 65636);
  b.push_back(ptp::FORM_RANGE);
  ptpip::putU32(b, 1); ptpip::putU32(b, 0xFFFFFFFFu); ptpip::putU32(b, 1);  // min/max/step

  std::vector<sony::ExtProp> props = sony::parseAllExtProps(b);
  CHECK_EQ_INT(props.size(), 2);

  const sony::ExtProp* iris = sony::findExtProp(props, sony::FX_IRIS);
  CHECK(iris != nullptr);
  if (iris) CHECK_EQ_INT(iris->current.i, 450);

  // Achar o shutter com o valor certo PROVA que o byte extra isEnabled e o skip
  // do form RANGE foram tratados (senão a prop 2 desincronizaria).
  const sony::ExtProp* sh = sony::findExtProp(props, sony::FX_SHUTTER);
  CHECK(sh != nullptr);
  if (sh) CHECK_EQ_INT(uint32_t(sh->current.i), 65636u);

  CHECK(sony::findExtProp(props, 0x9999) == nullptr);

  // Robustez: blob truncado não estoura (retorna o que deu p/ ler, sem crash).
  std::vector<uint8_t> trunc(b.begin(), b.begin() + 15);
  sony::parseAllExtProps(trunc);  // não deve travar/estourar
}

// ---- REGRESSÃO contra blobs REAIS da FX30 (RealCaptures.h) ------------------
static void test_fx30_real_props_dump() {
  TEST_GROUP("real/fx30_props_dump_0x9209");
  // Blob real de 396 bytes: parse TEM que fechar em exatamente 22 props.
  std::vector<sony::ExtProp> props =
      sony::parseAllExtProps(nativetest::fx30PropsDumpReal());
  CHECK_EQ_INT(props.size(), 22);

  // Valores confirmados na câmera na hora da captura ([CAP]):
  const sony::ExtProp* iris = sony::findExtProp(props, sony::FX_IRIS);
  CHECK(iris != nullptr);
  if (iris) CHECK_EQ_INT(iris->current.i, 450);           // f/4.5
  const sony::ExtProp* wb = sony::findExtProp(props, sony::FX_WB_KELVIN);
  CHECK(wb != nullptr);
  if (wb) CHECK_EQ_INT(wb->current.i, 5500);              // 5500K
  const sony::ExtProp* sh = sony::findExtProp(props, sony::FX_SHUTTER);
  CHECK(sh != nullptr);
  if (sh) CHECK_EQ_INT(uint32_t(sh->current.i), 0xFFFFFFFFu); // shutter OFF
  const sony::ExtProp* iso = sony::findExtProp(props, sony::FX_ISO_BASE);
  CHECK(iso != nullptr);
  if (iso) CHECK_EQ_INT(iso->current.i, 800);             // base Cine EI
}

static void test_fx30_real_ext_device_info() {
  TEST_GROUP("real/fx30_ext_device_info_0x9202");
  sony::ExtDeviceInfo info =
      sony::parseExtDeviceInfo(nativetest::fx30ExtInfoReal());
  CHECK(info.valid);
  CHECK_EQ_INT(info.version, 0x00C8);
  CHECK_EQ_INT(info.props.size(), 25);
  CHECK_EQ_INT(info.controls.size(), 16);
  // Controls confirmados/comportamentais:
  CHECK(info.hasControl(0xD2C8));   // REC (funciona [CAP])
  CHECK(info.hasControl(0xD2C1));   // AF
  CHECK(info.hasControl(0xD2C2));   // still
  CHECK(info.hasControl(0xD21E));   // ISO steppável (funciona [CAP])
  CHECK(info.hasControl(0xD20D));   // shutter steppável (funciona [CAP])
  CHECK(!info.hasControl(0xD20F));  // WB-K NÃO está na lista de controls
  // Props anunciadas mas ausentes do dump 0x9209 (dormentes no modo atual):
  bool hasD21F = false, has500C = false;
  for (auto p : info.props) { if (p == 0xD21F) hasD21F = true; if (p == 0x500C) has500C = true; }
  CHECK(hasD21F);
  CHECK(has500C);
  // Robustez: truncado -> invalid, sem crash.
  std::vector<uint8_t> full = nativetest::fx30ExtInfoReal();
  std::vector<uint8_t> t(full.begin(), full.begin() + 9);
  CHECK(!sony::parseExtDeviceInfo(t).valid);
}

// ---- REGRESSÃO do parser v300 (ENUM DOBRADO + RESYNC) contra o blob real ----
static void test_fx30_real_props_dump_v300() {
  TEST_GROUP("real/fx30_props_dump_0x9209_v300");
  std::vector<uint8_t> blob = nativetest::fx30PropsDumpV300();

  // Com doubledEnum=TRUE + resync: das 353 declaradas, recupera ~352 (só ~2
  // entradas irregulares são puladas). É o que garante o menu Vídeo em
  // qualquer modo — D286/D241/D22C/... vivem DEPOIS da região irregular.
  std::vector<sony::ExtProp> v3 = sony::parseAllExtProps(blob, /*doubledEnum=*/true);
  CHECK(v3.size() >= 300);

  // Valores confirmados pelo decode offline (docs/RE_FX30_v300.md):
  const sony::ExtProp* wbMode = sony::findExtProp(v3, 0x5005);
  CHECK(wbMode != nullptr);
  if (wbMode) CHECK_EQ_INT(wbMode->current.i, 32786);
  const sony::ExtProp* wbK = sony::findExtProp(v3, 0xD20F);
  CHECK(wbK != nullptr);
  if (wbK) CHECK_EQ_INT(wbK->current.i, 5500);                  // 5500K (RANGE)

  // FORM capturado — é o que alimenta o menu Vídeo (v3.0):
  const sony::ExtProp* fps = sony::findExtProp(v3, 0xD286);      // frame rate
  CHECK(fps != nullptr);
  if (fps) {
    CHECK_EQ_INT(fps->formFlag, ptp::FORM_ENUM);
    CHECK_EQ_INT(fps->enumVals.size(), 4);
    bool has120 = false;
    for (int64_t v : fps->enumVals) if (v == 0x17) has120 = true;
    CHECK(has120);                                               // 119.88p presente
  }
  const sony::ExtProp* zoom = sony::findExtProp(v3, 0xD25C);     // zoom CIZ
  CHECK(zoom != nullptr);
  if (zoom) {
    CHECK_EQ_INT(zoom->formFlag, ptp::FORM_RANGE);
    CHECK_EQ_INT(zoom->rangeMin, 1000);                          // 1.0x
    CHECK_EQ_INT(zoom->rangeMax, 1500);                          // 1.5x (4K)
    CHECK_EQ_INT(zoom->rangeStep, 100);
  }
  const sony::ExtProp* ang = sony::findExtProp(v3, 0xD00E);      // shutter ângulo
  CHECK(ang != nullptr);
  if (ang) {
    CHECK_EQ_INT(ang->formFlag, ptp::FORM_ENUM);
    // v300: 1ª lista VAZIA, valores na 2ª (19 ângulos ×1000, 360.0° primeiro).
    CHECK_EQ_INT(ang->enumVals.size(), 19);
    if (!ang->enumVals.empty()) CHECK_EQ_INT(ang->enumVals[0], 360000);
    CHECK_EQ_INT(ang->current.i, 172800);                        // 172.8° na captura
  }

  // Contraprova: com doubledEnum=FALSE (modo v200) o MESMO blob desalinha em
  // cada ENUM (a 2ª lista vira lixo) -> o resync DESCARTA os props de enum
  // (ex. 0x5005) e recupera bem menos. Prova que o enum-dobrado é necessário.
  std::vector<sony::ExtProp> v2 = sony::parseAllExtProps(blob, /*doubledEnum=*/false);
  CHECK(v2.size() < v3.size());
  CHECK(sony::findExtProp(v2, 0x5005) == nullptr);
}

void run_prop_tests() {
  test_value_roundtrip();
  test_prop_desc_value_over_mock();
  test_sony_ext_props();
  test_fx30_real_props_dump();
  test_fx30_real_ext_device_info();
  test_fx30_real_props_dump_v300();
}
