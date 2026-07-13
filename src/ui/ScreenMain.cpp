// =============================================================================
//  ScreenMain.cpp — implementação do desenho da tela principal.
// =============================================================================
#include "ui/ScreenMain.h"

namespace ui {

using namespace hal::color;

void ScreenMain::header(const char* right, uint16_t rightCol) {
  auto& d = _d.gfx();
  d.fillRect(0, 0, d.width(), 16, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 4);
  d.print("SONY FX30");
  d.setTextColor(rightCol, BAR);
  int w = d.textWidth(right);
  d.setCursor(d.width() - w - 4, 4);
  d.print(right);
}

void ScreenMain::drawConnecting(const char* msg) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  header("...", DIM);
  d.setTextColor(TXT, BG);
  d.setCursor(6, 40);
  d.print(msg);
  d.setTextColor(DIM, BG);
  d.setCursor(6, 70);
  d.print("Autent. Acesso = OFF na camera");
}

void ScreenMain::drawError(const String& msg) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  header("ERRO", REC);
  d.setTextColor(TXT, BG);
  d.setCursor(6, 34); d.print(msg);
  d.setTextColor(DIM, BG);
  d.setCursor(6, 64); d.print("Verifique SSID/senha e Wi-Fi");
  d.setCursor(6, 78); d.print("Direct. Tecla ` = tela de inicio");
}

void ScreenMain::drawMain(const core::CameraSnapshot& s) {
  auto& d = _d.gfx();
  d.fillScreen(BG);

  // ---- Barra superior: REC (com cronômetro) ou modelo conectado ------------
  if (s.recording) {
    d.fillRect(0, 0, d.width(), 18, REC);
    d.setTextColor(TXT, REC);
    d.setCursor(4, 5);
    uint32_t el = s.recStartMs ? (millis() - s.recStartMs) / 1000 : 0;
    d.printf("\x07 REC  %02u:%02u", (unsigned)(el / 60), (unsigned)(el % 60));
    d.setCursor(d.width() - d.textWidth(s.model.c_str()) - 4, 5);
    d.print(s.model.c_str());
  } else {
    d.fillRect(0, 0, d.width(), 18, BAR);
    d.setTextColor(ACCENT, BAR);
    d.setCursor(4, 5); d.print("SONY FX30");
    d.setTextColor(hal::color::OK, BAR);   // 'OK' qualificado (colide c/ ROM)
    int w = d.textWidth("CONNECTED");
    d.setCursor(d.width() - w - 4, 5); d.print("CONNECTED");
  }

  // ---- Valores principais em fonte GRANDE (leitura à distância) ------------
  // Duas linhas, 2 colunas: ISO | SHUTTER  //  IRIS | WB
  struct { const char* label; const String* val; } cells[4] = {
    { "ISO",  &s.iso }, { "SH",   &s.shutter },
    { "IRIS", &s.iris }, { "WB",  &s.wb },
  };
  for (int i = 0; i < 4; ++i) {
    int cx = (i % 2) ? 124 : 4;
    int cy = (i / 2) ? 72 : 26;
    d.setTextSize(1);
    d.setTextColor(DIM, BG);
    d.setCursor(cx, cy); d.print(cells[i].label);
    d.setTextSize(2);
    d.setTextColor(TXT, BG);
    d.setCursor(cx, cy + 12); d.print(cells[i].val->c_str());
  }
  d.setTextSize(1);

  // ---- Linha de contexto + rodapé -------------------------------------------
  d.setTextColor(DIM, BG);
  d.setCursor(4, 108);
  if (s.battery >= 0) d.printf("bat %d%%  fw %s", s.battery, s.firmware.c_str());
  else                d.printf("fw %s", s.firmware.c_str());

  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("a:REC b/n:ISO c/v:SH d/f:IRIS  ?:ajuda");
}

