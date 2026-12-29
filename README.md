# CamStream Bridge

Cliente desktop gratuito (Windows/Linux x64) que recebe o
CamStream Pro via CamStream Link e entrega para switchers e
videochamadas. Etapa 2: motor headless CLI, 1 camera, saida
NDI. Consome o `camstream-core` (MIT) via `CAMSTREAM_CORE_DIR`.

## Build

FFmpeg LGPL dinamico obrigatorio (nunca build GPL): aponte
`FFMPEG_DIR` para o prefixo do `lgpl-shared` pinado/espelhado.

    cmake -S . -B build -DCAMSTREAM_CORE_DIR=../camstream-core
    cmake --build build -j
    ./build/bridge-tests
    ./build/camstream-bridge --list
    ./build/camstream-bridge --device "CAM 1"

Sem FFmpeg no prefixo, compila sem decode (aviso no CMake);
o CI injeta o build pinado e bloqueia `--enable-gpl`/
`--enable-nonfree` e qualquer DLL NDI no artefato.

## NDI

Modulo isolado e removivel (`-DCAMSTREAM_ENABLE_NDI=OFF`).
Carregamento dinamico do runtime instalado pelo usuario
(`NDI_RUNTIME_DIR_V6` no Windows, caminhos padrao no Linux);
nenhuma DLL e redistribuida.

NDI® is a registered trademark of Vizrt NDI AB
https://ndi.video

## Licencas

FFmpeg/Qt6 LGPL dinamicos (avisos no instalador/Sobre, Etapa 3);
libopus BSD; core MIT. Plugin OBS e GPL e nao faz parte daqui.
