// =============================================================================
//  RealCaptures.h — blobs REAIS capturados da FX30 (não sintéticos!).
//
//  Diferente de Fixtures.h (dados fabricados), tudo aqui veio da câmera real:
//    ILME-FX30, firmware 6.00, sessão de RE de 2026-07-08/09 (via serial dump,
//    remontado por offset e validado por parse integral). São a base dos testes
//    de REGRESSÃO dos parsers Sony: se o layout do parser mudar e quebrar
//    contra estes bytes, quebrou contra a câmera de verdade.
// =============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nativetest {

// Converte string hex em bytes (helper dos blobs abaixo).
inline std::vector<uint8_t> hexToBytes(const char* hex) {
  auto nib = [](char c) -> uint8_t {
    if (c >= '0' && c <= '9') return uint8_t(c - '0');
    if (c >= 'a' && c <= 'f') return uint8_t(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return uint8_t(c - 'A' + 10);
    return 0;
  };
  std::vector<uint8_t> out;
  for (const char* p = hex; p[0] && p[1]; p += 2)
    out.push_back(uint8_t((nib(p[0]) << 4) | nib(p[1])));
  return out;
}

// SDIO_GetAllExtDevicePropInfo (0x9209) — 396 bytes, 22 props.
// Estado da câmera na captura: Cine EI (ISO base 800), shutter OFF (0xFFFFFFFF),
// iris f/4.5 (450), WB 5500K. Formato: u64 count + por prop
// {code u16, type u16, getSet u8, isEnabled u8, default, current, formFlag, form}.
inline std::vector<uint8_t> fx30PropsDumpReal() {
  return hexToBytes(
      "160000000000000005500400010100001280020c0004001180108006000180028003"
      "80048012802080218022800a500400010100000480020200048001000b5004000101"
      "000006800206000180028004800580038006801050030000020000000002000001d2"
      "0200010200010200000dd20600000000000000ffffffff01803e01000a0019000100"
      "00000fd20400010100007c1501c409ac26640011d20200010000020200001"
      "3d202000001000102000017d202000001000102000021d20200000100010200001ed2"
      "06000000000000002003000002000022d20400010100001100020300010011001000"
      "0ed202000001000502000018d201000001002101ff64011350040001000000000002"
      "000003d20200010100010203000102030450020001000003020000075004000002ff"
      "ffc20101c201c20101000e500400010100005380020d000080020003000400010050"
      "8051805280538059805a805b805c8014d2060000010000000040753902010000000"
      "0ffffffff0100000015d20400000100000000010000ffff0100");
}

// SDIO_GetExtDeviceInfo (0x9202) — 92 bytes.
// version=0x00C8; 25 property codes; 16 control codes (inclui REC=0xD2C8,
// AF=0xD2C1, still=0xD2C2 e os steppáveis 5007/5010/D200/D20D/D21E).
inline std::vector<uint8_t> fx30ExtInfoReal() {
  return hexToBytes(
      "c8001900000005500a500b500c50105000d201d20dd20fd211d213d217d221d21ed2"
      "22d20ed218d2135003d21fd2045007500e5014d215d210000000c1d2c2d2c3d2c4d2"
      "c7d2c8d2c9d20750105000d20dd21ed2cdd2ced2cfd2d0d2");
}

} // namespace nativetest
