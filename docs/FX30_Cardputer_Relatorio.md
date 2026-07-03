# Sony FX30 + M5Stack Cardputer ADV — Relatório de Engenharia e Plano de Firmware

**Objetivo do documento:** responder, sem suposições, aos 7 entregáveis do briefing, seguindo a ordem obrigatória de investigação (SDK → Command → Toolkit → compatibilidade FX30) e classificando cada conclusão pela sua **fonte de evidência**.

**Legenda de fontes**

| Tag | Significado |
|---|---|
| `[DOC]` | Documentação oficial Sony (SDK/Command/Help Guide/pro.sony) |
| `[EX]` | Código de exemplo / projeto open-source verificável (Alpha-Fairy, libgphoto2, sequoia-ptpy) |
| `[CAP]` | Requer captura de protocolo (Wireshark/USBPcap) para confirmar |
| `[HIP]` | Hipótese a validar — sem evidência direta ainda |

---

## 0. Conclusão executiva (leia isto primeiro)

O briefing manda **priorizar APIs oficiais e só recorrer a engenharia reversa se necessário**. Investigando a fundo, o resultado é contra-intuitivo mas sólido:

1. **`[DOC]` O Camera Remote SDK oficial NÃO roda no ESP32-S3.** Ele é distribuído apenas como biblioteca **binária compilada** para Windows, macOS e Linux (x86_64, ARMv7, ARMv8). Precisa de um sistema operacional completo. O Cardputer ADV é bare-metal (FreeRTOS), então o SDK está fisicamente fora de alcance. Isso é confirmado pela própria Sony (requisitos de plataforma) e pelo autor do principal remoto open-source, que tentou e descreve o SDK como "um blob binário que não pode ser usado em um microcontrolador".

2. **`[DOC]` O Camera Remote Command (o protocolo PTP que você realmente precisaria) é restrito a clientes corporativos.** Como pessoa física você não obtém legitimamente a referência oficial de opcodes.

3. **Portanto, no Cardputer não existe caminho oficial utilizável.** MAS — e aqui está a boa notícia — **a engenharia reversa já foi feita e é open-source.** O caminho realista é **PTP-IP sobre Wi-Fi**, portando o projeto **Alpha-Fairy** (que já roda em um M5Stack com ESP32 e controla câmeras Sony via PTP reverso) para o Cardputer ADV, e validando/estendendo as tabelas específicas da FX30.

4. **`[DOC]` O único bloqueio técnico real (a conexão criptografada nova da Sony) tem chave de desligar.** Ajustando **Rede → Opções de Rede → Config. Autent. Acesso → Autent. Acesso = OFF**, a câmera passa a comunicar em PTP-IP **sem SSH/criptografia** — que é justamente o modo que o protocolo reverso consegue falar. Sem isso, o tráfego é cifrado e inatacável na prática (chave privada não trafega na rede).

**Resumo de uma linha:** não é "SDK oficial + RE se sobrar"; é "portar RE open-source já pronto, sobre Wi-Fi PTP-IP, com a câmera em modo autenticação desligada, e completar as lacunas específicas da FX30 com uma sessão de Wireshark".

---

## 1. Camera Remote SDK — findings

Fonte: página oficial do SDK (`support.d-imaging.sony.co.jp/app/sdk`) e Camera Remote Toolkit (`pro.sony`).

