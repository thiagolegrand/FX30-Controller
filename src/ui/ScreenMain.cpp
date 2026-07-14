// =============================================================================
//  ScreenMain.cpp — implementação do desenho da tela principal.
// =============================================================================
#include "ui/ScreenMain.h"

namespace ui {

using namespace hal::color;

// ---- Rótulos do menu Vídeo (tabelas [CAP] em docs/RE_FX30_v300.md) ----------
static const char* videoItemName(uint16_t code) {
  switch (code) {
    case 0xD286: return "Frame rate";
    case 0xD241: return "Formato";
    case 0xD242: return "Rec setting";
    case 0xD010: return "Shutter modo";
    case 0xD00E: return "Shutter angulo";
    case 0xD22C: return "LUT";
    case 0xD0DA: return "SteadyShot";
    case 0xD0D6: return "TC Run";
    case 0xD0D3: return "TC Preset";
    default:     return "?";
  }
}

// Valor -> nome amigável; desconhecido -> hex cru (dá pra usar e mapear depois).
static String videoLabel(uint16_t code, int64_t v) {
  char buf[20];
  switch (code) {
    case 0xD286: switch (v) {
      case 0x08: return "23.98p"; case 0x09: return "29.97p";
      case 0x0A: return "59.94p"; case 0x17: return "119.88p"; } break;
    case 0xD241: switch (v) {
      case 0x0B: return "XAVC HS 4K";  case 0x08: return "XAVC S 4K";
      case 0x09: return "XAVC S HD";   case 0x0E: return "XAVC S-I 4K";
      case 0x0F: return "XAVC S-I HD"; case 0x14: return "XAVC S-I DCI 4K"; } break;
    case 0xD242: switch (v) {
      case 0x36: return "100M 4:2:2 10bit"; case 0x38: return "100M 4:2:0 8bit";
      case 0x3C: return "60M 4:2:0 8bit"; } break;
    case 0xD010: switch (v) { case 1: return "Speed"; case 2: return "Angulo"; } break;
    case 0xD00E:
      snprintf(buf, sizeof(buf), "%lld.%lld", (long long)(v / 1000),
               (long long)((v % 1000) / 100));
      return String(buf);
    case 0xD22C: switch (v) {
      case 1: return "S-Log3"; case 2: return "s709"; case 3: return "709(800%)";
      case 0x101: return "User1"; case 0x102: return "User2";
      case 0x103: return "User3"; case 0x104: return "User4"; } break;
    case 0xD0DA: switch (v) {
      case 3: return "Active"; case 2: return "Standard"; case 1: return "Off"; } break;
    case 0xD0D6: switch (v) { case 1: return "Rec Run"; case 2: return "Free Run"; } break;
    case 0xD0D3: {  // TC: hh<<24|mm<<16|ss<<8|ff (binário) [CAP 2026-07-13]
      if (v == core::kTcTypeIn) return "Digitar TC...";
      uint32_t t = uint32_t(v);
      snprintf(buf, sizeof(buf), "%02u:%02u:%02u:%02u",
               unsigned(t >> 24), unsigned((t >> 16) & 0xFF),
               unsigned((t >> 8) & 0xFF), unsigned(t & 0xFF));
      return String(buf);
    }
  }
  snprintf(buf, sizeof(buf), "0x%llX", (unsigned long long)v);
  return String(buf);
}

// Formato curto p/ o rodapé da tela principal.
static String fmtShort(int64_t v) {
  switch (v) {
    case 0x0B: return "HS4K"; case 0x08: return "S4K";  case 0x09: return "SHD";
    case 0x0E: return "SI4K"; case 0x0F: return "SIHD"; case 0x14: return "DCI4K";
  }
  return "--";
}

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

void ScreenMain::drawMain(const core::CameraSnapshot& s, int sel) {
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
    // TC no topo. A FX30 só publica o registrador de PRESET (parado) — o TC
    // correndo NÃO é exposto [CAP 2026-07-13/14]. Em Free Run, SINTETIZAMOS:
    // base (último set/mudança do preset) + tempo decorrido, no relógio do
    // Cardputer. Depois de um "Digitar TC" a síntese casa com a câmera.
    if (s.tcVal != 0xFFFFFFFFu) {
      uint32_t shown = s.tcVal;
      const char* tag = "TCp ";
      if (s.tcRunVal == 2 && s.tcBaseVal != 0xFFFFFFFFu) {   // Free Run: corre
        uint32_t b = s.tcBaseVal;
        uint32_t sec = (b >> 24) * 3600u + ((b >> 16) & 0xFF) * 60u + ((b >> 8) & 0xFF);
        sec = (sec + (millis() - s.tcBaseMs) / 1000u) % 86400u;
        shown = ((sec / 3600u) << 24) | (((sec % 3600u) / 60u) << 16)
              | ((sec % 60u) << 8);                           // ff = 00
        tag = "TC ";
      }
      String tc = String(tag) + videoLabel(0xD0D3, int64_t(shown));
      d.setTextColor(TXT, BAR);
      d.setCursor(d.width() - d.textWidth(tc.c_str()) - 4, 5); d.print(tc.c_str());
    } else {
      d.setTextColor(hal::color::OK, BAR);   // 'OK' qualificado (colide c/ ROM)
      int w = d.textWidth("CONNECTED");
      d.setCursor(d.width() - w - 4, 5); d.print("CONNECTED");
    }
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
    // v3.5: campo selecionado (navegação por setas) ganha uma faixa de fundo,
    // igual ao destaque já usado em Settings/Video/Home — mesma linguagem visual.
    bool selCell = (i == sel);
    if (selCell) d.fillRect(cx - 2, cy - 2, 116, 34, BAR);
    d.setTextSize(1);
    d.setTextColor(selCell ? ACCENT : DIM, selCell ? BAR : BG);
    d.setCursor(cx, cy); d.print(cells[i].label);
    d.setTextSize(2);
    d.setTextColor(TXT, selCell ? BAR : BG);
    d.setCursor(cx, cy + 12); d.print(cells[i].val->c_str());
  }
  d.setTextSize(1);

