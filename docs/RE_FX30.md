# RE_FX30 — Achados de engenharia reversa da FX30

> Este arquivo é preenchido **à medida que chegam capturas reais**. Enquanto
> vazio, todos os valores no código permanecem `TODO(FX30)`. Nada aqui pode ser
> "assumido": ou tem captura (`[CAP]`) / fonte open-source (`[EX]`), ou é hipótese
> explícita (`[HIP]`).

Status: **sem captura ainda.** As tabelas abaixo são gabaritos a completar.

---

## 1. Como capturar (passo-a-passo — VOCÊ executa)

Pré-requisito **absoluto**: câmera com **Autent. Acesso = OFF**
(Rede → Opções de Rede → Config. Autent. Acesso). Com ON, o canal é SSH-cifrado
e a captura não revela nada.

1. **Câmera**: firmware recente; `Wi-Fi` ON; `Rede → PC Remote` → método
   **Wi-Fi Direct**; **Autent. Acesso = OFF**.
2. No PC, conecte-se ao **AP da câmera** (SSID/senha em "Wi-Fi Direct Info.").
3. Abra o **Wireshark** na interface Wi-Fi; filtro **`tcp.port == 15740`**
   (o Wireshark decodifica `ptp` nativamente, mas nosso decoder não depende disso).
4. Conecte com o **app oficial** (Monitor & Control **ou** Imaging Edge Desktop →
   Remote) e **exercite cada função**, uma de cada vez e devagar:
   conectar → ISO/Gain → WB → FPS → Iris → Shutter → REC start → REC stop →
   AF (meio-clique) → foco (passos) → still (se aplicável).
5. Pare a captura e **exporte como `.pcapng`** (ou `.pcap`).
6. Rode o decoder e cole a saída aqui:

   ```bash
   python3 tools/pcap_ptp_decode.py sua_captura.pcapng > docs/_decode_raw.txt
   ```

7. Preencha as tabelas abaixo e remova os `TODO(FX30)` correspondentes em
   `src/protocol/sony/SonyCamera.*`. Atualize também a tabela §6 do relatório.

Dica: capture **também** com o firmware `SonyCamera::dumpAllProps` (tecla `h` /
`DUMP_PROPS`) salvando no SD — o `.bin` cru complementa a captura de rede.

---

## 2. 2º handshake Sony (a parte crítica)

**Estado (v1.2):** `sony::SonyCamera::sonyConnectHandshake()` **já implementa** a
sequência `[EX]` do libgphoto2 (camlibs/ptp2, Sony):

```
SDIO_Connect(1,0,0)  [data-IN]
SDIO_Connect(2,0,0)  [data-IN]
SDIO_GetExtDeviceInfo(0x00C8)  [data-IN]
SDIO_Connect(3,0,0)  [data-IN]
```

Isso é verde contra o mock (que exige a ordem). **Falta a captura `[CAP]` para
confirmar na FX30**: os params exatos das fases e o conteúdo das data phases podem
diferir por modelo. Transcreva abaixo, na ordem, os `OperationRequest` `0x92xx`
que o app oficial envia logo após o `OpenSession` — opcode, params, e a data phase
(direção + hexdump). Se bater com o esqueleto acima, marque ✅; senão, ajuste o
`sonyConnectHandshake()`.

| Ordem | Opcode | Nome (hipótese) | Params | Data phase (dir + hex) | Resp |
|------:|--------|-----------------|--------|------------------------|------|
| 1 | `0x____` | `SDIO_Connect?` | `TODO(FX30)` | `TODO(FX30)` | `0x____` |
| 2 | `0x____` | ? | | | |
| 3 | `0x____` | ? | | | |

→ Confirmar/ajustar `sony::SonyCamera::sonyConnectHandshake()`.

---

## 3. Control codes (SDIO_ControlDevice) — REC / Shutter / AF

**Fonte:** a FX30 **anuncia** seus controls no `SDIO_GetExtDeviceInfo (0x9202)` — capturado
e decodificado em 2026-07-09 (fw 6.00, blob 92 B, layout libgphoto2: `u16 version(0xC8)` +
`u32 n + n×u16 props` + `u32 n + n×u16 controls`):

