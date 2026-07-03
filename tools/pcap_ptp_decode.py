#!/usr/bin/env python3
# =============================================================================
#  pcap_ptp_decode.py — decodifica PTP-IP (porta 15740) de um .pcap/.pcapng.
#
#  Objetivo (§7.3 do prompt): a partir de uma captura Wireshark do app oficial
#  falando com a FX30 (Autent. Acesso = OFF), imprimir um TRANSCRIPT cronológico
#  pronto p/ virar tabela C++ em protocol/sony/SonyCamera:
#    - sequência do 2º handshake (SDIO_Connect ...),
#    - opcodes, parâmetros, transaction ids,
#    - data phases (hexdump), property codes e formatos.
#
#  SEM DEPENDÊNCIAS: só a stdlib do Python 3 (parsers de pcap/pcapng, IPv4/TCP e
#  reassembly TCP embutidos). Assim roda em qualquer máquina com Wireshark.
#
#  Uso:
#    python3 tools/pcap_ptp_decode.py captura.pcapng
#    python3 tools/pcap_ptp_decode.py captura.pcap --port 15740 --max-hex 256
#    python3 tools/pcap_ptp_decode.py --make-sample test_pcaps/sample.pcap
#    python3 tools/pcap_ptp_decode.py --selftest
#
#  Identificadores em inglês; comentários em PT-BR (padrão do projeto).
# =============================================================================
import argparse
import struct
import sys

# ---- Tabelas de nomes (fonte citada; CONFIRMAR NA FX30 os 0x92xx/0xD2xx) ----
PACKET_TYPES = {
    1: "InitCommandRequest", 2: "InitCommandAck", 3: "InitEventRequest",
    4: "InitEventAck", 5: "InitFail", 6: "OperationRequest",
    7: "OperationResponse", 8: "Event", 9: "StartData", 10: "Data",
    11: "CancelTransaction", 12: "EndData", 13: "Ping", 14: "Pong",
}  # fonte: CIPA DC-X005 / ISO 15740

OPCODES = {
    # PTP padrão (fonte: ISO 15740)
    0x1001: "GetDeviceInfo", 0x1002: "OpenSession", 0x1003: "CloseSession",
    0x1004: "GetStorageIDs", 0x1014: "GetDevicePropDesc",
    0x1015: "GetDevicePropValue", 0x1016: "SetDevicePropValue",
    # Sony SDIO (fonte: relatório Apêndice A / sequoia-ptpy / libgphoto2 —
    # variam por modelo → CONFIRMAR NA FX30)
    0x9201: "SDIO_Connect?", 0x9202: "SDIO_GetExtDeviceInfo?",
    0x9205: "SDIO_SetExtDevicePropValue?", 0x9207: "SDIO_ControlDevice?",
    0x9209: "SDIO_GetAllExtDevicePropInfo?", 0x920A: "SDIO_GetExtLensInfo?",
}

RESP_CODES = {
    0x2001: "OK", 0x2002: "GeneralError", 0x2003: "SessionNotOpen",
    0x2006: "ParameterNotSupported", 0x2019: "DeviceBusy",
    0x201E: "SessionAlreadyOpen",
}  # fonte: ISO 15740


# =============================================================================
#  Leitura de arquivos de captura (pcap clássico + pcapng), só stdlib
# =============================================================================
def read_capture(path):
    """Retorna lista de (ts_float, link_type, frame_bytes)."""
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 4:
        raise ValueError("arquivo muito curto")
    magic = data[:4]
    if magic in (b"\xa1\xb2\xc3\xd4", b"\xd4\xc3\xb2\xa1",
                 b"\xa1\xb2\x3c\x4d", b"\x4d\x3c\xb2\xa1"):
        return _read_pcap(data)
    if magic == b"\x0a\x0d\x0d\x0a":
        return _read_pcapng(data)
    raise ValueError("formato não reconhecido (esperado pcap ou pcapng)")


