# The decoder on the CPU backend (AQ_CPU): aquadecoder (the same C API as libaquadecoder.dylib) and aq_check.
#   cmake -S decoder/native/cpu -B decoder/native/cpu/build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build decoder/native/cpu/build
cmake_minimum_required(VERSION 3.20)
project(aquadecoder_cpu CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

find_package(OpenMP REQUIRED)
find_package(Git QUIET)

set(NATIVE ${CMAKE_CURRENT_SOURCE_DIR}/..)

# The version aq_version() returns (DECODER_NATIVE_VERSION, "<commit>-cpu+<date>", "-dirty" with uncommitted changes) is
# worked out at every build by aq_version.cmake, not when CMake configures: a build folder configured once kept the
# commit it was configured at (0.9.0's test builds said 032122c).  Only aquadecoder.cpp - shared with the Mac, which
# defines the macro its own way - includes the header, forced in here, and recompiles when the header changes.
set(AQ_VERSION_H ${CMAKE_CURRENT_BINARY_DIR}/aq_version.h)
add_custom_target(aq_version_h
  COMMAND ${CMAKE_COMMAND} "-DGIT=${GIT_EXECUTABLE}" "-DSRC=${CMAKE_CURRENT_SOURCE_DIR}" "-DOUT=${AQ_VERSION_H}"
          -P ${CMAKE_CURRENT_SOURCE_DIR}/aq_version.cmake
  BYPRODUCTS ${AQ_VERSION_H}
  COMMENT "decoder version"
  VERBATIM)
if(MSVC)
  set(_aq_force_include "/FI${AQ_VERSION_H}")
else()
  set(_aq_force_include "-include;${AQ_VERSION_H}")
endif()
set_source_files_properties(${NATIVE}/aquadecoder.cpp PROPERTIES OBJECT_DEPENDS ${AQ_VERSION_H} COMPILE_OPTIONS "${_aq_force_include}")

# AQ_WITH_ORT: the syllable pass can run on ONNX Runtime, when syl.onnx (packaging/export_syllable_onnx.py) is in the
# model folder.  AQ_ORT_DIR is an unpacked ONNX Runtime package (include/, lib/), e.g. onnxruntime-win-x64-1.29.0 from
# its GitHub release.  On Windows onnxruntime.dll is delay-loaded and ships beside the decoder: without it, or without
# syl.onnx, the decoder runs its own kernels as a build without AQ_WITH_ORT does.
option(AQ_WITH_ORT "syllable pass on ONNX Runtime when syl.onnx is in the model folder" OFF)
set(AQ_ORT_DIR "" CACHE PATH "unpacked ONNX Runtime package (include/, lib/)")
if(AQ_WITH_ORT)
  if(NOT EXISTS "${AQ_ORT_DIR}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR "AQ_WITH_ORT needs AQ_ORT_DIR=<onnxruntime package> (no include/onnxruntime_cxx_api.h under '${AQ_ORT_DIR}')")
  endif()
  find_library(AQ_ORT_LIB onnxruntime PATHS "${AQ_ORT_DIR}/lib" NO_DEFAULT_PATH REQUIRED)
  message(STATUS "AQ_WITH_ORT: ${AQ_ORT_LIB}")
endif()

# one full decoder per instruction set; ISA is avx2, avx (AVX with F16C, no FMA: Ivy Bridge) or sse
function(aq_decoder_lib name isa)
  add_library(${name} SHARED
    ${NATIVE}/edit.cpp ${NATIVE}/enumerate.cpp ${NATIVE}/v2_session.cpp ${NATIVE}/aquadecoder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/v2_model_cpu.cpp ${CMAKE_CURRENT_SOURCE_DIR}/cpu_ops.cpp)
  target_include_directories(${name} PUBLIC ${NATIVE})
  target_compile_definitions(${name} PRIVATE AQ_CPU _CRT_SECURE_NO_WARNINGS)
  add_dependencies(${name} aq_version_h)
  target_link_libraries(${name} PRIVATE OpenMP::OpenMP_CXX)
  if(AQ_WITH_ORT)
    target_compile_definitions(${name} PRIVATE AQ_WITH_ORT)
    target_include_directories(${name} PRIVATE "${AQ_ORT_DIR}/include")
    target_link_libraries(${name} PRIVATE "${AQ_ORT_LIB}")
    if(MSVC)
      target_link_libraries(${name} PRIVATE delayimp)
      target_link_options(${name} PRIVATE /DELAYLOAD:onnxruntime.dll)
    elseif(NOT WIN32)
      set_property(TARGET ${name} PROPERTY BUILD_RPATH "${AQ_ORT_DIR}/lib")
    endif()
  endif()
  if(MSVC)
    set_property(TARGET ${name} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")   # static CRT: only vcomp140 ships beside it
    target_compile_options(${name} PRIVATE /O2 /fp:precise /utf-8 /EHsc /W3 /wd4244 /wd4267 /wd4305)
    if(isa STREQUAL "avx2")
      target_compile_options(${name} PRIVATE /arch:AVX2)
    elseif(isa STREQUAL "avx")
      target_compile_options(${name} PRIVATE /arch:AVX)   # MSVC emits no FMA or AVX2 for it; F16C only from the intrinsics
    endif()                                   # sse: MSVC's x64 default (SSE2) for the compiler's own code; the kernels use SSE4.1
  elseif(isa STREQUAL "avx2")
    target_compile_options(${name} PRIVATE -O3 -mavx2 -mfma -mf16c)
  elseif(isa STREQUAL "avx")
    target_compile_options(${name} PRIVATE -O3 -mavx -mf16c)
  else()
    target_compile_options(${name} PRIVATE -O3 -msse4.1)
  endif()
endfunction()

if(WIN32)
  # aquadecoder.dll checks the CPU and loads aquadecoder_avx2.dll, aquadecoder_avx.dll or aquadecoder_sse.dll (aq_dispatch.cpp)
  aq_decoder_lib(aquadecoder_avx2 avx2)
  aq_decoder_lib(aquadecoder_avx avx)
  aq_decoder_lib(aquadecoder_sse sse)
  add_library(aquadecoder SHARED aq_dispatch.cpp)
  target_include_directories(aquadecoder PUBLIC ${NATIVE})
  add_dependencies(aquadecoder aquadecoder_avx2 aquadecoder_avx aquadecoder_sse)
  if(MSVC)
    set_property(TARGET aquadecoder PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    target_compile_definitions(aquadecoder PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(aquadecoder PRIVATE /O2 /utf-8 /EHsc /W3)
  endif()
  # The variants need OpenMP's DLL, which has no static form: vcomp140.dll ships beside the decoder (app-local, from the
  # toolset's x64 desktop redist; that build depends on KERNEL32 only - the onecore one would also want vcruntime140).
  set(_redist "$ENV{VCToolsRedistDir}")
  file(GLOB AQ_RUNTIME_DLLS "${_redist}x64/Microsoft.VC*.OpenMP/vcomp140.dll")
  if(NOT AQ_RUNTIME_DLLS)
    message(FATAL_ERROR "vcomp140.dll not found under VCToolsRedistDir='${_redist}' (configure from a vcvars64 shell)")
  endif()
  if(AQ_WITH_ORT)
    list(APPEND AQ_RUNTIME_DLLS "${AQ_ORT_DIR}/lib/onnxruntime.dll")   # the CPU provider needs no other runtime DLL
  endif()
  set(AQ_RUNTIME_DLLS ${AQ_RUNTIME_DLLS} CACHE INTERNAL "runtime DLLs shipped beside aquadecoder")
  # the variants and the runtime sit next to the dispatcher, wherever it is copied
  add_custom_command(TARGET aquadecoder POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:aquadecoder_avx2> $<TARGET_FILE:aquadecoder_avx> $<TARGET_FILE:aquadecoder_sse> ${AQ_RUNTIME_DLLS} $<TARGET_FILE_DIR:aquadecoder>)
else()
  aq_decoder_lib(aquadecoder avx2)
endif()

add_executable(aq_check aq_check.cpp)
target_link_libraries(aq_check PRIVATE aquadecoder)
if(MSVC)
  set_property(TARGET aq_check PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")   # runs from a folder with no VC runtime installed
  target_compile_options(aq_check PRIVATE /O2 /utf-8 /EHsc)
endif()

if(WIN32)
  # the installer's speed check: loads aquadecoder.dll from its own folder, prints one JSON line (aq_bench.cpp)
  add_executable(aq_bench aq_bench.cpp)
  add_dependencies(aq_bench aquadecoder)
  if(MSVC)
    set_property(TARGET aq_bench PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    target_compile_options(aq_bench PRIVATE /O2 /utf-8 /EHsc)
    target_link_options(aq_bench PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)   # no console window; stdout still reaches a redirect
  endif()
endif()

add_executable(bench_gemm bench_gemm.cpp cpu_ops.cpp)
target_link_libraries(bench_gemm PRIVATE OpenMP::OpenMP_CXX)
if(MSVC)
  target_compile_options(bench_gemm PRIVATE /O2 /arch:AVX2 /utf-8 /EHsc)
endif()
