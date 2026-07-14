// =============================================================================
//  Ptp.cpp — implementação dos parsers PTP genéricos (ISO 15740).
// =============================================================================
#include "protocol/ptp/Ptp.h"

namespace ptp {

using ptpip::getU16;
using ptpip::getU32;
using ptpip::getU64;

// ---- PtpReader --------------------------------------------------------------
bool PtpReader::need(size_t k) {
  if (!_ok) return false;
  if (_off + k > _n) { _ok = false; return false; }
  return true;
}

uint8_t PtpReader::u8() { if (!need(1)) return 0; return _p[_off++]; }
uint16_t PtpReader::u16() { if (!need(2)) return 0; uint16_t v = getU16(_p + _off); _off += 2; return v; }
uint32_t PtpReader::u32() { if (!need(4)) return 0; uint32_t v = getU32(_p + _off); _off += 4; return v; }
uint64_t PtpReader::u64() { if (!need(8)) return 0; uint64_t v = getU64(_p + _off); _off += 8; return v; }

std::string PtpReader::str() {
  std::string s;
  if (!need(1)) return s;
  uint8_t len = _p[_off++];              // nº de chars UTF-16 (inclui null)
  for (uint8_t i = 0; i < len; ++i) {
    if (!need(2)) break;
    char c = char(_p[_off]);             // byte baixo do UTF-16LE
    _off += 2;
    if (c) s += c;
  }
  return s;
}

std::vector<uint16_t> PtpReader::arrU16() {
  std::vector<uint16_t> out;
  uint32_t count = u32();
  if (!_ok) return out;
  out.reserve(count < 4096 ? count : 0);   // evita reserva absurda em dado ruim
  for (uint32_t i = 0; i < count; ++i) {
    uint16_t v = u16();
    if (!_ok) break;
    out.push_back(v);
  }
  return out;
}

std::vector<uint32_t> PtpReader::arrU32() {
  std::vector<uint32_t> out;
  uint32_t count = u32();
  if (!_ok) return out;
  out.reserve(count < 4096 ? count : 0);   // evita reserva absurda em dado ruim
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t v = u32();
    if (!_ok) break;
    out.push_back(v);
  }
  return out;
}

void PtpReader::skipArrU16() {
  uint32_t count = u32();
  if (!_ok) return;
  need(size_t(count) * 2);
  _off += size_t(count) * 2;
}

PtpValue PtpReader::value(uint16_t dt) {
  PtpValue v; v.type = dt;
  switch (dt) {
    case DT_INT8:   v.i = int8_t(u8());  break;
    case DT_UINT8:  v.i = u8();          break;
    case DT_INT16:  v.i = int16_t(u16()); break;
    case DT_UINT16: v.i = u16();         break;
    case DT_INT32:  v.i = int32_t(u32()); break;
    case DT_UINT32: v.i = u32();         break;
    case DT_INT64:  v.i = int64_t(u64()); break;
    case DT_UINT64: v.i = int64_t(u64()); break;   // guardado como int64 (bits preservados)
    case DT_STR:    v.s = str(); v.isStr = true; break;
    default:
      // Arrays AINT8..AUINT32 (0x4001..0x4006): u32 count + count×elem. Surgem no
      // dump v300 (ex. curvas/tabelas). Pulamos preservando alinhamento (guardamos
      // o count em .i) — sem isso o parser morre no 1º array e perde o resto.
      if ((dt & 0xF000) == 0x4000) {
        static const uint8_t esz[8] = {0,1,1,2,2,4,4,0};  // por (dt & 0x0F)
        uint8_t es = esz[dt & 0x07];
        uint32_t count = u32();
        if (es && need(size_t(count) * es)) _off += size_t(count) * es;
        else _ok = false;
        v.i = count;
      } else {
        // 128-bit e outros ainda não mapeados: falha controlada.
        _ok = false;
      }
      break;
  }
  return v;
}

// ---- DeviceInfo -------------------------------------------------------------
bool DeviceInfo::supportsOperation(uint16_t op) const {
  for (uint16_t x : operationsSupported) if (x == op) return true;
  return false;
}
bool DeviceInfo::supportsProperty(uint16_t prop) const {
  for (uint16_t x : devicePropsSupported) if (x == prop) return true;
  return false;
}

