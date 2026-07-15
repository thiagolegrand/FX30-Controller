// =============================================================================
//  main.cpp — FX30 Controller (Cardputer ADV) — bootstrap + tasks.
//
//  Arquitetura (§5/§7 do relatório):
//    - TASK DE REDE (core 0): CameraController fala PTP-IP com a câmera.
//    - LOOP DE UI (core 1):    lê teclado, enfileira comandos, renderiza estado.
//  A UI nunca bloqueia esperando a câmera; comunicação via CommandQueue+AppState.
//
//  Estado: M0/M1 sobre o mock verdes (env native). No hardware, REC/ISO/WB/etc.
//  dependem dos control/property codes TODO(FX30) (M2, ver SonyCamera.*).
// =============================================================================
#include <M5Cardputer.h>
#include <esp_mac.h>
#include <WiFi.h>
#include <vector>

#include "core/AppState.h"
#include "core/Events.h"
#include "hal/Display.h"
#include "hal/Keyboard.h"
#include "hal/Power.h"
#include "ui/ScreenMain.h"
#include "ui/Menus.h"
#include "storage/Store.h"
#include "controller/CameraController.h"

// ---- CONFIG (fallback; substituído pelas creds salvas em NVS, se houver) ----
// Preencha com a "Wi-Fi Direct Info." da câmera. Câmera em:
//   Rede -> PC Remote -> Wi-Fi Direct  e  Autent. Acesso = OFF.
static const char* CAM_SSID = "DIRECT-xxFX30";
static const char* CAM_PASS = "xxxxxxxx";

// Stack do loopTask do Arduino: o default (8KB) ESTOUROU na v3.5 (Guru
// Meditation "Double exception" em loop()->snapshot()) — o CameraSnapshot tem
// ~3KB (menu Vídeo etc.) e o loop chega a ter 2-3 cópias vivas na stack.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

// ---- Objetos globais --------------------------------------------------------
core::AppState        g_state;
core::CommandQueue    g_queue;
storage::Store        g_store;
controller::CameraController g_ctrl(g_state, g_queue, g_store);

hal::Display  g_disp;
hal::Keyboard g_kb;
hal::Power    g_power;
ui::ScreenMain g_screen(g_disp);
ui::Menus      g_menus(g_disp);

// LED RGB do Cardputer (SK6812): G21 no Cardputer original; a doc do ADV não
// publica o pino (lib oficial não expõe API de LED) — CONFIRMAR NO HW: se não
// acender, trocar só esta constante. Aceso VERMELHO durante REC (funciona até
// com o monitor apagado — o rail do LED segue energizado com brilho 0).
static constexpr int kRecLedPin = 21;

static uint8_t g_guid[16] = {0};
static core::Phase g_lastPhase = core::Phase::BOOT;
static uint32_t g_lastSig = 0;   // hash do último frame desenhado (anti-flicker)
static uint32_t g_toastMs = 0;   // quando o último toast foi mostrado
static bool g_uiProps = false;   // tela do browser de props (tecla m)
static bool g_help = false;      // tela de ajuda (tecla ?)

// ---- Navegação por SETAS na tela principal (v3.5) --------------------------
// As teclas ;/.,,// já são as "setas" físicas do Cardputer (cluster j-k-l-;
// e m-,-.-/ no teclado — sem setas dedicadas no hardware). Antes só serviam
// pra listas (Wi-Fi/Config/Video); agora também navegam+ajustam ISO/Shutter/
// Iris/WB na tela principal, sem precisar decorar b/n c/v d/f w/q (que
// continuam funcionando, para quem já tem o hábito).
static int g_mainSel = 0;   // 0=ISO 1=SH 2=IRIS 3=WB

// ---- Tela de INICIO (menu principal) ---------------------------------------
// Boot cai aqui: Conectar / Configuracoes / Sobre. A tecla ` volta pra cá de
// qualquer lugar (app, config, picker, sobre) — e daqui, ` fecha (volta ao app).
enum HomeMode { HOME_OFF, HOME_MENU, HOME_ABOUT };
static HomeMode g_home = HOME_MENU;
static int  g_homeSel = 0;
static bool g_settingsFromHome = false;   // config aberta pelo menu inicial?

// ---- Câmeras cadastradas (v3.8) --------------------------------------------
// A tela inicial é uma LISTA de câmeras (estilo RED Control): cada uma conecta
// com 1 toque (senha lembrada). "+ Nova camera" cadastra (escaneia -> senha ->
// apelido). Boot AUTO-conecta se houver exatamente 1 cadastrada.
static std::vector<storage::SavedCam> g_cams;
static void refreshCams() { g_cams.clear(); g_store.listCams(g_cams); }

