#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate=scripts/cmake-portability-gate.cmake
gate_expect_green portability-control cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_patch_append CMakeLists.txt 'set(CMAKE_CXX_COMPILER clang++)'
gate_expect_red portability-compiler-pin PORTABILITY-REFUSED cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_restore_now
gate_patch_append CMakeLists.txt 'add_compile_options(-march=native)'
gate_expect_red portability-host-tuning PORTABILITY-REFUSED cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_restore_now
gate_expect_green portability-restored cmake -DPV_ROOT="$gate_root" -P "$gate"
echo "PROOF-OK portability"