- `[DOC]` **FX30 é modelo compatível** desde a versão **1.06** do SDK (out/2022), junto com FX6 e FX3. Requer a câmera na última versão de firmware.
- `[DOC]` **Plataformas suportadas:** macOS, Windows 11, Linux 64-bit ARMv8, Linux 32-bit ARMv7, Linux 64-bit x86. **Todas exigem SO.** (Há suporte a Raspberry Pi via Linux ARM — é o "microcontrolador" oficialmente viável, mas o RPi não tem sleep e é ruim para dispositivo de bolso a bateria.)
- `[DOC]` **Funções nomeadas explicitamente para a linha FX** na 1.06: REC START/STOP, Iris (íris/diafragma), Shutter, Gain, ND, Zoom, Focus. Versões posteriores (2.00, 2.01) adicionaram Peaking/Zebra/Marker display e ~100 funções de automação (troca de slot, ISO AUTO máx/mín) — mas nem tudo se aplica a todos os modelos.
- `[DOC]` **A lista de funções é por-modelo.** A fonte autoritativa para "a FX30 expõe X?" é a **Function List da API Reference do SDK, filtrada por ILME-FX30** (PDF dentro do pacote do SDK, obtido gratuitamente após cadastro). É exatamente o passo que o briefing pede — e é a única forma de fechar as células `[HIP]` da tabela abaixo com certeza.
- `[DOC]` **Interfaces:** o SDK controla via USB e, a partir da linha recente, também via IP. Para a FX30 especificamente, veja a seção 4.

**Veredito:** SDK é a documentação de referência mais completa das *capacidades* da FX30, mas **inutilizável como runtime no Cardputer**. Use-o como **catálogo de funções** (baixe e leia a Function List da FX30), não como biblioteca.

---

## 2. Camera Remote Command — findings

Fonte: `support.d-imaging.sony.co.jp/app/cameraremotecommand`.

- `[DOC]` É a **extensão proprietária da Sony sobre o PTP (Picture Transfer Protocol, ISO 15740)**. Pensado para ambientes multi-marca e para portar software existente — sem dependência de SO. Em teoria, é o que caberia num ESP32.
- `[DOC]` **Adicionou controle por IP (PTP-IP) na versão 2024.1.0**, e >300 comandos na 2024.0.0 (inclusive emulação de tela remota, transferência em background, update de firmware remoto).
- `[DOC]` **FX30 está na lista de compatibilidade.**
- `[DOC]` **Restrição decisiva:** *"Camera Remote Command is only available for corporate customers."* Pessoa física **não recebe** a referência de comandos. O pacote (command references + sample code) fica atrás de cadastro corporativo.

**Veredito:** conceitualmente é o caminho certo (PTP puro, sem SO), mas **legalmente indisponível** para você. A boa notícia: o **conteúdo equivalente** (opcodes, property codes, formatos) já foi reconstruído de forma independente e pública por projetos open-source (seção 5) — que é onde vamos beber.

---

## 3. Camera Remote Toolkit — SDK vs Command (overhead no ESP32)

`[DOC]` "Camera Remote Toolkit" é apenas o guarda-chuva que reúne **SDK** (alto nível, C++, binário) + **Command** (baixo nível, PTP, referência+samples).

| Critério | Camera Remote SDK | Camera Remote Command | Melhor p/ ESP32 |
|---|---|---|---|
| Nível | Alto (API C++) | Baixo (PTP) | Command (conceito) |
| Formato | **Binário compilado** | Referência + sample code | Command |
| Roda em MCU? | **Não** (precisa SO) | Em tese sim (só protocolo) | Command |
| Overhead runtime | Alto (libs, SO) | Baixo (só sockets + parsing) | **Command** |
| Disponível p/ PF? | Sim (cadastro) | **Não (corporativo)** | — |

**Conclusão:** o **menor overhead** é o do protocolo PTP (linha "Command"). Como a referência oficial é inacessível, implementamos o **mesmo protocolo** a partir das fontes open-source. Ou seja: arquitetura "estilo Command", código "estilo Alpha-Fairy".

---

## 4. Compatibilidade e interfaces da FX30 (ILME-FX30)

Fonte: Help Guide oficial da FX30 e do app Monitor & Control.

