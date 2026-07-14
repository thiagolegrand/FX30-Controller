// =============================================================================
//  SonyCamera.h — camada de comandos Sony sobre PTP-IP.
//
//  ESTA É A CAMADA QUE PRECISA DE VALIDAÇÃO NA FX30 (Milestone M2).
//  O transporte (protocol/ptpip) é padrão e estável. Aqui vivem:
//    (1) o 2º handshake proprietário Sony (pós-init PTP-IP), e
//    (2) os opcodes/property-codes/control-codes específicos.
//
//  DISCIPLINA DE EVIDÊNCIA (regra do projeto):
//    - Cada opcode/prop/control ou tem FONTE citada, ou é TODO(FX30).
//    - NADA fabricado é apresentado como real. Control codes = 0xFFFF até
//      captura Wireshark contra o app oficial (ver docs/RE_FX30.md).
//
//  FONTES para portar/validar (open-source):
//    - Alpha-Fairy (frank26080115): classe PTP/Sony + doc de RE (handshake
//      ORIENTADO A TABELA — porte o modelo mais próximo e ajuste com captura).
//    - libgphoto2 camlibs/ptp2 (Sony); sequoia-ptpy sony.py.
//
//  Framework-agnóstico (STL puro): compila e é testado no PC contra o mock.
// =============================================================================
#pragma once
#include <cstdint>
#include <vector>
#include <functional>
#include "protocol/ptpip/PtpIp.h"
#include "protocol/ptp/Ptp.h"

namespace sony {

// ---- Opcodes PTP padrão usados (fonte: ISO 15740) --------------------------
enum StdOp : uint16_t {
  OP_GET_DEVICE_INFO      = 0x1001,
  OP_OPEN_SESSION         = 0x1002,
  OP_CLOSE_SESSION        = 0x1003,
  OP_GET_STORAGE_IDS      = 0x1004,
  OP_GET_OBJECT_HANDLES   = 0x1007,
  OP_GET_OBJECT_INFO      = 0x1008,
  OP_GET_OBJECT           = 0x1009,
  OP_GET_THUMB            = 0x100A,
  OP_GET_DEVICE_PROP_DESC = 0x1014,
  OP_GET_DEVICE_PROP_VAL  = 0x1015,
  OP_SET_DEVICE_PROP_VAL  = 0x1016,
};

// Handle "mágico" do frame de Live View nas Sony (fonte: libgphoto2 [EX],
// ptp_sony: objeto 0xFFFFC002 = frame JPEG do liveview via GetObject).
// TODO(FX30): confirmar que a FX30 responde a este handle (M6, experimental).
constexpr uint32_t SONY_LV_HANDLE = 0xFFFFC002u;

// ---- Opcodes Sony (SDIO) ----------------------------------------------------
// fonte: FX30_Cardputer_Relatorio Apêndice A, atribuído a sequoia-ptpy sony.py
// e libgphoto2 camlibs/ptp2 (Sony). Valores variam por modelo → CONFIRMAR NA
// FX30 via captura (M2). Tratar como ponto de partida, não verdade final.
enum SonyOp : uint16_t {
  SDIO_CONNECT              = 0x9201, // handshake/auth de sessão SDIO
  SDIO_GET_EXT_DEVICE_INFO  = 0x9202, // info estendida (props/controls suportados)
  SDIO_SET_EXT_DEVICE_PROP  = 0x9205, // setar propriedade estendida
  SDIO_CONTROL_DEVICE       = 0x9207, // "apertar botões" (REC, shutter, AF...)
  SDIO_GET_ALL_EXT_DEV_PROP = 0x9209, // dump de todas as props estendidas
  SDIO_GET_EXT_LENS_INFO    = 0x920A, // info de lente (foco/zoom)
};

// ---- Control codes p/ SDIO_CONTROL_DEVICE ----------------------------------
// Fonte: ANUNCIADOS pela FX30 real via SDIO_GetExtDeviceInfo 0x9202 (captura
// 2026-07-09, fw 6.00: controls = D2C1 D2C2 D2C3 D2C4 D2C7 D2C8 D2C9 5007 5010
// D200 D20D D21E D2CD D2CE D2CF D2D0) + nomes do libgphoto2 [EX]. Payload
// on/off = u16 LE (2=press/down, 1=release/up), padrão Alpha-Fairy/libgphoto2.
// Confirmação final [CAP] = teste comportamental (REC de fato grava).
enum SonyControlCode : uint16_t {
  CTRL_MOVIE_REC    = 0xD2C8, // Movie REC toggle (libgphoto2 PTP_DPC_SONY_Movie)
  CTRL_SHUTTER_HALF = 0xD2C1, // AutoFocus (meio-clique)
  CTRL_SHUTTER_FULL = 0xD2C2, // Capture (disparo still)
  CTRL_AF_TOGGLE    = 0xD2C1, // idem meio-clique
};

// ---- Property codes FX30 confirmados (dump 0x9209 + diff no HW real) --------
// Fonte: docs/RE_FX30.md §4. Formatos observados na câmera.
enum FxProp : uint16_t {
  FX_REC_STATE = 0xD215,  // u16: 0 = parado; ≥0x8001 durante gravação (conta)
                          // [CAP] diff 2026-07-09: REC no corpo -> 0->8001..8007->0
  FX_IRIS      = 0x5007,  // u16, FNumber×100 (450 = f/4.5)
  FX_SHUTTER   = 0xD20D,  // u32, (num<<16)|den (0x00010064 = 1/100); 0xFFFFFFFF = modo ângulo
  FX_WB_KELVIN = 0xD20F,  // u16, Kelvin (5500)
  FX_ISO_BASE  = 0xD21E,  // u32, ISO base do sensor (800 em Cine EI)
};

// Uma propriedade estendida do dump SDIO_GET_ALL_EXT_DEV_PROP (0x9209).
// ---- SDIO_GetExtDeviceInfo (0x9202) decodificado ----------------------------
// Layout confirmado na FX30 real (fw 6.00, 2026-07-09): u16 version (0x00C8) +
// u32 n + n×u16 property codes + u32 n + n×u16 control codes. Os control codes
// são os ajustáveis via 0x9207 (botões E props steppáveis).
struct ExtDeviceInfo {
  uint16_t version = 0;
  std::vector<uint16_t> props;     // property codes anunciados
  std::vector<uint16_t> controls;  // control codes anunciados (0x9207)
  bool valid = false;