def _read_pcap(data):
    # Global header: magic(4) vmaj(2) vmin(2) zone(4) sig(4) snap(4) net(4)
    if data[:4] in (b"\xa1\xb2\xc3\xd4", b"\xa1\xb2\x3c\x4d"):
        endian = ">"
    else:
        endian = "<"
    nano = data[:4] in (b"\xa1\xb2\x3c\x4d", b"\x4d\x3c\xb2\xa1")
    (_maj, _min, _zone, _sig, _snap, net) = struct.unpack(
        endian + "HHiIII", data[4:24])
    out = []
    off = 24
    while off + 16 <= len(data):
        ts_sec, ts_frac, incl, _orig = struct.unpack(
            endian + "IIII", data[off:off + 16])
        off += 16
        frame = data[off:off + incl]
        off += incl
        ts = ts_sec + ts_frac / (1e9 if nano else 1e6)
        out.append((ts, net, frame))
    return out


def _read_pcapng(data):
    out = []
    off = 0
    endian = "<"
    if_linktypes = []  # link type por interface (IDB), na ordem
    while off + 12 <= len(data):
        # cada bloco: type(4) len(4) ... len(4)
        btype = struct.unpack_from(endian + "I", data, off)[0]
        # Section Header Block define a endianness pelo byte-order magic
        if btype == 0x0A0D0D0A:
            bom = struct.unpack_from("<I", data, off + 8)[0]
            endian = "<" if bom == 0x1A2B3C4D else ">"
            btype = struct.unpack_from(endian + "I", data, off)[0]
        blen = struct.unpack_from(endian + "I", data, off + 4)[0]
        if blen < 12 or off + blen > len(data):
            break
        body = data[off:off + blen]
        if btype == 0x00000001:  # Interface Description Block
            linktype = struct.unpack_from(endian + "H", body, 8)[0]
            if_linktypes.append(linktype)
        elif btype == 0x00000006:  # Enhanced Packet Block
            (iface, tsh, tsl, cap_len, _orig) = struct.unpack_from(
                endian + "IIIII", body, 8)
            frame = body[28:28 + cap_len]
            ts = ((tsh << 32) | tsl) / 1e6  # assume resolução us (default)
            lt = if_linktypes[iface] if iface < len(if_linktypes) else 1
            out.append((ts, lt, frame))
        elif btype == 0x00000003:  # Simple Packet Block
            cap_len = struct.unpack_from(endian + "I", body, 8)[0]
            frame = body[12:12 + cap_len]
            lt = if_linktypes[0] if if_linktypes else 1
            out.append((0.0, lt, frame))
        off += blen
    return out


# =============================================================================
#  Ethernet / IPv4 / TCP
# =============================================================================
def parse_frame(link_type, frame):
    """Retorna (ip_src, ip_dst, sport, dport, seq, payload) ou None."""
    if link_type == 1:            # Ethernet
        if len(frame) < 14:
            return None
        etype = struct.unpack_from(">H", frame, 12)[0]
        l3 = frame[14:]
        if etype == 0x8100:       # 802.1Q VLAN
            if len(frame) < 18:
                return None
            etype = struct.unpack_from(">H", frame, 16)[0]
            l3 = frame[18:]
        if etype != 0x0800:
            return None
    elif link_type in (101, 12, 14):   # Raw IP
        l3 = frame
    elif link_type == 113:             # Linux SLL
        if len(frame) < 16:
            return None
        etype = struct.unpack_from(">H", frame, 14)[0]
        if etype != 0x0800:
            return None
        l3 = frame[16:]
    else:
        return None

    if len(l3) < 20 or (l3[0] >> 4) != 4:
        return None
    ihl = (l3[0] & 0x0F) * 4
    proto = l3[9]
    if proto != 6:                # TCP
        return None
    ip_src = ".".join(str(b) for b in l3[12:16])
    ip_dst = ".".join(str(b) for b in l3[16:20])
    total_len = struct.unpack_from(">H", l3, 2)[0]
    l4 = l3[ihl:total_len] if total_len >= ihl else l3[ihl:]
    if len(l4) < 20:
        return None
    sport, dport, seq = struct.unpack_from(">HHI", l4, 0)
    doff = (l4[12] >> 4) * 4
    payload = l4[doff:]
    return (ip_src, ip_dst, sport, dport, seq, payload)