- `[DOC]` **USB-C:** modos MTP, Mass Storage e **PC Remote** (Imaging Edge / SDK). Comunicação USB.
- `[DOC]` **Multi/Micro USB:** aceita acessórios de Multi Terminal (ex.: controle remoto com fio). Não é o caminho de dados de controle rico.
- `[DOC]` **Wi-Fi:** disponível com **firmware Ver. 3.00 ou superior**.
- `[DOC]` **USB-LAN (Ethernet com fio via adaptador USB-C):** firmware 3.00+; recursos ampliados em 6.00+.
- `[DOC]` **PC Remote — métodos de conexão:** **USB / Wi-Fi Direct / Wi-Fi Access Point.** No Wi-Fi Direct a própria câmera vira ponto de acesso (ideal em set, sem roteador).
- `[DOC]` **Autenticação de acesso (Config. Autent. Acesso):** existe na FX30 (o app Monitor & Control tem tópico de autenticação para a FX30). Pode ser **On/Off**. **Off = sem SSH, sem criptografia** → protocolo reverso funciona. Deixe **Off** para desenvolvimento/uso do controlador.
- `[DOC]` **Firmware mínimo recomendado:** atualize a FX30 para a versão mais recente (o SDK/Command exigem última versão). Para todo o caminho Wi-Fi, **3.00+ é o piso**.
- `[DOC]` **Restrição operacional:** com um smartphone conectado, o PC Remote não funciona; e as portas USB-C e Multi/Micro não fazem USB simultâneo.

**Veredito de transporte:** o alvo é **PC Remote via Wi-Fi Direct + PTP-IP**, com **Autent. Acesso = Off**. É o caminho com melhor relação viabilidade/esforço no ESP32-S3 (stack Wi-Fi/TCP madura; USB-Host PTP no S3 é imaturo e a config padrão do Cardputer é USB-device).

---

## 5. Prior art open-source (a base real do projeto)

| Projeto | O que é | Relevância p/ FX30 |
|---|---|---|
| **Alpha-Fairy** (frank26080115) | Remoto Wi-Fi p/ Sony em M5StickC-Plus (ESP32-PICO), C++. PTP-IP reverso via Wireshark + fallback HTTP/JSON. Handshake **orientado a tabela** (novos modelos entram fácil). | **Base principal.** FX30 listada como "suportada em teoria via PTP", ainda **não testada** pelo autor. Código da classe PTP/Sony é o que vamos portar. `[EX]` |
| **libgphoto2** (camlibs/ptp2) | Driver PTP maduro, com muitos opcodes/props Sony mapeados. Issue #1219 (mar/2026) confirma que **câmeras Sony novas exigem uma inicialização PTP-IP vendor-specific** (o "segundo handshake") antes de operar. | Referência de opcodes e do 2º handshake. `[EX]` |
| **sequoia-ptpy** (Parrot) `sony.py` | Extensão Sony do PTP em Python (opcodes, props). | Fonte cruzada de opcodes Sony. `[EX]` |
| **esp32_macro_rail** (raduprv) | ESP32 controlando câmeras por PTP-IP e HTTP. | Exemplo de PTP-IP em ESP32. `[EX]` |
| CIPA **DC-X005** / ISO 15740 | Especificação do PTP-IP e do PTP. | Estrutura de pacotes do transporte. `[DOC]` |

**Fato de engenharia (Alpha-Fairy):** o handshake tem **duas partes** — (1) o init PTP-IP padrão (documentado) e (2) uma **sequência de operation requests com opcodes proprietários Sony**, ligeiramente diferente entre modelos. Por isso a etapa crítica da FX30 é **capturar essa 2ª parte** (Wireshark) e preencher a tabela do modelo. Detalhes já conhecidos e reutilizáveis: coordenada de ponto de foco empacotada como 2× int16; passos de foco válidos = 1, 3 ou 7; ativar modo APS-C desabilita vários comandos PTP; comando de MF trava o modo até novo comando PTP liberar.

---

## 6. Tabela de funções — Disponível? / Via / Fonte / Necessita RE?

> **Como ler:** "Via" = SDK (só p/ referência de capacidade), **PTP-IP** (nosso caminho real) ou N/D. A coluna Fonte usa a legenda do topo. Onde está `[HIP]`/`[CAP]`, a **decisão final** vem da **Function List da FX30 no SDK** e/ou de **uma captura Wireshark**. Nada aqui foi assumido como verdade sem marcar a incerteza.

### 6.1 Controle essencial (alta confiança)

