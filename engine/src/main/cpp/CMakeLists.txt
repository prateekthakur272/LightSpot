# Native build of the `engine` Android library module, and of the editing engine it contains.
#
#   lightspot_engine   static library: the platform-independent C++ editing engine (everything in
#                      the folders next to this file). It also builds and tests on a desktop host.
#   engine             shared library for Android: engine.cpp (JNI glue) + lightspot_engine.
#                      Gradle packages it; Kotlin loads it with System.loadLibrary("engine").
#
# Host build and tests (no Android needed), see README.md:
#   cmake -S . -B /tmp/lightspot-build && cmake --build /tmp/lightspot-build -j
cmake_minimum_required(VERSION 3.22.1)
project("engine" VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(LIGHTSPOT_IS_TOP_LEVEL ON)
else()
  set(LIGHTSPOT_IS_TOP_LEVEL OFF)
endif()

# Unit tests run on a host machine; Android builds (Gradle) skip them.
if(ANDROID)
  set(LIGHTSPOT_TESTS_DEFAULT OFF)
else()
  set(LIGHTSPOT_TESTS_DEFAULT ${LIGHTSPOT_IS_TOP_LEVEL})
endif()
option(LIGHTSPOT_BUILD_TESTS "Build engine unit tests" ${LIGHTSPOT_TESTS_DEFAULT})
# AUTO: use the library if it can be found. ON: require it. OFF: disable.
set(LIGHTSPOT_WITH_PNG  "AUTO" CACHE STRING "PNG codec via libpng (AUTO/ON/OFF)")
set(LIGHTSPOT_WITH_JPEG "AUTO" CACHE STRING "JPEG codec via libjpeg(-turbo) (AUTO/ON/OFF)")
set(LIGHTSPOT_WITH_OPENCV "AUTO" CACHE STRING "OpenCV (Gradle AAR/prefab package `OpenCV`, or a host install) (AUTO/ON/OFF)")
set(LIGHTSPOT_WITH_VULKAN "AUTO" CACHE STRING "Vulkan GPU backend (NDK libvulkan, or the host Vulkan SDK) (AUTO/ON/OFF)")
set(LIGHTSPOT_WITH_RAW  "AUTO" CACHE STRING "RAW decoding via the vendored LibRaw (AUTO/ON/OFF)")

add_library(lightspot_engine STATIC
  base/json.cpp
  base/parallel.cpp
  image/image.cpp
  color/color.cpp
  color/histogram.cpp
  geometry/resample.cpp
  geometry/transform.cpp
  filters/filters.cpp
  filters/blur.cpp
  filters/detail.cpp
  filters/hsl.cpp
  filters/creative.cpp
  masking/mask.cpp
  graph/edit_document.cpp
  graph/builtin_ops.cpp
  graph/builtin_ops_extra.cpp
  graph/builtin_ops_creative.cpp
  graph/preset.cpp
  graph/looks.cpp
  graph/catalogue.cpp
  graph/history.cpp
  graph/render_cache.cpp
  graph/renderer.cpp
  graph/source.cpp
  raw/color_temperature.cpp
  raw/raw_develop.cpp
  raw/raw_source.cpp
  raw/raw_decoder.cpp
  image-io/image_io.cpp
  image-io/row_sink.cpp
  graph/tiled_export.cpp
  gpu/vulkan_probe.cpp
  platform/capabilities.cpp
)
target_include_directories(lightspot_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(lightspot_engine PUBLIC cxx_std_20)

find_package(Threads REQUIRED)
target_link_libraries(lightspot_engine PUBLIC Threads::Threads)

if(NOT MSVC)
  target_compile_options(lightspot_engine PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-missing-field-initializers)
endif()

macro(lightspot_optional_codec NAME OPTION PKG TARGET DEFINE)
  if(NOT ${OPTION} STREQUAL "OFF")
    if(${OPTION} STREQUAL "ON")
      find_package(${PKG} REQUIRED)
    else()
      find_package(${PKG} QUIET)
    endif()
    if(${PKG}_FOUND)
      target_link_libraries(lightspot_engine PRIVATE ${TARGET})
      target_compile_definitions(lightspot_engine PRIVATE ${DEFINE})
      message(STATUS "lightspot: ${NAME} codec enabled")
    else()
      message(STATUS "lightspot: ${NAME} codec disabled (library not found)")
    endif()
  endif()
endmacro()

lightspot_optional_codec(PNG  LIGHTSPOT_WITH_PNG  PNG  PNG::PNG      LIGHTSPOT_HAVE_PNG)
lightspot_optional_codec(JPEG LIGHTSPOT_WITH_JPEG JPEG JPEG::JPEG    LIGHTSPOT_HAVE_JPEG)

# JPEG detection above sets JPEG::JPEG, which LibRaw reuses for lossy DNG.
if(NOT LIGHTSPOT_WITH_RAW STREQUAL "OFF")
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/LibRaw/libraw/libraw.h)
    include(cmake/libraw.cmake)
    target_link_libraries(lightspot_engine PRIVATE lightspot_libraw)
    target_compile_definitions(lightspot_engine PUBLIC LIGHTSPOT_HAVE_LIBRAW)
    message(STATUS "lightspot: RAW decoding enabled (LibRaw)")
  elseif(LIGHTSPOT_WITH_RAW STREQUAL "ON")
    message(FATAL_ERROR "LIGHTSPOT_WITH_RAW=ON but third_party/LibRaw is missing")
  else()
    message(STATUS "lightspot: RAW decoding disabled (third_party/LibRaw not found)")
  endif()
endif()

# OpenCV: on Android it comes from the Gradle dependency `org.opencv:opencv` (prefab).
if(NOT LIGHTSPOT_WITH_OPENCV STREQUAL "OFF")
  if(LIGHTSPOT_WITH_OPENCV STREQUAL "ON")
    find_package(OpenCV CONFIG REQUIRED)
  else()
    find_package(OpenCV CONFIG QUIET)
  endif()
  if(OpenCV_FOUND)
    target_link_libraries(lightspot_engine PUBLIC OpenCV::opencv_java4)
    target_compile_definitions(lightspot_engine PUBLIC LIGHTSPOT_HAVE_OPENCV)
    message(STATUS "lightspot: OpenCV enabled")
  else()
    message(STATUS "lightspot: OpenCV disabled (package `OpenCV` not found)")
  endif()
endif()

# Vulkan: libvulkan ships with the NDK (API 24+); on a host it needs the Vulkan SDK/loader.
if(NOT LIGHTSPOT_WITH_VULKAN STREQUAL "OFF")
  if(ANDROID)
    find_library(LIGHTSPOT_VULKAN_LIB vulkan)
    if(LIGHTSPOT_VULKAN_LIB)
      target_link_libraries(lightspot_engine PRIVATE ${LIGHTSPOT_VULKAN_LIB})
      target_compile_definitions(lightspot_engine PRIVATE LIGHTSPOT_HAVE_VULKAN)
      set(LIGHTSPOT_VULKAN_FOUND TRUE)
    endif()
  else()
    if(LIGHTSPOT_WITH_VULKAN STREQUAL "ON")
      find_package(Vulkan REQUIRED)
    else()
      find_package(Vulkan QUIET)
    endif()
    if(Vulkan_FOUND)
      target_link_libraries(lightspot_engine PRIVATE Vulkan::Vulkan)
      target_compile_definitions(lightspot_engine PRIVATE LIGHTSPOT_HAVE_VULKAN)
      set(LIGHTSPOT_VULKAN_FOUND TRUE)
    endif()
  endif()
  if(LIGHTSPOT_VULKAN_FOUND)
    message(STATUS "lightspot: Vulkan enabled")
  elseif(LIGHTSPOT_WITH_VULKAN STREQUAL "ON")
    message(FATAL_ERROR "LIGHTSPOT_WITH_VULKAN=ON but Vulkan was not found")
  else()
    message(STATUS "lightspot: Vulkan disabled (not found)")
  endif()
endif()

if(LIGHTSPOT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# JNI library for the Android module (not built on a desktop host).
if(ANDROID)
  add_library(${CMAKE_PROJECT_NAME} SHARED engine.cpp)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE lightspot_engine android log jnigraphics)
endif()