void ScreenMain::drawProps(const core::CameraSnapshot& s) {
  // Browser de props (RE no aparelho): 2 colunas x 11 linhas = 22 props.
  // Valores que mudaram no último poll ficam em destaque (ACCENT) — mude um
  // parâmetro na câmera e veja qual código pisca, sem precisar de computador.
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("PROPS (0x9209)  m:voltar");

  for (uint8_t i = 0; i < s.propCount && i < core::kMaxPropRows; ++i) {
    int col = i / 11;
    int row = i % 11;
    if (col > 1) break;                      // só 22 cabem; extra fica de fora
    int x = 4 + col * 120;
    int y = 17 + row * 10;
    d.setTextColor(DIM, BG);
    d.setCursor(x, y); d.printf("%04X", s.props[i].code);
    d.setTextColor(s.props[i].changed ? ACCENT : TXT, BG);
    d.setCursor(x + 30, y); d.printf("%lX", (unsigned long)s.props[i].value);
  }
}

void ScreenMain::drawSetup(const String& ssid, const String& pass, int field) {
  // Tela de configuração de Wi-Fi (digitação no teclado do Cardputer).
  // field 0 = SSID, 1 = senha. Campo ativo com cursor "_" e destaque.
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print(field == 0 ? "DIGITAR SSID" : "SENHA DO Wi-Fi");

  d.setTextColor(DIM, BG);
  d.setCursor(4, 22); d.print("SSID (Wi-Fi Direct Info.):");
  d.setTextColor(field == 0 ? ACCENT : TXT, BG);
  d.setCursor(8, 34); d.print(ssid.c_str());
  if (field == 0) d.print("_");

  d.setTextColor(DIM, BG);
  d.setCursor(4, 54); d.print("Senha:");
  d.setTextColor(field == 1 ? ACCENT : TXT, BG);
  d.setCursor(8, 66); d.print(pass.c_str());          // senha visível (facilita digitar)
  if (field == 1) d.print("_");

  d.setTextColor(DIM, BG);
  d.setCursor(4, 92);  d.print("Enter = proximo/salvar");
  d.setCursor(4, 104); d.print("Backspace = apaga");
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("camera: PC Remote > Wi-Fi Direct, Auth=OFF");
}

void ScreenMain::drawWifiList(const std::vector<String>& items, int sel, bool scanning) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("SELECIONE O Wi-Fi");
  d.setTextColor(DIM, BAR);
  d.setCursor(d.width() - 40, 3); d.print(scanning ? "buscando" : ";/. Enter");

  if (items.empty()) {
    d.setTextColor(DIM, BG); d.setCursor(6, 40);
    d.print(scanning ? "Procurando redes..." : "Nenhuma rede. [Rescan]");
  } else {
    // Janela de 8 itens rolando ao redor da seleção.
    int visible = 8, top = sel - visible / 2;
    if (top < 0) top = 0;
    if (top > (int)items.size() - visible) top = (int)items.size() - visible;
    if (top < 0) top = 0;
    int y = 18;
    for (int i = top; i < (int)items.size() && i < top + visible; ++i) {
      bool s = (i == sel);
      if (s) d.fillRect(0, y - 1, d.width(), 12, BAR);
      d.setTextColor(s ? ACCENT : TXT, s ? BAR : BG);
      d.setCursor(6, y); d.print(items[i].c_str());
      y += 12;
    }
  }
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("Enter=conectar  k=digitar SSID");
}

void ScreenMain::drawHome(int sel) {
  // Tela de INICIO (menu principal): Conectar / Configuracoes / Sobre.
  // Fonte grande p/ leitura à distância; item selecionado com faixa ACCENT.
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 16, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 4); d.print("SONY FX30 CONTROLLER");

  const char* items[3] = { "Conectar", "Configuracoes", "Sobre" };
  int y = 32;
  for (int i = 0; i < 3; ++i) {
    bool s = (i == sel);
    if (s) d.fillRect(0, y - 3, d.width(), 22, BAR);
    d.setTextSize(2);
    d.setTextColor(s ? ACCENT : TXT, s ? BAR : BG);
    d.setCursor(12, y); d.print(items[i]);
    y += 26;
  }
  d.setTextSize(1);
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print(";/. mover   Enter: selecionar");
}

