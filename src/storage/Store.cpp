// =============================================================================
//  Store.cpp — implementação de NVS + SD.
//  microSD do Cardputer: barramento SPI dedicado (pinos definidos pela BSP do
//  M5Cardputer). Se o cartão não montar, savePropDump degrada para "" sem
//  travar o firmware.
// =============================================================================
#include "storage/Store.h"
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>

namespace storage {

// Pinos do slot microSD do Cardputer (SPI). Ajuste conforme a BSP em uso.
static constexpr int SD_SCK  = 40;
static constexpr int SD_MISO = 39;
static constexpr int SD_MOSI = 14;
static constexpr int SD_CS   = 12;

static Preferences g_prefs;

bool Store::begin() {
  // NVS
  bool nvsOk = g_prefs.begin("fx30", /*readOnly=*/false);

  // SD (SPI dedicado)
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  _sdOk = SD.begin(SD_CS, SPI);
  if (_sdOk && !SD.exists("/fx30")) SD.mkdir("/fx30");

  return nvsOk;  // NVS é obrigatório; SD é opcional.
}

bool Store::loadWifi(String& ssid, String& pass) {
  ssid = g_prefs.getString("ssid", "");
  pass = g_prefs.getString("pass", "");
  return ssid.length() > 0;
}

bool Store::saveWifi(const String& ssid, const String& pass) {
  g_prefs.putString("ssid", ssid);
  g_prefs.putString("pass", pass);
  return true;
}

void Store::loadSettings(core::Settings& s) {
  s.brightness = g_prefs.getUChar("brt", s.brightness);
  s.accentIdx  = g_prefs.getUChar("acc", s.accentIdx);
  s.sleepIdx   = g_prefs.getUChar("slp", s.sleepIdx);
  s.clampAll();
}

void Store::saveSettings(const core::Settings& s) {
  g_prefs.putUChar("brt", s.brightness);
  g_prefs.putUChar("acc", s.accentIdx);
  g_prefs.putUChar("slp", s.sleepIdx);
}

String Store::savePropDump(const std::vector<uint8_t>& data) {
  if (!_sdOk) return String();
  String path = "/fx30/props-" + String((uint32_t)millis()) + ".bin";
  File f = SD.open(path, FILE_WRITE);
  if (!f) return String();
  size_t w = f.write(data.data(), data.size());
  f.close();
  return (w == data.size()) ? path : String();
}

} // namespace storage
