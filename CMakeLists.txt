cmake_minimum_required(VERSION 3.16)
project(openvqe C)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(OVQ_STATIC "link engines statically, to copy onto a camera" OFF)
if(OVQ_STATIC)
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static -s")
endif()
add_compile_options(-ffunction-sections -fdata-sections)
add_link_options(-Wl,--gc-sections)
set(D ${CMAKE_SOURCE_DIR}/deps)
set(E ${CMAKE_SOURCE_DIR}/engines)
if(NOT EXISTS ${D}/speexdsp/libspeexdsp)
  message(FATAL_ERROR "run scripts/fetch-deps.sh first")
endif()

include(CheckCSourceCompiles)
check_c_source_compiles("#ifndef __ARM_NEON\n#error\n#endif\nint main(void){return 0;}" OVQ_NEON)
check_c_source_compiles("#ifndef __SSE2__\n#error\n#endif\nint main(void){return 0;}" OVQ_SSE2)

function(engine name)
  add_executable(${name} ${ARGN})
  target_include_directories(${name} PRIVATE ${E})
  target_link_libraries(${name} PRIVATE m)
endfunction()

engine(passthrough ${E}/passthrough.c)

# --- the engine this repository is for ---
add_library(openvqe_core STATIC src/openvqe.c src/fft.c)
target_include_directories(openvqe_core PUBLIC include PRIVATE src)
target_compile_options(openvqe_core PRIVATE -Wall -Wextra -ffast-math)
engine(openvqe ${E}/openvqe.c)
target_link_libraries(openvqe PRIVATE openvqe_core m)
# the same with its constants open to the environment, for bench/tune.json
# the same in integers, for processors without floating point
add_library(openvqe_fixed STATIC src/fixed.c)
target_include_directories(openvqe_fixed PUBLIC include PRIVATE src)
target_compile_options(openvqe_fixed PRIVATE -Wall -Wextra)
engine(openvqe-fixed ${E}/openvqe.c)
target_compile_definitions(openvqe-fixed PRIVATE OVQ_FIXED)
target_link_libraries(openvqe-fixed PRIVATE openvqe_fixed)

engine(openvqe_tune ${E}/openvqe.c src/openvqe.c src/fft.c)
target_include_directories(openvqe_tune PRIVATE include src)
target_compile_definitions(openvqe_tune PRIVATE OVQ_TUNE)
target_compile_options(openvqe_tune PRIVATE -ffast-math)

