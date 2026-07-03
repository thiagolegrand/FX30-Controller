// =============================================================================
//  SonyCamera.cpp — implementação da camada Sony.
//  Pontos TODO(FX30) = confirmar com captura Wireshark (M2). Nada aqui foi
//  assumido como pronto: o que não é padrão PTP está explicitamente marcado.
// =============================================================================
#include "protocol/sony/SonyCamera.h"
#include "core/Time.h"

namespace sony {

bool SonyCamera::openSession(uint32_t sessionId) {
  auto r = _link.transact(OP_OPEN_SESSION, { sessionId });
  // OK ou "já aberta" contam como sucesso.
  return r.responseCode == ptpip::RSP_OK ||
         r.responseCode == ptpip::RSP_SESSION_ALREADY_OPEN;
}

bool SonyCamera::sonyConnectHandshake() {
  // -------------------------------------------------------------------------
  // TODO(FX30) — 2º HANDSHAKE PROPRIETÁRIO (parte crítica do M2)
  //
  // Padrão observado em câmeras Sony (Alpha-Fairy / libgphoto2 #1219):
  //   1) SDIO_CONNECT com 1..3 parâmetros de "fase" (ex.: 1, 2, 3), cada um
  //      podendo carregar uma pequena data phase. A câmera responde e só então
  //      libera propriedades/controle. Sem isso, a tela fica em "Conectando...".
  //   2) SDIO_GET_EXT_DEVICE_INFO para obter a lista de props/controls suportados.
  //
  // AÇÃO: capture no Wireshark o app oficial (Monitor & Control / Imaging Edge
  //       Remote) conectando à FX30 (Autent. Acesso = OFF) e replique a
  //       sequência EXATA (parâmetros + data phases) aqui. Porte da tabela do
  //       Alpha-Fairy o modelo mais próximo como ponto de partida.
  //
  // Esqueleto (parâmetros são PLACEHOLDERS — confirmar por captura):
  //   _link.transact(SDIO_CONNECT, {1, 0, 0});
  //   _link.transact(SDIO_CONNECT, {2, 0, 0});
  //   _link.transact(SDIO_GET_EXT_DEVICE_INFO, {0xC8 /*version?*/}, {}, true);
  //   _link.transact(SDIO_CONNECT, {3, 0, 0});
  // -------------------------------------------------------------------------
  (void)_link;
  return false; // false até ser implementado com dados reais da FX30.
}

bool SonyCamera::begin() {
  if (!openSession(1)) return false;
  // Enquanto o handshake não estiver validado, seguimos "meio-conectados":
  // GetDeviceInfo padrão já costuma funcionar e é ótimo p/ smoke test.
  sonyConnectHandshake(); // no-op até M2
  return true;
}

ptp::DeviceInfo SonyCamera::getDeviceInfo() {
  auto r = _link.transact(OP_GET_DEVICE_INFO, {}, {}, /*wantData=*/true);
  if (!r.ok) return ptp::DeviceInfo{};
  return ptp::parseDeviceInfo(r.data);
}

bool SonyCamera::getPropDesc(uint16_t propCode, ptp::DevicePropDesc& out) {
  auto r = _link.transact(OP_GET_DEVICE_PROP_DESC, { propCode }, {}, /*wantData=*/true);
  if (!r.ok) return false;
  out = ptp::parseDevicePropDesc(r.data);
  return out.valid;
}

bool SonyCamera::getPropValue(uint16_t propCode, uint16_t dataType, ptp::PtpValue& out) {
  auto r = _link.transact(OP_GET_DEVICE_PROP_VAL, { propCode }, {}, /*wantData=*/true);
  if (!r.ok) return false;
  ptp::DevicePropValue pv = ptp::parseDevicePropValue(r.data, dataType);
  if (!pv.ok) return false;
  out = pv.value;
  return true;
}

bool SonyCamera::setPropValue(uint16_t propCode, const ptp::PtpValue& value) {
  std::vector<uint8_t> data;
  ptp::encodePtpValue(data, value);
  // Padrão PTP (0x1016). OBS(FX30): confirmar se a FX30 exige SDIO 0x9205.
  auto r = _link.transact(OP_SET_DEVICE_PROP_VAL, { propCode }, data, /*wantData=*/false);
  return r.ok;
}

bool SonyCamera::controlDevice(uint16_t controlCode, const std::vector<uint8_t>& value) {
  if (controlCode == 0xFFFF) return false; // ainda não mapeado (TODO(FX30))
  // Padrão típico: SDIO_CONTROL_DEVICE com param = controlCode e data = value.
  auto r = _link.transact(SDIO_CONTROL_DEVICE, { controlCode }, value, false);
  return r.ok;
}

bool SonyCamera::recStart() {
  // TODO(FX30): confirmar controlCode + payload (Alpha-Fairy usa on/off por byte).
  std::vector<uint8_t> on = { 0x02 };  // placeholder (down)
  if (controlDevice(CTRL_MOVIE_REC, on)) { _recording = true; return true; }
  return false;
}

bool SonyCamera::recStop() {
  std::vector<uint8_t> off = { 0x01 }; // placeholder (up)
  if (controlDevice(CTRL_MOVIE_REC, off)) { _recording = false; return true; }
  return false;
}

bool SonyCamera::triggerShutter() {
  std::vector<uint8_t> down = { 0x02 };
  std::vector<uint8_t> up   = { 0x01 };
  bool a = controlDevice(CTRL_SHUTTER_FULL, down);
  core::platform_delay(60);
  bool b = controlDevice(CTRL_SHUTTER_FULL, up);
  return a && b;
}

bool SonyCamera::autofocus(bool on) {
  std::vector<uint8_t> v = { uint8_t(on ? 0x02 : 0x01) };
  return controlDevice(CTRL_SHUTTER_HALF, v);
}

ptpip::OpResult SonyCamera::dumpAllProps() {
  // M2: rodar isto, salvar res.data no SD e decifrar offline comparando com o app.
  return _link.transact(SDIO_GET_ALL_EXT_DEV_PROP, {}, {}, /*wantData=*/true);
}

} // namespace sony