// ---- Cadastro/seleção de Wi-Fi (o "+ Nova camera") -------------------------
// Escaneia as redes, o usuário escolhe, digita a SENHA e o APELIDO -> salva.
enum PkMode { PK_OFF, PK_SCAN, PK_LIST, PK_PASS, PK_TYPESSID, PK_NICK };
struct Picker {
  PkMode mode = PK_OFF;
  std::vector<String> items;   // rótulos exibidos (SSID + marcador)
  std::vector<String> ssids;   // SSID real por item ("" = ação [Rescan])
  int sel = 0;
  String chosen, pass, typed, nick;
  String renameSsid;           // != "" => editando o apelido de uma já cadastrada
};
static Picker g_pk;

static bool isPlaceholderSsid(const String& s) {
  return s.length() == 0 || s.startsWith("DIRECT-xx");
}

static void pickerEnter() {
  g_ctrl.setEnabled(false);      // rede ociosa durante a seleção
  g_pk.mode = PK_SCAN;
  g_pk.sel = 0;
  g_pk.renameSsid = "";          // cadastro de câmera nova
  g_lastSig = 0;
}

// Abre o editor de APELIDO de uma câmera JÁ cadastrada (renomear pela inicial).
static void nickEditorEnter(const storage::SavedCam& c) {
  g_pk.mode = PK_NICK;
  g_pk.renameSsid = c.ssid;
  g_pk.chosen = c.ssid;
  g_pk.pass = c.pass;
  g_pk.nick = c.nick;
  g_lastSig = 0;
}

static void pickerScan() {
  String last, lp; g_store.loadWifi(last, lp);
  std::vector<String> saved; g_store.listSavedSsids(saved);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  int n = WiFi.scanNetworks();
  g_pk.items.clear(); g_pk.ssids.clear();
  auto add = [&](const String& ssid, const char* tag) {
    for (auto& e : g_pk.ssids) if (e == ssid) return;   // dedup
    g_pk.ssids.push_back(ssid);
    g_pk.items.push_back(ssid + tag);
  };
  for (int i = 0; i < n; ++i) {
    String ss = WiFi.SSID(i);
    if (!ss.length()) continue;
    bool sv = false; for (auto& s : saved) if (s == ss) sv = true;
    add(ss, sv ? "  *" : "");
  }
  for (auto& s : saved) add(s, "  * (salva, fora)");   // salvas fora do alcance
  g_pk.ssids.push_back(""); g_pk.items.push_back("[ Rescan ]");
  WiFi.scanDelete();
  g_pk.sel = 0;                                          // pré-seleciona a última rede
  for (size_t i = 0; i < g_pk.ssids.size(); ++i) if (g_pk.ssids[i] == last) { g_pk.sel = int(i); break; }
  g_pk.mode = PK_LIST;
  g_lastSig = 0;
}

// Conecta numa câmera (cadastrada ou recém-cadastrada). NÃO mexe no cadastro.
static void pickerConnect(const String& ssid, const String& pass) {
  g_store.saveWifi(ssid, pass);                          // marca como a última (mantém apelido)
  g_ctrl.configure(ssid, pass, g_guid, "Cardputer-FX30");
  g_pk.mode = PK_OFF;
  g_home = HOME_OFF;
  g_ctrl.setEnabled(true);
  g_queue.post(core::Command::CONNECT);
  g_lastSig = 0;
}

// Fecha o cadastro: salva a câmera (SSID+senha+apelido) e conecta.
static void pickerFinish() {
  String nk = g_pk.nick.length() ? g_pk.nick : storage::Store::defaultNick(g_pk.chosen);
  g_store.saveCam(g_pk.chosen, g_pk.pass, nk);
  refreshCams();
  pickerConnect(g_pk.chosen, g_pk.pass);
}

