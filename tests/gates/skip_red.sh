#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
source scripts/lib/skips.sh
gate_insert tests/gates/seeds/skip_seed.cpp.seed tests/zz_seed_skip_test.cpp
gate_expect_red skip-seed 'a skip is never a pass' scripts/check.sh
# The leg's ctest log must show the skipped test itself, so a real skip is told apart from an
# unreadable log.
status=0
pv_has_skip_marker "build/$PV_BUILD_ID/logs/asan-ubsan.ctest.log" zz_seed_skip_test || status=$?
if ((status != 0)); then
    echo "RED-FAIL skip-marker (status $status)"
    exit 1
fi
gate_restore_now
gate_expect_green skip-restored-configure cmake --preset asan-ubsan
gate_expect_green skip-restored-build cmake --build --preset asan-ubsan
gate_expect_green skip-restored-ctest ctest --preset asan-ubsan
echo "PROOF-OK skip"