# =============================================================================
#  Reassembly TCP por direção + framer PTP-IP
# =============================================================================
class DirStream:
    """Acumula bytes de uma direção TCP, ordenando por número de sequência."""
    def __init__(self):
        self.isn = None
        self.segments = {}   # rel_seq -> payload
        self.consumed = 0    # bytes já entregues ao framer
        self.buf = bytearray()

    def add(self, seq, payload):
        if not payload:
            return
        if self.isn is None:
            self.isn = seq
        rel = (seq - self.isn) & 0xFFFFFFFF
        # heurística p/ wrap: mantemos o rel simples (capturas costumam ser curtas)
        self.segments[rel] = payload

    def assemble(self):
        """Concatena os segmentos contíguos em ordem de sequência."""
        self.buf = bytearray()
        expected = 0
        for rel in sorted(self.segments):
            if rel < expected:
                # sobreposição: pula o que já temos
                skip = expected - rel
                seg = self.segments[rel][skip:]
                if seg:
                    self.buf += seg
                    expected += len(seg)
            elif rel == expected:
                seg = self.segments[rel]
                self.buf += seg
                expected += len(seg)
            else:
                # buraco (segmento perdido): para aqui — reassembly incompleto
                break
        return bytes(self.buf)


def iter_ptpip_packets(stream_bytes):
    """Gera (ptype, payload) de um stream de bytes PTP-IP."""
    off = 0
    n = len(stream_bytes)
    while off + 8 <= n:
        length, ptype = struct.unpack_from("<II", stream_bytes, off)
        if length < 8 or off + length > n:
            break
        payload = stream_bytes[off + 8:off + length]
        yield (ptype, payload)
        off += length


# =============================================================================
#  Decodificação semântica de um pacote PTP-IP
# =============================================================================
def hexdump(b, max_bytes):
    b = b[:max_bytes]
    lines = []
    for i in range(0, len(b), 16):
        chunk = b[i:i + 16]
        hexs = " ".join(f"{x:02x}" for x in chunk)
        asc = "".join(chr(x) if 32 <= x < 127 else "." for x in chunk)
        lines.append(f"      {i:04x}  {hexs:<47}  {asc}")
    return "\n".join(lines)


def utf16le_str(b):
    """Lê string PTP: u8 count(inclui null) + chars UTF-16LE."""
    if not b:
        return "", 0
    count = b[0]
    raw = b[1:1 + count * 2]
    try:
        s = raw.decode("utf-16-le").rstrip("\x00")
    except Exception:
        s = "".join(chr(raw[i]) for i in range(0, len(raw), 2) if raw[i])
    return s, 1 + count * 2


