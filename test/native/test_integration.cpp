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
    CHECK(camc.begin());  // OpenSession OK (2º handshake = no-op até FX30)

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
}

void run_integration_tests() {
  test_connect_and_device_info();
  test_connect_failure_bad_port();
}