DeviceInfo parseDeviceInfo(const std::vector<uint8_t>& data) {
  DeviceInfo di;
  PtpReader r(data.data(), data.size());

  di.standardVersion  = r.u16();
  di.vendorExtId      = r.u32();
  di.vendorExtVersion = r.u16();
  di.vendorExtDesc    = r.str();
  di.functionalMode   = r.u16();
  di.operationsSupported  = r.arrU16();
  di.eventsSupported      = r.arrU16();
  di.devicePropsSupported = r.arrU16();
  di.captureFormats       = r.arrU16();
  di.imageFormats         = r.arrU16();
  di.manufacturer = r.str();
  di.model        = r.str();
  di.deviceVersion = r.str();
  di.serial       = r.str();

  di.valid = r.ok() && !di.model.empty();
  return di;
}

// ---- DevicePropDesc ---------------------------------------------------------
DevicePropDesc parseDevicePropDesc(const std::vector<uint8_t>& data) {
  DevicePropDesc d;
  PtpReader r(data.data(), data.size());

  d.propCode = r.u16();
  d.dataType = r.u16();
  d.getSet   = r.u8();
  d.defaultValue = r.value(d.dataType);
  d.currentValue = r.value(d.dataType);
  d.formFlag = r.u8();

  if (d.formFlag == FORM_RANGE) {
    d.rangeMin  = r.value(d.dataType);
    d.rangeMax  = r.value(d.dataType);
    d.rangeStep = r.value(d.dataType);
  } else if (d.formFlag == FORM_ENUM) {
    uint16_t count = r.u16();
    d.enumValues.reserve(count < 4096 ? count : 0);
    for (uint16_t i = 0; i < count; ++i) {
      PtpValue v = r.value(d.dataType);
      if (!r.ok()) break;
      d.enumValues.push_back(v);
    }
  }

  d.valid = r.ok();
  return d;
}

// ---- DevicePropValue --------------------------------------------------------
DevicePropValue parseDevicePropValue(const std::vector<uint8_t>& data, uint16_t dataType) {
  DevicePropValue out;
  PtpReader r(data.data(), data.size());
  out.value = r.value(dataType);
  out.ok = r.ok();
  return out;
}

// ---- ObjectInfo ---------------------------------------------------------
ObjectInfo parseObjectInfo(const std::vector<uint8_t>& data) {
  ObjectInfo o;
  PtpReader r(data.data(), data.size());

  o.storageId      = r.u32();
  o.objectFormat    = r.u16();
  r.u16();                       // ProtectionStatus (não usado)
  o.compressedSize  = r.u32();
  o.thumbFormat     = r.u16();
  o.thumbCompressedSize = r.u32();
  o.thumbPixWidth   = r.u32();
  o.thumbPixHeight  = r.u32();
  o.imagePixWidth   = r.u32();
  o.imagePixHeight  = r.u32();
  r.u32();                       // ImageBitDepth (não usado)
  o.parentObject    = r.u32();
  r.u16();                       // AssociationType (não usado)
  r.u32();                       // AssociationDesc (não usado)
  r.u32();                       // SequenceNumber (não usado)
  o.filename        = r.str();
  o.captureDate     = r.str();
  r.str();                       // ModificationDate (não usado)
  r.str();                       // Keywords (não usado)

  o.valid = r.ok();
  return o;
}

void encodePtpValue(std::vector<uint8_t>& out, const PtpValue& v) {
  switch (v.type) {
    case DT_INT8:
    case DT_UINT8:
      out.push_back(uint8_t(v.i));
      break;
    case DT_INT16:
    case DT_UINT16:
      ptpip::putU16(out, uint16_t(v.i));
      break;
    case DT_INT32:
    case DT_UINT32:
      ptpip::putU32(out, uint32_t(v.i));
      break;
    case DT_INT64:
    case DT_UINT64:
      ptpip::putU64(out, uint64_t(v.i));
      break;
    case DT_STR: {
      // String PTP: u8 count(inclui null) + chars UTF-16LE.
      if (v.s.empty()) { out.push_back(0); break; }
      out.push_back(uint8_t(v.s.size() + 1));
      for (char c : v.s) { out.push_back(uint8_t(c)); out.push_back(0); }
      out.push_back(0); out.push_back(0);
      break;
    }
    default:
      // Tipos array/128-bit não são serializados aqui (TODO se surgirem).
      break;
  }
}

} // namespace ptp
