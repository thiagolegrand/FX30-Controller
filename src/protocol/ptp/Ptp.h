// =============================================================================
//  Ptp.h — containers e parsers PTP genéricos (ISO 15740 / PTP 1.1).
//
//  Puro STL, sem Arduino: compila e é testado no PC (env `native`).
//  Cobre o que o firmware base precisa e o que os testes validam:
//    - PtpReader: cursor little-endian com checagem de limites.
//    - PtpValue : valor tipado (inteiro com sinal ou string).
//    - DeviceInfo dataset (Manufacturer/Model/Version/Serial + arrays).
//    - DevicePropDesc (code/type/getset/default/current + range|enum).
//
//  Fonte dos layouts: ISO 15740 (PTP) / CIPA DC-X005 (PTP-IP). Marcados [DOC].
// =============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "protocol/ptpip/Framing.h"

namespace ptp {

// ---- Códigos de tipo de dado PTP (fonte: ISO 15740, tabela DatatypeCode) ----
enum DataType : uint16_t {
  DT_UNDEF   = 0x0000,
  DT_INT8    = 0x0001,
  DT_UINT8   = 0x0002,
  DT_INT16   = 0x0003,
  DT_UINT16  = 0x0004,
  DT_INT32   = 0x0005,
  DT_UINT32  = 0x0006,
  DT_INT64   = 0x0007,
  DT_UINT64  = 0x0008,
  DT_AINT8   = 0x4001,
  DT_AUINT8  = 0x4002,
  DT_AINT16  = 0x4003,
  DT_AUINT16 = 0x4004,
  DT_AINT32  = 0x4005,
  DT_AUINT32 = 0x4006,
  DT_STR     = 0xFFFF,
};

// FormFlag de um DevicePropDesc (fonte: ISO 15740).
enum FormFlag : uint8_t {
  FORM_NONE  = 0x00,
  FORM_RANGE = 0x01,
  FORM_ENUM  = 0x02,
};

// Valor PTP tipado. Para tipos inteiros guardamos em int64 (com sinal
// estendido quando aplicável); para DT_STR guardamos a string.
struct PtpValue {
  uint16_t    type = DT_UNDEF;
  int64_t     i = 0;
  std::string s;
  bool        isStr = false;
};

// ---- Cursor de leitura com checagem de limites ------------------------------
// Qualquer leitura fora dos limites marca ok()=false e passa a retornar zero;
// assim um dataset truncado nunca causa leitura inválida de memória.
class PtpReader {
public:
  PtpReader(const uint8_t* data, size_t len) : _p(data), _n(len) {}

  bool   ok() const { return _ok; }
  size_t offset() const { return _off; }
  size_t remaining() const { return _off <= _n ? _n - _off : 0; }

  uint8_t  u8();
  uint16_t u16();
  uint32_t u32();
  uint64_t u64();

  // String PTP: u8 = nº de chars (UTF-16LE, incluindo o null terminador),
  // seguido dos chars. Retornamos só o byte baixo de cada char (ASCII/Latin-1).
  std::string str();

  // Array PTP: u32 count seguido de `count` elementos u16.
  std::vector<uint16_t> arrU16();
  void skipArrU16();

  // Array de handles (GetObjectHandles, 0x1007): u32 count + `count` u32.
  // Mesma forma de array-com-contador do resto do PTP, só que de u32.
  std::vector<uint32_t> arrU32();

  // Lê um valor escalar do tipo `dt` (inteiro com sinal estendido) ou string.
  PtpValue value(uint16_t dt);

private:
  bool need(size_t k);
  const uint8_t* _p;
  size_t _n;
  size_t _off = 0;
  bool   _ok = true;
};

// ---- DeviceInfo dataset (ISO 15740, GetDeviceInfo 0x1001) -------------------
struct DeviceInfo {
  uint16_t standardVersion = 0;
  uint32_t vendorExtId = 0;
  uint16_t vendorExtVersion = 0;
  std::string vendorExtDesc;
  uint16_t functionalMode = 0;
  std::vector<uint16_t> operationsSupported;
  std::vector<uint16_t> eventsSupported;
  std::vector<uint16_t> devicePropsSupported;
  std::vector<uint16_t> captureFormats;
  std::vector<uint16_t> imageFormats;
  std::string manufacturer;
  std::string model;
  std::string deviceVersion;   // ~ versão de firmware
  std::string serial;
  bool valid = false;