  // ---- Linha de contexto: fps · formato · LUT · min restantes · bateria -----
  d.setTextColor(DIM, BG);
  d.setCursor(4, 108);
  String ctx;
  if (s.fpsVal >= 0) ctx += videoLabel(0xD286, s.fpsVal) + " ";
  if (s.fmtVal >= 0) ctx += fmtShort(s.fmtVal) + " ";
  if (s.lutVal >= 0) ctx += videoLabel(0xD22C, s.lutVal) + " ";
  if (s.recMinutes != 0xFFFF) ctx += String(s.recMinutes) + "min ";
  if (s.zoomPos > 1000) {   // só mostra zoom quando != 1.0x
    char zb[12]; snprintf(zb, sizeof(zb), "z%lu.%lux ", (unsigned long)(s.zoomPos / 1000),
                          (unsigned long)((s.zoomPos % 1000) / 100));
    ctx += zb;
  }
  if (s.battery >= 0) ctx += "b" + String(s.battery) + "%";
  d.print(ctx.length() ? ctx.c_str() : "--");

  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("a:REC r:vid []zoom setas ajusta");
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
  d.setCursor(6, 44); d.print("v3.0  -  M5Cardputer ADV (ESP32-S3)");
  d.setTextColor(DIM, BG);
  d.setCursor(6, 58); d.print("Controle da Sony FX30 (ILME-FX30)");
  d.setCursor(6, 70); d.print("via Wi-Fi Direct + PTP-IP (15740).");
  d.setCursor(6, 84); d.print("REC/AF/expo/video/LUT/zoom/LiveView.");
  d.setTextColor(TXT, BG);
  d.setCursor(6, 100); d.print("Instagram: @ThiagoLeGrand");
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12); d.print("` = voltar ao inicio   ? = teclas");
}

