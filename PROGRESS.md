# PROGRESS — FX30 Controller (Cardputer ADV)

Documento vivo: **feito / decisões de design / lista de `TODO(FX30)`**.
Fonte de verdade do projeto: [`docs/FX30_Cardputer_Relatorio.md`](docs/FX30_Cardputer_Relatorio.md).

_Última atualização: 2026-07-10 (v2.0 — release: **config de Wi-Fi no aparelho**
(tela de digitação → NVS, tecla `k`; primeiro boot sem creds abre o setup),
**tela de ajuda** (`?`), **serial limpa** ([diff]/RE atrás da tecla `p`),
andaime de RE removido (D200), crash-loop do pollEvent corrigido. Histórico v1.x:
Live View (`g`), browser de props (`m`)._

_v1.4 (2026-07-09): Live View experimental (`g`), browser
de props no aparelho (`m`, com destaque do que mudou), tela principal v2 (valores
grandes + cronômetro REC), auto-repeat nas teclas de ajuste, teto de payload no
transporte (sem PSRAM), fix PSRAM no ini, experimentos WB `w`/`q` e D200 `y`/`t`
reflashados de verdade — a 1ª tentativa tinha build quebrado por case duplicado)._

---

## Checklist de milestones

| # | Milestone | Estado | Verificação |
|---|-----------|--------|-------------|
| **M0** | HAL + esqueleto na árvore modular | 🟢 **compila, flasha e roda na FX30 ADV** (v1.2) | `pio run -e cardputer-adv` SUCCESS; upload USB `--no-stub`; boot estável |
| **M1** | Conexão PTP-IP (handshake, session, DeviceInfo) | 🟢 **CONFIRMADO no HW real** (além do mock) | `[net] PTP-IP OK connNumber=…` + DeviceInfo real da FX30 |
| **M2** | Handshake Sony + dumper SD + `pcap_ptp_decode.py` + parser offline | 🟢 **handshake SDIO `[EX]` CONFIRMADO na FX30 real** (2026-07-08) | `[net] SDIO handshake: OK` + `DeviceInfo model='ILME-FX30' fw='6.00'` no HW |
| M3 | REC/Shutter/AF | 🟢 **REC FUNCIONANDO na FX30** (tecla `a` → câmera grava): `0xD2C8` via 0x9207, payload u16 2/1. Codes anunciados pelo 0x9202 (D2C1=AF, D2C2=still — falta teste comportamental) | ✅ [CAP] comportamental 2026-07-09; docs/RE_FX30 §3 |
| M4 | Leitura de status | 🟢 **FUNCIONANDO NO HW**: tela mostra Iris/Shutter/WB/ISO ao vivo (poll 0x9209 a cada 2 s). Codes ✅[CAP]: Iris `0x5007`, Shutter `0xD20D` (num<<16\|den; FFFFFFFF=OFF; ângulo→fração equiv.), WB-K `0xD20F`, ISO `0xD21E` (flex=real; Cine EI=base 800). **Fora do 0x9209**: EI, flag Cine EI, fps → próxima fronteira 0x9202 | validado pelo usuário na FX30; docs/RE_FX30 §4 |
| M5 | Set de parâmetros | 🟢 **ISO, SHUTTER (speed) e WB-Kelvin FUNCIONANDO na FX30**: ISO/shutter por passo (`0x9207`+i8, teclas `b/n c/v`), WB absoluto (`0x9205`, `w/q`). REGRA: prop na lista de controls do 0x9202 = step; fora = absoluto. Íris aguarda lente eletrônica; `0xD200` sem efeito (33 steps); shutter em ângulo segue sem caminho | ✅ [CAP] 2026-07-09; docs/RE_FX30 §3-4 |
| M6 | Live View | 🟢 **FUNCIONA na FX30** (`g` → GetObject `0xFFFFC002`, imagem na tela). fps baixo corrigido (espera do laço 200→5ms em LV). Indicador REC verdadeiro via `0xD215` (cobre REC no corpo) | ✅ [CAP] first light 2026-07-09 |
| M7 | OTA + energia | ⬜ | — |

Legenda: 🟢 pronto/verde · 🟡 parcial · ⬜ não iniciado.

---

## O que está VERDE (verificado neste ambiente)

Rodado com `make test` (clang++ 17, sem PlatformIO):

```
[ PASS ]  93 checks, 0 failures
```

Cobre:
- **Framing PTP-IP** — round-trip `encode/decode`, helpers LE (16/32/64), guardas de cabeçalho.
- **Parser `DeviceInfo`** (ISO 15740) — strings + arrays + `supportsOperation/Property`.
- **Parser `DevicePropDesc`** — formas ENUM e RANGE, inteiros **com sinal** (INT16 negativo), robustez a dataset truncado (sem estouro de limites).
- **DevicePropValue** — round-trip `encode/parse` (com sinal e string) + robustez a bytes faltando.
- **M1 integração** — `ptpip::PtpIp` + `sony::SonyCamera` reais contra o **mock server**:
  handshake (comando+evento) → `connectionNumber` → `OpenSession` → `GetDeviceInfo` (parse) →
  `dumpAllProps`. Também testa falha de conexão limpa.
- **M4/M5 mecanismo** — `getPropDesc` / `getPropValue` / `setPropValue` (PTP padrão 0x1014/0x1015/0x1016)
  contra o mock, incluindo **reflexão Set → Get**. (Quais property codes = FX30 permanece TODO(FX30).)
