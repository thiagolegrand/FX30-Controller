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

static uint8_t g_guid[16] = {0};
static core::Phase g_lastPhase = core::Phase::BOOT;
static uint32_t g_lastSig = 0;   // hash do último frame desenhado (anti-flicker)
static uint32_t g_toastMs = 0;   // quando o último toast foi mostrado
static bool g_uiProps = false;   // tela do browser de props (tecla m)

// Hash FNV-1a dos campos visíveis: só repinta quando algo muda de verdade.
static uint32_t snapshotSig(const core::CameraSnapshot& s) {
  uint32_t h = 2166136261u;
  auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
  auto mixStr = [&](const String& str) { for (char c : str) mix(uint8_t(c)); };
  mix(uint32_t(s.phase)); mix(g_uiProps); mix(s.recording); mix(uint32_t(s.battery));
  mixStr(s.status); mixStr(s.iso); mixStr(s.shutter); mixStr(s.iris); mixStr(s.wb);
  for (uint8_t i = 0; i < s.propCount; ++i) {
    mix(s.props[i].code); mix(s.props[i].value); mix(s.props[i].changed);
  }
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
  if (g_state.snapshot().liveView) return;
  g_disp.lock();
  g_screen.toast(msg);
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
    case 'e': uiToast("MENU (M5)");       break;
    case 'p': g_queue.post(core::Command::RE_TOGGLE);
              uiToast("RE serial on/off"); break;
    case 'w': g_queue.post(core::Command::WB_UP);
              uiToast("WB +100K");         break;
    case 'q': g_queue.post(core::Command::WB_DOWN);
              uiToast("WB -100K");         break;
    case 'y': g_queue.post(core::Command::D200_UP);
              uiToast("D200 +1 (exp)");    break;
    case 't': g_queue.post(core::Command::D200_DOWN);
              uiToast("D200 -1 (exp)");    break;
    case 'g': g_queue.post(core::Command::LV_TOGGLE);
              uiToast("Live View...");     break;
    case 'm': g_uiProps = !g_uiProps;             break;  // alterna tela de props
    case 'h': g_queue.post(core::Command::DUMP_PROPS);
              uiToast("dump props -> SD"); break;
    case 'x': g_queue.post(core::Command::AUTOFOCUS);
              uiToast("AF (0xD2C1)...");   break;
    case 's': g_queue.post(core::Command::SHUTTER);
              uiToast("still (0xD2C2)...");break;
    case '`': g_queue.post(core::Command::CONNECT);
              uiToast("reconectando...");  break;
    default: break;
  }
}

// Renderiza conforme a fase atual (chamado pelo loop de UI).
static void render(const core::CameraSnapshot& s) {
  // M6: em Live View a task de REDE desenha os frames; a UI não toca no
  // display (evita corrida). Teclas continuam funcionando (g = sair).
  if (s.liveView) return;

  switch (s.phase) {
    case core::Phase::BOOT:
    case core::Phase::WIFI:
    case core::Phase::CONNECT:
      g_screen.drawConnecting(s.status.length() ? s.status.c_str()
                                                : "Conectando...");
      break;
    case core::Phase::READY:
      if (g_uiProps) g_screen.drawProps(s);
      else           g_screen.drawMain(s);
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
  Serial.println("\n[boot] FX30 Controller v1.2 — monitor serial ativo (diagnostico de rede).");
  g_disp.begin();
  makeGuid();

  g_state.begin();
  g_queue.begin();
  g_store.begin();

  // Credenciais: NVS tem prioridade; senão usa o fallback compilado.
  String ssid, pass;
  if (!g_store.loadWifi(ssid, pass)) { ssid = CAM_SSID; pass = CAM_PASS; }
  g_ctrl.configure(ssid, pass, g_guid, "Cardputer-FX30");
  g_ctrl.setDisplay(&g_disp);   // M6: rede desenha o Live View direto na tela

  // Task de rede fixada no core 0 (a UI/loop roda no core 1).
  xTaskCreatePinnedToCore(controller::CameraController::taskEntry, "net",
                          8192, &g_ctrl, 5, nullptr, 0);

  // Pede a conexão inicial.
  g_queue.post(core::Command::CONNECT);
}

void loop() {
  M5Cardputer.update();

  // Teclado -> comandos/ações.
  char c;
  if (g_kb.poll(c)) { onKey(c); g_toastMs = millis(); }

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
    g_disp.lock();          // display compartilhado com a task de rede (LV)
    render(s);
    g_disp.unlock();
    g_lastPhase = s.phase;
    g_lastSig = sig;
  }

  delay(20);  // a UI cede CPU; a task de rede trabalha em paralelo.
}