def describe_packet(ptype, payload, max_hex):
    name = PACKET_TYPES.get(ptype, f"Unknown(0x{ptype:x})")
    lines = [f"  PTP-IP {name} (type={ptype}, {len(payload)} bytes)"]

    if ptype == 1 and len(payload) >= 16:  # InitCommandRequest
        guid = payload[:16].hex()
        hostname, _ = utf16le_str(payload[16:])
        lines.append(f"      GUID={guid}")
        lines.append(f"      HostName=\"{hostname}\"")
    elif ptype == 2 and len(payload) >= 20:  # InitCommandAck
        conn = struct.unpack_from("<I", payload, 0)[0]
        guid = payload[4:20].hex()
        camname, _ = utf16le_str(payload[20:])
        lines.append(f"      ConnectionNumber={conn}")
        lines.append(f"      CameraGUID={guid}")
        lines.append(f"      CameraName=\"{camname}\"")
    elif ptype == 3 and len(payload) >= 4:  # InitEventRequest
        conn = struct.unpack_from("<I", payload, 0)[0]
        lines.append(f"      ConnectionNumber={conn}")
    elif ptype == 6 and len(payload) >= 10:  # OperationRequest
        dpi, opcode, tid = struct.unpack_from("<IHI", payload, 0)
        opname = OPCODES.get(opcode, f"0x{opcode:04x}")
        nparams = (len(payload) - 10) // 4
        params = struct.unpack_from("<" + "I" * nparams, payload, 10) if nparams else ()
        pstr = ", ".join(f"0x{p:08x}" for p in params)
        dpi_txt = {1: "no-data/in", 2: "data-out"}.get(dpi, str(dpi))
        lines.append(f"      Opcode=0x{opcode:04x} {opname}  tid={tid}  dataPhase={dpi_txt}")
        lines.append(f"      Params=[{pstr}]")
    elif ptype == 7 and len(payload) >= 6:  # OperationResponse
        rc, tid = struct.unpack_from("<HI", payload, 0)
        rcname = RESP_CODES.get(rc, f"0x{rc:04x}")
        nparams = (len(payload) - 6) // 4
        params = struct.unpack_from("<" + "I" * nparams, payload, 6) if nparams else ()
        pstr = ", ".join(f"0x{p:08x}" for p in params)
        lines.append(f"      ResponseCode=0x{rc:04x} {rcname}  tid={tid}")
        if params:
            lines.append(f"      Params=[{pstr}]")
    elif ptype in (9, 10, 12):  # StartData / Data / EndData
        if len(payload) >= 4:
            tid = struct.unpack_from("<I", payload, 0)[0]
            body = payload[4:]
            if ptype == 9 and len(payload) >= 12:
                total = struct.unpack_from("<Q", payload, 4)[0]
                lines.append(f"      tid={tid}  totalLen={total}")
            else:
                lines.append(f"      tid={tid}  dataLen={len(body)}")
                if body:
                    lines.append(hexdump(body, max_hex))
    elif ptype == 8 and len(payload) >= 6:  # Event
        code, tid = struct.unpack_from("<HI", payload, 0)
        lines.append(f"      EventCode=0x{code:04x}  tid={tid}")
    else:
        if payload:
            lines.append(hexdump(payload, max_hex))
    return "\n".join(lines)


# =============================================================================
#  Pipeline principal
# =============================================================================
def decode_file(path, port, max_hex):
    packets = read_capture(path)
    # Agrupa por conexão (4-tupla ordenada) e por direção.
    conns = {}          # key -> {"id":int, "dirs":{dirkey:DirStream}, "first":ts}
    order = []
    seg_stream = []     # (ts, conn_id, dir_label, seq, payload)

    for ts, lt, frame in packets:
        parsed = parse_frame(lt, frame)
        if not parsed:
            continue
        ip_src, ip_dst, sport, dport, seq, payload = parsed
        if sport != port and dport != port:
            continue
        # chave canônica da conexão (independe da direção)
        a = (ip_src, sport)
        b = (ip_dst, dport)
        key = tuple(sorted([a, b]))
        if key not in conns:
            conns[key] = {"id": len(conns) + 1, "dirs": {}}
            order.append(key)
        cid = conns[key]["id"]
        # direção: cliente->câmera (dport==port) vs câmera->cliente (sport==port)
        if dport == port:
            dlabel = "C->Cam"
        else:
            dlabel = "Cam->C"
        seg_stream.append((ts, cid, dlabel, key, seq, payload))

    if not conns:
        print(f"[!] Nenhum tráfego TCP na porta {port} encontrado em {path}.")
        print("    Dica: capture com filtro tcp.port == 15740 e Autent. Acesso = OFF.")
        return 1

    # Reassembla cada (conn, direção) e decodifica em ordem cronológica de 1º byte.
    streams = {}   # (cid, dlabel, key) -> DirStream
    for ts, cid, dlabel, key, seq, payload in seg_stream:
        st = streams.setdefault((cid, dlabel, key), DirStream())
        st.add(seq, payload)

    print("=" * 78)
    print(f" PTP-IP decode  —  {path}")
    print(f" Conexões TCP na porta {port}: {len(conns)}")
    print("=" * 78)

    for key in order:
        cid = conns[key]["id"]
        (ha, hb) = key
        print(f"\n### Conexão #{cid}: {ha[0]}:{ha[1]}  <->  {hb[0]}:{hb[1]}")
        for dlabel in ("C->Cam", "Cam->C"):
            st = streams.get((cid, dlabel, key))
            if not st:
                continue
            data = st.assemble()
            pkts = list(iter_ptpip_packets(data))
            if not pkts:
                continue
            print(f"\n  --- direção {dlabel} ({len(data)} bytes, {len(pkts)} pacotes) ---")
            for ptype, payload in pkts:
                print(describe_packet(ptype, payload, max_hex))

    print("\n" + "=" * 78)
    print(" DICA: transcreva os OperationRequest 0x92xx (2º handshake) e os")
    print(" property codes 0xD2xx para as tabelas em protocol/sony/SonyCamera.")
    print(" Todo valor não confirmado permanece TODO(FX30) até esta captura.")
    print("=" * 78)
    return 0