```
controls(16): D2C1 D2C2 D2C3 D2C4 D2C7 D2C8 D2C9  5007 5010 D200 D20D D21E  D2CD D2CE D2CF D2D0
```

| Ação | Opcode | Control code | Payload | Confirmação |
|------|--------|--------------|---------|-------------|
| **REC start/stop** | `0x9207` (ControlDeviceB) | **`0xD2C8`** (Movie) | u16 LE: 2=start, 1=stop | ✅ **[CAP] comportamental — câmera GRAVOU** (2026-07-09) |
| AF meio-clique | `0x9207` | `0xD2C1` (AutoFocus) | u16 LE: 2=down, 1=up | ✅ aceito no protocolo (down+up RSP_OK); efeito visível a confirmar |
| Shutter (still) | `0x9207` | `0xD2C2` (Capture) | u16 LE: 2=down, 1=up | aceito no protocolo, **mas SEM efeito em modo filme** [CAP 2026-07-09]; testar em modo foto |
| (desconhecidos) | `0x9207` | `D2C3 D2C4 D2C7 D2C9 D2CD D2CE D2CF D2D0` | ? | anunciados; mapear (foco passos? zoom?) |
| **ISO ±1 passo** | `0x9207` | **`0xD21E`** | **i8: +1/-1** | ✅ **[CAP] comportamental — display muda 1 passo por comando** (2026-07-09) |
| **Shutter ±1 passo** | `0x9207` | **`0xD20D`** | i8: +1/-1 | ✅ **[CAP] em modo SPEED** (1 passo/comando; D20D acompanha, ex. 1/125=0x1007D). **Em modo ÂNGULO não altera** — ângulo deve ter outro caminho (0xD200?) |
| Íris ±1 passo | `0x9207` | `0x5007` | i8: +1/-1 | mecanismo idêntico; **não testado** (lente do usuário tem diafragma fixo) |
| EV/? por passo | `0x9207` | `5010 D200` | i8 ±1 (presumido) | anunciados; **teste pendente** — teclas `y`/`t` no firmware (a 1ª tentativa nunca rodou: build falhou por case duplicado e flashamos firmware velho; corrigido) |
| **WB Kelvin (set absoluto)** | `0x9205` | `0xD20F` | u16 (2500..9900, passo 100) | ✅ **[CAP] FUNCIONA** (teclas `w`/`q`, display acompanha ±100K — 2026-07-09) |

**REGRA DESCOBERTA (mecanismo de escrita):** a lista de *controls* do `0x9202` indica o
mecanismo — prop **NA lista** (ISO `D21E`, shutter `D20D`, iris `5007`) = ajusta **por
passo** via `0x9207` (absoluto via 0x9205 é aceito mas ignorado/clampa); prop **FORA da
lista** e gravável (WB-K `D20F`) = **set absoluto** via `0x9205`.
| **Live View lento (M6)** | `0x1009` GetObject | `0xFFFFC002` | frame JPEG c/ preâmbulo | ✅ funciona ~3 fps (fallback) |
| **Live View rápido (M6)** | HTTP `:60152/liveviewstream?...` (prop 0xD278) | — | ver notas abaixo | 🔴 **testado, DESLIGADO** (instabiliza a conexão) |