  bool supportsOperation(uint16_t op) const;
  bool supportsProperty(uint16_t prop) const;
};

// Faz o parse completo do dataset de DeviceInfo. valid=true se model != "".
DeviceInfo parseDeviceInfo(const std::vector<uint8_t>& data);

// ---- DevicePropDesc (ISO 15740, GetDevicePropDesc 0x1014) ------------------
struct DevicePropDesc {
  uint16_t propCode = 0;
  uint16_t dataType = DT_UNDEF;
  uint8_t  getSet   = 0;       // 0 = get-only, 1 = get/set
  PtpValue defaultValue;
  PtpValue currentValue;
  uint8_t  formFlag = FORM_NONE;
  PtpValue rangeMin, rangeMax, rangeStep;   // válidos se formFlag==FORM_RANGE
  std::vector<PtpValue> enumValues;         // válidos se formFlag==FORM_ENUM
  bool valid = false;
};

// Faz o parse de um DevicePropDesc. valid=true se o header pôde ser lido.
DevicePropDesc parseDevicePropDesc(const std::vector<uint8_t>& data);

// ---- DevicePropValue (ISO 15740, GetDevicePropValue 0x1015) ----------------
// O valor "solto" não carrega o tipo na wire: passe o dataType obtido antes via
// DevicePropDesc. `ok` = false se os bytes não bastam para o tipo.
struct DevicePropValue {
  PtpValue value;
  bool ok = false;
};

DevicePropValue parseDevicePropValue(const std::vector<uint8_t>& data, uint16_t dataType);

// Serializa um PtpValue para a data phase de SetDevicePropValue (0x1016).
void encodePtpValue(std::vector<uint8_t>& out, const PtpValue& v);

// ---- ObjectInfo (ISO 15740, GetObjectInfo 0x1008) --------------------------
// Playback (v3.5, experimental): navegação READ-ONLY dos objetos (fotos/vídeos)
// já gravados no cartão, via operações PTP PADRÃO (não é código Sony nenhum —
// mesma disciplina de evidência do resto do projeto: nada fabricado). Layout
// do dataset é o da tabela ObjectInfo do ISO 15740 (fonte: [DOC], igual ao
// DeviceInfo/DevicePropDesc acima). AINDA SEM CAPTURA [CAP] contra a FX30 real:
// o handshake SDIO é proprietário Sony e pode ou não liberar os opcodes-padrão
// de conteúdo (0x1004/0x1007/0x1008/0x100A) durante uma sessão de PC Remote —
// só o hardware real confirma. Ver docs/RE_FX30.md.
struct ObjectInfo {
  uint32_t storageId           = 0;
  uint16_t objectFormat        = 0;
  uint32_t compressedSize      = 0;
  uint16_t thumbFormat         = 0;
  uint32_t thumbCompressedSize = 0;
  uint32_t thumbPixWidth       = 0;
  uint32_t thumbPixHeight      = 0;
  uint32_t imagePixWidth       = 0;
  uint32_t imagePixHeight      = 0;
  uint32_t parentObject        = 0;
  std::string filename;
  std::string captureDate;
  bool valid = false;
};

// Faz o parse de um ObjectInfo. valid=true se o header pôde ser lido inteiro
// (robusto a dataset truncado, igual aos outros parsers desta camada).
ObjectInfo parseObjectInfo(const std::vector<uint8_t>& data);

// Helper para construir um PtpValue inteiro tipado.
inline PtpValue makeIntValue(uint16_t dataType, int64_t i) {
  PtpValue v; v.type = dataType; v.i = i; v.isStr = false; return v;
}

} // namespace ptp
