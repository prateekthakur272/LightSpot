add_executable(lightspot_tests
  test_main.cpp
  test_base.cpp
  test_image_color.cpp
  test_geometry.cpp
  test_filters.cpp
  test_detail.cpp
  test_masking.cpp
  test_preset.cpp
  test_creative.cpp
  test_assets.cpp
  test_exif.cpp
  test_icc.cpp
  test_analysis.cpp
  test_lowpass.cpp
  test_lightroom.cpp
  test_camera_looks.cpp
  test_concurrency.cpp
  test_fuzz.cpp
  test_golden.cpp
  test_tiled.cpp
  test_raw.cpp
  test_graph.cpp
  test_image_io.cpp
  test_advanced.cpp
  test_api.cpp
)
target_link_libraries(lightspot_tests PRIVATE lightspot_engine)
if(NOT MSVC)
  target_compile_options(lightspot_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME engine COMMAND lightspot_tests)

# Not part of the unit tests: runs the engine over real photos (see real_image_check.cpp).
add_executable(lightspot_real_check real_image_check.cpp)
target_link_libraries(lightspot_real_check PRIVATE lightspot_engine)
if(TARGET lightspot_libraw)   # compare with LibRaw's own pipeline
  target_include_directories(lightspot_real_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/LibRaw)
  target_link_libraries(lightspot_real_check PRIVATE lightspot_libraw)
  target_compile_definitions(lightspot_real_check PRIVATE LIGHTSPOT_HAVE_LIBRAW)
endif()
