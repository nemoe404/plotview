#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate_prepare_database
gate_expect_green cppcheck-control scripts/cppcheck.sh
gate_patch_append app/core/core_version.cpp 'int zz_seed() {
    int values[2] = {0, 1};
    return values[2];
}'
gate_expect_red cppcheck-seed arrayIndexOutOfBounds scripts/cppcheck.sh
gate_restore_now
gate_expect_green cppcheck-restored scripts/cppcheck.sh
echo "PROOF-OK cppcheck"
