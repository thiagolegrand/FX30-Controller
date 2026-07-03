// =============================================================================
//  MockCamera.h — servidor PTP-IP MOCK (env `native`, roda no PC).
//
//  Propósito (§7.2): aceitar o handshake padrão PTP-IP em dois canais (comando
//  + evento) e responder a operações (OpenSession, GetDeviceInfo, SDIO...) com
//  fixtures SINTÉTICOS, para testar o CLIENTE offline sem câmera.
//
//  NÃO reproduz o 2º handshake proprietário Sony (isso é TODO(FX30), depende de
//  captura real). Serve para validar transporte, parsing e fluxo de conexão.
//
//  Uso:
//    MockCamera cam; cam.start();          // escolhe porta livre
//    uint16_t port = cam.port();           // conecte o cliente aqui (127.0.0.1)
//    ... rode o cliente ...
//    cam.stop();
// =============================================================================
#pragma once
#include <cstdint>
#include <atomic>
#include <thread>
#include <vector>

namespace nativetest {

class MockCamera {
public:
  MockCamera() = default;
  ~MockCamera();

  bool start();          // abre o listener em 127.0.0.1:porta-livre
  void stop();
  uint16_t port() const { return _port; }

private:
  void acceptLoop();                 // aceita conexões e despacha por thread
  void handleConnection(int fd);     // decide canal (cmd/evento) pelo 1º pacote
  void serveCommandChannel(int fd);  // handshake cmd + loop de operações
  void serveEventChannel(int fd);    // handshake evento + idle

  int _listenFd = -1;
  uint16_t _port = 0;
  std::atomic<bool> _running{false};
  std::thread _acceptThread;
  std::vector<std::thread> _workers;
};

} // namespace nativetest