  bool hasControl(uint16_t code) const {
    for (auto c : controls) if (c == code) return true;
    return false;
  }
};

ExtDeviceInfo parseExtDeviceInfo(const std::vector<uint8_t>& blob);

struct ExtProp {
  uint16_t      code   = 0;
  uint16_t      type   = 0;
  uint8_t       getSet = 0;
  ptp::PtpValue current;
  // Forma (v3.0): o menu Vídeo lê as OPÇÕES VÁLIDAS AGORA daqui (mode-dependente,
  // nunca hardcodar). ENUM v300 vem em 2 listas (às vezes a 1ª vazia, ex. D00E);
  // enumVals = a primeira não-vazia. RANGE = min/max/step (ex. zoom D25C).
  uint8_t       formFlag = 0;             // 0 none | 1 range | 2 enum
  int64_t       rangeMin = 0, rangeMax = 0, rangeStep = 0;
  std::vector<int64_t> enumVals;
};

// Parseia o blob do 0x9209. Formato Sony (validado na FX30): u64 count + por
// prop {code(2) type(2) getSet(1) isEnabled(1) default(val) current(val)
// formFlag(1) form}. Robusto a truncamento (PtpReader com bounds-check).
// doubledEnum=true p/ o protocolo v300 (0x012C), onde o ENUM vem em dobro.
// enumCodes/nEnumCodes: GUARDA os valores de enum SÓ p/ esses codes (nullptr =
// todos). No firmware, guardar os ~350 enums a cada poll de 2s esgotava a heap
// junto com o sprite de 63KB (bad_alloc real no HW, 2026-07-14) — o menu Vídeo
// só precisa dos 9 dele. Os enums não guardados ainda são PERCORRIDOS (o
// alinhamento do blob exige), só não alocam.
std::vector<ExtProp> parseAllExtProps(const std::vector<uint8_t>& blob,
                                      bool doubledEnum = false,
                                      const uint16_t* enumCodes = nullptr,
                                      size_t nEnumCodes = 0);

// Versão STREAMING (v3.5.2): entrega prop a prop num ExtProp REUTILIZADO, sem
// materializar o vetor de ~352 props (~30KB contíguos) — é o que o firmware usa
// no poll (a heap com o sprite de 63KB não entregava o bloco: bad_alloc real).
// parseAllExtProps é implementado sobre esta (uma só lógica de parse).
void forEachExtProp(const std::vector<uint8_t>& blob, bool doubledEnum,
                    const uint16_t* enumCodes, size_t nEnumCodes,
                    const std::function<void(const ExtProp&)>& fn);

// Acha uma prop por código (nullptr se ausente).
const ExtProp* findExtProp(const std::vector<ExtProp>& v, uint16_t code);

class SonyCamera {
public:
  explicit SonyCamera(ptpip::PtpIp& link) : _link(link) {}

  // Sequência mínima de "ficar pronto".
  bool begin();                 // OpenSession + (tentativa de) 2º handshake
  bool openSession(uint32_t sessionId = 1);
  bool sonyConnectHandshake();  // 2º handshake SDIO [EX] libgphoto2 (ver .cpp)

  // true se o 2º handshake Sony completou (câmera liberou props/controle).
  // Se false, seguimos "meio-conectados" (só GetDeviceInfo padrão funciona).
  bool handshakeOk() const { return _handshakeOk; }

  // Resposta crua do SDIO_GetExtDeviceInfo (0x9202) capturada no handshake:
  // lista de props/controls suportados (layout: ver ExtDeviceInfo acima).
  const std::vector<uint8_t>& extDeviceInfo() const { return _extDeviceInfo; }

