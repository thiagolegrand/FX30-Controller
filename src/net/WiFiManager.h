// =============================================================================
//  WiFiManager.h — join ao AP da FX30 (Wi-Fi Direct) ou a um roteador.
//  Câmera em: MENU -> Rede -> PC Remote -> Método = Wi-Fi Direct.
//  Pega SSID/senha na câmera: Rede -> PC Remote -> "Wi-Fi Direct Info."
//  IMPORTANTE: Rede -> Opções -> Config. Autent. Acesso -> Autent. Acesso = OFF
// =============================================================================
#pragma once
#include <Arduino.h>
#include <WiFi.h>

namespace net {

class WiFiManager {
public:
  // ssid/pass exibidos na tela "Wi-Fi Direct Info." da câmera.
  bool join(const char* ssid, const char* pass, uint32_t timeoutMs = 15000) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    // Desliga o modem-sleep do Wi-Fi: sem isso o ESP32 dorme entre beacons e o AP
    // da câmera o expulsa periodicamente (AUTH_LEAVE/ASSOC_LEAVE a cada ~30 s).
    WiFi.setSleep(false);
    WiFi.disconnect(true, true);
    delay(100);
    WiFi.begin(ssid, pass);

    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED) {
      if (millis() - t0 > timeoutMs) return false;
      delay(150);
    }
    _gateway = WiFi.gatewayIP();  // no Wi-Fi Direct, o gateway = a câmera (AP)
    return true;
  }

  bool connected() const { return WiFi.status() == WL_CONNECTED; }
  IPAddress cameraIP() const { return _gateway; }   // câmera como AP
  IPAddress localIP()  const { return WiFi.localIP(); }
  int rssi()           const { return WiFi.RSSI(); }

private:
  IPAddress _gateway;
};

} // namespace net