// Uma tecla no cadastro: LIST (escolhe SSID) -> PASS (senha) -> NICK (apelido).
static void pickerKey(char c) {
  if (c == '`') { g_pk.mode = PK_OFF; g_home = HOME_MENU; g_lastSig = 0; return; }  // cancela -> inicio
  if (g_pk.mode == PK_LIST && !g_pk.items.empty()) {
    int N = int(g_pk.items.size());
    if (c == ';')      g_pk.sel = (g_pk.sel + N - 1) % N;
    else if (c == '.') g_pk.sel = (g_pk.sel + 1) % N;
    else if (c == 'k') { g_pk.mode = PK_TYPESSID; g_pk.typed = ""; }
    else if (c == '\r') {
      String ss = g_pk.ssids[g_pk.sel];
      if (ss.length() == 0) g_pk.mode = PK_SCAN;         // [Rescan]
      else {                                             // escolheu -> senha (pré-preenche se conhecida)
        g_pk.chosen = ss;
        g_pk.pass = g_store.findSavedPass(ss);
        g_pk.nick = storage::Store::defaultNick(ss);
        g_pk.mode = PK_PASS;
      }
    }
  } else if (g_pk.mode == PK_PASS) {
    if (c == '\r')       { g_pk.mode = PK_NICK; }        // senha -> apelido
    else if (c == '\b') { if (g_pk.pass.length()) g_pk.pass.remove(g_pk.pass.length() - 1); }
    else if (c >= 32 && c < 127 && g_pk.pass.length() < 63) g_pk.pass += c;
  } else if (g_pk.mode == PK_NICK) {
    if (c == '\r') {
      if (g_pk.renameSsid.length()) {                    // renomear câmera existente
        String nk = g_pk.nick.length() ? g_pk.nick : storage::Store::defaultNick(g_pk.chosen);
        g_store.saveCam(g_pk.renameSsid, g_pk.pass, nk);
        refreshCams();
        g_pk.mode = PK_OFF; g_home = HOME_MENU;
      } else {
        pickerFinish();                                  // cadastro novo -> salva + conecta
      }
    } else if (c == '\b') { if (g_pk.nick.length()) g_pk.nick.remove(g_pk.nick.length() - 1); }
    else if (c >= 32 && c < 127 && g_pk.nick.length() < 16) g_pk.nick += c;
  } else if (g_pk.mode == PK_TYPESSID) {
    if (c == '\r' && g_pk.typed.length()) {
      g_pk.chosen = g_pk.typed;
      g_pk.pass = g_store.findSavedPass(g_pk.chosen);
      g_pk.nick = storage::Store::defaultNick(g_pk.chosen);
      g_pk.mode = PK_PASS;
    } else if (c == '\b') { if (g_pk.typed.length()) g_pk.typed.remove(g_pk.typed.length() - 1); }
    else if (c >= 32 && c < 127 && g_pk.typed.length() < 63) g_pk.typed += c;
  }
  g_lastSig = 0;
}

// ---- Menu Vídeo (v3.0) ------------------------------------------------------
// Dois níveis: lista de itens (fps/formato/...) -> lista de valores VÁLIDOS
// AGORA (enum lido ao vivo). Enter aplica via 0x9205 (Command::VIDEO_SET).
struct VideoMenu { bool open = false; bool inList = false; int sel = 0; int lsel = 0; };
static VideoMenu g_vm;

// Editor de TC (v3.4): digita hhmmssff no teclado -> injeta no D0D3.
static bool   g_tcEdit = false;
static String g_tcDigits;
static void uiToast(const char* msg);   // definido adiante

static void tcEditorKey(char c, const core::CameraSnapshot& s) {
  if (c == '`') { g_tcEdit = false; g_lastSig = 0; return; }
  if (c >= '0' && c <= '9' && g_tcDigits.length() < 8) g_tcDigits += c;
  else if (c == '\b' && g_tcDigits.length()) g_tcDigits.remove(g_tcDigits.length() - 1);
  else if (c == '\r') {
    // Completa com zeros à direita (ex. "0102" -> 01:02:00:00) e valida.
    String d = g_tcDigits;
    while (d.length() < 8) d += '0';
    uint32_t hh = (d[0]-'0')*10 + (d[1]-'0'), mm = (d[2]-'0')*10 + (d[3]-'0');
    uint32_t ss = (d[4]-'0')*10 + (d[5]-'0'), ff = (d[6]-'0')*10 + (d[7]-'0');
    if (hh > 23 || mm > 59 || ss > 59 || ff > 119) { uiToast("TC invalido"); return; }
    // type do D0D3 vem do item do menu (u32 no dump real).
    uint16_t type = 0x0006;
    for (uint8_t i = 0; i < s.videoCount; ++i)
      if (s.video[i].code == 0xD0D3) type = s.video[i].type;
    g_state.requestSet(0xD0D3, type, int64_t((hh << 24) | (mm << 16) | (ss << 8) | ff));
    g_queue.post(core::Command::VIDEO_SET);
    g_tcEdit = false;
  }
  g_lastSig = 0;
}

