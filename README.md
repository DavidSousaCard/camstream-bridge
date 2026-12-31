# CamStream Bridge — v2.2.0

Cliente desktop gratuito (Windows/Linux x64) que recebe um ou mais celulares com o **CamStream Pro** via protocolo **CamStream Link** (`camstream-core`, MIT) e entrega vídeo, áudio e Tally para switchers profissionais (**Corte, vMix, SMIX, Wirecast, OBS Studio**) via **NDI®** e **SRT**, além de videochamadas (**Zoom, Teams, Meet, Discord**) através do *NDI Webcam*.

> **Manual completo offline:** abra [`docs/manual_camstream_bridge.html`](docs/manual_camstream_bridge.html) no navegador para o guia detalhado de instalação, requisitos, drivers, configurações, modos de uso e solução de problemas.

## Principais recursos (v2.2.0)

- **Interface Desktop Qt 6 Widgets (`Liquid Glass Dark Broadcast`):** barra lateral persistente com 5 telas (**Câmeras**, **Áudio & Saídas**, **Configurações**, **Logs de Sistema**, **Guia rápido**), barra de título nativa escura no Windows 11, bandeja do sistema, instância única e inicialização opcional com o sistema.
- **Multicâmera real:** cada celular descoberto (`UDP 47810`) ou adicionado manualmente por IP ganha sessão, decoder, saída NDI, mudo e Tally independentes (1ª câmera preserva o nome `CamStream Bridge`, persistido por `deviceId` em `config.ini`).
- **Saída NDI® (módulo isolado):** carregamento dinâmico do runtime NDI instalado pelo usuário (zero redistribuição de DLLs NDI), áudio estéreo 48 kHz float planar (`FLTp`) e **placeholder animado** automático em quedas de sinal.
- **Saída SRT (MPEG-TS sem re-encode):** modos **Listener** e **Caller** rodando em paralelo ao NDI em thread e fila próprias (`0 ms` de impacto no pipeline NDI), com porta, latência e URL pronta para copiar.
- **Tally Light automático e manual:** integração XML com **Corte / vMix / SMIX** (porta HTTP `8088`), Tally nativo NDI (vMix / OBS+DistroAV) e botões manuais **Program / Preview / Standby**.
- **Controle remoto retrátil (`MSG_CONFIG 0x32`):** troca de lente (`0.6x / 1x / 3x / Frontal`), foco, exposição, balanço de branco, blackout OLED e iniciar/parar stream direto no cartão da câmera (quando liberado no app).
- **Pareamento opcional por PIN na rede local:** campo **PIN LAN** em *Configurações* (salvo em `config.ini`) enviado no `MSG_HELLO`, com alerta visual `🔒 PIN INCORRETO` no cartão caso o celular recuse a conexão.
- **Preview ao vivo & VU Meters segmentados:** miniaturas `16:9` leves (5 fps, geradas após o envio NDI) + VU meters estéreo de 24 segmentos em cada cartão, no dock inferior e em *Áudio & Saídas*.
- **Diagnóstico e suporte:** logs filtráveis por categoria/busca, rotação em arquivo e exportação em **`.zip`** com um clique.
- **Instalador Windows unificado (WiX v5 MSI):** opções selecionáveis (**CamStream Link** para OBS e **CamStream Bridge**) + pacote portátil `.zip`.

## Requisitos rápidos

- **Sistema operacional:** Windows 10/11 x64 ou Linux x64.
- **NDI® Runtime:** gratuito via [NDI Tools (Vizrt)](https://ndi.video/tools/).
- **Rede:** celular e PC na mesma rede local (preferencialmente Wi-Fi 5 GHz ou cabo USB/Ethernet).
- **Portas no Firewall (perfil Privado):** `47810/UDP` (descoberta Link), `47812/TCP` (mídia/Tally/controle Link), `8088/TCP` (Tally automático Corte/vMix/SMIX) e `9000/UDP` (saída SRT, configurável).

## Build

FFmpeg LGPL dinâmico obrigatório (nunca build GPL): aponte `FFMPEG_DIR` para o prefixo do `lgpl-shared` pinado.

```sh
cmake -S . -B build -DCAMSTREAM_CORE_DIR=../camstream-core
cmake --build build -j
./build/bridge-tests
```

Sem FFmpeg no prefixo, o projeto compila sem decode (aviso no CMake); o CI injeta o build LGPL pinado e bloqueia `--enable-gpl`, `--enable-nonfree` e qualquer DLL NDI no artefato.

## NDI®

Módulo isolado e removível (`-DCAMSTREAM_ENABLE_NDI=OFF`). Carregamento dinâmico do runtime instalado pelo usuário (`NDI_RUNTIME_DIR_V6` no Windows, caminhos padrão no Linux); nenhuma DLL NDI é redistribuída.

> NDI® is a registered trademark of Vizrt NDI AB — https://ndi.video

## Licenças

- **Qt 6 Widgets / Network:** LGPL v3 (ligação dinâmica).
- **FFmpeg:** LGPL v2.1+ (ligação dinâmica; https://ffmpeg.org).
- **libopus:** BSD.
- **camstream-core:** MIT.
- **camstream-link (plugin OBS):** GPL v2+ (empacotado como módulo separado no instalador).
