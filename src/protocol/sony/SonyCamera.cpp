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
  // 2º HANDSHAKE PROPRIETÁRIO SONY (SDIO connect) — parte crítica do M2.
  //
  // Fonte: [EX] libgphoto2 camlibs/ptp2 (`camera_init` p/ Sony) e sequoia-ptpy.
  // Sequência (cada SDIOConnect é uma operação data-IN / GETDATA):
  //   1) SDIOConnect(1,0,0)              — fase 1
  //   2) SDIOConnect(2,0,0)              — fase 2
  //   3) SDIOGetExtDeviceInfo(0x00C8)    — versão 200; devolve props/controls
  //   4) SDIOConnect(3,0,0)              — fase 3 (libera a sessão SDIO)
  // Só após a fase 3 a câmera para de mostrar "Conectando..." e libera
  // propriedades/controle.
  //
  // OBS(FX30): os OPCODES (0x9201/0x9202) e a ORDEM vêm do open-source [EX];
  // a confirmação NA FX30 (params exatos + data phases) depende de captura
  // Wireshark [CAP] — ver docs/RE_FX30.md §2. Se algum passo falhar aqui, o
  // begin() segue "meio-conectado" (GetDeviceInfo padrão ainda funciona).
  // -------------------------------------------------------------------------
  if (!_link.transact(SDIO_CONNECT, {1, 0, 0}, {}, /*wantData=*/true).ok) return false;
  if (!_link.transact(SDIO_CONNECT, {2, 0, 0}, {}, /*wantData=*/true).ok) return false;
  // Versão do protocolo SDIO = 200 (0xC8). A 300 (0x12C) existe e anuncia MUITO
  // mais props/controls (353/55 vs 25/16), MAS muda o layout do 0x9209 (ENUM
  // vira lista DUPLA + irregularidades) e quebra o parser. O v200 já traz tudo
  // que usamos (inclusive REC 0xD2C8). Blob v300 salvo em docs p/ RE futura.
  ptpip::OpResult ext = _link.transact(SDIO_GET_EXT_DEVICE_INFO, {_sdioVersion}, {}, /*wantData=*/true);
  if (!ext.ok) return false;
  _extDeviceInfo = ext.data;  // cru (RE) + decodificado (capacidades)
  _extInfo = parseExtDeviceInfo(ext.data);
  if (!_link.transact(SDIO_CONNECT, {3, 0, 0}, {}, /*wantData=*/true).ok) return false;
  return true;
}