static void videoMenuKey(char c, const core::CameraSnapshot& s) {
  if (c == 'r' || (c == '`' && !g_vm.inList)) { g_vm.open = false; g_lastSig = 0; return; }
  if (!g_vm.inList) {
    int N = s.videoCount ? s.videoCount : 1;
    if (c == ';')      g_vm.sel = (g_vm.sel + N - 1) % N;
    else if (c == '.') g_vm.sel = (g_vm.sel + 1) % N;
    else if (c == '\r' && s.videoCount) {
      g_vm.inList = true;
      // pré-seleciona o valor ATUAL da câmera na lista
      const core::VideoItem& it = s.video[g_vm.sel];
      g_vm.lsel = 0;
      for (int i = 0; i < it.nOpts; ++i)
        if (it.opts[i] == it.current) { g_vm.lsel = i; break; }
    }
  } else {
    const core::VideoItem& it = s.video[g_vm.sel];
    int N = it.nOpts ? it.nOpts : 1;
    if (c == ';')      g_vm.lsel = (g_vm.lsel + N - 1) % N;
    else if (c == '.') g_vm.lsel = (g_vm.lsel + 1) % N;
    else if (c == '`') g_vm.inList = false;
    else if (c == '\r' && it.nOpts) {
      if (it.opts[g_vm.lsel] == core::kTcTypeIn) {
        // "Digitar TC...": abre o editor em vez de setar (tratado na UI).
        g_tcEdit = true; g_tcDigits = ""; g_vm.inList = false;
      } else {
        g_state.requestSet(it.code, it.type, it.opts[g_vm.lsel]);
        g_queue.post(core::Command::VIDEO_SET);
        g_vm.inList = false;   // volta pro nível 1; o poll traz o valor confirmado
      }
    }
  }
  g_lastSig = 0;
}

// ---- Configurações (menu) + tela de descanso -------------------------------
static core::Settings g_settings;
static bool  g_settingsMode = false;
static int   g_settingsSel = 0;
static uint32_t g_lastActivityMs = 0;   // p/ o temporizador de descanso
static bool  g_asleep = false;          // tela de descanso ativa (backlight off)

static void applySettings() {
  g_disp.setBrightnessPct(g_settings.brightness);
  hal::color::ACCENT = g_settings.accentColor();
  g_lastSig = 0;                         // força repaint com a cor nova
}

// Uma tecla no menu de configurações: ;/. move, ,// ajusta, e/` sai (salva).
static void settingsKey(char c) {
  const int N = 5;
  if (c == ';')        g_settingsSel = (g_settingsSel + N - 1) % N;   // cima
  else if (c == '.')   g_settingsSel = (g_settingsSel + 1) % N;       // baixo
  else if (c == ',' || c == '/') {                                    // esq/dir
    int dir = (c == '/') ? +1 : -1;
    switch (g_settingsSel) {
      case 0: g_settings.brightness = uint8_t(constrain(g_settings.brightness + dir * 10, 10, 100));
              g_disp.setBrightnessPct(g_settings.brightness); break;
      case 1: g_settings.accentIdx = uint8_t((g_settings.accentIdx + core::kAccentCount + dir) % core::kAccentCount);
              hal::color::ACCENT = g_settings.accentColor(); break;
      case 2: g_settings.sleepIdx = uint8_t((g_settings.sleepIdx + core::kSleepCount + dir) % core::kSleepCount); break;
      default: break;   // frame rate / conexão = read-only
    }
  } else if (c == 'e' || c == '`') {                                  // sair + salvar
    g_store.saveSettings(g_settings);
    g_settingsMode = false;
    if (g_settingsFromHome) { g_settingsFromHome = false; g_home = HOME_MENU; }
  }
  g_lastSig = 0;
}

// Tela de INICIO (v3.8): lista = [câmeras...] + Nova + Configuracoes + Sobre.
//  ;/. move · Enter age · k renomeia câmera · Backspace esquece câmera · ` fecha
static void homeKey(char c) {
  const int nc = int(g_cams.size());
  const int N  = nc + 3;                 // + Nova, Config, Sobre
  const int iNova = nc, iCfg = nc + 1, iSobre = nc + 2;
  if (c == ';')      g_homeSel = (g_homeSel + N - 1) % N;
  else if (c == '.') g_homeSel = (g_homeSel + 1) % N;
  else if (c == '`') g_home = HOME_OFF;                     // fecha o menu
  else if (c == 'k' && g_homeSel < nc) {                    // renomear câmera
    g_home = HOME_OFF; nickEditorEnter(g_cams[g_homeSel]);
  } else if (c == '\b' && g_homeSel < nc) {                 // esquecer câmera
    g_store.deleteCam(g_cams[g_homeSel].ssid);
    refreshCams();
    if (g_homeSel >= int(g_cams.size()) + 3) g_homeSel = 0;
    uiToast("camera esquecida");
  } else if (c == '\r') {
    if (g_homeSel < nc) {                                   // conecta a câmera
      pickerConnect(g_cams[g_homeSel].ssid, g_cams[g_homeSel].pass);
    } else if (g_homeSel == iNova) {                        // + Nova camera
      g_home = HOME_OFF; pickerEnter();
    } else if (g_homeSel == iCfg) {                         // Configuracoes
      g_home = HOME_OFF; g_settingsFromHome = true;
      g_settingsMode = true; g_settingsSel = 0;
    } else if (g_homeSel == iSobre) {                       // Sobre
      g_home = HOME_ABOUT;
    }
  }
  g_lastSig = 0;
}


