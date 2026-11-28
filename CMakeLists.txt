cmake_minimum_required(VERSION 3.16)
project(openvoodoo LANGUAGES CXX VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_library(ov_core STATIC
  src/types.cpp
  src/surface.cpp
  src/rasterizer.cpp
  src/backend.cpp
  src/backend_software.cpp
  src/backend_vulkan.cpp
  src/input_backend.cpp
  src/config.cpp
  src/api.cpp
  src/ddraw.cpp
  src/d3d.cpp
  src/d3d10.cpp
  src/d3d11.cpp
  src/d3d12.cpp
  src/glide.cpp
)
target_include_directories(ov_core PUBLIC include)
target_link_libraries(ov_core PUBLIC ${CMAKE_DL_LIBS})
target_compile_options(ov_core PRIVATE -Wall -Wextra -Wpedantic)

add_library(openvoodoo SHARED src/ddraw.cpp src/api.cpp src/d3d.cpp src/d3d10.cpp src/d3d11.cpp src/d3d12.cpp src/glide.cpp)
target_link_libraries(openvoodoo PRIVATE ov_core)
target_include_directories(openvoodoo PUBLIC include)

enable_testing()
add_executable(ov_tests tests/test_core.cpp)
target_link_libraries(ov_tests PRIVATE ov_core)
target_compile_options(ov_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME core COMMAND ov_tests)

add_executable(ov_backend_tests tests/test_backend.cpp)
target_link_libraries(ov_backend_tests PRIVATE ov_core)
target_compile_options(ov_backend_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME backend COMMAND ov_backend_tests)

add_executable(ov_input_tests tests/test_input_backend.cpp)
target_link_libraries(ov_input_tests PRIVATE ov_core)
target_compile_options(ov_input_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME input COMMAND ov_input_tests)

add_executable(ov_d3d12_tests tests/test_d3d12.cpp)
target_link_libraries(ov_d3d12_tests PRIVATE openvoodoo ov_core)
target_compile_options(ov_d3d12_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME d3d12 COMMAND ov_d3d12_tests)

add_executable(ov_glide_tests tests/test_glide.cpp)
target_link_libraries(ov_glide_tests PRIVATE openvoodoo ov_core)
target_compile_options(ov_glide_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME glide COMMAND ov_glide_tests)
