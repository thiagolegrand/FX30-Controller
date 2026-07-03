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

Transcreva, na ordem, os `OperationRequest` proprietários (`0x92xx`) logo após o
`OpenSession` e antes do primeiro `GetDevicePropValue`. Para cada um: opcode,
params, e se há data phase (host→device ou device→host) com o hexdump.

| Ordem | Opcode | Nome (hipótese) | Params | Data phase (dir + hex) | Resp |
|------:|--------|-----------------|--------|------------------------|------|
| 1 | `0x____` | `SDIO_Connect?` | `TODO(FX30)` | `TODO(FX30)` | `0x____` |
| 2 | `0x____` | ? | | | |
| 3 | `0x____` | ? | | | |

→ Portar para `sony::SonyCamera::sonyConnectHandshake()`.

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

| Parâmetro | DevicePropCode | DataType | Form (enum/range) | Formato/observação | Fonte |
|-----------|----------------|----------|-------------------|--------------------|-------|
| ISO / Gain | `0x____` | | | | `[CAP]` |
| White Balance | `0x____` | | | | `[CAP]` |
| Tint | `0x____` | | | | `[HIP]` |
| Shutter | `0x____` | | | | `[CAP]` |
| Iris/Aperture | `0x____` | | | | `[CAP]` |
| FPS (rec) | `0x____` | | | | `[CAP]` |
| Codec/File format | `0x____` | | | | `[HIP]` |
| Battery (câmera) | `0x____` | | | | `[EX]` |
| Media/Slot | `0x____` | | | | `[CAP]` |

→ Alimenta o M4 (leitura de status) e o M5 (menus de set).

---

## 5. Decode bruto (cole a saída do decoder aqui)

```
(vazio — cole aqui a saída de tools/pcap_ptp_decode.py da FX30 real)
```
