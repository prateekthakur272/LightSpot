# Vendored libpng 1.6.47 (third_party/libpng), built as a static library with the target PNG::PNG.
# Needs zlib (present in the Android NDK sysroot and on every host).
find_package(ZLIB REQUIRED)
set(_png ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libpng)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/libpng_gen)
configure_file(${_png}/pnglibconf.h.prebuilt ${CMAKE_CURRENT_BINARY_DIR}/libpng_gen/pnglibconf.h COPYONLY)
add_library(lightspot_png STATIC
  ${_png}/png.c ${_png}/pngerror.c ${_png}/pngget.c ${_png}/pngmem.c ${_png}/pngpread.c ${_png}/pngread.c
  ${_png}/pngrio.c ${_png}/pngrtran.c ${_png}/pngrutil.c ${_png}/pngset.c ${_png}/pngtrans.c ${_png}/pngwio.c
  ${_png}/pngwrite.c ${_png}/pngwtran.c ${_png}/pngwutil.c)
set_target_properties(lightspot_png PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
# The portable C paths only: no ARM/Intel/MIPS-specific filters.
target_compile_definitions(lightspot_png PRIVATE PNG_ARM_NEON_OPT=0 PNG_INTEL_SSE_OPT=0 PNG_MIPS_MSA_OPT=0 PNG_POWERPC_VSX_OPT=0
                                                 PNG_LOONGARCH_LSX_OPT=0)
target_include_directories(lightspot_png PUBLIC ${_png} ${CMAKE_CURRENT_BINARY_DIR}/libpng_gen)
target_link_libraries(lightspot_png PUBLIC ZLIB::ZLIB)
if(NOT WIN32)
  target_link_libraries(lightspot_png PUBLIC m)
endif()
add_library(PNG::PNG ALIAS lightspot_png)
set(PNG_FOUND TRUE)