**Live View HTTP — achados (2026-07-10), DESLIGADO por ora:** socket abre e entrega
dados (net/LiveStream.h). Headers reais da FX30:
`HTTP/1.1 200 OK | Transfer-Encoding: CHUNKED | Content-Type: image/jpeg |
Server: UPnP/1.0 SonyImagingDevice/1.0`. Ou seja NÃO é o framing Sony antigo que
supus — é **HTTP chunked** (`<hexsize>\r\n<dados>\r\n`) e o corpo tem um **header de
frame Sony** (`B8 00 00 00 80 18 …`) + **JPEG** (vi `FF C4` DHT e as Huffman tables
padrão nos bytes crus; falta localizar o `FF D8` SOI). PARSER CORRETO = de-chunkar,
depois extrair JPEG (FF D8…FF D9) por frame. **PROBLEMA:** com o parser errado o
socket cai e reabre sem parar, e a churn de um 2º socket TCP no Wi-Fi Direct **derruba
a sessão PTP** (OpenSession recusada, Wi-Fi cai). Retomar numa sessão dedicada: (1)
de-chunk correto, (2) manter o socket ABERTO (sem reabrir), (3) talvez pausar o poll
PTP durante o LV. Bytes crus e headers salvos no histórico de RE.
| **REC state (leitura)** | prop `0xD215` | — | u16: 0=parado; ≥0x8001 gravando (conta 8001..8007 durante) | ✅ **[CAP] diff** com REC no corpo (2026-07-09) → indicador REC verdadeiro |
| ~~0xD200~~ | `0x9207` step | `0xD200` | i8 ±1 | ❌ aceito (RSP_OK) mas **sem efeito visível** (33 steps testados) — função desconhecida; NÃO é o ângulo |
| ~~Set absoluto de ISO~~ | `0x9205` | `0xD21E` | u32 | ❌ **NÃO funciona p/ ISO**: aceito (RSP_OK) mas a câmera clampa no máx (32000) ou cai em AUTO (0xFFFFFF). Os corpos novos ajustam POR PASSO via 0x9207 |

✅ `sony::SonyControlCode` já usa os codes reais (sem mais `0xFFFF`).

---

## 4. Property codes (leitura/escrita de status e parâmetros)

Fonte dos códigos: **dump `0x9209` (GetAllExtDeviceProp) da FX30 real** (fw 6.00),
capturado via serial em 2026-07-08 e validado (parse limpo: **22 props / 396 bytes
exatos**). Formato Sony: `u64 count` + por prop `{code(2) type(2) getSet(1)
isEnabled(1) default(var) current(var) formFlag(1) form}`. Confirmação `[CAP]` =
valor `current` do dump bateu com o valor exibido na câmera.

| Parâmetro | DevicePropCode | DataType | current (no dump) | Confirmação | Fonte |
|-----------|----------------|----------|-------------------|-------------|-------|
| **Iris/Aperture (FNumber)** | `0x5007` | u16 | 450 → **f/4.5** | ✅ bateu | `[CAP]` |
| **WB Temp. de cor (Kelvin)** | `0xD20F` | u16 (range 2500–9900, passo 100) | 5500 → **5500K** | ✅ bateu | `[CAP]` |
| **EV/exposição** | `0xD218` (i8, range -1..100) e/ou `0xD20E` (u8) | — | mudaram ao alterar EV 0→−2.0 (`0xD218` 33→17, `0xD20E` 5→4) | ✅ *diff* identificou | `[CAP]` |
| ~~Exposure Comp~~ `0x5010` | `0x5010` | i16 | ficou 0 mesmo com EV=−2.0 | ❌ **NÃO é o EV** (match 0/0.0 era coincidência) | — |
| **Shutter** | `0xD20D` | u32 = `num<<16 \| den` | `0x00010064` → **1/100**; em modo ÂNGULO reporta a fração equivalente (90°@23.98p → `0x10060` = **1/96** ✅); **`0xFFFFFFFF` = shutter OFF** (não "modo ângulo") | ✅ *diff* ao vivo | `[CAP]` |
| **ISO** | `0xD21E` | u32 | Em **Flexible ISO** segue o ISO real ao vivo (12800→8000 ✅); em **Cine EI** trava na base **800** | ✅ *diff* ao vivo | `[CAP]` |
| Nível de exposição (medido) | `0xD218` (i8), `0xD20E` (u8) | — | mudam com EV **e** ISO (readout, não setável) | `[CAP]` diff | `[HIP]` |
| (código `0xD214` u32=37320000: estável, significado desconhecido) | `0xD214` | u32 | — | não é shutter | `[HIP]` |
| White Balance (modo) | `0x5005` | u16 (enum 12) | 32786 | estrutural | `[CAP?]` |
| Modo de exposição (P/A/S/M) | `0x500E` | u16 (enum 13) | 32851 | estrutural | `[CAP?]` |
| Modo de foco | `0x500A` | u16 (enum 2) | 32772 | estrutural | `[CAP?]` |
| Medição | `0x500B` | u16 (enum 6) | 32774 | estrutural | `[CAP?]` |
| Compressão/qualidade | `0x5004` | u8 | 3 | estrutural | `[CAP?]` |
| StillCaptureMode | `0x5013` | u16 | 0 | estrutural | `[CAP?]` |
| (status/flags Sony) | `0xD201/D203/D20E/D211/D213/D217/D218/D221/D222/D215/D20D` | — | vários | a mapear por diff | `[HIP]` |

