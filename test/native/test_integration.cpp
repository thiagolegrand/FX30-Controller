// =============================================================================
//  test_integration.cpp — cliente PTP-IP real contra o mock server (M1).
//
//  Valida o critério de aceite do M1 (§9 do prompt): handshake completo contra
//  o mock, connectionNumber logado, e GetDeviceInfo parseado ponta-a-ponta.
//  Usa as MESMAS classes do firmware (ptpip::PtpIp, sony::SonyCamera).
// =============================================================================
#include "test/native/mini_test.h"
#include "test/native/mock/MockCamera.h"
#include "test/native/mock/PosixTcpTransport.h"
#include "protocol/ptpip/PtpIp.h"
#include "protocol/sony/SonyCamera.h"

using namespace nativetest;

static void test_connect_and_device_info() {
  TEST_GROUP("integration/connect_and_device_info");

  MockCamera cam;
  CHECK(cam.start());
  if (cam.port() == 0) return;

  PosixTcpTransportFactory factory;
  ptpip::PtpIp link(factory);

  uint8_t guid[16];
  for (int i = 0; i < 16; ++i) guid[i] = uint8_t(i);

  // Handshake PTP-IP (canal comando + evento) contra o mock.
  bool connected = link.connect("127.0.0.1", guid, "NativeTest", cam.port());
  CHECK(connected);
  CHECK(link.isConnected());
  // connectionNumber sintético do mock = 1.
  CHECK_EQ_INT(link.connectionNumber(), 1);

  if (connected) {
    sony::SonyCamera camc(link);
    CHECK(camc.begin());        // OpenSession + 2º handshake SDIO
    CHECK(camc.handshakeOk());  // sequência SDIO 1->2->extinfo->3 aceita pelo mock

    ptp::DeviceInfo di = camc.getDeviceInfo();
    CHECK(di.valid);
    CHECK_EQ_STR(di.model, "ILME-FX30");     // fixture sintético
    CHECK_EQ_STR(di.manufacturer, "Sony");
    CHECK(di.supportsOperation(0x9209));

    // Dump de props (M2): o mock devolve dados sintéticos; validamos o fluxo.
    ptpip::OpResult dump = camc.dumpAllProps();
    CHECK(dump.ok);
    CHECK(dump.data.size() > 0);
  }

  link.close();
  CHECK(!link.isConnected());
  cam.stop();
}

static void test_connect_failure_bad_port() {
  TEST_GROUP("integration/connect_failure");
  // Sem servidor: connect deve falhar de forma limpa (sem travar).
  PosixTcpTransportFactory factory;
  ptpip::PtpIp link(factory);
  uint8_t guid[16] = {0};
  // Porta 1 em loopback: recusa de conexão esperada.
  bool ok = link.connect("127.0.0.1", guid, "NativeTest", 1, /*timeoutMs=*/500);
  CHECK(!ok);
  CHECK(!link.isConnected());
  // lastError() deve apontar o estágio exato (socket do canal de comando) —
  // é o que o firmware loga no Serial para diagnosticar "cmd socket error".
  CHECK_EQ_STR(link.lastError(), "cmd:socket");
}

static void test_sony_handshake() {
  TEST_GROUP("integration/sony_handshake");

  MockCamera cam;
  CHECK(cam.start());
  if (cam.port() == 0) return;

  PosixTcpTransportFactory factory;
  ptpip::PtpIp link(factory);
  uint8_t guid[16] = {0};
  CHECK(link.connect("127.0.0.1", guid, "NativeTest", cam.port()));

  // Negativo: enviar a fase 3 fora de ordem deve ser rejeitado pela câmera
  // (mock devolve DEVICE_BUSY). Prova que a ordem importa — dá sentido ao
  // handshakeOk() do caminho positivo.
  auto outOfOrder = link.transact(sony::SDIO_CONNECT, {3, 0, 0}, {}, /*wantData=*/true);
  CHECK(!outOfOrder.ok);

  // Positivo: begin() emite a sequência SDIO na ordem correta → handshake OK.
  sony::SonyCamera camc(link);
  CHECK(camc.begin());
  CHECK(camc.handshakeOk());
  // O 0x9202 deve ser retido cru E decodificado (capacidades) no handshake.
  CHECK_EQ_INT(camc.extDeviceInfo().size(), 18);  // blob sintético do mock
  CHECK(camc.extInfo().valid);
  CHECK_EQ_INT(camc.extInfo().version, 0x00C8);
  CHECK(camc.extInfo().hasControl(0xD2C8));
  CHECK(!camc.extInfo().hasControl(0xD2C1));      // mock não anuncia AF

  // M5: setExtProp (0x9205) grava e o Get padrão reflete (round-trip no mock).
  CHECK(camc.setExtProp(0xD21E, ptp::makeIntValue(ptp::DT_UINT32, 3200)));
  ptp::PtpValue rd;
  CHECK(camc.getPropValue(0xD21E, ptp::DT_UINT32, rd));
  CHECK_EQ_INT(rd.i, 3200);

  link.close();
  cam.stop();
}

static void test_liveview_fetch_and_truncation() {
  TEST_GROUP("integration/lv_fetch_truncation");

  MockCamera cam;
  CHECK(cam.start());
  if (cam.port() == 0) return;

  PosixTcpTransportFactory factory;
  ptpip::PtpIp link(factory);
  uint8_t guid[16] = {0};
  CHECK(link.connect("127.0.0.1", guid, "NativeTest", cam.port()));
  sony::SonyCamera camc(link);
  CHECK(camc.begin());

  // 1) Fetch normal: frame sintético de 3000 bytes com SOI após o preâmbulo.
  ptpip::OpResult r = camc.fetchLiveViewFrame();
  CHECK(r.ok);
  CHECK_EQ_INT(r.data.size(), 3000);
  CHECK(!r.dataTruncated);
  CHECK(r.data.size() > 17 && r.data[16] == 0xFF && r.data[17] == 0xD8);

  // 2) Teto menor que o frame: payload drenado e descartado, resposta OK.
  ptpip::OpResult r2 = link.transact(sony::OP_GET_OBJECT,
                                     { sony::SONY_LV_HANDLE }, {},
                                     /*wantData=*/true, 8000, /*maxDataLen=*/1024);
  CHECK(r2.ok);
  CHECK(r2.dataTruncated);
  CHECK_EQ_INT(r2.data.size(), 0);

  // 3) CRÍTICO: o dreno preservou a sincronia — a próxima operação funciona.
  ptp::DeviceInfo di = camc.getDeviceInfo();
  CHECK(di.valid);
  CHECK_EQ_STR(di.model, "ILME-FX30");

  // 4) Handle inválido -> resposta != OK, sem travar.
  ptpip::OpResult r3 = camc.fetchLiveViewFrame(0x12345678u);
  CHECK(!r3.ok);

  link.close();
  cam.stop();
}

void run_integration_tests() {
  test_connect_and_device_info();
  test_connect_failure_bad_port();
  test_sony_handshake();
  test_liveview_fetch_and_truncation();
}
