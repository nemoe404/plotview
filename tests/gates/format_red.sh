#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate_expect_green format-control scripts/format.sh
gate_patch_append app/core/core_version.cpp 'int   zz_seed  ( int x ){return x;}'
gate_expect_red format-seed 'format: not clang-formatted:' scripts/format.sh
gate_restore_now
gate_expect_green format-restored scripts/format.sh
echo "PROOF-OK format"