// Hash FNV-1a dos campos visíveis: só repinta quando algo muda de verdade.
static uint32_t snapshotSig(const core::CameraSnapshot& s) {
  uint32_t h = 2166136261u;
  auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
  auto mixStr = [&](const String& str) { for (char c : str) mix(uint8_t(c)); };
  mix(uint32_t(s.phase)); mix(g_uiProps); mix(g_help); mix(s.recording);
  mix(g_mainSel); mix(s.playback);   // v3.5: cursor de setas + modo Playback
  mix(g_settingsMode); mix(g_settingsSel); mix(g_settings.brightness);
  mix(g_settings.accentIdx); mix(g_settings.sleepIdx); mixStr(s.model); mixStr(s.firmware);
  mix(g_pk.mode); mix(g_pk.sel); mixStr(g_pk.chosen); mixStr(g_pk.pass); mixStr(g_pk.typed);
  mix(g_pk.items.size());
  mix(g_home); mix(g_homeSel); mix(g_cams.size());
  // v3.0: menu Vídeo + readouts do rodapé — repinta quando o poll confirma.
  mix(g_vm.open); mix(g_vm.inList); mix(g_vm.sel); mix(g_vm.lsel);
  mix(g_tcEdit); mixStr(g_tcDigits);
  mix(s.videoCount);
  for (uint8_t i = 0; i < s.videoCount; ++i) {
    mix(uint32_t(s.video[i].current)); mix(s.video[i].nOpts);
  }
  mix(uint32_t(s.fpsVal)); mix(uint32_t(s.fmtVal)); mix(uint32_t(s.lutVal));
  mix(s.recSeconds); mix(s.zoomPos); mix(s.tcVal); mix(uint32_t(s.camBattery));
  // Alerta de bateria <=5% pisca 1x/s: inclui o segundo no hash p/ repintar.
  if (s.camBattery >= 0 && s.camBattery <= 5) mix(millis() / 1000u);
  mixStr(s.status); mixStr(s.iso); mixStr(s.shutter); mixStr(s.iris); mixStr(s.wb);
  // Bateria QUANTIZADA a 10% — o ADC oscila ±1% a cada leitura; incluir o valor
  // cru fazia o hash mudar todo frame -> repaint sem parar -> tela piscando.
  mix(s.battery < 0 ? 0u : uint32_t(s.battery / 10));
  // Props só disparam repaint NA tela de props (senão os valores ao vivo da
  // câmera repintavam a tela principal a cada poll de status).
  if (g_uiProps)
    for (uint8_t i = 0; i < s.propCount; ++i) { mix(s.props[i].value); mix(s.props[i].changed); }
  if (s.recording) mix((millis() - s.recStartMs) / 1000);  // tick do cronômetro
  return h;
}

// GUID do host derivado do MAC (estável entre reboots).
static void makeGuid() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  memcpy(g_guid, "FX30CARDPUTER-", 14);
  g_guid[14] = mac[4];
  g_guid[15] = mac[5];
}

// Toast seguro: em Live View a task de REDE é dona do display (toast junto
// com drawJpg = deadlock do SPI, visto no HW); fora do LV, desenha sob lock.
static void uiToast(const char* msg) {
  bool lv = false, pb = false;
  g_state.displayOwner(lv, pb);        // acessor leve (não copia 3KB p/ stack)
  if (lv || pb) return;                // rede é dona do display nesses modos
  g_disp.lock();
  g_screen.toast(msg);
  g_disp.present();
  g_disp.unlock();
}

