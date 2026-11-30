#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate=scripts/toolchain-gate.cmake
gate_expect_green toolchain-control cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_patch_replace CMakePresets.json '"clang++-21"' '"g++"'
gate_expect_red toolchain-static TOOLCHAIN-REFUSED cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_restore_now
probe="$gate_root/build/$PV_BUILD_ID/gcc-probe"
rm -rf "$probe"
gate_expect_green toolchain-probe-configure cmake -S . -B "$probe" -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
gate_expect_red toolchain-leg TOOLCHAIN-REFUSED cmake -DPV_ROOT="$gate_root" -DPV_BUILD_DIR="$probe" -DPV_LEG=release -P "$gate"
rm -rf "$probe"
gate_expect_green toolchain-restored cmake -DPV_ROOT="$gate_root" -P "$gate"
echo "PROOF-OK toolchain"