# --- SpeexDSP, float and fixed ---
file(WRITE ${CMAKE_BINARY_DIR}/speex/speexdsp_config_types.h
"#include <stdint.h>
typedef int16_t spx_int16_t; typedef uint16_t spx_uint16_t;
typedef int32_t spx_int32_t; typedef uint32_t spx_uint32_t;\n")
set(SPX ${D}/speexdsp/libspeexdsp)
set(SPXI ${D}/speexdsp/include ${CMAKE_BINARY_DIR}/speex ${SPX})
foreach(k float fixed)
  engine(speexdsp-${k} ${E}/speexdsp.c ${SPX}/preprocess.c ${SPX}/filterbank.c
    ${SPX}/fftwrap.c ${SPX}/kiss_fft.c ${SPX}/kiss_fftr.c ${SPX}/smallft.c ${SPX}/mdf.c)
  target_include_directories(speexdsp-${k} PRIVATE ${SPXI})
  target_compile_definitions(speexdsp-${k} PRIVATE EXPORT= OVQ_ENGINE_NAME="speexdsp-${k}")
endforeach()
target_compile_definitions(speexdsp-float PRIVATE FLOATING_POINT USE_SMALLFT)
target_compile_definitions(speexdsp-fixed PRIVATE FIXED_POINT USE_KISS_FFT)

# --- RNNoise 0.1.1: small weights, kept in its git ---
set(R1 ${D}/rnnoise01/src)
engine(rnnoise01 ${E}/rnnoise.c ${SPX}/resample.c ${R1}/denoise.c ${R1}/rnn.c ${R1}/rnn_data.c
  ${R1}/rnn_reader.c ${R1}/pitch.c ${R1}/kiss_fft.c ${R1}/celt_lpc.c)
target_include_directories(rnnoise01 PRIVATE ${D}/rnnoise01/include ${R1} ${SPXI})
target_compile_definitions(rnnoise01 PRIVATE EXPORT= FLOATING_POINT OVQ_RNN="rnnoise01")
# arch.h refuses -ffast-math without it; 32-bit NEON needs -ffast-math to vectorise floats
target_compile_definitions(rnnoise01 PRIVATE FLOAT_APPROX)

# --- RNNoise 0.2, full and little weights ---
if(EXISTS ${D}/rnnoise/src/rnnoise_data.c)
  set(R ${D}/rnnoise/src)
  foreach(k "" "_little")
    engine(rnnoise${k} ${E}/rnnoise.c ${SPX}/resample.c ${R}/denoise.c ${R}/rnn.c ${R}/pitch.c
      ${R}/kiss_fft.c ${R}/celt_lpc.c ${R}/nnet.c ${R}/nnet_default.c ${R}/parse_lpcnet_weights.c
      ${R}/rnnoise_data${k}.c ${R}/rnnoise_tables.c)
    target_include_directories(rnnoise${k} PRIVATE ${D}/rnnoise/include ${R} ${SPXI})
    target_compile_definitions(rnnoise${k} PRIVATE EXPORT= FLOATING_POINT OVQ_RNN="rnnoise${k}")
  endforeach()
else()
  message(STATUS "no RNNoise 0.2 weights: rnnoise and rnnoise_little are not built")
endif()

# --- WebRTC's C cores ---
set(AP ${D}/webrtc/webrtc/modules/audio_processing)
set(CA ${D}/webrtc/webrtc/common_audio)
file(GLOB SPL ${CA}/signal_processing/*.c)
list(FILTER SPL EXCLUDE REGEX "_(neon|mips|armv7)\\.c$")
set(WSRC ${E}/webrtc.c ${E}/webrtc_glue.c ${SPL} ${CA}/ring_buffer.c ${CA}/fft4g.c
  ${AP}/ns/noise_suppression.c ${AP}/ns/ns_core.c ${AP}/ns/noise_suppression_x.c ${AP}/ns/nsx_core.c ${AP}/ns/nsx_core_c.c
  ${AP}/agc/legacy/analog_agc.c ${AP}/agc/legacy/digital_agc.c
  ${AP}/aecm/aecm_core.c ${AP}/aecm/aecm_core_c.c ${AP}/aecm/echo_control_mobile.c
  ${AP}/aec/aec_core.c ${AP}/aec/aec_rdft.c ${AP}/aec/aec_resampler.c ${AP}/aec/echo_cancellation.c
  ${AP}/utility/delay_estimator.c ${AP}/utility/delay_estimator_wrapper.c)
if(OVQ_NEON)
  foreach(f min_max_operations cross_correlation downsample_fast)
    list(APPEND WSRC ${CA}/signal_processing/${f}_neon.c)
  endforeach()
  list(APPEND WSRC ${AP}/ns/nsx_core_neon.c ${AP}/aecm/aecm_core_neon.c ${AP}/aec/aec_core_neon.c ${AP}/aec/aec_rdft_neon.c)
elseif(OVQ_SSE2)
  list(APPEND WSRC ${AP}/aec/aec_core_sse2.c ${AP}/aec/aec_rdft_sse2.c)
endif()
engine(webrtc ${WSRC})
target_include_directories(webrtc PRIVATE ${D}/webrtc ${CA}/signal_processing/include)
target_compile_definitions(webrtc PRIVATE WEBRTC_POSIX WEBRTC_LINUX)
if(OVQ_NEON)
  target_compile_definitions(webrtc PRIVATE WEBRTC_HAS_NEON)
endif()

# --- GTCRN by hand, docs/gtcrn.md ---
engine(gtcrn ${E}/gtcrn.c ${SPX}/kiss_fft.c ${SPX}/kiss_fftr.c)
target_include_directories(gtcrn PRIVATE ${SPXI})
target_compile_definitions(gtcrn PRIVATE EXPORT= FLOATING_POINT)
target_compile_options(gtcrn PRIVATE -ffast-math)

# --- tests ---
enable_testing()
find_package(Python3 COMPONENTS Interpreter)
function(smoke name engine)
  add_test(NAME ${name} COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/smoke.py $<TARGET_FILE:${engine}> ${ARGN})
endfunction()
smoke(passthrough passthrough)
add_test(NAME download-retries COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/net.py)
add_executable(engine_test tests/engine.c)
target_link_libraries(engine_test PRIVATE openvqe_core m)
foreach(t echo ticking short silence early unheard overdriven extremes highpass level room wide)
  add_test(NAME engine-${t} COMMAND engine_test ${t})
endforeach()
# the same requirements for the integer engine, and one more
add_executable(fixed_engine_test tests/engine.c)
target_link_libraries(fixed_engine_test PRIVATE openvqe_fixed m)
foreach(t echo ticking short silence early unheard overdriven extremes highpass level room wide)
  add_test(NAME fixed-${t} COMMAND fixed_engine_test ${t})
endforeach()
add_executable(fixed_test tests/fixed.c)
target_include_directories(fixed_test PRIVATE src)
target_link_libraries(fixed_test PRIVATE openvqe_fixed m)
add_test(NAME fixed-same COMMAND fixed_test)
add_executable(fft_test tests/fft.c)
target_include_directories(fft_test PRIVATE src)
target_link_libraries(fft_test PRIVATE openvqe_core m)
add_test(NAME engine-fft COMMAND fft_test)
foreach(r 8000 16000)
  smoke(openvqe-fixed-ns-${r} openvqe-fixed --rate ${r} --expect noise=6)
  smoke(openvqe-fixed-aec-${r} openvqe-fixed --rate ${r} --expect echo=6 --set ns=0 --set aec=1)
  smoke(openvqe-ns-${r} openvqe --rate ${r} --expect noise=6)
  smoke(openvqe-aec-${r} openvqe --rate ${r} --expect echo=6 --set ns=0 --set aec=1)
endforeach()
smoke(gtcrn gtcrn --rate 16000 --expect noise=10)
foreach(r 8000 16000)
  foreach(k float fixed)
    smoke(speex-ns-${k}-${r} speexdsp-${k} --rate ${r} --expect noise=6 --set ns=1 --set aec=0)
    smoke(speex-aec-${k}-${r} speexdsp-${k} --rate ${r} --expect echo=6 --set ns=0 --set aec=1)
    smoke(webrtc-ns-${k}-${r} webrtc --rate ${r} --expect noise=6 --set ns=${k})
  endforeach()
  smoke(webrtc-aec-${r} webrtc --rate ${r} --expect echo=6 --set ns=0 --set aec=aec)
  # AECM does worse on made-up noise bursts than on speech; this is a check
  # that it is connected, and bench.py says how good it is.
  smoke(webrtc-aecm-${r} webrtc --rate ${r} --expect echo=3 --set ns=0 --set aec=aecm)
  smoke(rnnoise01-${r} rnnoise01 --rate ${r} --expect noise=10)
endforeach()