  // Versão decodificada (parseada no handshake). Use hasControl() antes de
  // step/controlDevice para saber se a câmera anuncia aquele code.
  const ExtDeviceInfo& extInfo() const { return _extInfo; }

  // Versão do protocolo SDIO negociada no handshake (0x9202). Default v300
  // (0x012C): 353 props / 55 controls — é onde vivem FPS/formato/LUT/etc.
  // (validado estável ao vivo 2026-07-12/13). Fallback v200 (0x00C8) via
  // toggle (tecla 3) se algum firmware/modo destabilizar.
  void     setSdioVersion(uint16_t v) { _sdioVersion = v; }
  uint16_t sdioVersion() const { return _sdioVersion; }

  // GetDeviceInfo padrão (funciona mesmo sem o 2º handshake) — smoke test.
  ptp::DeviceInfo getDeviceInfo();

  // ---- Leitura/escrita GENÉRICA de propriedades (PTP padrão ISO 15740) -----
  // O MECANISMO é padrão e testável; QUAIS property codes são ISO/WB/FPS/etc.
  // na FX30 é TODO(FX30) (Function List do SDK + captura). Fluxo típico:
  //   getPropDesc(code) -> obtém dataType/forma; getPropValue(code, dataType).
  //
  // OBS(FX30): a Sony pode exigir SDIO_SetExtDevicePropValue (0x9205) no lugar
  // do SetDevicePropValue (0x1016) padrão. Começamos pelo padrão; confirmar.
  bool getPropDesc(uint16_t propCode, ptp::DevicePropDesc& out);
  bool getPropValue(uint16_t propCode, uint16_t dataType, ptp::PtpValue& out);
  bool setPropValue(uint16_t propCode, const ptp::PtpValue& value);

  // Set Sony (M5): SDIO_SetExtDevicePropValue (0x9205, "ControlDeviceA") com o
  // valor absoluto na data phase. Para os codes que o 0x9202 anuncia na lista
  // de controls (5007/5010/D200/D20D/D21E na FX30 fw 6.00).
  // OBS(FX30): p/ ISO (0xD21E) o absoluto NÃO pega (câmera clampa no máx/AUTO,
  // observado 2026-07-09) — use stepExtProp.
  bool setExtProp(uint16_t propCode, const ptp::PtpValue& value);

  // Ajuste POR PASSO via 0x9207 ("ControlDeviceB") com payload i8 (+1/-1),
  // padrão dos corpos Sony novos (libgphoto2 [EX]) p/ ISO/shutter/iris.
  bool stepExtProp(uint16_t propCode, int8_t delta);

  // Ações de alto nível (dependem dos control codes acima → TODO(FX30)).
  bool recStart();
  bool recStop();
  bool triggerShutter();
  bool autofocus(bool on);

  // Dump bruto de propriedades (M2): salvar no SD e decifrar offline.
  ptpip::OpResult dumpAllProps();  // SDIO_GET_ALL_EXT_DEV_PROP

  // RE (v3.7): dispara um opcode arbitrário SEM params, lendo a data phase
  // (timeout curto, resposta pequena) — sonda dos 0x920x inexplorados.
  ptpip::OpResult probeOp(uint16_t opcode) {
    return _link.transact(opcode, {}, {}, /*wantData=*/true,
                          /*timeoutMs=*/1500, /*maxDataLen=*/4096);
  }

  // M6 (experimental): busca um frame de Live View (GetObject no handle Sony).
  // Retorna o blob cru (JPEG com preâmbulo proprietário — procurar 0xFFD8).
  ptpip::OpResult fetchLiveViewFrame(uint32_t handle = SONY_LV_HANDLE);

  // ---- Playback (v3.5, experimental): navegação PADRÃO ISO 15740 -----------
  // READ-ONLY, sem opcode Sony nenhum — só GetObjectHandles/Info/Thumb.
  // AINDA SEM [CAP] na FX30 real (ver comentário em Ptp.h::ObjectInfo).
  // storageId = 0xFFFFFFFF (padrão) = "todos os armazenamentos".
  std::vector<uint32_t> getObjectHandles(uint32_t storageId = 0xFFFFFFFFu);
  ptp::ObjectInfo        getObjectInfo(uint32_t handle);
  ptpip::OpResult        getThumb(uint32_t handle);

  bool recording() const { return _recording; }

private:
  bool controlDevice(uint16_t controlCode, const std::vector<uint8_t>& value);

  ptpip::PtpIp& _link;
  bool _recording   = false;
  bool _handshakeOk = false;
  uint16_t _sdioVersion = 0x012C;       // v300 padrão (v3.0); 0x00C8 = fallback v200
  std::vector<uint8_t> _extDeviceInfo;  // blob cru do 0x9202 (ver getter)
  ExtDeviceInfo _extInfo;               // 0x9202 decodificado
};

} // namespace sony
