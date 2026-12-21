# Builds the vendored LibRaw (third_party/LibRaw) as a static library target
# `lightspot_libraw`. LibRaw ships no CMake build, so the source list is kept here.
# Used under the LGPL-2.1 option of its dual licence (see third_party/NOTICES.md).
#
# Optional features: zlib (deflate-compressed DNG) and libjpeg (lossy DNG, e.g.
# some phone and Adobe-converted files) are enabled when found. Lossless-JPEG,
# the vendor-specific compressions and all demosaic algorithms LibRaw uses
# internally need nothing extra.

set(LIBRAW_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/LibRaw)

file(GLOB_RECURSE LIBRAW_SOURCES CONFIGURE_DEPENDS ${LIBRAW_DIR}/src/*.cpp)
# *_ph.cpp are empty placeholder stubs for builds without post-processing; they would
# clash with the real implementations (upstream's own build list leaves them out).
list(FILTER LIBRAW_SOURCES EXCLUDE REGEX "_ph\\.cpp$")
add_library(lightspot_libraw STATIC ${LIBRAW_SOURCES})
target_include_directories(lightspot_libraw PUBLIC ${LIBRAW_DIR})
target_include_directories(lightspot_libraw PRIVATE ${LIBRAW_DIR}/internal)
target_compile_definitions(lightspot_libraw PUBLIC LIBRAW_NODLL LIBRAW_NOTHREADS)
set_target_properties(lightspot_libraw PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET default)
# Third-party code: do not hold it to our warning level.
target_compile_options(lightspot_libraw PRIVATE -w)
target_compile_features(lightspot_libraw PUBLIC cxx_std_14)

find_package(ZLIB QUIET)
if(ZLIB_FOUND)
  target_link_libraries(lightspot_libraw PRIVATE ZLIB::ZLIB)
  target_compile_definitions(lightspot_libraw PRIVATE USE_ZLIB)
  message(STATUS "lightspot: LibRaw with zlib (deflate DNG)")
endif()
if(TARGET JPEG::JPEG)
  target_link_libraries(lightspot_libraw PRIVATE JPEG::JPEG)
  target_compile_definitions(lightspot_libraw PRIVATE USE_JPEG USE_JPEG8)
  message(STATUS "lightspot: LibRaw with libjpeg (lossy DNG)")
endif()
