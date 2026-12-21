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
  test_tiled.cpp
  test_raw.cpp
  test_graph.cpp
  test_image_io.cpp
  test_api.cpp
)
target_link_libraries(lightspot_tests PRIVATE lightspot_engine)
if(NOT MSVC)
  target_compile_options(lightspot_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME engine COMMAND lightspot_tests)
