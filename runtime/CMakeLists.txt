cmake_minimum_required(VERSION 3.22)
project(nier_runtime C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra)

# libnnsdk.so: nuestra reimplementación del SDK de Nintendo. Todo símbolo que
# define se enlaza al juego con prioridad sobre bionic y sobre los stubs.
add_library(nnsdk SHARED
  src/nnsdk/account.cpp
  src/nnsdk/audio.cpp
  src/nnsdk/codec.cpp
  src/nnsdk/cxx.cpp
  src/nnsdk/diag.cpp
  src/nnsdk/fs.cpp
  src/nnsdk/hid.cpp
  src/nnsdk/libc.cpp
  src/nnsdk/logros.cpp
  src/nnsdk/logros_datos.cpp
  src/nnsdk/logros_descripciones.cpp
  src/nnsdk/mem.cpp
  src/nnsdk/movie.cpp
  src/nnsdk/oe.cpp
  src/nnsdk/swkbd.cpp
  src/nnsdk/teclado_android.cpp
  src/nnsdk/time.cpp
  src/nnsdk/util.cpp
  src/nnsdk/nvn/buffer.cpp
  src/nnsdk/nvn/device.cpp
  src/nnsdk/nvn/cmdbuf.cpp
  src/nnsdk/nvn/formats.cpp
  src/nnsdk/nvn/executor.cpp
  src/nnsdk/nvn/gpu_memory.cpp
  src/nnsdk/nvn/memory.cpp
  src/nnsdk/nvn/layout.cpp
  src/nnsdk/nvn/lsfg/chain.cpp
  src/nnsdk/nvn/lsfg/dll.cpp
  src/nnsdk/nvn/lsfg/framegen.cpp
  src/nnsdk/nvn/state.cpp
  src/nnsdk/nvn/procs.cpp
  src/nnsdk/nvn/program.cpp
  src/nnsdk/nvn/queue.cpp
  src/nnsdk/nvn/texture.cpp
  src/nnsdk/nvn/vk.cpp
  src/nnsdk/nvn/driver.cpp
  src/nnsdk/nvn/vk_jump.S
  src/nnsdk/nvn/window.cpp
  src/nnsdk/nvn/hud.cpp
  src/nnsdk/nvn/hud_logros.cpp
  src/nnsdk/nvn/fsr.cpp
  src/nnsdk/os.cpp
  src/nnsdk/vi.cpp
)
target_include_directories(nnsdk PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/gen)
# El contenido del DLC (nnsdk/fs.cpp), generado: no se copia ningún fichero del juego.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gen/dlc_cpk.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/gen
  COMMAND Python3::Interpreter ${CMAKE_CURRENT_LIST_DIR}/../tools/dlc_cpk.py --header ${CMAKE_CURRENT_BINARY_DIR}/gen/dlc_cpk.h
  DEPENDS ${CMAKE_CURRENT_LIST_DIR}/../tools/dlc_cpk.py VERBATIM)
target_sources(nnsdk PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/gen/dlc_cpk.h)
# Recompilador de shaders de Eden (GPL-3): libnnsdk.so queda bajo GPL-3.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory(recompiler)
add_subdirectory(../third_party/adrenotools ${CMAKE_BINARY_DIR}/adrenotools)
target_link_libraries(nnsdk PRIVATE eden_shader)
# libopus (BSD-3, third_party/opus con tools/setup.sh): el HardwareOpusDecoder de nn::codec (codec.cpp), con el que
# Wwise decodifica todo el Opus NX del juego (voces, música). Estática y sin exportar (--exclude-libs,ALL).
set(OPUS_DIR ${CMAKE_CURRENT_LIST_DIR}/../third_party/opus)
if(NOT EXISTS ${OPUS_DIR}/CMakeLists.txt)
  message(FATAL_ERROR "Falta third_party/opus (libopus v1.6.1): tools/setup.sh")
endif()
foreach(opcion OPUS_BUILD_SHARED_LIBRARY OPUS_BUILD_TESTING OPUS_BUILD_PROGRAMS OPUS_INSTALL_PKG_CONFIG_MODULE
               OPUS_INSTALL_CMAKE_CONFIG_MODULE OPUS_CUSTOM_MODES OPUS_DRED OPUS_OSCE OPUS_DEEP_PLC)
  set(${opcion} OFF CACHE BOOL "" FORCE)
endforeach()
set(OPUS_PRESUME_NEON ON CACHE BOOL "" FORCE)  # arm64: NEON siempre, sin detección en tiempo de ejecución
add_subdirectory(${OPUS_DIR} ${CMAKE_CURRENT_BINARY_DIR}/opus EXCLUDE_FROM_ALL)
target_link_libraries(nnsdk PRIVATE opus)
# astc-encoder de ARM (Apache-2.0, third_party/astc-encoder con tools/setup.sh), solo para descomprimir: los iconos de los
# logros (ASTC 6x6) se decodifican una vez en la CPU (nnsdk/logros_datos.cpp). Estática y sin exportar.
set(ASTC_DIR ${CMAKE_CURRENT_LIST_DIR}/../third_party/astc-encoder/Source)
if(NOT EXISTS ${ASTC_DIR}/astcenc.h)
  message(FATAL_ERROR "Falta third_party/astc-encoder (5.7.1): tools/setup.sh")
endif()
file(GLOB ASTC_SOURCES ${ASTC_DIR}/astcenc_*.cpp)
list(FILTER ASTC_SOURCES EXCLUDE REGEX "astcenccli_")
add_library(astcdec STATIC ${ASTC_SOURCES})
target_include_directories(astcdec PUBLIC ${ASTC_DIR})
target_compile_definitions(astcdec PUBLIC ASTCENC_DECOMPRESSOR=1 ASTCENC_NEON=1 ASTCENC_SSE=0 ASTCENC_AVX=0
                           ASTCENC_POPCNT=0 ASTCENC_F16C=0 ASTCENC_SVE=0)
target_compile_options(astcdec PRIVATE -O2 -w)
target_link_libraries(nnsdk PRIVATE astcdec)
target_link_libraries(nnsdk PRIVATE adrenotools android mediandk aaudio)
# Su libc++ estática no se exporta: el juego debe usar una sola copia de libc++abi (la del loader).
target_link_options(nnsdk PRIVATE -Wl,--exclude-libs,ALL)

# Núcleo del loader: carga main, lo reloca contra libnnsdk/bionic/stubs y lo arranca.
add_library(loader_core OBJECT
  src/loader/run.cpp
  src/loader/logros.cpp
  src/loader/nso.cpp
  src/loader/imports.cpp
  src/loader/crash.cpp
  src/loader/host_symbols.c
  src/loader/stub_dispatch.S
)
target_include_directories(loader_core PUBLIC src)
set_target_properties(loader_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# nier_loader: desde la terminal de la Flip, sin ventana.
add_executable(nier_loader src/loader/main.cpp)
target_link_libraries(nier_loader PRIVATE loader_core dl)

# libnier.so: la APK (NativeActivity), con ventana.
set(GLUE ${ANDROID_NDK}/sources/android/native_app_glue)
add_library(nier SHARED src/loader/android_main.cpp ${GLUE}/android_native_app_glue.c)
target_include_directories(nier PRIVATE ${GLUE})
target_link_libraries(nier PRIVATE loader_core android log dl)
target_link_options(nier PRIVATE -u ANativeActivity_onCreate)
