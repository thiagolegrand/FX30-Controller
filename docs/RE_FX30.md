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

| Ação | Opcode ControlDevice | Control code | Payload (on/off) | Fonte |
|------|----------------------|--------------|------------------|-------|
| REC start/stop | `0x____` | `0x____` | `TODO(FX30)` | `[CAP]` |
| Shutter (still) | `0x____` | `0x____` | | `[CAP]` |
| AF meio-clique | `0x____` | `0x____` | | `[CAP]` |
| Foco (passos 1/3/7) | `0x____` | `0x____` | `2×int16?` | `[EX]` Alpha-Fairy + `[CAP]` |

→ Substituir os `0xFFFF` em `sony::SonyControlCode`.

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
ou "ISO flex em 800". **Próxima fronteira: `SDIO_GetExtDeviceInfo (0x9202)`** — já é
chamado no handshake mas a resposta é DESCARTADA; parsear para obter a lista completa
de props/controls suportados (e possivelmente ler os que faltam via 0x1015/0x9205).
`0xD214` (u32=0x2397540=37.320.000) segue desconhecido — estável sob mudanças de
ângulo, EI e fps.

→ Alimenta o M4 (leitura de status) e o M5 (menus de set).

---

## 5. Decode bruto (cole a saída do decoder aqui)

```
(vazio — cole aqui a saída de tools/pcap_ptp_decode.py da FX30 real)
```
