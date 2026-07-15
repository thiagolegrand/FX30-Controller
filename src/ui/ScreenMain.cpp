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
    // TC no topo: SÓ o valor REAL lido da câmera (o registrador de preset —
    // o contador correndo não é exposto pelo protocolo [CAP 2026-07-13/14]).
    // A síntese local foi REMOVIDA a pedido do usuário ("sem gambiarra");
    // a caça a uma fonte REAL do TC correndo segue nos opcodes (sonda `o`).
    if (s.tcVal != 0xFFFFFFFFu) {
      String tc = "TCp " + videoLabel(0xD0D3, int64_t(s.tcVal));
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
  if (s.recSeconds != 0xFFFFFFFFu) {
    // D24A é em SEGUNDOS [CAP 2026-07-14: câmera "2min" = 163]. Formata como a
    // câmera: horas+min quando grande, min normalmente, s quando < 1 min.
    char rb[16];
    uint32_t sec = s.recSeconds;
    if (sec >= 3600)     snprintf(rb, sizeof(rb), "%luh%02lum ", (unsigned long)(sec / 3600), (unsigned long)((sec % 3600) / 60));
    else if (sec >= 60)  snprintf(rb, sizeof(rb), "%lumin ", (unsigned long)(sec / 60));
    else                 snprintf(rb, sizeof(rb), "%lus ", (unsigned long)sec);
    ctx += rb;
  }
  if (s.zoomPos > 1000) {   // só mostra zoom quando != 1.0x
    char zb[12]; snprintf(zb, sizeof(zb), "z%lu.%lux ", (unsigned long)(s.zoomPos / 1000),
                          (unsigned long)((s.zoomPos % 1000) / 100));
    ctx += zb;
  }
  d.print(ctx.c_str());
  // Baterias com cor própria: VERMELHO abaixo de 15% (pedido do usuário).
  if (s.camBattery >= 0) {
    d.setTextColor(s.camBattery < 15 ? REC : DIM, BG);
    d.printf("cam%d%% ", s.camBattery);
  }
  if (s.battery >= 0) {
    d.setTextColor(s.battery < 15 ? REC : DIM, BG);
    d.printf("cp%d%%", s.battery);
  }

  // Alerta de bateria da câmera <= 5%: faixa vermelha PISCANDO no rodapé
  // (sobrepõe a linha de teclas; volta ao normal no segundo seguinte).
  if (s.camBattery >= 0 && s.camBattery <= 5 && (millis() / 1000) % 2 == 0) {
    d.fillRect(0, d.height() - 14, d.width(), 14, REC);
    d.setTextColor(TXT, REC);
    d.setCursor(6, d.height() - 12);
    d.print("!! TROCAR BATERIA DA CAMERA !!");
  } else {
    d.setTextColor(ACCENT, BG);
    d.setCursor(4, d.height() - 12);
    d.print("a:REC r:vid []zoom setas ajusta");
  }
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

void ScreenMain::drawHome(const std::vector<String>& items, int nCams, int sel) {
  // Tela inicial (v3.8): lista de CÂMERAS cadastradas (● conecta com 1 toque)
  // + ações (+ Nova / Configuracoes / Sobre). Janela rolante de 6 linhas.
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print("CAMERAS");
  d.setTextColor(DIM, BAR);
  d.setCursor(d.width() - 58, 3); d.print(";/. Enter");

  const int n = int(items.size());
  const int visible = 6;
  int top = sel - visible / 2;
  if (top > n - visible) top = n - visible;
  if (top < 0) top = 0;
  int y = 18;
  for (int i = top; i < n && i < top + visible; ++i) {
    bool s = (i == sel);
    bool isCam = (i < nCams);
    if (s) d.fillRect(0, y - 2, d.width(), 16, BAR);
    d.setTextColor(s ? ACCENT : TXT, s ? BAR : BG);
    d.setTextSize(isCam ? 2 : 1);           // câmeras em fonte grande
    d.setCursor(6, isCam ? y - 1 : y + 2);
    if (isCam) { d.print("\x07 "); }        // bolinha = câmera conectável
    d.print(items[i].c_str());
    y += 17;
  }
  d.setTextSize(1);
  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 11);
  if (sel < nCams) d.print("Enter=conecta k=renomeia del=esquece");
  else             d.print(";/. mover   Enter: selecionar");
}

void ScreenMain::drawNick(const String& ssid, const String& nick, bool rename) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  d.fillRect(0, 0, d.width(), 14, BAR);
  d.setTextColor(ACCENT, BAR);
  d.setCursor(4, 3); d.print(rename ? "RENOMEAR CAMERA" : "APELIDO DA CAMERA");

  d.setTextColor(DIM, BG);
  d.setCursor(4, 22); d.print("Rede:");
  d.setTextColor(TXT, BG);
  d.setCursor(38, 22); d.print(ssid.c_str());

  d.setTextColor(DIM, BG);
  d.setCursor(4, 44); d.print("Apelido:");
  d.setTextSize(2);
  d.setTextColor(ACCENT, BG);
  d.setCursor(8, 58); d.print(nick.c_str()); d.print("_");
  d.setTextSize(1);

  d.setTextColor(ACCENT, BG);
  d.setCursor(4, d.height() - 12);
  d.print("Enter = salvar   ` = cancelar");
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
    {"e", "Configuracoes"}, {"k", "Cadastrar nova camera"},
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
