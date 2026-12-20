cmake_minimum_required(VERSION 3.16)
project(openvoodoo LANGUAGES CXX VERSION 0.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(WIN32)
  add_compile_definitions(NOMINMAX=1)
endif()
if(MSVC)
  # ICF would merge distinct COM stubs that share a body, breaking vtable identity checks.
  add_link_options(/OPT:NOICF)
endif()

set(OV_WARNING_FLAGS
  $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-Wall>
  $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-Wextra>
  $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-Wpedantic>
  $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/W3>)
set(OV_ASSERT_FLAGS
  $<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-UNDEBUG>
  $<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/UNDEBUG>)

option(OV_ENABLE_VULKAN "Build the optional native Vulkan discovery runtime" OFF)
if(OV_ENABLE_VULKAN)
  # Vulkan-Headers is a header-only Khronos package. No SDK loader import
  # library is linked; the runtime loads the process-matched loader dynamically.
  find_package(VulkanHeaders 1.3.290 EXACT REQUIRED CONFIG)
  set(OV_VULKAN_PROVIDER_SOURCE src/vulkan_runtime_native.cpp)
else()
  set(OV_VULKAN_PROVIDER_SOURCE src/vulkan_runtime_disabled.cpp)
endif()

add_library(ov_core STATIC
  src/vulkan_runtime.cpp
  ${OV_VULKAN_PROVIDER_SOURCE}
  src/types.cpp
  src/surface.cpp
  src/rasterizer.cpp
  src/backend.cpp
  src/backend_software.cpp
  src/dxvk.cpp
  src/input_backend.cpp
  src/config.cpp
  src/api.cpp
  src/ddraw.cpp
  src/d3d.cpp
  src/d3d10.cpp
  src/d3d11.cpp
  src/d3d12.cpp
  src/glide.cpp
  panel/src/panel_core.cpp
)
target_include_directories(ov_core PUBLIC include panel/include)
target_compile_definitions(ov_core PUBLIC OV_ENABLE_VULKAN=$<BOOL:${OV_ENABLE_VULKAN}>)
if(OV_ENABLE_VULKAN)
  target_link_libraries(ov_core PRIVATE Vulkan::Headers)
endif()
target_link_libraries(ov_core PUBLIC ${CMAKE_DL_LIBS})
if(WIN32)
  target_link_libraries(ov_core PUBLIC user32 gdi32)
endif()
target_compile_options(ov_core PRIVATE ${OV_WARNING_FLAGS})

add_library(openvoodoo SHARED src/ddraw.cpp src/api.cpp src/d3d.cpp src/d3d10.cpp src/d3d11.cpp src/d3d12.cpp src/glide.cpp)
target_link_libraries(openvoodoo PRIVATE ov_core)
target_include_directories(openvoodoo PUBLIC include)
target_compile_definitions(openvoodoo PRIVATE OV_BUILDING_SHARED=1)

if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  if(MSVC)
    # Export Win32 stdcall functions under the undecorated names imported by
    # legacy games. The .def file maps those names to decorated linker symbols.
    target_sources(openvoodoo PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/openvoodoo-x86.def")
  elseif(MINGW)
    # MinGW otherwise exports stdcall names with @N suffixes.
    target_link_options(openvoodoo PRIVATE -Wl,--kill-at)
  endif()
endif()

enable_testing()
add_executable(ov_tests tests/test_core.cpp)
target_link_libraries(ov_tests PRIVATE ov_core)
add_dependencies(ov_tests openvoodoo)
target_compile_options(ov_tests PRIVATE ${OV_WARNING_FLAGS})
add_test(NAME core COMMAND ov_tests)

add_executable(ov_backend_tests tests/test_backend.cpp)
target_link_libraries(ov_backend_tests PRIVATE ov_core)
add_dependencies(ov_backend_tests openvoodoo)
target_compile_options(ov_backend_tests PRIVATE ${OV_WARNING_FLAGS})
add_test(NAME backend COMMAND ov_backend_tests)

add_executable(ov_vulkan_runtime_tests tests/test_vulkan_runtime.cpp)
target_include_directories(ov_vulkan_runtime_tests PRIVATE src)
target_link_libraries(ov_vulkan_runtime_tests PRIVATE ov_core)
target_compile_options(ov_vulkan_runtime_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME vulkan_runtime COMMAND ov_vulkan_runtime_tests)

add_executable(ov_input_tests tests/test_input_backend.cpp)
target_link_libraries(ov_input_tests PRIVATE ov_core)
add_dependencies(ov_input_tests openvoodoo)
target_compile_options(ov_input_tests PRIVATE ${OV_WARNING_FLAGS})
add_test(NAME input COMMAND ov_input_tests)

target_sources(ov_core PRIVATE src/input_opengl.cpp)
add_executable(ov_opengl_input_tests tests/test_input_opengl.cpp)
target_link_libraries(ov_opengl_input_tests PRIVATE ov_core)
target_compile_options(ov_opengl_input_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME opengl_input COMMAND ov_opengl_input_tests)

add_executable(ov_d3d12_tests tests/test_d3d12.cpp)
target_link_libraries(ov_d3d12_tests PRIVATE ov_core)
add_dependencies(ov_d3d12_tests openvoodoo)
target_compile_options(ov_d3d12_tests PRIVATE ${OV_WARNING_FLAGS})
add_test(NAME d3d12 COMMAND ov_d3d12_tests)

# Shim tests perform required setup inside assert(), so Release must keep asserts.
add_executable(ov_d3d10_tests tests/test_d3d10.cpp)
target_link_libraries(ov_d3d10_tests PRIVATE ov_core)
add_dependencies(ov_d3d10_tests openvoodoo)
target_compile_options(ov_d3d10_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME d3d10 COMMAND ov_d3d10_tests)

add_executable(ov_d3d11_tests tests/test_d3d11.cpp)
target_link_libraries(ov_d3d11_tests PRIVATE ov_core)
add_dependencies(ov_d3d11_tests openvoodoo)
target_compile_options(ov_d3d11_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME d3d11 COMMAND ov_d3d11_tests)

add_executable(ov_d3d7_tests tests/test_d3d7.cpp)
target_link_libraries(ov_d3d7_tests PRIVATE ov_core)
add_dependencies(ov_d3d7_tests openvoodoo)
target_compile_options(ov_d3d7_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME d3d7 COMMAND ov_d3d7_tests)

add_executable(ov_d3d8_tests tests/test_d3d8.cpp)
target_link_libraries(ov_d3d8_tests PRIVATE ov_core)
add_dependencies(ov_d3d8_tests openvoodoo)
target_compile_options(ov_d3d8_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME d3d8 COMMAND ov_d3d8_tests)

add_executable(ov_d3d9_tests tests/test_d3d9.cpp)
target_link_libraries(ov_d3d9_tests PRIVATE ov_core)
add_dependencies(ov_d3d9_tests openvoodoo)
target_compile_options(ov_d3d9_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME d3d9 COMMAND ov_d3d9_tests)

add_executable(ov_ddraw_tests tests/test_ddraw.cpp)
target_link_libraries(ov_ddraw_tests PRIVATE ov_core)
add_dependencies(ov_ddraw_tests openvoodoo)
target_compile_options(ov_ddraw_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME ddraw COMMAND ov_ddraw_tests)

add_executable(ov_glide_tests tests/test_glide.cpp)
target_link_libraries(ov_glide_tests PRIVATE ov_core)
add_dependencies(ov_glide_tests openvoodoo)
target_compile_options(ov_glide_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME glide COMMAND ov_glide_tests)

add_executable(ov_app_corpus_tests tests/test_app_corpus.cpp)
target_link_libraries(ov_app_corpus_tests PRIVATE ov_core)
add_dependencies(ov_app_corpus_tests openvoodoo)
target_compile_options(ov_app_corpus_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME app_corpus COMMAND ov_app_corpus_tests)

add_executable(ov_panel_tests panel/tests/test_panel_core.cpp)
target_link_libraries(ov_panel_tests PRIVATE ov_core)
target_compile_definitions(ov_panel_tests PRIVATE PANEL_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(ov_panel_tests PRIVATE ${OV_WARNING_FLAGS} ${OV_ASSERT_FLAGS})
add_test(NAME panel COMMAND ov_panel_tests)

if(WIN32)
  add_executable(ov_control_panel WIN32 panel/src/panel_win32.cpp)
  target_link_libraries(ov_control_panel PRIVATE ov_core comctl32)
  target_compile_options(ov_control_panel PRIVATE ${OV_WARNING_FLAGS})

  # Legacy games load graphics APIs by their Windows DLL names. Stage copies of
  # the shared shim under those names so users can deploy them beside a game EXE.
  # These are identical builds of the same module, not separate API implementations.
  set(OV_PROXY_DLL_NAMES
    ddraw
    d3d8
    d3d9
    d3d10
    d3d11
    d3d12
    glide2x
    glide3x
  )
  set(OV_PROXY_DLL_FILES)
  foreach(OV_PROXY_DLL_NAME IN LISTS OV_PROXY_DLL_NAMES)
    add_custom_command(TARGET openvoodoo POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
              "$<TARGET_FILE:openvoodoo>"
              "$<TARGET_FILE_DIR:openvoodoo>/${OV_PROXY_DLL_NAME}.dll"
      COMMENT "Staging ${OV_PROXY_DLL_NAME}.dll game-local proxy"
      VERBATIM
    )
    list(APPEND OV_PROXY_DLL_FILES
      "$<TARGET_FILE_DIR:openvoodoo>/${OV_PROXY_DLL_NAME}.dll"
    )
  endforeach()

  # Install the main module, control panel, and the staged game-local aliases.
  install(TARGETS openvoodoo ov_control_panel RUNTIME DESTINATION .)
  install(FILES ${OV_PROXY_DLL_FILES} DESTINATION .)
endif()