# =============================================================================
#  Geração de amostra sintética + selftest (para validar o decoder sem câmera)
# =============================================================================
def _ptpip_pkt(ptype, payload):
    return struct.pack("<II", 8 + len(payload), ptype) + payload


def _sample_streams():
    """Constrói (client_bytes, cam_bytes) simulando um handshake + GetDeviceInfo."""
    guid = bytes(range(16))
    hostname = "Cardputer".encode("utf-16-le") + b"\x00\x00"
    client = b""
    cam = b""
    # InitCommandRequest / Ack
    client += _ptpip_pkt(1, guid + bytes([len("Cardputer") + 1]) + hostname + struct.pack("<I", 0x00010000))
    camname = "MockFX30".encode("utf-16-le") + b"\x00\x00"
    cam += _ptpip_pkt(2, struct.pack("<I", 1) + bytes(range(0xA0, 0xB0)) +
                      bytes([len("MockFX30") + 1]) + camname + struct.pack("<I", 0x00010000))
    # OpenSession
    client += _ptpip_pkt(6, struct.pack("<IHI", 1, 0x1002, 1) + struct.pack("<I", 1))
    cam += _ptpip_pkt(7, struct.pack("<HI", 0x2001, 1))
    # 2º handshake SINTÉTICO (ilustra o formato — NÃO é a FX30 real)
    client += _ptpip_pkt(6, struct.pack("<IHI", 1, 0x9201, 2) + struct.pack("<I", 1))
    cam += _ptpip_pkt(7, struct.pack("<HI", 0x2001, 2))
    # GetDeviceInfo com data phase
    client += _ptpip_pkt(6, struct.pack("<IHI", 1, 0x1001, 3))
    di = _tiny_device_info()
    cam += _ptpip_pkt(9, struct.pack("<IQ", 3, len(di)))
    cam += _ptpip_pkt(12, struct.pack("<I", 3) + di)
    cam += _ptpip_pkt(7, struct.pack("<HI", 0x2001, 3))
    return client, cam


def _tiny_device_info():
    def s(txt):
        return bytes([len(txt) + 1]) + txt.encode("utf-16-le") + b"\x00\x00"
    def arr(vals):
        return struct.pack("<I", len(vals)) + b"".join(struct.pack("<H", v) for v in vals)
    out = b""
    out += struct.pack("<H", 100)          # StandardVersion
    out += struct.pack("<I", 0x11)         # VendorExtID
    out += struct.pack("<H", 100)          # VendorExtVersion
    out += s("Sony PTP")                    # VendorExtDesc
    out += struct.pack("<H", 0)            # FunctionalMode
    out += arr([0x1001, 0x1002, 0x9201, 0x9209])
    out += arr([])
    out += arr([0xD200])
    out += arr([])
    out += arr([])
    out += s("Sony") + s("ILME-FX30") + s("3.00") + s("SYNTH-0001")
    return out