| Função | Disponível remoto? | Via | Fonte | Necessita RE? |
|---|---|---|---|---|
| REC Start | Sim | PTP-IP | `[DOC]` SDK 1.06 lista "REC START/STOP" p/ FX + `[EX]` gravação Alpha-Fairy | Não (validar tabela FX30) |
| REC Stop | Sim | PTP-IP | idem | Não |
| Photo (still) | Sim | PTP-IP | `[DOC]` "shutter release" + `[EX]` shutter Alpha-Fairy | Não |
| Autofocus (meio-clique) | Sim | PTP-IP | `[EX]` Alpha-Fairy (AF/half-press) | Não |
| Focus (drive MF) | Sim | PTP-IP | `[EX]` Alpha-Fairy (passos 1/3/7) | Não |
| Aperture / Iris | Sim | PTP-IP | `[DOC]` "Iris" nomeado p/ FX | Não |
| Shutter Speed | Sim | PTP-IP | `[DOC]` "Shutter" nomeado p/ FX | Não |
| ISO / Gain | Sim | PTP-IP | `[DOC]` "Gain" nomeado p/ FX | Não |
| Zoom (lente motorizada) | Sim* | PTP-IP | `[DOC]` "Zoom" nomeado p/ FX | Não (*só power-zoom) |
| Battery (leitura) | Sim | PTP-IP | `[EX]` status Alpha-Fairy | Não |
| Camera Model/Name | Sim | PTP-IP | `[DOC]`/`[EX]` PTP GetDeviceInfo | Não |
| Firmware Version | Sim | PTP-IP | `[DOC]`/`[EX]` PTP DeviceVersion | Não |

### 6.2 Provável, mas confirmar na Function List / captura

| Função | Disponível remoto? | Via | Fonte | Necessita RE? |
|---|---|---|---|---|
| White Balance | Provável | PTP-IP | `[EX]` prop WB libgphoto2/Alpha-Fairy | Validar formato FX30 `[CAP]` |
| Tint | Talvez | PTP-IP | `[HIP]` sub-propriedade de WB | Validar `[CAP]` |
| FPS (rec frame rate) | Provável | PTP-IP | `[HIP]` prop de formato de gravação | Validar na Function List `[CAP]` |
| Shutter Angle | Talvez | PTP-IP | `[HIP]` é modo de exibição do shutter | Validar `[CAP]` |
| EI (Exposure Index) | Talvez | PTP-IP | `[HIP]` específico do modo Cine EI | Validar na Function List `[CAP]` |
| Face Detect | Talvez | PTP-IP | `[HIP]` | Validar `[CAP]` |
| Codec / File Format (leitura) | Provável | PTP-IP | `[HIP]` prop de file format | Validar `[CAP]` |
| Resolution / Rec Format (leitura) | Provável | PTP-IP | `[HIP]` | Validar `[CAP]` |
| Media Remaining / Card Slot | Parcial | PTP-IP | `[DOC]` "Media" + `[EX]` status | Validar campos FX30 `[CAP]` |
| Picture Profile (PP1–11) | Talvez | PTP-IP | `[HIP]` | Validar na Function List `[CAP]` |
| Recording Time / Elapsed | Talvez | PTP-IP | `[HIP]` | Validar `[CAP]` |
| Proxy Recording | Talvez | PTP-IP | `[HIP]` | Validar na Function List `[CAP]` |
| Color Space | Talvez | PTP-IP | `[HIP]` | Validar `[CAP]` |

### 6.3 Baixa probabilidade de exposição remota (cinema-specific / hardware)

