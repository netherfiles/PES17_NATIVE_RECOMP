option(PES17_BATMAN_COMPAT "Build experimental Batman compatibility host library" OFF)

if(PES17_BATMAN_COMPAT)
  file(GLOB PES17_BATMAN_HOST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/compat/batman/host/*.c")
  list(FILTER PES17_BATMAN_HOST_SOURCES EXCLUDE REGEX ".*/(d3d9_dxvk|hlsl_vkd3d|openal|pe|pe_builtin|pe_images)\\.c$")
  add_library(pes17_batman_compat STATIC ${PES17_BATMAN_HOST_SOURCES})
  target_include_directories(pes17_batman_compat PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/compat/batman
    ${CMAKE_CURRENT_SOURCE_DIR}/compat/batman/runtime
    ${CMAKE_CURRENT_SOURCE_DIR}/compat/batman/host)
endif()

cmake_minimum_required(VERSION 3.22)
project(pes17_native_recomp VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CAPSTONE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CAPSTONE_BUILD_CSTOOL OFF CACHE BOOL "" FORCE)
set(CAPSTONE_BUILD_CSTEST OFF CACHE BOOL "" FORCE)
set(CAPSTONE_INSTALL OFF CACHE BOOL "" FORCE)
set(CAPSTONE_ARCHITECTURE_DEFAULT OFF CACHE BOOL "" FORCE)
set(CAPSTONE_X86_SUPPORT ON CACHE BOOL "" FORCE)
FetchContent_Declare(capstone URL https://github.com/capstone-engine/capstone/archive/refs/tags/5.0.3.tar.gz)
FetchContent_MakeAvailable(capstone)
set(PES17_RUNTIME_SOURCES
 runtime/pe/pe_image.cpp runtime/pe/pe_loader.cpp runtime/pe/entry_point.cpp runtime/x86/decoder.cpp
 runtime/analysis/basic_block_builder.cpp runtime/analysis/function_analyzer.cpp
 runtime/analysis/function_normalizer.cpp runtime/analysis/call_graph_analyzer.cpp
 runtime/ir/ir.cpp runtime/ir/operand.cpp runtime/ir/x86_lifter.cpp runtime/ir/verifier.cpp
 runtime/codegen/cpp_generator.cpp runtime/codegen/batch_recompiler.cpp
 runtime/execution/machine_state.cpp runtime/execution/function_registry.cpp
 runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp runtime/win32/crt_stubs.cpp runtime/win32/win32_bridge.cpp runtime/win32/d3dx9_batman.cpp runtime/win32/win32_init_batch.cpp runtime/win32/win32_essentials.cpp runtime/win32/win32_crt_variadic.cpp runtime/win32/win32_com.cpp runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/dinput8_guest.cpp runtime/bat/bat_initializer.cpp)
if(NOT DEFINED PES17_BUILD_COMMIT)
 set(PES17_BUILD_COMMIT "local")
endif()
if(NOT DEFINED PES17_BUILD_RUN_ID)
 set(PES17_BUILD_RUN_ID "local")
endif()
if(ANDROID)
 add_library(pes17 SHARED jni_bridge.cpp runtime/android/native_analyzer.cpp runtime/android/runtime_bridge.cpp runtime/android/gles_backend.cpp generated/functions/pes17_fn_033743bc.cpp ${PES17_RUNTIME_SOURCES})
 # Generated sources include "runtime/..." paths, so the project root must be an include dir.
 target_include_directories(pes17 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/runtime ${CMAKE_CURRENT_SOURCE_DIR}/runtime/win32)
 target_compile_definitions(pes17 PRIVATE
  PES17_BUILD_COMMIT="${PES17_BUILD_COMMIT}"
  PES17_BUILD_RUN_ID="${PES17_BUILD_RUN_ID}")
 target_compile_options(pes17 PRIVATE -Wall -Wextra -Wpedantic)
 target_link_options(pes17 PRIVATE "-Wl,-z,max-page-size=16384")
 target_link_libraries(pes17 PRIVATE capstone log android EGL GLESv3)
else()
 add_executable(pes17_host runtime/main.cpp runtime/core/build_info.cpp ${PES17_RUNTIME_SOURCES}
  runtime/execution/machine_state_test.cpp
  runtime/execution/executor.cpp runtime/execution/function_executor.cpp
  runtime/execution/function_executor_test.cpp runtime/execution/executor_test.cpp)
 target_include_directories(pes17_host PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_host PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_host PRIVATE capstone)

 add_executable(pes17_pe_loader_test
  runtime/pe/pe_image.cpp runtime/pe/pe_loader.cpp runtime/pe/entry_point.cpp runtime/pe/pe_loader_test.cpp
  runtime/execution/machine_state.cpp runtime/execution/function_registry.cpp
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp runtime/win32/crt_stubs.cpp runtime/win32/win32_bridge.cpp runtime/win32/d3dx9_batman.cpp runtime/win32/win32_init_batch.cpp runtime/win32/win32_essentials.cpp runtime/win32/win32_crt_variadic.cpp runtime/win32/win32_com.cpp runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/dinput8_guest.cpp)
 target_include_directories(pes17_pe_loader_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_pe_loader_test PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_pe_loader_test PRIVATE capstone pthread dl)

 add_executable(pes17_win32_find_test
  tests/win32/test_find_virtual.cpp
  runtime/win32/win32_file_stubs.cpp runtime/win32/win32_stubs.cpp runtime/win32/win32_com.cpp)
 target_include_directories(pes17_win32_find_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_win32_find_test PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_win32_find_test PRIVATE pthread dl)

 # Ponte COM guest -> host (vtable, AddRef/Release, heap guest, thunk de slot)
 add_executable(pes17_com_bridge_test
  tests/win32/test_com_bridge.cpp
  runtime/win32/win32_com.cpp runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp)
 target_include_directories(pes17_com_bridge_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_com_bridge_test PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_com_bridge_test PRIVATE pthread dl)

 # Direct3D 9: IDirect3D9, CreateDevice, swapchain, backbuffer e apresentacao
 add_executable(pes17_d3d9_shader_test
  tests/win32/test_d3d9_shader.cpp runtime/win32/d3d9_shader.cpp)
target_include_directories(pes17_d3d9_shader_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
target_compile_options(pes17_d3d9_shader_test PRIVATE -Wall -Wextra -Wpedantic)

add_executable(pes17_d3d9_guest_test
  tests/win32/test_d3d9_guest.cpp
  runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/win32_com.cpp
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp)
 target_include_directories(pes17_d3d9_guest_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_d3d9_guest_test PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_d3d9_guest_test PRIVATE pthread dl)

 # Direct3D 9: caminho de desenho (FVF, buffers, texturas, DrawPrimitive)
 add_executable(pes17_d3d9_draw_test
  tests/win32/test_d3d9_draw.cpp
  runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/win32_com.cpp
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp)
 target_include_directories(pes17_d3d9_draw_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_d3d9_draw_test PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_d3d9_draw_test PRIVATE pthread dl)

 # DirectInput 8: DirectInput8Create, registro de dispositivos e EnumDevices
 add_executable(pes17_dinput8_guest_test
  tests/win32/test_dinput8_guest.cpp
  runtime/win32/dinput8_guest.cpp runtime/win32/win32_com.cpp
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp)
 target_include_directories(pes17_dinput8_guest_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} runtime runtime/win32)
 target_compile_options(pes17_dinput8_guest_test PRIVATE -Wall -Wextra -Wpedantic)
 target_link_libraries(pes17_dinput8_guest_test PRIVATE pthread dl)
endif()