// Traduz uma tecla em comando/ação de UI.
static void onKey(char c) {
  switch (c) {
    case 'a': g_queue.post(core::Command::REC_TOGGLE); break;
    case 'b': g_queue.post(core::Command::ISO_UP);
              uiToast("ISO +1");          break;
    case 'n': g_queue.post(core::Command::ISO_DOWN);
              uiToast("ISO -1");          break;
    case 'c': g_queue.post(core::Command::SHUTTER_UP);
              uiToast("SHUTTER +1");      break;
    case 'v': g_queue.post(core::Command::SHUTTER_DOWN);
              uiToast("SHUTTER -1");      break;
    case 'd': g_queue.post(core::Command::IRIS_UP);
              uiToast("IRIS +1 (fecha)"); break;
    case 'f': g_queue.post(core::Command::IRIS_DOWN);
              uiToast("IRIS -1 (abre)");  break;
    case 'e': g_settingsMode = true; g_settingsSel = 0; g_lastSig = 0; break;  // menu config
    case 'k': pickerEnter();  break;   // menu de conexão (trocar/escolher Wi-Fi)
    case 'p': g_queue.post(core::Command::RE_TOGGLE);
              uiToast("RE serial on/off"); break;
    case 'w': g_queue.post(core::Command::WB_UP);
              uiToast("WB +100K");         break;
    case 'q': g_queue.post(core::Command::WB_DOWN);
              uiToast("WB -100K");         break;
    case 'g': g_queue.post(core::Command::LV_TOGGLE);
              uiToast("Live View...");     break;
    case 'm': g_uiProps = !g_uiProps;             break;  // alterna tela de props
    case 'h': g_queue.post(core::Command::DUMP_PROPS);
              uiToast("dump props -> SD"); break;
    case 'x': g_queue.post(core::Command::AUTOFOCUS);
              uiToast("AF (0xD2C1)...");   break;
    case 's': g_queue.post(core::Command::SHUTTER);
              uiToast("still (0xD2C2)...");break;
    case 'r': g_vm.open = true; g_vm.inList = false; g_vm.sel = 0;
              g_lastSig = 0;               break;   // menu Vídeo (v3.0)
    case '[': g_queue.post(core::Command::ZOOM_OUT);
              uiToast("zoom -");           break;
    case ']': g_queue.post(core::Command::ZOOM_IN);
              uiToast("zoom +");           break;
    case '3': g_queue.post(core::Command::SDIO_VER_TOGGLE);   // fallback v300<->v200
              uiToast("SDIO v300<->v200"); break;
    case 'o': g_queue.post(core::Command::SDIO_PROBE);        // RE: caca ao TC real
              uiToast("sonda SDIO (RE)...");  break;
    case 'i': g_queue.post(core::Command::PLAYBACK_TOGGLE);
              uiToast("Playback...");      break;
    default: break;
  }
}

// Setas na tela principal (v3.5): ;/. troca ISO<->SH<->IRIS<->WB (cima/baixo);
// ,// ajusta o campo selecionado -1/+1 passo (mesmo Command das teclas antigas
// b/n c/v d/f w/q). Espelha o padrão já usado em settingsKey().
static void mainNavKey(char c) {
  if (c == ';')      g_mainSel = (g_mainSel + 3) % 4;
  else if (c == '.') g_mainSel = (g_mainSel + 1) % 4;
  else if (c == ',' || c == '/') {
    bool up = (c == '/');
    switch (g_mainSel) {
      case 0: g_queue.post(up ? core::Command::ISO_UP : core::Command::ISO_DOWN);
              uiToast(up ? "ISO +1" : "ISO -1");                       break;
      case 1: g_queue.post(up ? core::Command::SHUTTER_UP : core::Command::SHUTTER_DOWN);
              uiToast(up ? "SHUTTER +1" : "SHUTTER -1");               break;
      case 2: g_queue.post(up ? core::Command::IRIS_UP : core::Command::IRIS_DOWN);
              uiToast(up ? "IRIS +1 (fecha)" : "IRIS -1 (abre)");      break;
      default: g_queue.post(up ? core::Command::WB_UP : core::Command::WB_DOWN);
              uiToast(up ? "WB +100K" : "WB -100K");                   break;
    }
  }
  g_lastSig = 0;
}

// Setas no Playback (v3.5): ;/. ou ,// andam pro item anterior/próximo
// (aceita os dois pares — não hà "ajuste de valor" aqui, só navegação).
// ` fecha o Playback E volta pra tela de início (mesmo padrão do Live View).
static void playbackKey(char c) {
  if (c == '`') {
    g_queue.post(core::Command::PLAYBACK_TOGGLE);
    g_home = HOME_MENU; g_homeSel = 0; g_lastSig = 0;
    return;
  }
  if (c == ';' || c == ',')      g_queue.post(core::Command::PLAYBACK_PREV);
  else if (c == '.' || c == '/') g_queue.post(core::Command::PLAYBACK_NEXT);
  g_lastSig = 0;
}

