// =============================================================================
//  ScreenMain.h — tela principal (layout do relatório §7).
//  Renderiza um core::CameraSnapshot. Campos "--" = ainda não confirmados na
//  FX30 (política: não inventar). Puro desenho; sem falar com a câmera.
// =============================================================================
#pragma once
#include <vector>
#include "hal/Display.h"
#include "core/AppState.h"
#include "core/Settings.h"

namespace ui {

class ScreenMain {
public:
  explicit ScreenMain(hal::Display& disp) : _d(disp) {}

  void drawConnecting(const char* msg);
  void drawError(const String& msg);
  // sel (v3.5): campo em destaque p/ navegação por setas (0=ISO 1=SH 2=IRIS 3=WB).
  void drawMain(const core::CameraSnapshot& s, int sel);
  void drawProps(const core::CameraSnapshot& s);  // browser de props (tecla m)
  void drawSetup(const String& ssid, const String& pass, int field);  // senha Wi-Fi
  void drawWifiList(const std::vector<String>& items, int sel, bool scanning);
  // Tela inicial (v3.8): lista de câmeras cadastradas + ações. items = rótulos
  // (as nCams primeiras são câmeras; o resto são ações). sel = item corrente.
  void drawHome(const std::vector<String>& items, int nCams, int sel);
  void drawNick(const String& ssid, const String& nick, bool rename);  // editor de apelido
  void drawAbout();                                // tela "Sobre"
  void drawHelp();                                 // mapa de teclas (tecla ?)
  // Menu Vídeo (v3.0): sel = item; inList = lista de valores aberta; listSel =
  // valor selecionado na lista. Opções lidas AO VIVO do snapshot (mode-dep).
  void drawVideoMenu(const core::CameraSnapshot& s, int sel, bool inList, int listSel);
  // Editor de TC (v3.4): usuário digita hhmmssff; mostrado como hh:mm:ss:ff.
  void drawTcEditor(const String& digits);
  void drawSettings(const core::Settings& st, int sel, const core::CameraSnapshot& s);
  void toast(const char* msg);

private:
  void header(const char* right, uint16_t rightCol);
  hal::Display& _d;
};

} // namespace ui