- **v1.2 conectividade** — 2º handshake SDIO Sony (`sonyConnectHandshake`, sequência
  `[EX]` libgphoto2 `1→2→ExtDeviceInfo→3`) verde contra o mock, que agora modela as
  fases **com ordem obrigatória** (fase fora de ordem → `DEVICE_BUSY`). `PtpIp::lastError()`
  reporta o estágio exato de falha (`cmd:socket`, `cmd:init-ack-timeout`, …). `begin()` é
  resiliente: se o handshake falhar, segue meio-conectado e expõe `handshakeOk()`.

Rodado com `python3`:
- `tools/pcap_ptp_decode.py --selftest` → **PASS**; `--make-sample` + decode → transcript PTP-IP completo.
- `tools/parse_prop_dump.py --selftest` → **PASS** (parser offline do dump SD, best-effort até captura).

---

## O que NÃO foi verificado aqui (e por quê)

- **Build `-e cardputer-adv`**: este ambiente **não tem PlatformIO nem o toolchain
  ESP32-S3** (nem as libs `M5Cardputer`). A camada Arduino (`main.cpp`, `hal/`, `ui/`,
  `net/`, `storage/`, `controller/`) foi escrita de forma idiomática mas **precisa de
  `pio run -e cardputer-adv` na sua máquina** para fechar o M0. Reporte aqui warnings/erros.
- **`pio test -e native`**: idem (sem PlatformIO). O equivalente **é** `make test`,
  que compila os MESMOS arquivos portáveis + testes com clang++. O env `native` do
  `platformio.ini` está configurado para quando você tiver o PIO.
- **Diagnóstico de conexão v1.2** (`controller/CameraController.cpp`, `main.cpp`):
  logs `[net]` no Serial (115200), validação de gateway `0.0.0.0` e retry no socket de
  comando. É camada Arduino → **só compila/roda na sua máquina**. Fluxo de teste:
  `pio run -e cardputer-adv -t upload`, abrir o monitor serial e tentar conectar; colar
  aqui as linhas `[net]` (é o que mostra o "cmd socket error" com estágio + motivo).

---

## Decisões de design (desvios do esqueleto — justificados)

1. **Camada `protocol/` framework-agnóstica** (STL puro, sem `WiFiClient`/`String` do
   Arduino). Motivo: permite compilar e **testar 100% do transporte/pareders no PC**
   contra um mock, que é o portão de qualidade sem hardware (§7/§8 do prompt).
   - `core::ITransport` + `core::ITransportFactory` abstraem o socket.
     Device: `net::WiFiTransport` (WiFiClient). Host: `PosixTcpTransport` (testes).
   - `core::platform_millis/delay` (`core/Time.h`) abstraem o tempo (Arduino vs chrono).
   - `DeviceInfo`/parsers movidos para `protocol/ptp/Ptp.*` usando `std::string`.

2. **`PtpIp::connect` recebe `host` textual** (não `IPAddress`) — remove dependência de
   Arduino do transporte. No device passamos `cameraIP().toString().c_str()`.

3. **Data phase host→device com `totalLen` de 64 bits** (`putU64`), em vez do par
   low/high 32-bit do esqueleto. Mesma semântica na wire; código mais claro.

4. **Micro-framework de teste próprio** (`test/native/mini_test.h`) em vez de Unity —
   evita dependência extra; funciona no `make` e no `pio test` (`test_framework=custom`).

5. **Concorrência**: task de rede (`CameraController`, core 0) separada da UI (loop, core 1),
   comunicando por `CommandQueue` (FreeRTOS) + `AppState` (mutex). A UI nunca bloqueia.

---

## Lista viva de `TODO(FX30)` (destrava com captura Wireshark — ver docs/RE_FX30.md)

| Onde | O quê | Fonte atual |
|------|-------|-------------|
| `sony/SonyCamera.cpp::sonyConnectHandshake` | ✅ implementado `[EX]` (`1→2→ExtDeviceInfo→3`); **confirmar params/data-phases exatos na FX30** | libgphoto2 camlibs/ptp2 (Sony) — `[CAP]` pendente |
| `sony/SonyCamera.h::SonyOp` | Confirmar opcodes `0x92xx` na FX30 | Relatório Apêndice A (sequoia-ptpy/libgphoto2) |
| `sony/SonyCamera.h::SonyControlCode` | Control codes REC/Shutter/AF (hoje `0xFFFF`) | **sem fonte — só captura** |
| `sony/SonyCamera.cpp::recStart/recStop/triggerShutter/autofocus` | Payload on/off por control | Alpha-Fairy (padrão on/off por byte) |
| props de status/set (ISO/WB/FPS/Iris/Shutter) | property codes + formatos FX30 | Function List do SDK + captura |

**Regra:** nada acima entra como "real" sem fonte citada **ou** vira `TODO(FX30)`. Ao
confirmar por captura, atualizar a tabela do relatório (§6) e este arquivo.

---

## Como rodar

```bash
# Testes de host (verificado):
make test                    # clang++/g++, sem PlatformIO
pio test -e native           # se tiver PlatformIO

# Decoder de captura:
python3 tools/pcap_ptp_decode.py --selftest
python3 tools/pcap_ptp_decode.py sua_captura.pcapng

# Firmware (na sua máquina, com PlatformIO + toolchain ESP):
pio run -e cardputer-adv
pio run -e cardputer-adv -t upload
```

---

## Próximo passo que depende de VOCÊ (humano)

Fazer **uma captura Wireshark** da FX30 (passo-a-passo em `docs/RE_FX30.md`) e rodar
`tools/pcap_ptp_decode.py` nela. Isso destrava M2 → M3+ de forma mecânica.