| Função | Disponível remoto? | Via | Fonte | Necessita RE? |
|---|---|---|---|---|
| Timecode (valor) | Improvável | PTP-IP | `[HIP]` raramente exposto | RE dedicada `[CAP]` |
| User Bits | Improvável | PTP-IP | `[HIP]` | RE dedicada `[CAP]` |
| Clip Name / Project Name | Improvável | PTP-IP | `[HIP]` | RE dedicada `[CAP]` |
| Base ISO (Dual Base switch) | Improvável | PTP-IP | `[HIP]` | Validar/RE `[CAP]` |
| Cine EI / S-Log3 / S-Cinetone (modo) | Talvez (ler/setar modo) | PTP-IP | `[HIP]` | Validar na Function List `[CAP]` |
| Monitor LUT / LUT Status | Improvável | PTP-IP | `[HIP]` | RE dedicada `[CAP]` |
| Audio Levels / Headphone Volume | Improvável | PTP-IP | `[HIP]` | RE dedicada `[CAP]` |
| Temperature (térmico) | Improvável | PTP-IP | `[HIP]` | RE dedicada `[CAP]` |
| Fan Mode | Improvável | PTP-IP | `[HIP]` | RE dedicada `[CAP]` |
| Genlock | Não (hardware) | N/D | `[HIP]` | Fora do escopo PTP |
| Live View (stream JPEG) | Sim, porém pesado | PTP-IP | `[DOC]` "live view monitoring" + `[EX]` (Alpha-Fairy nota custo) | Não, mas milestone tardio |

**Nota honesta:** as seções 6.2 e 6.3 são onde o briefing exige "não assumir". A forma correta e barata de fechá-las é: (a) baixar o SDK e abrir a **Function List do ILME-FX30**, que diz taxativamente o que é exposto; (b) para o que ela não cobrir, uma sessão de Wireshark contra o app oficial (seção 8). Só marque como "disponível" o que aparecer numa dessas duas fontes.

---

## 7. Arquitetura recomendada (modular, PlatformIO/ESP-IDF/Arduino)

Transporte-alvo: **Wi-Fi Direct → PTP-IP (TCP 15740)**, câmera com **Autent. Acesso OFF**.

```
firmware/
├─ platformio.ini
└─ src/
   ├─ main.cpp                 # bootstrap, tasks FreeRTOS, loop de UI
   ├─ core/
   │  ├─ AppState.h            # store de estado (camera, conexão, settings)
   │  └─ Events.h              # fila de eventos UI<->rede
   ├─ hal/                     # abstração do Cardputer ADV (via M5Cardputer)
   │  ├─ Display.*             # ST7789 240x135
   │  ├─ Keyboard.*            # matriz 4x14 (56 teclas)
   │  └─ Power.*               # bateria 1750mAh, botão independente
   ├─ net/
   │  └─ WiFiManager.*         # join ao AP da câmera (Wi-Fi Direct) + NVS creds
   ├─ protocol/
   │  ├─ ptpip/PtpIp.*         # transporte PTP-IP (init, phases, framing) [DC-X005]
   │  ├─ ptp/Ptp.*             # containers PTP, OpenSession, Get/SetDeviceProp
   │  └─ sony/SonyCamera.*     # 2º handshake + opcodes/props Sony (tabela FX30)
   ├─ controller/
   │  └─ CameraController.*    # cola UI<->protocolo, modelo de estado da câmera
   ├─ ui/
   │  ├─ ScreenMain.*          # tela principal (layout do briefing)
   │  └─ Menus.*               # ISO/WB/FPS/MEDIA/STATUS
   └─ storage/
      └─ Store.*               # NVS (settings) + SD (logs, dumps de props)
```

**Mapeamento de teclas (o Cardputer não tem botões físicos A–H rotulados; mapeamos para teclas):**

| Ação do briefing | Tecla sugerida |
|---|---|
| A — REC | `a` (ou `Enter`) |
| B — ISO | `b` |
| C — WB | `c` |
| D — FPS | `d` |
| E — MENU | `e` |
| F — MEDIA | `f` |
| G — LIVE VIEW | `g` |
| H — STATUS | `h` |

**Tela principal (layout):**
```
 SONY FX30            [CONNECTED]
 ─────────────────────────────────
 ● REC  00:12:34   TC 01:00:12:03
 Bat 84%   Media A: 42min
 FPS 24    ISO 800   WB 5600K
 SH 1/50   IRIS f2.8 CODEC XAVC HS
 4K 4:2:2 10bit      Temp: --
 ─────────────────────────────────
 A:REC B:ISO C:WB D:FPS E:MENU
```
(Campos sem prop confirmada na FX30 aparecem como `--` até a validação — coerente com "não assumir".)

