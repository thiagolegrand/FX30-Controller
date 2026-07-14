# FX30 Controller — M5Stack Cardputer ADV

Controlador da **Sony FX30 (ILME-FX30)** rodando no **M5Stack Cardputer ADV**
(ESP32-S3), comunicando por **Wi-Fi Direct → PTP-IP (TCP 15740)**.

**Estado (2026-07-09): FUNCIONANDO na câmera real** — conexão estável, status ao
vivo na tela (Íris/Shutter/WB/ISO), REC start/stop e ajuste de ISO/Shutter por
passo, tudo confirmado comportamentalmente na FX30 (fw 6.00).

**v3.5 (2026-07-14, não testado na FX30 ainda):** zoom em `[`/`]`, navegação
por SETAS (`;/.  ,//`) pra ISO/Shutter/Iris/WB na tela principal, tela sem
flicker (sprite/double-buffer) e Playback experimental (`i`) pra rever fotos/
vídeos do cartão sem tocar na câmera. Detalhes em [`PROGRESS.md`](PROGRESS.md).

Fonte de verdade do projeto: [`docs/FX30_Cardputer_Relatorio.md`](docs/FX30_Cardputer_Relatorio.md).
Estado por milestone: [`PROGRESS.md`](PROGRESS.md).
Achados de engenharia reversa (property/control codes reais): [`docs/RE_FX30.md`](docs/RE_FX30.md).

---

## ⚠️ Pré-requisitos na câmera

O controlador fala **PTP-IP sem criptografia**. Na FX30:

> **Rede → Opções de Rede → Config. Autent. Acesso → Autent. Acesso = OFF**

Com **ON**, o canal é SSH-cifrado e nada funciona (sintoma: `cmd:init-ack-timeout`
no log). Também: `Rede → PC Remote → Método = Wi-Fi Direct`, firmware **3.00+**,
e **apenas um cliente** no AP da câmera (desconecte o celular).

**Credenciais (v2.0): configuráveis no próprio Cardputer.** No primeiro boot sem
credenciais salvas, o firmware abre a **tela de Config Wi-Fi** — digite SSID e
senha (da tela "Wi-Fi Direct Info." da câmera) no teclado, Enter salva no **NVS**.
Para trocar de câmera depois, tecla **`k`**. (Alternativa de dev: preencher
`CAM_SSID`/`CAM_PASS` em `src/main.cpp` antes de compilar.)

---

## Teclas (Cardputer)

| Tecla | Ação | Estado |
|---|---|---|
| `a` | REC start/stop | ✅ confirmado na FX30 |
| `b` / `n` | ISO +1 / −1 passo | ✅ confirmado |
| `c` / `v` | Shutter +1 / −1 passo (ou ÂNGULO, se o modo for Angle) | ✅ confirmado (modo *speed*; em ângulo não responde) |
| `d` / `f` | Íris +1 / −1 passo | mecanismo idêntico; aguarda lente de íris eletrônica |
| `w` / `q` | WB Kelvin +100 / −100 | ✅ |
| `[` / `]` | Zoom OUT / IN (v3.5; era `u`/`z`) | mecanismo idêntico ao D25C já usado |
| `;` `.`  `,` `/` | **Setas** (v3.5): `;/.` trocam o campo selecionado (ISO→SH→Iris→WB) na tela principal, `,//` ajustam -1/+1 no campo selecionado. Mesmas teclas já eram as "setas" do Wi-Fi/Config/Vídeo/Início — agora também funcionam na tela principal | não testado na FX30 ainda |
| `x` | Autofoco (meio-clique 800 ms) | aceito no protocolo |
| `s` | Still | aceito, **sem efeito em modo filme** |
| `r` | Menu VIDEO (fps/formato/rec/LUT/SteadyShot/TC/ângulo) | ✅ |
| `g` | **Live View** (~3 fps) | ✅ |
| `i` | **Playback** (v3.5, experimental): browser read-only das fotos/vídeos do cartão via PTP padrão (não é opcode Sony) — `` ` `` fecha, `;/.`/`,//` navegam | **não testado na FX30** — ver PROGRESS.md |
| `m` | **Browser de props** (RE no aparelho; mudanças em destaque) | ✅ |
| `k` | **Configurar Wi-Fi** (SSID/senha) | ✅ |
| `e` | Configurações (brilho, cor, descanso) | ✅ |
| `?` | **Ajuda** (mapa de teclas) | ✅ |
| `h` | Dump de props (SD + serial) | ✅ |
| `p` | Liga/desliga emissões de RE na serial | ✅ |
| `3` | Fallback protocolo SDIO v200/v300 | experimental |
| `G0` (botão lateral) | Monitor on/off (economia de bateria) | ✅ |
| `` ` `` | Reconectar / voltar pra tela de início (fecha Live View/Playback) | ✅ |

Teclas de ajuste (`b/n c/v d/f w/q [ ]`) têm **auto-repeat** ao segurar.

**Sem flicker (v3.5):** o desenho agora vai pra um sprite off-screen em RAM
(`M5Canvas`, ver `hal/Display.h`) que só é mandado pro painel físico de uma vez
(`present()`) — antes cada repaint fazia `fillScreen` direto no LCD, visível
como um flash preto sempre que algo mudava (poll de status, cronômetro de REC).

---

## Arquitetura (resumo)

```
src/
├─ main.cpp                  # bootstrap; task de rede (core 0) + loop de UI (core 1)
├─ core/    Transport.h Time.h AppState.h Events.h   # interfaces + estado + fila
├─ hal/     Display Keyboard Power                    # Cardputer (M5)
├─ net/     WiFiManager WiFiTransport                 # Wi-Fi + ITransport no device
├─ protocol/
│  ├─ ptpip/  Framing.h PtpIp.*     # transporte PTP-IP (framework-agnóstico)
│  ├─ ptp/    Ptp.*                 # containers/parsers ISO 15740
│  └─ sony/   SonyCamera.*          # handshake SDIO + props/controls reais da FX30
├─ controller/ CameraController.*   # cola UI<->protocolo (task de rede)
├─ ui/       ScreenMain.* Menus.h   # telas
└─ storage/  Store.*                # NVS (credenciais) + SD (dumps)