void ScreenMain::drawHelp() {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("TECLAS  (? volta)");
  struct { const char* k; const char* v; } rows[] = {
    {"a", "REC start/stop"}, {"b/n", "ISO +/-"}, {"c/v", "Shutter +/-"},
    {"d/f", "Iris +/-"}, {"w/q", "WB Kelvin +/-"}, {"[/]", "Zoom -/+"},
    {"^v<>", "Setas: navega+ajusta ISO/SH/Iris/WB"},
    {"r", "Menu VIDEO (fps/formato/LUT...)"},
    {"x", "Autofoco"}, {"g", "Live View"}, {"i", "Playback (experimental)"},
    {"m", "Browser de props"},
    {"e", "Configuracoes"}, {"k", "Menu de conexao (Wi-Fi)"},
    {"3", "Fallback protocolo v200/v300"},
    {"G0", "Botao lateral: monitor on/off"},
    {"`", "Tela de inicio"},
  };
  int y = 16;
  for (auto& r : rows) {
    d.setTextColor(ACCENT, BG); d.setCursor(4, y);  d.print(r.k);
    d.setTextColor(TXT, BG);    d.setCursor(34, y); d.print(r.v);
    y += 7;   // 17 linhas agora (v3.5) — espaçamento mais apertado p/ caber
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
  rows[3] = { "Frame rate", (s.fpsVal >= 0 ? videoLabel(0xD286, s.fpsVal)
                                           : String("--")) };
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

void ScreenMain::drawVideoMenu(const core::CameraSnapshot& s, int sel,
                               bool inList, int listSel) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);

  if (s.videoCount == 0) {
    d.setCursor(4, 3); d.print("VIDEO");
    d.setTextColor(DIM, BG);
    d.setCursor(6, 40); d.print("Sem dados da camera ainda.");
    d.setCursor(6, 54); d.print("Conecte (v300) e aguarde o poll.");
    return;
  }

  if (!inList) {
    // Nível 1: lista de itens com o valor atual à direita.
    d.setCursor(4, 3); d.print("VIDEO");
    d.setTextColor(DIM, BAR);
    d.setCursor(d.width() - 78, 3); d.print(";/. Enter  r=sair");
    int y = 18;
    for (int i = 0; i < s.videoCount; ++i) {
      const core::VideoItem& it = s.video[i];
      bool selRow = (i == sel);
      if (selRow) d.fillRect(0, y - 2, d.width(), 13, BAR);
      d.setTextColor(selRow ? ACCENT : TXT, selRow ? BAR : BG);
      d.setCursor(6, y); d.print(videoItemName(it.code));
      String val = videoLabel(it.code, it.current);
      d.setTextColor(selRow ? TXT : DIM, selRow ? BAR : BG);
      d.setCursor(d.width() - d.textWidth(val.c_str()) - 6, y);
      d.print(val.c_str());
      y += 13;
    }
    return;
  }

  // Nível 2: opções válidas AGORA do item selecionado ("*" = valor atual).
  const core::VideoItem& it = s.video[sel];
  d.setCursor(4, 3); d.print(videoItemName(it.code));
  d.setTextColor(DIM, BAR);
  d.setCursor(d.width() - 82, 3); d.print("Enter=aplicar `=volta");
  if (it.nOpts == 0) {
    d.setTextColor(DIM, BG);
    d.setCursor(6, 40); d.print("Sem opcoes neste modo.");
    return;
  }
  int visible = 8, top = listSel - visible / 2;
  if (top > int(it.nOpts) - visible) top = int(it.nOpts) - visible;
  if (top < 0) top = 0;
  int y = 18;
  for (int i = top; i < int(it.nOpts) && i < top + visible; ++i) {
    bool selRow = (i == listSel);
    if (selRow) d.fillRect(0, y - 2, d.width(), 13, BAR);
    d.setTextColor(selRow ? ACCENT : TXT, selRow ? BAR : BG);
    d.setCursor(6, y);
    d.print(videoLabel(it.code, it.opts[i]).c_str());
    if (it.opts[i] == it.current) d.print("  *");   // valor atual na câmera
    y += 13;
  }
}

void ScreenMain::drawTcEditor(const String& digits) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("DIGITAR TC (hh:mm:ss:ff)");

  // Monta hh:mm:ss:ff com os dígitos já digitados; faltantes viram '-'.
  String shown;
  for (int i = 0; i < 8; ++i) {
    shown += (i < (int)digits.length()) ? digits[i] : '-';
    if (i == 1 || i == 3 || i == 5) shown += ':';
  }
  d.setTextSize(2);
  d.setTextColor(TXT, BG);
  d.setCursor(30, 48); d.print(shown.c_str());
  d.setTextSize(1);

  d.setTextColor(DIM, BG);
  d.setCursor(6, 84);  d.print("Digite os numeros (ex. 01000000)");
  d.setCursor(6, 96);  d.print("Backspace apaga  Enter injeta");
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12); d.print("` = cancelar");
}

void ScreenMain::toast(const char* msg) {
  auto& d = _d.gfx();
  d.fillRect(0, d.height() - 28, d.width(), 14, BAR);
  d.setTextColor(TXT, BAR);
  d.setCursor(4, d.height() - 26);
  d.print(msg);
}

} // namespace ui