**Princípios (do briefing):** sem libs desnecessárias (usar M5Cardputer + lwIP nativo); compatível PlatformIO/ESP-IDF/Arduino; PSRAM (8 MB) para buffers de Live View; OTA via ArduinoOTA/esp_https_ota; UI responsiva com task de rede separada da task de UI; código documentado.

---

## 8. Plano de implementação (por milestones)

| # | Milestone | Depende da câmera? | Risco | Entrega |
|---|---|---|---|---|
| M0 | Toolchain + HAL (display, teclado, Wi-Fi, bateria) | Não | Baixo | Cardputer "vivo", tela e teclas |
| M1 | Join Wi-Fi Direct ao AP da FX30 + TCP connect à 15740 | Sim | Baixo | Log "socket aberto" |
| M2 | **Handshake PTP-IP + 2º handshake Sony + OpenSession + GetDeviceInfo + dump de TODAS as device properties p/ SD** | Sim | **Médio-alto** | Tabela real da FX30 (fecha as células `[HIP]`) |
| M3 | REC Start/Stop + Shutter | Sim | Baixo | Controle básico funcional |
| M4 | Leitura de status (bat, media, ISO/SH/IRIS/WB/FPS/codec onde exposto) | Sim | Baixo | Tela principal com dados reais |
| M5 | Set de parâmetros (ISO/EI, WB/Tint, Shutter, Iris, FPS) | Sim | Médio | Menus funcionais |
| M6 | Live View (JPEG em PSRAM) | Sim | Médio-alto | Preview no display |
| M7 | OTA + gestão de energia (light-sleep mantendo Wi-Fi) + polimento | Não | Médio | Firmware "de produção" |

**M2 é o marco crítico.** É onde se descobre, de fato, o que a *sua* FX30 (com *seu* firmware) expõe. Estratégia: rodar o app oficial (**Monitor & Control** ou **Imaging Edge Desktop → Remote**) contra a câmera e **capturar no Wireshark** enquanto se muda cada parâmetro; comparar os opcodes/props com as tabelas do Alpha-Fairy; preencher o que faltar. Sem a câmera em mãos e sem essa captura, ninguém — nem o SDK — consegue afirmar 6.2/6.3 com certeza.

---

## 9. Metodologia de engenharia reversa (só para as lacunas)

**Pré-requisito absoluto:** **Autent. Acesso = OFF** na câmera. Com ON, o canal é SSH-cifrado; a chave privada não trafega, então sniffar não revela o payload. OFF é a rota sancionada (é um ajuste oficial da própria câmera).

**Wi-Fi PTP-IP (caminho principal):**
1. Coloque PC + FX30 na mesma rede (ou use o Wi-Fi Direct da câmera e capture na interface do PC conectado a ela).
2. Wireshark com filtro `ptp` / `tcp.port == 15740`. Ele **decodifica PTP-IP** nativamente.
3. Dirija a câmera pelo **app oficial**; para cada função (ISO, WB, FPS, REC…), registre: opcode, transaction flow, property code, formato/endianness do valor, e a **sequência do 2º handshake**.
4. Traduza para a tabela em `protocol/sony/SonyCamera` (mesmo esquema orientado a tabela do Alpha-Fairy).

**Ferramentas:** Wireshark (Wi-Fi/PTP-IP); para o caminho USB (se um dia necessário): USBPcap/Wireshark ou analisador de hardware (Beagle) — mas USB-Host PTP no ESP32-S3 é imaturo, então **priorize Wi-Fi**. nRF Sniffer/Ubertooth só entram se você quiser explorar o **BLE** da câmera (função limitada: disparo/geo — não é controle rico; deixe fora do MVP).

**Checksums/CRC:** o PTP-IP roda sobre TCP (integridade garantida pelo próprio TCP); os containers PTP **não** usam CRC de aplicação. Ou seja, você não precisa quebrar CRC — só respeitar tamanho/campos do container. `[DOC]`/`[EX]`

