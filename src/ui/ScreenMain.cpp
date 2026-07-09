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
  d.setCursor(6, 78); d.print("Direct. Tecla ` = retry");
}

void ScreenMain::drawMain(const core::CameraSnapshot& s) {
  auto& d = _d.gfx();
  d.fillScreen(BG);
  header("CONNECTED", hal::color::OK);  // qualificado: 'OK' colide com enum STATUS::OK da ROM (ets_sys.h)

  const int x = 4;
  int y = 20;
  d.setTextColor(s.recording ? REC : DIM, BG);
  d.setCursor(x, y); d.print(s.recording ? "\x07 REC" : "  REC");
  d.setTextColor(TXT, BG);
  d.setCursor(x + 60, y);  d.print("00:00:00");            // rec time (M4)
  d.setTextColor(DIM, BG);
  d.setCursor(x + 140, y); d.print("TC --");               // (M2/M3)

  y += 16;
  d.setTextColor(TXT, BG);
  d.setCursor(x, y);
  if (s.battery >= 0) d.printf("Bat %d%%", s.battery);
  else                d.print("Bat --");
  d.setTextColor(DIM, BG);
  d.setCursor(x + 90, y); d.printf("Media %s", s.media.c_str());

  y += 16;
  d.setTextColor(TXT, BG);
  d.setCursor(x, y);       d.printf("FPS %s", s.fps.c_str());
  d.setCursor(x + 70, y);  d.printf("ISO %s", s.iso.c_str());
  d.setCursor(x + 140, y); d.printf("WB %s",  s.wb.c_str());

  y += 16;
  d.setCursor(x, y);       d.printf("SH %s",   s.shutter.c_str());
  d.setCursor(x + 70, y);  d.printf("IRIS %s", s.iris.c_str());

  y += 16;
  d.setTextColor(DIM, BG);
  d.setCursor(x, y); d.printf("CODEC %s  %s", s.codec.c_str(), s.model.c_str());

  // rodapé de teclas (mapa real do firmware)
  d.setTextColor(ACCENT, BG);
  d.setCursor(x, d.height() - 12);
  d.print("a:REC b/n:ISO c/v:SH d/f:IRIS x:AF");
}

void ScreenMain::toast(const char* msg) {
  auto& d = _d.gfx();
  d.fillRect(0, d.height() - 28, d.width(), 14, BAR);
  d.setTextColor(TXT, BAR);
  d.setCursor(4, d.height() - 26);
  d.print(msg);
}

} // namespace ui
