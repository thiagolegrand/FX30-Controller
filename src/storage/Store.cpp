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

// Lista de câmeras: blob NVS "ssid\tpass\tnick\n...". Compat: linhas antigas
// só "ssid\tpass" ganham apelido derivado. (SSID/senha/apelido não contêm \t
// nem \n na prática.)
static void parseCams(const String& blob, std::vector<SavedCam>& out) {
  int i = 0;
  while (i < (int)blob.length()) {
    int nl = blob.indexOf('\n', i);
    if (nl < 0) nl = blob.length();
    String line = blob.substring(i, nl);
    int t1 = line.indexOf('\t');
    if (t1 > 0) {
      SavedCam c;
      c.ssid = line.substring(0, t1);
      int t2 = line.indexOf('\t', t1 + 1);
      if (t2 > 0) { c.pass = line.substring(t1 + 1, t2); c.nick = line.substring(t2 + 1); }
      else        { c.pass = line.substring(t1 + 1); }
      if (c.nick.length() == 0) c.nick = Store::defaultNick(c.ssid);
      out.push_back(c);
    }
    i = nl + 1;
  }
}

static void writeCams(const std::vector<SavedCam>& cams) {
  String blob;
  for (const auto& c : cams) blob += c.ssid + "\t" + c.pass + "\t" + c.nick + "\n";
  g_prefs.putString("nets", blob);
}

String Store::defaultNick(const String& ssid) {
  int colon = ssid.indexOf(':');            // "DIRECT-xxxx:FX30_ABCD" -> "FX30_ABCD"
  return colon >= 0 ? ssid.substring(colon + 1) : ssid;
}

void Store::listCams(std::vector<SavedCam>& out) {
  parseCams(g_prefs.getString("nets", ""), out);
}

bool Store::saveCam(const String& ssid, const String& pass, const String& nick) {
  g_prefs.putString("ssid", ssid);   // última câmera
  g_prefs.putString("pass", pass);
  std::vector<SavedCam> cams; listCams(cams);
  bool found = false;
  for (auto& c : cams) if (c.ssid == ssid) { c.pass = pass; c.nick = nick; found = true; }
  if (!found) cams.push_back({nick, ssid, pass});
  writeCams(cams);
  return true;
}

void Store::deleteCam(const String& ssid) {
  std::vector<SavedCam> cams; listCams(cams);
  std::vector<SavedCam> keep;
  for (auto& c : cams) if (c.ssid != ssid) keep.push_back(c);
  writeCams(keep);
}

bool Store::saveWifi(const String& ssid, const String& pass) {
  // Upsert PRESERVANDO o apelido (o controller chama isto ao conectar).
  std::vector<SavedCam> cams; listCams(cams);
  String nick;
  for (auto& c : cams) if (c.ssid == ssid) nick = c.nick;
  if (nick.length() == 0) nick = defaultNick(ssid);
  return saveCam(ssid, pass, nick);
}

void Store::listSavedSsids(std::vector<String>& out) {
  std::vector<SavedCam> cams; listCams(cams);
  for (auto& c : cams) out.push_back(c.ssid);
}

String Store::findSavedPass(const String& ssid) {
  std::vector<SavedCam> cams; listCams(cams);
  for (auto& c : cams) if (c.ssid == ssid) return c.pass;
  return String();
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