bool SonyCamera::begin() {
  if (!openSession(1)) return false;
  // Handshake SDIO [EX]: se completar, câmera libera props/controle. Se falhar,
  // seguimos "meio-conectados" — GetDeviceInfo padrão ainda serve de smoke test
  // e handshakeOk()==false sinaliza que falta captura/ajuste na FX30.
  _handshakeOk = sonyConnectHandshake();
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

bool SonyCamera::setExtProp(uint16_t propCode, const ptp::PtpValue& value) {
  std::vector<uint8_t> data;
  ptp::encodePtpValue(data, value);
  auto r = _link.transact(SDIO_SET_EXT_DEVICE_PROP, { propCode }, data, false);
  return r.ok;
}

bool SonyCamera::stepExtProp(uint16_t propCode, int8_t delta) {
  std::vector<uint8_t> data = { uint8_t(delta) };  // i8 na wire (+1/-1)
  auto r = _link.transact(SDIO_CONTROL_DEVICE, { propCode }, data, false);
  return r.ok;
}

bool SonyCamera::controlDevice(uint16_t controlCode, const std::vector<uint8_t>& value) {
  if (controlCode == 0xFFFF) return false; // ainda não mapeado (TODO(FX30))
  // Padrão típico: SDIO_CONTROL_DEVICE com param = controlCode e data = value.
  auto r = _link.transact(SDIO_CONTROL_DEVICE, { controlCode }, value, false);
  return r.ok;
}

// Payload de controle Sony: u16 LE — 2 = press/down, 1 = release/up
// (fonte: libgphoto2 setcontroldevicevalueb / Alpha-Fairy [EX]).
static std::vector<uint8_t> ctrlU16(uint16_t v) {
  return { uint8_t(v & 0xFF), uint8_t(v >> 8) };
}

bool SonyCamera::recStart() {
  if (controlDevice(CTRL_MOVIE_REC, ctrlU16(2))) { _recording = true; return true; }
  return false;
}

bool SonyCamera::recStop() {
  if (controlDevice(CTRL_MOVIE_REC, ctrlU16(1))) { _recording = false; return true; }
  return false;
}

bool SonyCamera::triggerShutter() {
  bool a = controlDevice(CTRL_SHUTTER_FULL, ctrlU16(2));
  core::platform_delay(60);
  bool b = controlDevice(CTRL_SHUTTER_FULL, ctrlU16(1));
  return a && b;
}

bool SonyCamera::autofocus(bool on) {
  return controlDevice(CTRL_SHUTTER_HALF, ctrlU16(on ? 2 : 1));
}

ptpip::OpResult SonyCamera::dumpAllProps() {
  // M2: rodar isto, salvar res.data no SD e decifrar offline comparando com o app.
  return _link.transact(SDIO_GET_ALL_EXT_DEV_PROP, {}, {}, /*wantData=*/true);
}

ptpip::OpResult SonyCamera::fetchLiveViewFrame(uint32_t handle) {
  // GetObject padrão no handle mágico de LV. Timeout curto (LV é fluxo) e teto
  // de 100 KB por frame (ESP32-S3 FN8 sem PSRAM — frame maior é descartado
  // limpo via dataTruncated, sem estourar o heap).
  return _link.transact(OP_GET_OBJECT, { handle }, {}, /*wantData=*/true,
                        /*timeoutMs=*/3000, /*maxDataLen=*/100 * 1024);
}

// ---- Playback (v3.5, experimental) ------------------------------------------
std::vector<uint32_t> SonyCamera::getObjectHandles(uint32_t storageId) {
  // Params padrão (ISO 15740): storageID, objectFormatCode (0=todos os
  // formatos), associationOOH (0xFFFFFFFF=todos os objetos, sem filtrar pasta).
  auto r = _link.transact(OP_GET_OBJECT_HANDLES, { storageId, 0, 0xFFFFFFFFu },
                          {}, /*wantData=*/true, /*timeoutMs=*/5000,
                          /*maxDataLen=*/32 * 1024);   // teto de RAM (sem PSRAM)
  std::vector<uint32_t> out;
  if (!r.ok || r.data.empty()) return out;
  ptp::PtpReader rd(r.data.data(), r.data.size());
  return rd.arrU32();
}

ptp::ObjectInfo SonyCamera::getObjectInfo(uint32_t handle) {
  auto r = _link.transact(OP_GET_OBJECT_INFO, { handle }, {}, /*wantData=*/true,
                          /*timeoutMs=*/5000);
  if (!r.ok) return ptp::ObjectInfo{};
  return ptp::parseObjectInfo(r.data);
}

ptpip::OpResult SonyCamera::getThumb(uint32_t handle) {
  // Teto de 60 KB — miniaturas PTP costumam ficar bem abaixo disso.
  return _link.transact(OP_GET_THUMB, { handle }, {}, /*wantData=*/true,
                        /*timeoutMs=*/5000, /*maxDataLen=*/60 * 1024);
}

// ---- Parser do dump 0x9209 (formato Sony validado na FX30) ------------------
ExtDeviceInfo parseExtDeviceInfo(const std::vector<uint8_t>& blob) {
  // Layout confirmado na FX30 (2026-07-09): u16 version + u32 n + n×u16 props
  // + u32 n + n×u16 controls. Robusto a truncamento (PtpReader com limites).
  ExtDeviceInfo info;
  ptp::PtpReader r(blob.data(), blob.size());
  info.version = r.u16();
  uint32_t np = r.u32();
  for (uint32_t i = 0; i < np && r.ok(); ++i) info.props.push_back(r.u16());
  uint32_t nc = r.u32();
  for (uint32_t i = 0; i < nc && r.ok(); ++i) info.controls.push_back(r.u16());
  info.valid = r.ok() && info.props.size() == np && info.controls.size() == nc;
  if (!info.valid) { info.props.clear(); info.controls.clear(); }
  return info;
}

// Header plausível de prop no offset o? (code Sony + type PTP válido + gs/en
// pequenos). Usado pela aceitação sequencial E pelo RESYNC.
static bool plausibleHeader(const std::vector<uint8_t>& b, size_t o) {
  if (o + 6 > b.size()) return false;
  uint16_t c = uint16_t(b[o]) | (uint16_t(b[o + 1]) << 8);
  uint16_t t = uint16_t(b[o + 2]) | (uint16_t(b[o + 3]) << 8);
  bool sonyCode = (c >= 0x5000 && c <= 0x5FFF) || (c >= 0xD000 && c <= 0xDFFF);
  bool okType = (t >= 0x0001 && t <= 0x000A) || t == 0xFFFF ||
                (t >= 0x4001 && t <= 0x4006);
  return sonyCode && okType && b[o + 4] <= 2 && b[o + 5] <= 2;
}

std::vector<ExtProp> parseAllExtProps(const std::vector<uint8_t>& blob, bool doubledEnum,
                                      const uint16_t* enumCodes, size_t nEnumCodes) {
  std::vector<ExtProp> out;
  forEachExtProp(blob, doubledEnum, enumCodes, nEnumCodes,
                 [&out](const ExtProp& p) { out.push_back(p); });
  return out;
}

void forEachExtProp(const std::vector<uint8_t>& blob, bool doubledEnum,
                    const uint16_t* enumCodes, size_t nEnumCodes,
                    const std::function<void(const ExtProp&)>& fn) {
  // doubledEnum: no protocolo SDIO v300 (version 0x012C) o ENUM é DOBRADO — a
  // lista {u16 count + count×valor} aparece DUAS vezes (a 1ª pode vir VAZIA,
  // ex. D00E; os valores reais ficam na 2ª). No v200 (0x00C8) é simples. RANGE
  // é simples em ambos. Ver docs/RE_FX30_v300.md.
  //
  // RESYNC: o dump v300 real tem ~2 entradas irregulares (~prop 55, tipos ainda
  // não mapeados). Sem resync o parse PARAVA ali e perdia D286/D241/D22C/etc —
  // as props do menu Vídeo. Com resync (validado offline: 352/353) um prop
  // ruim é pulado até o próximo header plausível e o resto é recuperado.
  if (blob.size() < 8) return;
  uint64_t count = 0;
  for (int i = 0; i < 8; ++i) count |= uint64_t(blob[i]) << (8 * i);
  if (count > 2048) return;                        // sanidade em dado corrompido
  size_t off = 8;

  ExtProp p;               // REUTILIZADO por prop (enumVals mantém a capacidade)
  uint64_t emitted = 0;
  while (emitted < count && off + 6 <= blob.size()) {
    ptp::PtpReader r(blob.data() + off, blob.size() - off);
    p.code   = r.u16();
    p.type   = r.u16();
    p.getSet = r.u8();
    r.u8();                     // isEnabled — byte EXTRA do formato Sony
    r.value(p.type);            // default (descartado)
    p.current = r.value(p.type);
    uint8_t form = r.u8();
    p.formFlag = form;
    p.rangeMin = p.rangeMax = p.rangeStep = 0;   // (reuso: limpa o prop anterior)
    p.enumVals.clear();
    bool good = r.ok();
    if (good && form == ptp::FORM_RANGE) {
      p.rangeMin  = r.value(p.type).i;
      p.rangeMax  = r.value(p.type).i;
      p.rangeStep = r.value(p.type).i;
      good = r.ok();
    } else if (good && form == ptp::FORM_ENUM) {
      // Guarda os valores só se este code está na whitelist (ou sem whitelist).
      bool wantEnum = (enumCodes == nullptr);
      for (size_t w = 0; w < nEnumCodes && !wantEnum; ++w)
        if (enumCodes[w] == p.code) wantEnum = true;
      const int reps = doubledEnum ? 2 : 1;
      for (int rep = 0; rep < reps && r.ok(); ++rep) {
        const bool keep = wantEnum && p.enumVals.empty();   // 1ª lista, ou 1ª vazia
        uint16_t n = r.u16();
        if (n > 512) { good = false; break; }   // count absurdo = desalinhado
        for (uint16_t k = 0; k < n && r.ok(); ++k) {
          int64_t v = r.value(p.type).i;
          if (keep) p.enumVals.push_back(v);
        }
      }
      good = good && r.ok();
    } else if (good && form != ptp::FORM_NONE) {
      good = false;                              // formFlag desconhecido
    }
    // Aceita só se o parse fechou E o que vem depois parece outro prop (ou fim).
    size_t next = off + r.offset();
    if (good && (next >= blob.size() || plausibleHeader(blob, next))) {
      fn(p);
      ++emitted;
      off = next;
    } else {
      // RESYNC: pula este prop e procura o próximo header plausível.
      size_t o = off + 1;
      while (o + 6 <= blob.size() && !plausibleHeader(blob, o)) ++o;
      off = o;
    }
  }
}

const ExtProp* findExtProp(const std::vector<ExtProp>& v, uint16_t code) {
  for (const auto& p : v) if (p.code == code) return &p;
  return nullptr;
}

} // namespace sony
