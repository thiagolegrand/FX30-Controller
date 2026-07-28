# PROGRESS — FX30 Controller (Cardputer ADV)

Documento vivo: **feito / decisões de design / lista de `TODO(FX30)`**.
Fonte de verdade do projeto: [`docs/FX30_Cardputer_Relatorio.md`](docs/FX30_Cardputer_Relatorio.md).

_**v3.8 (2026-07-15)** — a tela inicial virou uma **lista de câmeras
cadastradas** (apelido + credenciais no NVS), no espírito do RED Control e dos
controladores Skaarhoj/Cyanview: cada câmera conecta com **um toque** e a senha
fica lembrada por SSID. `Enter` conecta, `k` renomeia, `del` esquece; *+ Nova
câmera* escaneia o Wi-Fi → senha → apelido digitado → salva. No boot, auto-conecta
se houver **exatamente uma** cadastrada; com 0 ou mais de uma, mostra a lista.
No `Store`: `SavedCam {nick, ssid, pass}`; o blob `nets` ganhou o 3º campo e
entradas antigas derivam o apelido do SSID depois dos dois-pontos (compat).
`make test` 181/0, build OK, **flashado e validado na FX30**._

_**v3.7 / v3.7.1 (2026-07-14)** — **timecode 100% real**: a síntese local foi
removida a pedido (sem gambiarra), o topo mostra só o `TCp` lido da câmera. A
caça à fonte do TC **correndo** passou pra sonda SDIO (tecla `o`, read-only nos
opcodes `0x9203/04/06/08/0B/0C/0D`): respondem, mas nenhum campo tica — sem
fonte de TC correndo pelo PTP. Caminho futuro identificado: o Cardputer como
**gerador de LTC** via adaptador VMC-BNCM1 (TC IN do multi terminal). Também:
**bateria da câmera** (`0xD218`, `BatteryLevel` [EX] libgphoto2) ao lado da do
Cardputer, com `cam%` vermelho abaixo de 15% e faixa piscante "TROCAR BATERIA DA
CÂMERA" em ≤5%; e o **tempo de cartão** (`0xD24A`) cravado em **segundos** pelo
teste na câmera (2 min → 163), formatado como a FX30 mostra. Flashado, boot 18 s
sem panics._

_**v3.6 → v3.6.2 (2026-07-14)** — ISO/shutter/íris por **enum-walk** (`0x9205`,
protocolo v300). Dois ajustes de direção vindos de feedback ao vivo: o enum do
shutter-**speed** (`0xD20D`) parecia invertido, mas o feedback era em modo
**ângulo** — corrigido lá (tecla da direita = ângulo maior) e a inversão do
speed foi desfeita, já que nunca tinha sido testada._

