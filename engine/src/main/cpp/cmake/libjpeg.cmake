# Vendored libjpeg-turbo 3.1.0 (third_party/libjpeg-turbo), built as the static library target JPEG::JPEG.
# Its own CMake build refuses add_subdirectory(), so the source lists below mirror its CMakeLists.txt
# (JPEG16_SOURCES / JPEG12_SOURCES / JPEG_SOURCES). NEON is enabled on arm64; other ABIs use plain C.
set(_jt ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libjpeg-turbo)
set(_gen ${CMAKE_CURRENT_BINARY_DIR}/libjpeg_gen)
file(MAKE_DIRECTORY ${_gen} ${_gen}/arm)

set(VERSION 3.1.0)
set(JPEG_LIB_VERSION 62)
set(LIBJPEG_TURBO_VERSION_NUMBER 3001000)
set(BUILD "lightspot")
set(HIDDEN "__attribute__((visibility(\"hidden\")))")
set(INLINE "inline __attribute__((always_inline))")
set(THREAD_LOCAL "__thread")
set(SIZE_T ${CMAKE_SIZEOF_VOID_P})
set(C_ARITH_CODING_SUPPORTED 1)
set(D_ARITH_CODING_SUPPORTED 1)
set(HAVE_BUILTIN_CTZL 1)
set(MEM_SRCDST_FUNCTIONS "")
set(_jt_simd FALSE)
if(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
  set(_jt_simd TRUE)
  set(WITH_SIMD 1)
  set(HAVE_VLD1_S16_X3 1)
  set(HAVE_VLD1_U16_X2 1)
  set(HAVE_VLD1Q_U8_X4 1)
endif()
configure_file(${_jt}/src/jconfig.h.in ${_gen}/jconfig.h)
configure_file(${_jt}/src/jconfigint.h.in ${_gen}/jconfigint.h)
configure_file(${_jt}/src/jversion.h.in ${_gen}/jversion.h)

set(_s ${_jt}/src)
set(_jpeg16 ${_s}/jcapistd.c ${_s}/jccolor.c ${_s}/jcdiffct.c ${_s}/jclossls.c ${_s}/jcmainct.c ${_s}/jcprepct.c
  ${_s}/jcsample.c ${_s}/jdapistd.c ${_s}/jdcolor.c ${_s}/jddiffct.c ${_s}/jdlossls.c ${_s}/jdmainct.c
  ${_s}/jdpostct.c ${_s}/jdsample.c ${_s}/jutils.c)
set(_jpeg12 ${_jpeg16} ${_s}/jccoefct.c ${_s}/jcdctmgr.c ${_s}/jdcoefct.c ${_s}/jddctmgr.c ${_s}/jdmerge.c
  ${_s}/jfdctfst.c ${_s}/jfdctint.c ${_s}/jidctflt.c ${_s}/jidctfst.c ${_s}/jidctint.c ${_s}/jidctred.c
  ${_s}/jquant1.c ${_s}/jquant2.c)
set(_jpeg8 ${_jpeg12} ${_s}/jcapimin.c ${_s}/jchuff.c ${_s}/jcicc.c ${_s}/jcinit.c ${_s}/jclhuff.c ${_s}/jcmarker.c
  ${_s}/jcmaster.c ${_s}/jcomapi.c ${_s}/jcparam.c ${_s}/jcphuff.c ${_s}/jctrans.c ${_s}/jdapimin.c ${_s}/jdatadst.c
  ${_s}/jdatasrc.c ${_s}/jdhuff.c ${_s}/jdicc.c ${_s}/jdinput.c ${_s}/jdlhuff.c ${_s}/jdmarker.c ${_s}/jdmaster.c
  ${_s}/jdphuff.c ${_s}/jdtrans.c ${_s}/jerror.c ${_s}/jfdctflt.c ${_s}/jmemmgr.c ${_s}/jmemnobs.c ${_s}/jpeg_nbits.c
  ${_s}/jaricom.c ${_s}/jcarith.c ${_s}/jdarith.c)

set(_simd_src)
if(_jt_simd)
  set(_neon ${_jt}/simd/arm)
  configure_file(${_neon}/neon-compat.h.in ${_gen}/arm/neon-compat.h @ONLY)
  set(_simd_src ${_neon}/aarch64/jsimd.c ${_neon}/aarch64/jchuff-neon.c ${_neon}/jccolor-neon.c ${_neon}/jcgray-neon.c
    ${_neon}/jcphuff-neon.c ${_neon}/jcsample-neon.c ${_neon}/jdcolor-neon.c ${_neon}/jdmerge-neon.c
    ${_neon}/jdsample-neon.c ${_neon}/jfdctfst-neon.c ${_neon}/jfdctint-neon.c ${_neon}/jidctfst-neon.c
    ${_neon}/jidctint-neon.c ${_neon}/jidctred-neon.c ${_neon}/jquanti-neon.c)
endif()

add_library(lightspot_jpeg12 OBJECT ${_jpeg12})
add_library(lightspot_jpeg16 OBJECT ${_jpeg16})
target_compile_definitions(lightspot_jpeg12 PRIVATE BITS_IN_JSAMPLE=12)
target_compile_definitions(lightspot_jpeg16 PRIVATE BITS_IN_JSAMPLE=16)
add_library(lightspot_jpeg STATIC ${_jpeg8} ${_simd_src} $<TARGET_OBJECTS:lightspot_jpeg12> $<TARGET_OBJECTS:lightspot_jpeg16>)
foreach(t lightspot_jpeg lightspot_jpeg12 lightspot_jpeg16)
  set_target_properties(${t} PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
  target_include_directories(${t} PRIVATE ${_gen} ${_gen}/arm ${_s} ${_jt}/simd ${_jt}/simd/arm)
  target_compile_options(${t} PRIVATE -w)
  if(_jt_simd)
    target_compile_definitions(${t} PRIVATE NEON_INTRINSICS)
  endif()
endforeach()
# What users of <jpeglib.h> see: the public headers and the generated jconfig.h.
target_include_directories(lightspot_jpeg PUBLIC ${_gen} ${_s})
add_library(JPEG::JPEG ALIAS lightspot_jpeg)
set(JPEG_FOUND TRUE)