test/native/   # mock PTP-IP + testes; RealCaptures.h = blobs REAIS da FX30
tools/         # pcap_ptp_decode.py, parse_prop_dump.py, serial_dump_reassemble.py
docs/          # relatório (fonte de verdade) + RE_FX30 (códigos confirmados)
```

A camada `protocol/` **não depende do Arduino**: compila e é testada no PC contra
um mock **e contra blobs reais capturados da FX30** (regressão de verdade).

## Como funciona a conexão (validado na FX30)

1. Wi-Fi join no AP da câmera (`WiFi.setSleep(false)` — sem isso o AP derruba o cliente).
2. Handshake PTP-IP (InitCommand + InitEvent, TCP 15740).
3. Handshake Sony SDIO: `0x9201(1) → 0x9201(2) → 0x9202(0xC8) → 0x9201(3)`.
4. O `0x9202` anuncia props e **control codes** (REC=`0xD2C8`, AF=`0xD2C1`, …).
5. Poll do `0x9209` a cada 2 s = status na tela **e** keep-alive (sem tráfego a
   câmera desassocia em ~30 s).
6. Ajustes: por **passo** via `0x9207` + i8 ±1 (set absoluto via 0x9205 não
   funciona p/ ISO — clampa/AUTO).

---

## Build & testes

```bash
# Testes de host (clang++/g++, sem hardware) — inclui regressão c/ blobs reais:
make test

# Firmware (PlatformIO):
pio run -e cardputer-adv
pio run -e cardputer-adv -t upload        # upload via USB

# Se o upload falhar com "No serial data received" (stub do USB-JTAG do S3):
python3 ~/.platformio/packages/tool-esptoolpy/esptool.py --chip esp32s3 \
  --port /dev/cu.usbmodemXXXX --no-stub write_flash 0x10000 \
  .pio/build/cardputer-adv/firmware.bin

# Ferramentas de RE (offline):
python3 tools/pcap_ptp_decode.py sua_captura.pcapng     # captura Wireshark
python3 tools/parse_prop_dump.py props.bin              # dump 0x9209 (SD)
python3 tools/serial_dump_reassemble.py cap.txt --tag D -o props.bin  # dump serial
```

Monitor serial (115200): logs `[net]` (conexão), `[stat]` (status), `[ctrl]`
(comandos). No macOS, `pio device monitor` pode falhar sem TTY — use
`stty -f /dev/cu.usbmodemXXXX 115200 raw -echo -hupcl && cat /dev/cu.usbmodemXXXX`
(anexo passivo, não reseta a placa).

---

## Ética / legalidade

Interoperabilidade com hardware próprio, usando um ajuste **documentado da própria
câmera** (Autent. Acesso OFF) e conhecimento **open-source** (Alpha-Fairy,
libgphoto2, sequoia-ptpy). Sem burlar DRM e sem redistribuir binários da Sony.