_v3.5 (2026-07-14) — 4 pedidos de UX/ergonomia, feitos de uma vez (ver "Decisões
de design" e o [README](README.md#teclas-cardputer) pro mapa de teclas atualizado):_

1. **Zoom em `[`/`]`** (era `u`/`z`) — `[` = zoom OUT, `]` = zoom IN (convenção
   tipo Photoshop: colchete esquerdo diminui, direito aumenta). Segurar repete
   (mesmo auto-repeat de antes).
2. **Navegação por SETAS na tela principal** — as teclas `;` `.` `,` `/` (o
   cluster que já fazia de seta em Wi-Fi/Config/Vídeo/Início) agora TAMBÉM
   navegam+ajustam ISO/Shutter/Iris/WB direto na tela principal: `;`/`.`
   trocam qual campo está selecionado (com destaque visual), `,`/`/` ajustam
   -1/+1 no campo selecionado. As teclas antigas (`b/n c/v d/f w/q`) continuam
   funcionando iguais — isto é aditivo, não substituição.
3. **Fim do flicker** — trocado desenho direto no painel por um **sprite
   off-screen (double buffer)**: todo desenho agora vai pra um `M5Canvas` em
   RAM; um `present()` manda o frame PRONTO pro painel de uma vez (um burst
   SPI contínuo), nunca expondo um `fillScreen` preto por um instante como
   antes. Detalhe em "Decisões de design" #6 abaixo.
4. **Playback experimental (`i`)** — browser READ-ONLY dos objetos (fotos/
   vídeos) já gravados no cartão, via operações PTP **padrão** (ISO 15740:
   `GetObjectHandles` 0x1007, `GetObjectInfo` 0x1008, `GetThumb` 0x100A) —
   **nenhum opcode Sony inventado**. Mostra nome do arquivo + miniatura
   (best-effort). `` ` `` fecha, `;/.` ou `,//` navegam entre os itens.
   **SEM CAPTURA [CAP] contra a FX30 real ainda** — pode ser que o handshake
   SDIO restrinja esses opcodes durante uma sessão de PC Remote; o app
   detecta isso (`GetDeviceInfo.operationsSupported`) e avisa na tela em vez
   de travar. Reporte o que aconteceu (mensagem na tela + log `[pb]` na serial).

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
[ PASS ]  181 checks, 0 failures
```

Cobre (além do histórico v1.x/v2.x/v3.x já testado):
- **v3.5**: parser `ObjectInfo` (GetObjectInfo 0x1008 — nome/dimensões do
  Playback) com dataset sintético + robustez a truncamento; `PtpReader::arrU32`
  (array de handles do GetObjectHandles 0x1007) com robustez a truncamento.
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

- **Build `-e cardputer-adv`**: a partir de 2026-07-14 este ambiente **TEM**
  PlatformIO + toolchain ESP32-S3 instalados (`~/.local/bin/pio`, libdeps em
  `.pio/libdeps/cardputer-adv/`), então `pio run -e cardputer-adv` roda e foi
  usado pra validar as mudanças do v3.5 — **compilou limpo** (só 2 warnings
  pré-existentes de `inline variable` em C++17, inofensivos), RAM estática
  16.7% (54640/327680 B), Flash 30.3%. Isso confirma SINTAXE/TIPOS, não
  comportamento: **nenhuma mudança do v3.5 foi testada na FX30 real** (sem
  hardware neste ambiente) — Playback em especial precisa de validação com a
  câmera (ver item 4 no topo do arquivo). Reporte aqui o que acontecer no HW.
- **`pio test -e native`**: não rodado neste ambiente (usamos `make test`, que
  compila os MESMOS arquivos portáveis + testes com clang++ e dá o mesmo resultado).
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

6. **v3.5 — sprite off-screen em vez de dirty-rect** (fix do flicker). Duas
   formas de eliminar o flicker: (a) dirty-rect (só redesenhar as regiões que
   mudaram) ou (b) double buffer (desenhar tudo num sprite em RAM, mandar de
   uma vez). Escolhido (b): o código de desenho (`ui/ScreenMain.cpp`) já é
   "redesenha a tela inteira" em todo lugar — dirty-rect exigiria reescrever
   CADA `drawXxx()` pra saber quais sub-regiões mudaram (alto risco de
   regressão numa noite sem hardware pra testar). Com o sprite, a mudança
   ficou **inteira em `hal/Display.h`**: `gfx()` passou a devolver o sprite
   (`M5Canvas`, mesma API de desenho de sempre — `LGFX_Sprite` e `LGFX_Device`
   compartilham a base `lgfx::LGFXBase`) e um `present()` novo manda o frame
   pronto pro painel. Nenhuma tela em `ui/ScreenMain.cpp` precisou mudar.
   Custo: ~63 KB de RAM fixos pro sprite 240×135×16bpp (sem PSRAM — a ESP32-S3
   FN8 tem 320 KB, e o build ficou em 16.7% de uso estático; não deve apertar,
   mas é o primeiro lugar a olhar se sobrar pouco heap em runtime).

7. **v3.5 — Playback via PTP padrão, não opcode Sony**. O pedido era "revisar
   fotos/vídeos quando a câmera está de difícil acesso". Duas rotas possíveis:
   (a) mandar um control code Sony ainda não identificado (`0xD2C3/C4/C7/C9/
   CD/CE/CF/D0` — anunciados no 0x9202 mas sem significado confirmado) na
   esperança de que algum seja "abrir Playback no corpo"; ou (b) usar as
   operações **padrão** ISO 15740 de navegação de objetos (`GetObjectHandles`
   0x1007, `GetObjectInfo` 0x1008, `GetThumb` 0x100A) pra buscar e mostrar as
   fotos/vídeos DIRETO na telinha do Cardputer. Escolhido (b): é read-only
   (zero risco de acionar sem querer alguma função desconhecida na câmera —
   ex. apagar/formatar), documentado pelo padrão PTP (sem fabricar semântica),
   e entrega o que foi pedido sem precisar tocar a câmera. Contra: incerto se
   a sessão SDIO da Sony libera esses opcodes durante PC Remote — por isso o
   código checa `GetDeviceInfo.operationsSupported` antes de tentar e mostra
   um aviso claro na tela em vez de simplesmente falhar calado.

---

## Lista viva de `TODO(FX30)` (destrava com captura Wireshark — ver docs/RE_FX30.md)

| Onde | O quê | Fonte atual |
|------|-------|-------------|
| `sony/SonyCamera.cpp::sonyConnectHandshake` | ✅ implementado `[EX]` (`1→2→ExtDeviceInfo→3`); **confirmar params/data-phases exatos na FX30** | libgphoto2 camlibs/ptp2 (Sony) — `[CAP]` pendente |
| `sony/SonyCamera.h::SonyOp` | Confirmar opcodes `0x92xx` na FX30 | Relatório Apêndice A (sequoia-ptpy/libgphoto2) |
| `sony/SonyCamera.h::SonyControlCode` | Control codes REC/Shutter/AF (hoje `0xFFFF`) | **sem fonte — só captura** |
| `sony/SonyCamera.cpp::recStart/recStop/triggerShutter/autofocus` | Payload on/off por control | Alpha-Fairy (padrão on/off por byte) |
| props de status/set (ISO/WB/FPS/Iris/Shutter) | property codes + formatos FX30 | Function List do SDK + captura |
| `sony/SonyCamera.cpp::getObjectHandles/getObjectInfo/getThumb` (v3.5) | Confirmar se a FX30 libera 0x1007/0x1008/0x100A durante sessão PC Remote (SDIO) — testar tecla `i` no HW e colar aqui o log `[pb]` | ISO 15740 padrão (não é Sony) — `[CAP]` pendente contra a FX30 |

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
