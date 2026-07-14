// =============================================================================
//  Fixtures.h — datasets SINTÉTICOS para os testes offline.
//
//  ATENÇÃO (disciplina de evidência §6/§7.2): tudo aqui é FABRICADO para exercer
//  o CLIENTE (parsers e transporte), NÃO é uma captura real da FX30. Os valores
//  (opcodes suportados, "ILME-FX30", "3.00", serial) são plausíveis porém
//  sintéticos e marcados como tal. Quando o humano trouxer uma captura real,
//  ela substitui estes fixtures — mas o formato do dataset (ISO 15740) é padrão.
// =============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "protocol/ptpip/Framing.h"

namespace nativetest {

// String no formato PTP: u8 (nº de chars UTF-16, INCLUINDO o null) + chars LE.
inline void putPtpString(std::vector<uint8_t>& b, const std::string& s) {
  if (s.empty()) { b.push_back(0); return; }
  b.push_back(uint8_t(s.size() + 1));           // +1 = null terminador
  for (char c : s) { b.push_back(uint8_t(c)); b.push_back(0); }
  b.push_back(0); b.push_back(0);               // null UTF-16
}

// Array PTP AUINT16: u32 count + count*u16.
inline void putPtpArrU16(std::vector<uint8_t>& b, const std::vector<uint16_t>& v) {
  ptpip::putU32(b, uint32_t(v.size()));
  for (uint16_t x : v) ptpip::putU16(b, x);
}

// Array PTP de handles (GetObjectHandles, 0x1007): u32 count + count*u32.
inline void putPtpArrU32(std::vector<uint8_t>& b, const std::vector<uint32_t>& v) {
  ptpip::putU32(b, uint32_t(v.size()));
  for (uint32_t x : v) ptpip::putU32(b, x);
}

// Dataset DeviceInfo sintético (ISO 15740). Modelo = "ILME-FX30" (SINTÉTICO).
inline std::vector<uint8_t> deviceInfoFixture() {
  std::vector<uint8_t> d;
  ptpip::putU16(d, 100);            // StandardVersion (1.00 * 100)
  ptpip::putU32(d, 0x00000011);     // VendorExtensionID (sintético)
  ptpip::putU16(d, 100);            // VendorExtensionVersion
  putPtpString(d, "Sony PTP");      // VendorExtensionDesc
  ptpip::putU16(d, 0);              // FunctionalMode
  // OperationsSupported (inclui padrão + SDIO Sony sintéticos)
  putPtpArrU16(d, {0x1001, 0x1002, 0x1003, 0x1014, 0x1015, 0x1016,
                   0x9201, 0x9202, 0x9205, 0x9207, 0x9209});
  putPtpArrU16(d, {0x4001, 0x4002});                 // EventsSupported
  putPtpArrU16(d, {0x5001, 0x5003, 0x5004, 0xD200}); // DevicePropsSupported
  putPtpArrU16(d, {});                               // CaptureFormats
  putPtpArrU16(d, {0x3801});                         // ImageFormats
  putPtpString(d, "Sony");          // Manufacturer
  putPtpString(d, "ILME-FX30");     // Model (SINTÉTICO)
  putPtpString(d, "3.00");          // DeviceVersion (SINTÉTICO)
  putPtpString(d, "SYNTH-0001");    // SerialNumber (SINTÉTICO)
  return d;
}

// DevicePropDesc sintético de tipo UINT16 (ex.: uma prop enumerada tipo ISO).
// formFlag = ENUM com 3 valores. propCode/valores SINTÉTICOS.
inline std::vector<uint8_t> devicePropDescEnumFixture() {
  std::vector<uint8_t> d;
  ptpip::putU16(d, 0x5003);         // DevicePropCode (sintético)
  ptpip::putU16(d, 0x0004);         // DataType = UINT16
  d.push_back(0x01);                // GetSet = 1 (get/set)
  ptpip::putU16(d, 100);            // DefaultValue
  ptpip::putU16(d, 200);            // CurrentValue
  d.push_back(0x02);                // FormFlag = ENUM
  ptpip::putU16(d, 3);              // count
  ptpip::putU16(d, 100);
  ptpip::putU16(d, 200);
  ptpip::putU16(d, 400);
  return d;
}

// DevicePropDesc sintético de tipo INT16 com FormFlag = RANGE.
inline std::vector<uint8_t> devicePropDescRangeFixture() {
  std::vector<uint8_t> d;
  ptpip::putU16(d, 0x5010);         // DevicePropCode (sintético)
  ptpip::putU16(d, 0x0003);         // DataType = INT16
  d.push_back(0x01);                // GetSet = 1
  ptpip::putU16(d, uint16_t(int16_t(0)));    // DefaultValue = 0
  ptpip::putU16(d, uint16_t(int16_t(-3)));   // CurrentValue = -3
  d.push_back(0x01);                // FormFlag = RANGE
  ptpip::putU16(d, uint16_t(int16_t(-9)));   // MIN = -9
  ptpip::putU16(d, uint16_t(int16_t(9)));    // MAX = +9
  ptpip::putU16(d, uint16_t(int16_t(3)));    // STEP = 3
  return d;
}

// Dados sintéticos p/ SDIO_GET_ALL_EXT_DEV_PROP (M2 dumpAllProps). Conteúdo
// opaco de propósito: no firmware isto é salvo cru no SD e decifrado offline.
inline std::vector<uint8_t> allExtPropsFixture() {
  std::vector<uint8_t> d;
  ptpip::putU32(d, 2);              // NumberOfProperties (sintético)
  // bloco opaco 1
  ptpip::putU16(d, 0xD200); ptpip::putU16(d, 0x0004); d.push_back(0x01);
  ptpip::putU16(d, 800);
  // bloco opaco 2
  ptpip::putU16(d, 0xD201); ptpip::putU16(d, 0x0002); d.push_back(0x01);
  d.push_back(0x05);
  return d;
}

// Dataset ObjectInfo sintético (ISO 15740, GetObjectInfo 0x1008). v3.5:
// Playback experimental — filename/dimensões SINTÉTICOS, só p/ exercer o parser.
inline std::vector<uint8_t> objectInfoFixture() {
  std::vector<uint8_t> d;
  ptpip::putU32(d, 0x00010001);     // StorageID (sintético)
  ptpip::putU16(d, 0x3801);         // ObjectFormat = EXIF/JPEG
  ptpip::putU16(d, 0);              // ProtectionStatus
  ptpip::putU32(d, 5242880);        // ObjectCompressedSize (5 MB, sintético)
  ptpip::putU16(d, 0x3808);         // ThumbFormat
  ptpip::putU32(d, 12345);          // ThumbCompressedSize
  ptpip::putU32(d, 160);            // ThumbPixWidth
  ptpip::putU32(d, 120);            // ThumbPixHeight
  ptpip::putU32(d, 3840);           // ImagePixWidth
  ptpip::putU32(d, 2160);           // ImagePixHeight
  ptpip::putU32(d, 24);             // ImageBitDepth
  ptpip::putU32(d, 0);              // ParentObject
  ptpip::putU16(d, 0);              // AssociationType
  ptpip::putU32(d, 0);              // AssociationDesc
  ptpip::putU32(d, 1);              // SequenceNumber
  putPtpString(d, "DSC00001.JPG");  // Filename (SINTÉTICO)
  putPtpString(d, "20260714T120000"); // CaptureDate (SINTÉTICO)
  putPtpString(d, "");              // ModificationDate
  putPtpString(d, "");              // Keywords
  return d;
}

} // namespace nativetest