void ScreenMain::drawAbout() {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 16, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 4); d.print("SOBRE");

  d.setTextSize(2);
  d.setTextColor(TXT, BG);
  d.setCursor(6, 22); d.print("FX30 Controller");
  d.setTextSize(1);
  d.setTextColor(ACCENT, BG);
  d.setCursor(6, 44); d.print("v2.2  -  M5Cardputer ADV (ESP32-S3)");
  d.setTextColor(DIM, BG);
  d.setCursor(6, 60); d.print("Controle da Sony FX30 (ILME-FX30)");
  d.setCursor(6, 72); d.print("via Wi-Fi Direct + PTP-IP (15740).");
  d.setCursor(6, 86); d.print("REC/AF/ISO/Shutter/Iris/WB/LiveView.");
  d.setCursor(6, 100); d.print("Tecla ? = mapa de teclas.");
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12); d.print("` = voltar ao inicio");
}

void ScreenMain::drawHelp() {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("TECLAS  (? volta)");
  struct { const char* k; const char* v; } rows[] = {
    {"a", "REC start/stop"}, {"b/n", "ISO +/-"}, {"c/v", "Shutter +/-"},
    {"d/f", "Iris +/- (abre/fecha)"}, {"w/q", "WB Kelvin +/-"},
    {"x", "Autofoco"}, {"g", "Live View"}, {"m", "Browser de props"},
    {"e", "Configuracoes"}, {"k", "Menu de conexao (Wi-Fi)"}, {"h", "Dump props"},
    {"3", "SDIO v200<->v300 (RE)"},
    {"4", "FPS 24/60/120 (D286, v300)"},
    {"`", "Tela de inicio (Conectar/Sobre)"},
  };
  int y = 18;
  for (auto& r : rows) {
    d.setTextColor(ACCENT, BG); d.setCursor(4, y);  d.print(r.k);
    d.setTextColor(TXT, BG);    d.setCursor(34, y); d.print(r.v);
    y += 10;
  }
}

void ScreenMain::drawSettings(const core::Settings& st, int sel,
                             const core::CameraSnapshot& s) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("CONFIGURACOES");
  d.setTextColor(DIM, BAR);
  d.setCursor(d.width() - 74, 3); d.print(";/. move  ,// ajusta");

  char buf[24];
  struct { const char* label; String val; } rows[5];
  snprintf(buf, sizeof(buf), "%d%%", st.brightness);           rows[0] = { "Brilho",    buf };
  rows[1] = { "Cor de destaque", core::kAccents[st.accentIdx % core::kAccentCount].name };
  if (st.sleepSec() == 0) rows[2] = { "Descanso (sleep)", "Desligado" };
  else { snprintf(buf, sizeof(buf), "%us", st.sleepSec()); rows[2] = { "Descanso (sleep)", buf }; }
  rows[3] = { "Frame rate", (s.fps == "--" ? String("(requer RE v300)") : s.fps) };
  rows[4] = { "Conexao", s.model + " fw" + s.firmware };

  int y = 22;
  for (int i = 0; i < 5; ++i) {
    bool selRow = (i == sel);
    if (selRow) { d.fillRect(0, y - 2, d.width(), 16, BAR); }
    d.setTextColor(selRow ? ACCENT : TXT, selRow ? BAR : BG);
    d.setCursor(6, y); d.print(rows[i].label);
    d.setTextColor(selRow ? TXT : DIM, selRow ? BAR : BG);
    int w = d.textWidth(rows[i].val.c_str());
    d.setCursor(d.width() - w - 6, y); d.print(rows[i].val.c_str());
    y += 18;
  }
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("e/` = sair (salva)");
}

void ScreenMain::toast(const char* msg) {
  auto& d = _d.gfx();
  d.fillRect(0, d.height() - 28, d.width(), 14, BAR);
  d.setTextColor(TXT, BAR);
  d.setCursor(4, d.height() - 26);
  d.print(msg);
}

} // namespace ui
