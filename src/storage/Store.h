// =============================================================================
//  Store.h — persistência: NVS (settings/creds) + SD (logs, dumps de props).
//  O dump de props do M2 (SDIO_GET_ALL_EXT_DEV_PROP) é salvo cru no SD para
//  decifrar offline com tools/pcap_ptp_decode.py / parser dedicado.
// =============================================================================
#pragma once
#include <Arduino.h>
#include <vector>
#include "core/Settings.h"

namespace storage {

class Store {
public:
  bool begin();   // inicializa NVS e monta o SD (se presente)

  // --- Credenciais Wi-Fi Direct (NVS) --------------------------------------
  bool loadWifi(String& ssid, String& pass);
  bool saveWifi(const String& ssid, const String& pass);

  // --- Preferências do usuário (NVS) ---------------------------------------
  void loadSettings(core::Settings& s);
  void saveSettings(const core::Settings& s);

  // --- Dump de props no SD (M2) --------------------------------------------
  // Salva os bytes crus em /fx30/props-<millis>.bin. Retorna o caminho ou "".
  String savePropDump(const std::vector<uint8_t>& data);

  bool sdAvailable() const { return _sdOk; }

private:
  bool _sdOk = false;
};

} // namespace storage
