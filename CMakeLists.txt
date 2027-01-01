cmake_minimum_required(VERSION 3.20)
project(camstream-bridge VERSION 2.4.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Core MIT (Etapa 1). CI aponta p/ o checkout do repo core.
set(CAMSTREAM_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../camstream-core"
    CACHE PATH "Diretorio do camstream-core")
if(NOT EXISTS "${CAMSTREAM_CORE_DIR}/CMakeLists.txt")
  message(FATAL_ERROR "camstream-core nao encontrado em ${CAMSTREAM_CORE_DIR}")
endif()
add_subdirectory("${CAMSTREAM_CORE_DIR}" camstream-core-build)

option(CAMSTREAM_ENABLE_NDI "Saida NDI (modulo removivel)" ON)
option(CAMSTREAM_BUILD_GUI "Interface desktop Qt6 Widgets (LGPL dinamico)" ON)
option(CAMSTREAM_BUILD_TESTS "Testes locais" ON)

# FFmpeg LGPL dinamico: CI injeta o prefixo do lgpl-shared
# pinado/espelhado via FFMPEG_DIR (nunca distro GPL no Linux).
set(FFMPEG_DIR "$ENV{FFMPEG_DIR}" CACHE PATH "Prefixo FFmpeg LGPL")
find_path(AVCODEC_INCLUDE libavcodec/avcodec.h
  HINTS "${FFMPEG_DIR}/include" /usr/include)
find_library(AVCODEC_LIB avcodec HINTS "${FFMPEG_DIR}/lib" "${FFMPEG_DIR}/bin")
find_library(AVFORMAT_LIB avformat HINTS "${FFMPEG_DIR}/lib" "${FFMPEG_DIR}/bin")
find_library(AVUTIL_LIB avutil HINTS "${FFMPEG_DIR}/lib" "${FFMPEG_DIR}/bin")
find_library(SWRESAMPLE_LIB swresample HINTS "${FFMPEG_DIR}/lib" "${FFMPEG_DIR}/bin")

add_library(bridge-media
  src/media/video-decoder.cpp
  src/media/audio-decoder.cpp
  src/media/placeholder-art.cpp)
target_include_directories(bridge-media PUBLIC include)
target_link_libraries(bridge-media PUBLIC camstream::core)
if(AVCODEC_INCLUDE AND AVCODEC_LIB AND AVUTIL_LIB AND SWRESAMPLE_LIB)
  message(STATUS "FFmpeg encontrado: ${AVCODEC_LIB}")
  target_compile_definitions(bridge-media PUBLIC CAMSTREAM_HAVE_FFMPEG)
  target_include_directories(bridge-media PUBLIC "${AVCODEC_INCLUDE}")
  target_link_libraries(bridge-media PUBLIC
    "${AVCODEC_LIB}" "${AVUTIL_LIB}" "${SWRESAMPLE_LIB}")
  if(WIN32)
    target_sources(bridge-media PRIVATE src/media/d3d11-canvas.cpp)
    target_link_libraries(bridge-media PUBLIC d3d11 dxgi d3dcompiler)
  endif()
else()
  message(WARNING "FFmpeg nao encontrado: media compila sem decode "
                  "(CI injeta FFMPEG_DIR do lgpl-shared pinado)")
endif()

if(CAMSTREAM_ENABLE_NDI)
  add_library(bridge-output-ndi src/outputs/ndi/ndi-output.cpp)
  target_include_directories(bridge-output-ndi PUBLIC include)
  target_link_libraries(bridge-output-ndi PUBLIC camstream::core)
  if(NOT WIN32)
    target_link_libraries(bridge-output-ndi PUBLIC dl)
  endif()
endif()

add_library(bridge-output-srt src/outputs/srt/srt-output.cpp)
target_include_directories(bridge-output-srt PUBLIC include src)
target_link_libraries(bridge-output-srt PUBLIC bridge-media)
if(AVCODEC_INCLUDE AND AVFORMAT_LIB AND AVCODEC_LIB AND AVUTIL_LIB)
  message(STATUS "FFmpeg avformat encontrado (SRT habilitado): ${AVFORMAT_LIB}")
  target_compile_definitions(bridge-output-srt PUBLIC CAMSTREAM_HAVE_FFMPEG_AVFORMAT)
  target_link_libraries(bridge-output-srt PUBLIC "${AVFORMAT_LIB}")
endif()

# Motor headless reutilizavel pela GUI Qt6 (zero dependencia Qt).
add_library(bridge-engine
  src/engine/bridge-engine.cpp
  src/outputs/vcam/vcam-output.cpp)
target_include_directories(bridge-engine PUBLIC include src)
target_link_libraries(bridge-engine PUBLIC bridge-media bridge-output-srt)
if(CAMSTREAM_ENABLE_NDI)
  target_compile_definitions(bridge-engine PUBLIC CAMSTREAM_ENABLE_NDI)
  target_link_libraries(bridge-engine PUBLIC bridge-output-ndi)
endif()
if(WIN32)
  target_link_libraries(bridge-engine PUBLIC ws2_32)
  # Filtro DirectShow x64 puro (zero BaseClasses / zero dependencia Qt)
  add_library(CamStreamVirtualCam SHARED
    src/outputs/vcam/camstream-vcam-dshow.cpp
    src/outputs/vcam/camstream-vcam-dshow.def)
  target_include_directories(CamStreamVirtualCam PRIVATE src)
  target_link_libraries(CamStreamVirtualCam PRIVATE
    ole32 oleaut32 advapi32 strmiids)
endif()

# CLI headless preservado para testes/soak em terminal.
add_executable(camstream-bridge-cli src/cli/main.cpp)
target_link_libraries(camstream-bridge-cli PRIVATE bridge-media)
if(CAMSTREAM_ENABLE_NDI)
  target_compile_definitions(camstream-bridge-cli PRIVATE CAMSTREAM_ENABLE_NDI)
  target_link_libraries(camstream-bridge-cli PRIVATE bridge-output-ndi)
endif()
if(WIN32)
  target_link_libraries(camstream-bridge-cli PRIVATE ws2_32)
endif()

# Interface desktop Qt6 Widgets (LGPL dinamico) — executavel principal sem janela de console.
set(HAS_QT6_GUI OFF)
if(CAMSTREAM_BUILD_GUI)
  find_package(Qt6 COMPONENTS Widgets Network QUIET)
  if(Qt6_FOUND)
    set(HAS_QT6_GUI ON)
    set(CMAKE_AUTOMOC ON)
    message(STATUS "Qt6 encontrado (${Qt6_VERSION}): compilando camstream-bridge GUI")
    add_executable(camstream-bridge WIN32
      src/ui/main-gui.cpp
      src/ui/app-settings.cpp
      src/ui/app-settings.hpp
      src/ui/main-window.cpp
      src/ui/main-window.hpp
      src/ui/camera-card.cpp
      src/ui/camera-card.hpp
      src/ui/segmented-vu-meter.hpp
      src/ui/toggle-switch.hpp
      src/ui/single-instance.cpp
      src/ui/single-instance.hpp)
    if(WIN32)
      target_sources(camstream-bridge PRIVATE
        src/cli/camstream-bridge.rc
        src/cli/camstream-bridge.manifest)
    endif()
    target_link_libraries(camstream-bridge PRIVATE
      bridge-engine
      Qt6::Widgets
      Qt6::Network)
  else()
    message(WARNING "Qt6 nao encontrado: compilando camstream-bridge como CLI fallback")
  endif()
endif()

if(NOT HAS_QT6_GUI)
  add_executable(camstream-bridge src/cli/main.cpp)
  if(WIN32)
    target_sources(camstream-bridge PRIVATE
      src/cli/camstream-bridge.rc
      src/cli/camstream-bridge.manifest)
  endif()
  target_link_libraries(camstream-bridge PRIVATE bridge-media)
  if(CAMSTREAM_ENABLE_NDI)
    target_compile_definitions(camstream-bridge PRIVATE CAMSTREAM_ENABLE_NDI)
    target_link_libraries(camstream-bridge PRIVATE bridge-output-ndi)
  endif()
  if(WIN32)
    target_link_libraries(camstream-bridge PRIVATE ws2_32 dwmapi)
  endif()
endif()

if(CAMSTREAM_BUILD_TESTS)
  enable_testing()
  add_executable(bridge-tests tests/bridge-tests.cpp)
  target_include_directories(bridge-tests PRIVATE include src)
  target_link_libraries(bridge-tests PRIVATE camstream::core)
  if(CAMSTREAM_ENABLE_NDI)
    target_compile_definitions(bridge-tests PRIVATE CAMSTREAM_ENABLE_NDI)
    target_link_libraries(bridge-tests PRIVATE bridge-output-ndi)
  endif()
  add_test(NAME bridge-tests COMMAND bridge-tests)
endif()
