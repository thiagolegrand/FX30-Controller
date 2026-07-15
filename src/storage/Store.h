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

// Câmera CADASTRADA (v3.8): apelido do usuário + credenciais Wi-Fi Direct.
// Persistidas no NVS (blob "nets" = "ssid\tpass\tnick\n..."; entradas antigas
// sem apelido ganham um derivado do SSID). É o modelo da tela inicial (lista
// de câmeras, estilo RED Control) — conecta com 1 toque, senha lembrada.
struct SavedCam { String nick, ssid, pass; };

class Store {
public:
  bool begin();   // inicializa NVS e monta o SD (se presente)

  // --- Câmeras cadastradas (NVS) -------------------------------------------
  void listCams(std::vector<SavedCam>& out);
  // Upsert por SSID: cria ou atualiza (senha/apelido) e marca como a última.
  bool saveCam(const String& ssid, const String& pass, const String& nick);
  void deleteCam(const String& ssid);            // "esquecer" câmera
  // Apelido padrão a partir do SSID (parte após ':' do Wi-Fi Direct).
  static String defaultNick(const String& ssid);

  // --- Credenciais Wi-Fi Direct (NVS) --------------------------------------
  // loadWifi devolve a ÚLTIMA câmera conectada (pré-seleção).
  bool loadWifi(String& ssid, String& pass);
  // saveWifi grava a última E faz upsert (PRESERVA o apelido existente).
  bool saveWifi(const String& ssid, const String& pass);

  // Lista de SSIDs já cadastrados (senha lembrada por SSID).
  void listSavedSsids(std::vector<String>& out);
  String findSavedPass(const String& ssid);   // "" se não houver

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