**Ética/legalidade:** interoperabilidade com hardware que você possui, usando um ajuste documentado da câmera e código open-source. Sem burlar DRM, sem redistribuir binários da Sony.

---

## 10. Riscos e mitigação

| Risco | Prob. | Mitigação |
|---|---|---|
| FX30 exige 2º handshake diferente dos modelos do Alpha-Fairy | Média | M2 com Wireshark resolve; esquema é orientado a tabela |
| Firmware novo da FX30 reforça autenticação sem opção OFF | Baixa (hoje há OFF) | Confirmar no menu antes; travar versão de firmware conhecida |
| Live View pesado demais p/ o S3 | Média | PSRAM 8 MB + downscale + FPS baixo; deixar p/ M6 |
| Props cinema (EI/LUT/TC) simplesmente não expostas | Média-alta | Aceitar como limite do protocolo; focar no que a Function List confirmar |
| light-sleep derruba Wi-Fi (autor do Alpha-Fairy relatou dificuldade) | Média | Modem-sleep + keep-alive; medir consumo real |

---

## 11. Entregáveis do briefing — status

1. **Relatório da documentação Sony** — este documento (seções 1–4). ✔
2. **Lista de APIs disponíveis** — SDK (referência) e PTP-IP (implementável); Command indisponível p/ PF. ✔
3. **Comandos suportados pela FX30** — tabela seção 6 (com incertezas marcadas; fechar via Function List + M2). ✔ (parcial por natureza)
4. **Arquitetura recomendada** — seção 7. ✔
5. **Plano de implementação** — seção 8. ✔
6. **Plano de engenharia reversa** — seção 9 (necessário só p/ lacunas). ✔
7. **Firmware do Cardputer ADV** — **esqueleto compilável entregue à parte** (base M0/M1 + scaffolding PTP-IP/Sony com TODOs de FX30). O firmware "completo" depende de M2 com a câmera física — nenhuma etapa foi fabricada como pronta sem validação. ✔ (fundação)

---

## 12. Próximos passos concretos (ordem sugerida)

1. **Cadastre-se e baixe o Camera Remote SDK**; abra a **Function List do ILME-FX30** e marque, na tabela 6, o que é oficialmente exposto. (Fecha 6.2/6.3 sem captura.)
2. Atualize a FX30 para o firmware mais recente; ligue **Wi-Fi** e **Autent. Acesso = OFF**.
3. Compile o esqueleto no Cardputer (M0) e confirme join Wi-Fi Direct + socket 15740 (M1).
4. Clone o **Alpha-Fairy**, estude `SonyCamera`/handshake, e porte a classe PTP/Sony para `protocol/sony/`.
5. Rode M2 (dump de props) com Wireshark ao lado → preencha a tabela FX30 → siga M3+.

---

### Referências (fontes citadas)

- Sony Camera Remote SDK — `support.d-imaging.sony.co.jp/app/sdk` (compat. FX30, plataformas, funções FX)
- Sony Camera Remote Command — `support.d-imaging.sony.co.jp/app/cameraremotecommand` (PTP vendor, PTP-IP, "corporate only")
- Camera Remote Toolkit — `pro.sony/.../camera-remote-toolkit` (SO suportados, SDK vs Command)
- FX30 Help Guide — modos USB, PC Remote (USB/Wi-Fi Direct/AP), USB-LAN, Wi-Fi 3.00+
- FX30 / Alpha (A7M4) Help Guide — Config. Autent. Acesso (On/Off, SSH quando On)
- Monitor & Control Help Guide — conexão Wi-Fi/LAN da FX30 e autenticação
- Alpha-Fairy (frank26080115) — repositório e doc `Camera-Reverse-Engineering.md`
- libgphoto2 issue #1219 — 2º handshake PTP-IP em Sony novas
- sequoia-ptpy (Parrot) `sony.py`; CIPA DC-X005 (PTP-IP); ISO 15740 (PTP)
- M5Stack Cardputer-Adv — docs oficiais (ESP32-S3FN8, 8 MB flash/PSRAM, LCD 240×135 ST7789, teclado 56 teclas, Wi-Fi/BLE5)