// Renderiza conforme a fase atual (chamado pelo loop de UI).
static void render(const core::CameraSnapshot& s) {
  // M6: em Live View a task de REDE desenha os frames; a UI não toca no
  // display (evita corrida). Teclas continuam funcionando (g = sair).
  if (s.liveView) return;
  // v3.5 (Playback experimental): mesma regra — a rede desenha a miniatura.
  if (s.playback) return;

  if (g_home == HOME_MENU) {
    // Monta os rótulos: câmeras + ações (nCams p/ a UI marcar as câmeras).
    std::vector<String> items;
    for (auto& c : g_cams) items.push_back(c.nick);
    items.push_back("+ Nova camera");
    items.push_back("Configuracoes");
    items.push_back("Sobre");
    g_screen.drawHome(items, int(g_cams.size()), g_homeSel); return;
  }
  if (g_home == HOME_ABOUT) { g_screen.drawAbout();         return; }

  if (g_pk.mode == PK_SCAN || g_pk.mode == PK_LIST) {
    g_screen.drawWifiList(g_pk.items, g_pk.sel, g_pk.mode == PK_SCAN); return;
  }
  if (g_pk.mode == PK_PASS)    { g_screen.drawSetup(g_pk.chosen, g_pk.pass, 1); return; }
  if (g_pk.mode == PK_TYPESSID){ g_screen.drawSetup(g_pk.typed,  "",        0); return; }
  if (g_pk.mode == PK_NICK)    { g_screen.drawNick(g_pk.chosen, g_pk.nick, g_pk.renameSsid.length() > 0); return; }
  if (g_settingsMode)    { g_screen.drawSettings(g_settings, g_settingsSel, s); return; }
  if (g_tcEdit)          { g_screen.drawTcEditor(g_tcDigits); return; }
  if (g_vm.open)         { g_screen.drawVideoMenu(s, g_vm.sel, g_vm.inList, g_vm.lsel); return; }
  if (g_help)            { g_screen.drawHelp(); return; }

  switch (s.phase) {
    case core::Phase::BOOT:
    case core::Phase::WIFI:
    case core::Phase::CONNECT:
      g_screen.drawConnecting(s.status.length() ? s.status.c_str()
                                                : "Conectando...");
      break;
    case core::Phase::READY:
      if (g_uiProps) g_screen.drawProps(s);
      else           g_screen.drawMain(s, g_mainSel);
      break;
    case core::Phase::ERROR:
      g_screen.drawError(s.status);
      break;
  }
}

// ---- Arduino ----------------------------------------------------------------
void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  Serial.setTxBufferSize(2048);   // segura o blob do [dump] sem descartar TX
  Serial.begin(115200);
  delay(200);
  Serial.println("\n[boot] FX30 Controller v3.5 — monitor serial 115200 (logs [net]/[stat]/[ctrl]).");
  g_disp.begin();
  makeGuid();

  g_state.begin();
  g_queue.begin();
  g_store.begin();
  g_store.loadSettings(g_settings);   // brilho/cor/descanso do NVS
  applySettings();
  g_lastActivityMs = millis();
  g_ctrl.setDisplay(&g_disp);   // M6: rede desenha o Live View direto na tela

  // Task de rede fixada no core 0 (a UI/loop roda no core 1). Nasce OCIOSA
  // (setEnabled(false) por padrão) — só conecta quando houver credenciais.
  // 12KB de stack: os handlers de zoom/ângulo copiam um CameraSnapshot (~3KB)
  // na stack — 8KB ficou apertado depois que o snapshot cresceu (menu Vídeo).
  xTaskCreatePinnedToCore(controller::CameraController::taskEntry, "net",
                          12288, &g_ctrl, 5, nullptr, 0);

  // Semeia a câmera do build como cadastrada se o NVS ainda estiver vazio.
  String ssid, pass;
  if (!g_store.loadWifi(ssid, pass) && !isPlaceholderSsid(CAM_SSID)) {
    g_store.saveCam(CAM_SSID, CAM_PASS, storage::Store::defaultNick(CAM_SSID));
  }
  refreshCams();

  // Boot (v3.8): AUTO-conecta se houver EXATAMENTE 1 câmera cadastrada
  // (escolha do usuário); senão, mostra a lista da tela inicial.
  if (g_cams.size() == 1) {
    pickerConnect(g_cams[0].ssid, g_cams[0].pass);   // já deixa HOME_OFF
  } else {
    g_home = HOME_MENU;
    g_homeSel = 0;
  }
}

