#!/usr/bin/env bash
# Compila e executa os testes de host (x86-64 Linux) do runtime PES17.
# Usado localmente e pelo workflow "Build Native Recompiler APK" antes do APK:
# o APK so e gerado se estes testes passarem.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${OUT:-${ROOT}/build/host-tests}
CXX=${CXX:-g++}
mkdir -p "${OUT}"

FLAGS=(-std=c++20 -O2 -g -Wall -Wextra -Wno-macro-redefined
       -I"${ROOT}" -I"${ROOT}/runtime" -I"${ROOT}/runtime/win32")

FAILED=0
PASSED=0

build_only() {
  local name=$1
  shift
  echo "=== ${name} (build)"
  if ! "${CXX}" "${FLAGS[@]}" -o "${OUT}/${name}" "$@" -lpthread -ldl; then
    echo "RESULT: BUILD FAILED (${name})"
    FAILED=1
  fi
}

run_test() {
  local name=$1
  shift
  echo "=== ${name}"
  if ! "${CXX}" "${FLAGS[@]}" -o "${OUT}/${name}" "$@" -lpthread -ldl; then
    echo "RESULT: BUILD FAILED (${name})"
    FAILED=1
    return
  fi
  if "${OUT}/${name}"; then
    echo "RESULT: PASS (${name})"
    PASSED=$((PASSED + 1))
  else
    echo "RESULT: FAIL (${name})"
    FAILED=1
  fi
}

run_test pes17_bat_test \
  tests/bat/test_bat_initializer.cpp runtime/bat/bat_initializer.cpp

run_test pes17_d3dx_test \
  tests/win32/test_d3dx9_batman.cpp runtime/win32/d3dx9_batman.cpp \
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp runtime/win32/win32_com.cpp

run_test pes17_win32_find_test \
  tests/win32/test_find_virtual.cpp runtime/win32/win32_file_stubs.cpp runtime/win32/win32_stubs.cpp runtime/win32/win32_com.cpp

run_test pes17_com_bridge_test \
  tests/win32/test_com_bridge.cpp runtime/win32/win32_com.cpp \
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp

run_test pes17_d3d9_shader_test \
  tests/win32/test_d3d9_shader.cpp runtime/win32/d3d9_shader.cpp

run_test pes17_d3d9_guest_test \
  tests/win32/test_d3d9_guest.cpp runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/win32_com.cpp \
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp

run_test pes17_d3d9_draw_test \
  tests/win32/test_d3d9_draw.cpp runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/win32_com.cpp \
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp

run_test pes17_import_essentials_test \
  tests/win32/test_import_essentials.cpp runtime/execution/machine_state.cpp \
  runtime/execution/function_registry.cpp runtime/win32/win32_stubs.cpp \
  runtime/win32/win32_file_stubs.cpp runtime/win32/crt_stubs.cpp \
  runtime/win32/win32_essentials.cpp runtime/win32/win32_crt_variadic.cpp \
  runtime/win32/win32_bridge.cpp runtime/win32/win32_com.cpp runtime/win32/win32_init_batch.cpp

run_test pes17_dinput8_guest_test \
  tests/win32/test_dinput8_guest.cpp runtime/win32/dinput8_guest.cpp runtime/win32/win32_com.cpp \
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp

# PE loader: precisa de um executavel PE32 real; sem ele o teste e declarado SKIP.
PE_EXE=${PES17_TEST_PE:-${ROOT}/../.tmp/exe/pes2013.exe}
build_only pes17_pe_loader_test \
  runtime/pe/pe_image.cpp runtime/pe/pe_loader.cpp runtime/pe/entry_point.cpp runtime/pe/pe_loader_test.cpp \
  runtime/execution/machine_state.cpp runtime/execution/function_registry.cpp \
  runtime/win32/win32_stubs.cpp runtime/win32/win32_file_stubs.cpp runtime/win32/crt_stubs.cpp \
  runtime/win32/win32_essentials.cpp runtime/win32/win32_crt_variadic.cpp \
  runtime/win32/win32_bridge.cpp runtime/win32/d3dx9_batman.cpp runtime/win32/win32_init_batch.cpp \
  runtime/win32/win32_com.cpp runtime/win32/d3d9_guest.cpp runtime/win32/d3d9_shader.cpp runtime/win32/dinput8_guest.cpp
if [ -f "${PE_EXE}" ]; then
  echo "PE de teste: ${PE_EXE}"
  if ! "${OUT}/pes17_pe_loader_test" "${PE_EXE}"; then
    echo "RESULT: FAIL (pes17_pe_loader_test com PE real)"
    FAILED=1
  fi
else
  echo "SKIP: pes17_pe_loader_test (sem PE real; defina PES17_TEST_PE)"
fi

echo
echo "host tests: ${PASSED} suites OK${FAILED:+}"
if [ "${FAILED}" -ne 0 ]; then
  echo "HOST TESTS FAILED"
  exit 1
fi
echo "HOST TESTS PASSED"
