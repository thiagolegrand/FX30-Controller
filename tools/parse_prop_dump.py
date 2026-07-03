#!/usr/bin/env python3
# =============================================================================
#  parse_prop_dump.py — leitor OFFLINE do dump de propriedades salvo no SD.
#
#  O firmware (SonyCamera::dumpAllProps -> SDIO_GET_ALL_EXT_DEV_PROP) grava a
#  resposta crua em /fx30/props-*.bin. Esta ferramenta lê esse .bin e decodifica
#  no MELHOR ESFORÇO usando o layout de DevicePropDesc PADRÃO (ISO 15740).
#
#  AVISO (disciplina de evidência §6): o formato EXATO do bloco estendido Sony
#  pode diferir do padrão (campos extras). Portanto isto é uma LEITURA
#  EXPLORATÓRIA para acelerar a RE — os campos confirmados viram tabela em
#  docs/RE_FX30.md; o que divergir permanece TODO(FX30). Quando o layout real
#  for confirmado por captura, ajuste read_desc() aqui.
#
#  Uso:
#    python3 tools/parse_prop_dump.py /caminho/props-123.bin
#    python3 tools/parse_prop_dump.py --selftest
# =============================================================================
import argparse
import struct
import sys

# Tamanho (bytes) por DatatypeCode PTP escalar. STR = 0xFFFF tratado à parte.
TYPE_SIZE = {
    0x0001: 1, 0x0002: 1,          # INT8, UINT8
    0x0003: 2, 0x0004: 2,          # INT16, UINT16
    0x0005: 4, 0x0006: 4,          # INT32, UINT32
    0x0007: 8, 0x0008: 8,          # INT64, UINT64
}
TYPE_SIGNED = {0x0001, 0x0003, 0x0005, 0x0007}
TYPE_NAME = {
    0x0001: "INT8", 0x0002: "UINT8", 0x0003: "INT16", 0x0004: "UINT16",
    0x0005: "INT32", 0x0006: "UINT32", 0x0007: "INT64", 0x0008: "UINT64",
    0xFFFF: "STR",
}
FORM_NAME = {0: "NONE", 1: "RANGE", 2: "ENUM"}


class Reader:
    def __init__(self, data):
        self.d = data
        self.off = 0
        self.ok = True

    def need(self, k):
        if self.off + k > len(self.d):
            self.ok = False
            return False
        return True

    def u(self, size, signed=False):
        if not self.need(size):
            return 0
        v = int.from_bytes(self.d[self.off:self.off + size], "little", signed=signed)
        self.off += size
        return v

    def value(self, dtype):
        if dtype == 0xFFFF:  # string PTP
            if not self.need(1):
                return ""
            n = self.d[self.off]; self.off += 1
            raw = self.d[self.off:self.off + n * 2]; self.off += n * 2
            try:
                return raw.decode("utf-16-le").rstrip("\x00")
            except Exception:
                return raw.hex()
        size = TYPE_SIZE.get(dtype)
        if size is None:
            self.ok = False
            return None
        return self.u(size, signed=(dtype in TYPE_SIGNED))


def read_desc(r):
    """Lê um DevicePropDesc PADRÃO. Retorna dict ou None se não bater."""
    start = r.off
    code = r.u(2)
    dtype = r.u(2)
    getset = r.u(1)
    if not r.ok:
        return None
    default = r.value(dtype)
    current = r.value(dtype)
    form = r.u(1)
    rng = None
    enum = None
    if form == 1:  # RANGE
        rng = (r.value(dtype), r.value(dtype), r.value(dtype))
    elif form == 2:  # ENUM
        n = r.u(2)
        enum = [r.value(dtype) for _ in range(n)]
    if not r.ok:
        r.off = start
        return None
    return {
        "code": code, "dtype": dtype, "getset": getset,
        "default": default, "current": current, "form": form,
        "range": rng, "enum": enum, "bytes": r.off - start,
    }


def fmt_desc(d):
    tn = TYPE_NAME.get(d["dtype"], f"0x{d['dtype']:04x}")
    line = (f"  prop 0x{d['code']:04x}  type={tn:<6} "
            f"getset={'RW' if d['getset'] else 'RO'}  "
            f"cur={d['current']}  def={d['default']}  form={FORM_NAME.get(d['form'], d['form'])}")
    extra = ""
    if d["range"]:
        extra = f"    range min={d['range'][0]} max={d['range'][1]} step={d['range'][2]}"
    elif d["enum"] is not None:
        extra = f"    enum={d['enum']}"
    return line + ("\n" + extra if extra else "")


def hexdump(b, limit=256):
    b = b[:limit]
    out = []
    for i in range(0, len(b), 16):
        c = b[i:i + 16]
        out.append(f"    {i:04x}  " + " ".join(f"{x:02x}" for x in c))
    return "\n".join(out)


def parse_dump(data):
    print(f"[i] dump de {len(data)} bytes")
    r = Reader(data)
    # Hipótese comum: u32 count no início. Se o 1º u32 for pequeno e plausível,
    # tratamos como contador; senão, tentamos ler descs direto.
    count_guess = struct.unpack_from("<I", data, 0)[0] if len(data) >= 4 else 0
    if 0 < count_guess < 4096:
        print(f"[i] possível contador inicial (u32) = {count_guess}  (hipótese — TODO(FX30))")
        r.off = 4

    found = 0
    while r.off < len(data):
        d = read_desc(r)
        if d is None:
            print(f"[!] layout divergiu em offset {r.off} — resto em hexdump "
                  f"(ajustar read_desc quando o formato Sony for confirmado):")
            print(hexdump(data[r.off:]))
            break
        print(fmt_desc(d))
        found += 1
    print(f"[i] {found} descritor(es) lido(s) no melhor esforço.")
    print("[i] confirme os property codes/format em docs/RE_FX30.md (nada é 'real' sem captura).")
    return found


def _build_sample():
    """Bytes sintéticos: u32 count + 2 DevicePropDesc padrão (enum + range)."""
    b = struct.pack("<I", 2)
    # prop 0x5003 UINT16 enum {100,200,400}, cur=200
    b += struct.pack("<HHB", 0x5003, 0x0004, 1)
    b += struct.pack("<HH", 100, 200)          # default, current
    b += struct.pack("<B", 2) + struct.pack("<H", 3)
    b += struct.pack("<HHH", 100, 200, 400)
    # prop 0x5010 INT16 range [-9..9] step 3, cur=-3
    b += struct.pack("<HHB", 0x5010, 0x0003, 1)
    b += struct.pack("<hh", 0, -3)             # default, current
    b += struct.pack("<B", 1)
    b += struct.pack("<hhh", -9, 9, 3)
    return b


def selftest():
    data = _build_sample()
    r = Reader(data)
    r.off = 4
    d1 = read_desc(r)
    d2 = read_desc(r)
    ok = (d1 and d2
          and d1["code"] == 0x5003 and d1["enum"] == [100, 200, 400] and d1["current"] == 200
          and d2["code"] == 0x5010 and d2["current"] == -3 and d2["range"] == (-9, 9, 3))
    print("selftest:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description="Parser offline do dump de props (SD).")
    ap.add_argument("dump", nargs="?", help="arquivo .bin salvo pelo firmware")
    ap.add_argument("--selftest", action="store_true")
    args = ap.parse_args()
    if args.selftest:
        return selftest()
    if not args.dump:
        ap.print_help()
        return 2
    try:
        with open(args.dump, "rb") as f:
            parse_dump(f.read())
        return 0
    except OSError as e:
        print(f"[erro] {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