void loop() {
  M5Cardputer.update();

  // v3.1: LED de REC — vermelho enquanto grava (estado local OU REC do corpo
  // via D215). Roda ANTES do early-return do descanso: continua funcionando
  // com o monitor apagado (é o ponto: saber que está gravando sem ligar a tela).
  {
    static bool ledRec = false;
    bool rec = g_state.recordingNow();   // acessor leve (não copia 3KB p/ stack)
    if (rec != ledRec) {
      ledRec = rec;
      neopixelWrite(kRecLedPin, rec ? 80 : 0, 0, 0);
    }
  }

  // v3.1: botão lateral (G0/BtnA, ao lado da tela) liga/desliga o monitor —
  // economia de bateria em set. Qualquer tecla também acorda (lógica abaixo).
  if (M5Cardputer.BtnA.wasPressed()) {
    g_asleep = !g_asleep;
    g_disp.setBrightnessPct(g_asleep ? 0 : g_settings.brightness);
    g_lastActivityMs = millis();
    g_lastSig = 0;
  }

  // Teclado -> roteado por modo: descanso > setup Wi-Fi > config > ajuda > normal.
  char c;
  bool key = g_kb.poll(c);
  if (key) {
    g_lastActivityMs = millis();
    if (g_asleep) {                       // acorda: restaura brilho, ignora a tecla
      g_asleep = false;
      g_disp.setBrightnessPct(g_settings.brightness);
      g_lastSig = 0;
    } else if (g_home == HOME_ABOUT) { g_home = HOME_MENU; g_lastSig = 0; }  // Sobre: tecla volta
    else if (g_home == HOME_MENU)  homeKey(c);
    else if (g_pk.mode != PK_OFF)  pickerKey(c);
    else if (g_settingsMode)       settingsKey(c);
    else if (g_tcEdit)             tcEditorKey(c, g_state.snapshot());
    else if (g_vm.open)            videoMenuKey(c, g_state.snapshot());
    else if (g_state.snapshot().playback) playbackKey(c);   // v3.5
    else if (c == '?')           { g_help = !g_help; g_lastSig = 0; }
    else if (g_help)             { g_help = false; g_lastSig = 0; }
    else if (c == '`')           {                       // volta pra tela de inicio
      if (g_state.snapshot().liveView) g_queue.post(core::Command::LV_TOGGLE);
      g_home = HOME_MENU; g_homeSel = 0; g_lastSig = 0;
    }
    // v3.5: setas (;/.,,//) navegam+ajustam ISO/Shutter/Iris/WB na tela
    // principal (fora do browser de props, que ainda não usa essas teclas).
    else if (!g_uiProps && (c == ';' || c == '.' || c == ',' || c == '/')) {
      mainNavKey(c);
    }
    else                         { onKey(c); g_toastMs = millis(); }
  }

  // Tela de descanso: após o tempo configurado sem tecla, apaga o backlight
  // (economia + anti burn-in). Não dorme durante o Live View/Playback nem na config.
  if (!g_asleep && !g_settingsMode && !g_vm.open && g_pk.mode == PK_OFF && g_settings.sleepSec() > 0 &&
      !g_state.snapshot().liveView && !g_state.snapshot().playback &&
      millis() - g_lastActivityMs > uint32_t(g_settings.sleepSec()) * 1000) {
    g_asleep = true;
    g_disp.setBrightnessPct(0);
  }
  if (g_asleep) { delay(40); return; }    // dormindo: nada a desenhar

  // Snapshot de estado + atualização do nível de bateria local.
  int bat = g_power.batteryPercent();
  g_state.update([&](core::CameraSnapshot& s){ s.battery = bat; });
  core::CameraSnapshot s = g_state.snapshot();

  // Toast expira: força um repaint p/ limpar a faixa (~1.5 s depois da tecla).
  if (g_toastMs && millis() - g_toastMs > 1500) { g_toastMs = 0; g_lastSig = 0; }

  // Anti-flicker: repinta SÓ quando o conteúdo visível muda (hash) — nada de
  // fillScreen a cada 500 ms. Em REC o hash inclui o segundo do cronômetro.
  uint32_t sig = snapshotSig(s);
  if (sig != g_lastSig) {
    g_disp.lock();          // display compartilhado com a task de rede (LV/Playback)
    render(s);
    // LV/Playback: a rede é dona do display e já manda o próprio present();
    // render() nem desenha nesses modos (early return) — não pisar no frame dela.
    if (!s.liveView && !s.playback) g_disp.present();
    g_disp.unlock();
    g_lastPhase = s.phase;
    g_lastSig = sig;
  }

  // Scan de Wi-Fi (bloqueia ~2-4s): roda DEPOIS de renderizar o "buscando",
  // e transiciona p/ a lista. Fica aqui p/ a tela mostrar o estado antes.
  if (g_pk.mode == PK_SCAN) pickerScan();

  delay(20);  // a UI cede CPU; a task de rede trabalha em paralelo.
}