def _tcp_frame(ip_src, ip_dst, sport, dport, seq, payload):
    """Monta um frame Ethernet/IPv4/TCP mínimo (checksums = 0)."""
    def ip4(s):
        return bytes(int(x) for x in s.split("."))
    tcp = struct.pack(">HHIIBBHHH", sport, dport, seq, 0, 0x50, 0x18, 65535, 0, 0)
    ip_body = tcp + payload
    total = 20 + len(ip_body)
    ip = struct.pack(">BBHHHBBH", 0x45, 0, total, 0, 0x4000, 64, 6, 0) + ip4(ip_src) + ip4(ip_dst)
    eth = b"\x02\x00\x00\x00\x00\x02" + b"\x02\x00\x00\x00\x00\x01" + b"\x08\x00"
    return eth + ip + ip_body


def make_sample(path, port):
    client, cam = _sample_streams()
    frames = []
    # intercala segmentos preservando sequência por direção
    cseq = 1
    sseq = 1
    # empacota cada pacote PTP-IP como um segmento TCP separado, alternando
    def split(stream):
        pkts = []
        off = 0
        while off + 8 <= len(stream):
            ln = struct.unpack_from("<I", stream, off)[0]
            pkts.append(stream[off:off + ln])
            off += ln
        return pkts
    cpk = split(client)
    spk = split(cam)
    ci = si = 0
    ts = 0.0
    records = []
    # ordem aproximada: req(cliente) depois resp(câmera)
    while ci < len(cpk) or si < len(spk):
        if ci < len(cpk):
            fr = _tcp_frame("192.168.1.10", "192.168.1.1", 49200, port, cseq, cpk[ci])
            cseq += len(cpk[ci])
            records.append((ts, fr)); ts += 0.001; ci += 1
        if si < len(spk):
            fr = _tcp_frame("192.168.1.1", "192.168.1.10", port, 49200, sseq, spk[si])
            sseq += len(spk[si])
            records.append((ts, fr)); ts += 0.001; si += 1
    # escreve pcap clássico (Ethernet, us)
    with open(path, "wb") as f:
        f.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 1))
        for t, fr in records:
            sec = int(t)
            usec = int((t - sec) * 1e6)
            f.write(struct.pack("<IIII", sec, usec, len(fr), len(fr)))
            f.write(fr)
    print(f"[ok] amostra sintética escrita em {path} ({len(records)} frames).")


def selftest(port):
    """Valida o decoder decodificando o stream sintético em memória."""
    client, cam = _sample_streams()
    ok = True
    cpk = list(iter_ptpip_packets(client))
    spk = list(iter_ptpip_packets(cam))
    ptypes_c = [p[0] for p in cpk]
    ptypes_s = [p[0] for p in spk]
    # cliente: InitCmdReq, OpenSession, SDIO_Connect, GetDeviceInfo
    ok &= ptypes_c == [1, 6, 6, 6]
    # câmera: InitCmdAck, resp, resp, StartData, EndData, resp
    ok &= ptypes_s == [2, 7, 7, 9, 12, 7]
    # confere o 2º pacote de operação = opcode 0x9201 (SDIO_Connect sintético)
    dpi, opcode, tid = struct.unpack_from("<IHI", cpk[2][1], 0)
    ok &= (opcode == 0x9201)
    # confere que o EndData carrega um DeviceInfo com model "ILME-FX30"
    endbody = spk[4][1][4:]
    ok &= (b"I\x00L\x00M\x00E\x00" in endbody)
    print("selftest:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description="Decodifica PTP-IP de um pcap/pcapng.")
    ap.add_argument("capture", nargs="?", help="arquivo .pcap ou .pcapng")
    ap.add_argument("--port", type=int, default=15740, help="porta PTP-IP (default 15740)")
    ap.add_argument("--max-hex", type=int, default=128, help="máx. bytes por hexdump")
    ap.add_argument("--make-sample", metavar="PATH", help="gera um pcap sintético e sai")
    ap.add_argument("--selftest", action="store_true", help="roda auto-teste e sai")
    args = ap.parse_args()

    if args.selftest:
        return selftest(args.port)
    if args.make_sample:
        make_sample(args.make_sample, args.port)
        return 0
    if not args.capture:
        ap.print_help()
        return 2
    try:
        return decode_file(args.capture, args.port, args.max_hex)
    except (OSError, ValueError) as e:
        print(f"[erro] {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
