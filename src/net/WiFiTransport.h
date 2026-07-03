// =============================================================================
//  WiFiTransport.h — implementação de core::ITransport sobre WiFiClient (lwIP).
//
//  É a ponte entre o transporte PTP-IP (framework-agnóstico) e o hardware:
//  no ESP32 os canais de comando/evento são WiFiClient. A fábrica cria um novo
//  transporte por canal (PtpIp abre dois).
//
//  Sem libs extras (§5): usa WiFi/WiFiClient nativos do core Arduino-ESP32.
// =============================================================================
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include "core/Transport.h"

namespace net {

class WiFiTransport : public core::ITransport {
public:
  bool connect(const char* host, uint16_t port, uint32_t timeoutMs) override {
    // WiFiClient::connect(host, port, timeout_ms) existe no core ESP32.
    return _c.connect(host, port, timeoutMs) == 1;
  }

  int read(uint8_t* dst, size_t n) override {
    int a = _c.available();
    if (a > 0) {
      int r = _c.read(dst, n);
      return r > 0 ? r : 0;
    }
    if (!_c.connected()) return -1;   // desconectado e sem dados = erro
    return 0;                         // nada disponível agora
  }

  size_t write(const uint8_t* src, size_t n) override {
    return _c.write(src, n);
  }

  void flush() override { _c.flush(); }
  bool connected() const override { return const_cast<WiFiClient&>(_c).connected(); }
  void close() override { _c.stop(); }
  void setNoDelay(bool on) override { _c.setNoDelay(on); }

private:
  WiFiClient _c;
};

class WiFiTransportFactory : public core::ITransportFactory {
public:
  std::unique_ptr<core::ITransport> create() override {
    return std::unique_ptr<core::ITransport>(new WiFiTransport());
  }
};

} // namespace net
