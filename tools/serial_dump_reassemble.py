#!/usr/bin/env python3
# =============================================================================
#  serial_dump_reassemble.py — remonta blobs emitidos pelo firmware na serial.
#
#  O firmware emite dumps em linhas marcadas por offset ("[D]0016:<hex>",
#  "[E]0000:<hex>"), repetidos periodicamente, porque o USB-CDC do ESP32-S3
#  DESCARTA bytes em rajadas (perda real observada nesta RE). Este script junta
#  as linhas ÍNTEGRAS de várias emissões (o que uma perde, outra traz) e
#  reconstrói o blob completo, validando contra o len= do cabeçalho.
#
#  Uso:
#    cat /dev/cu.usbmodemXXXX > captura.txt   (deixe acumular 2+ emissões)
#    python3 tools/serial_dump_reassemble.py captura.txt --tag D -o props.bin
#    python3 tools/serial_dump_reassemble.py captura.txt --tag E -o extinfo.bin
#
#  Aceita múltiplos arquivos de captura (faz merge de todos).
# =============================================================================
import argparse
import re
import sys


def reassemble(texts, tag):
    declen = None
    for txt in texts:
        m = re.search(r"\[dump " + re.escape(tag) + r"\] BEGIN len=(\d+)", txt)
        if not m:  # formato antigo: "[dump] BEGIN op=... len=N"
            m = re.search(r"\[dump\] BEGIN[^\n]*len=(\d+)", txt)
        if m:
            declen = int(m.group(1))
            break
    if declen is None:
        print("[erro] nenhum cabeçalho '[dump ...] BEGIN len=' encontrado", file=sys.stderr)
        return None

    chunks = {}
    pat = re.compile(r"\[" + re.escape(tag) + r"\](\d{4}):([0-9A-Fa-f]*)")
    for txt in texts:
        for off_s, hx in pat.findall(txt):
            off = int(off_s)
            if len(hx) % 2:
                hx = hx[:-1]                    # nibble final perdido
            b = bytes.fromhex(hx)
            expected = 16 if off + 16 <= declen else declen - off
            if len(b) == expected:              # só linhas íntegras entram
                chunks.setdefault(off, b)

    need = list(range(0, declen, 16))
    missing = [o for o in need if o not in chunks]
    print(f"[i] len={declen}  offsets {len(need) - len(missing)}/{len(need)}"
          + (f"  faltando={missing}" if missing else "  COMPLETO"))
    if missing:
        return None
    return b"".join(chunks[o] for o in need)


def main():
    ap = argparse.ArgumentParser(description="Remonta dumps seriais [D]/[E] do firmware.")
    ap.add_argument("captures", nargs="+", help="arquivo(s) de captura da serial")
    ap.add_argument("--tag", default="D", help="tag do dump (D=props 0x9209, E=extinfo 0x9202)")
    ap.add_argument("-o", "--out", required=True, help="arquivo .bin de saída")
    args = ap.parse_args()

    texts = []
    for path in args.captures:
        with open(path, "rb") as f:
            texts.append(f.read().decode("utf-8", "replace"))

    blob = reassemble(texts, args.tag)
    if blob is None:
        print("[erro] blob incompleto — capture mais emissões e rode de novo", file=sys.stderr)
        return 1
    with open(args.out, "wb") as f:
        f.write(blob)
    print(f"[ok] {len(blob)} bytes -> {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
