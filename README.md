# FX30 Controller — M5Stack Cardputer ADV

Controlador da **Sony FX30 (ILME-FX30)** rodando no **M5Stack Cardputer ADV**
(ESP32-S3), comunicando por **Wi-Fi Direct → PTP-IP (TCP 15740)**.

Fonte de verdade do projeto: [`docs/FX30_Cardputer_Relatorio.md`](docs/FX30_Cardputer_Relatorio.md).
Estado atual e próximos passos: [`PROGRESS.md`](PROGRESS.md).

---

## ⚠️ Pré-requisito na câmera: Autent. Acesso = OFF

O controlador fala **PTP-IP sem criptografia**. Para isso, na FX30:

> **Rede → Opções de Rede → Config. Autent. Acesso → Autent. Acesso = OFF**

Com **ON**, o canal é **SSH-cifrado** e o protocolo reverso **não** funciona
(a chave privada não trafega na rede). Também: `Rede → PC Remote → Método =
Wi-Fi Direct`, e firmware **3.00+** (piso para Wi-Fi). Pegue SSID/senha em
"Wi-Fi Direct Info." e preencha em `src/main.cpp` (`CAM_SSID`/`CAM_PASS`) ou
salve em NVS.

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
│  └─ sony/   SonyCamera.*          # opcodes/props Sony + 2º handshake (TODO(FX30))
├─ controller/ CameraController.*   # cola UI<->protocolo (task de rede)
├─ ui/       ScreenMain.* Menus.h   # telas
└─ storage/  Store.*                # NVS + SD (dump de props)

test/native/   # mock server PTP-IP + testes (rodam no PC)
tools/         # pcap_ptp_decode.py (decodifica capturas Wireshark)
docs/          # relatório (fonte de verdade) + RE_FX30 (achados de captura)
```

A camada `protocol/` **não depende do Arduino**: é compilada e testada no PC
contra um **mock server**, então o núcleo do projeto tem cobertura sem hardware.

---

## Build & testes

```bash
# Testes de host (verificados — sem PlatformIO, só clang++/g++):
make test

# Testes de host via PlatformIO:
pio test -e native

# Decoder de captura (offline):
python3 tools/pcap_ptp_decode.py --selftest
python3 tools/pcap_ptp_decode.py sua_captura.pcapng

# Firmware no Cardputer (requer PlatformIO + toolchain ESP32):
pio run -e cardputer-adv
pio run -e cardputer-adv -t upload
```

## Teclas (Cardputer)

`a`=REC · `b`=ISO · `c`=WB · `d`=FPS · `e`=MENU · `f`=MEDIA · `g`=LIVE ·
`h`=STATUS/dump props · `` ` ``=reconectar.

---

## Ética / legalidade

Interoperabilidade com hardware próprio, usando um ajuste **documentado da própria
câmera** (Autent. Acesso OFF) e conhecimento **open-source** (Alpha-Fairy,
libgphoto2, sequoia-ptpy). Sem burlar DRM e sem redistribuir binários da Sony.