Blob cru completo + parse em `scratchpad/props.bin` (sessão 2026-07-08). Os `[CAP?]`
estruturais precisam de um valor exibido para confirmar; os `[HIP]` precisam de *diff*
(mudar na câmera e ver qual `current` muda).

**NÃO estão no `0x9209`** (testado por diff ao vivo, 2026-07-09 — nenhum dos 22 códigos
se moveu): **valor do EI** (Cine EI), **flag de modo Cine EI/Flexible ISO**, e **frame
rate do projeto** (23.98→59.94). Consequências: (a) não dá para converter a fração do
`0xD20D` em ângulo sem o fps; (b) não dá para saber se o `0xD21E`=800 é "base Cine EI"
ou "ISO flex em 800". **`0x9202` decodificado (2026-07-09)**: anuncia **25 props** — as 22 do `0x9209` **+
`0x500C`, `0xD200`, `0xD21F`** (não retornadas pelo dump → provavelmente desabilitadas
no modo atual; candidatas a fps/EI — investigar por que não aparecem, ex. habilitar
por modo de câmera ou ler via `0x1015`).

**🎥 DESCOBERTA (2026-07-10): stream de Live View por HTTP.** O blob v300 contém a
prop **`0xD278` (string)** = **`http://192.168.122.1:60152/liveviewstream?!1234!!a:*:*:*:image/jpeg:...`**
— a FX30 expõe um **MJPEG sobre HTTP** na porta **60152** (o mesmo mecanismo do app
oficial). É o caminho certo pro M6: em vez de `GetObject` frame-a-frame por PTP (medido
~3 fps, ~30KB/frame, gargalo na rede PTP), abrir um socket TCP em `<gw>:60152`, mandar
`GET /liveviewstream?<query> HTTP/1.1` e ler o multipart MJPEG (boundary + `Content-Type:
image/jpeg` + `Content-Length` por frame). Isso deve dar fps muito maior. **Próximo passo
do LV.** A porta/URL vem da prop 0xD278 (ler dinamicamente, não hardcodar).

**SDIO versão 300 (`0x12C`) — explorada e ARQUIVADA (2026-07-10).** A FX30 aceita a
versão 300 no `0x9202` e aí anuncia **353 props / 55 controls** (vs 25/16 na v200) —
inclui `0xD2C8` (REC) e dezenas de códigos novos (`D2E1 D2E2 D2F3 D302 D303 F002 F005
F00C D30C…`). MAS o layout do `0x9209` v300 é DIFERENTE: **ENUM vira lista DUPLA**
(count+values repetidos 2×), RANGE segue simples, há strings (`0xFFFF`, ex. `0xD223`),
e há mais irregularidades além do ~prop 55 (parser trava). Blob real (8175 B) salvo em
`docs/fx30_props_0x9209_v300.hex` p/ decodificação futura. **Decisão: firmware usa v200**
(parser perfeito, já tem tudo que usamos). Decodificar o v300 é o caminho p/ os controls
novos (candidatos a REC-state, foco, zoom, AEL).
`0xD214` (u32=0x2397540=37.320.000) segue desconhecido — estável sob mudanças de
ângulo, EI e fps.

→ Alimenta o M4 (leitura de status) e o M5 (menus de set).

---

## 5. Decode bruto (cole a saída do decoder aqui)

```
(vazio — cole aqui a saída de tools/pcap_ptp_decode.py da FX30 real)
```
