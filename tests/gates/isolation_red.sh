#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate=scripts/core-isolation-gate.cmake
gate_expect_green isolation-control cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_write app/core/zz_seed_isolation.hpp '#include <QWidget>'
gate_expect_red isolation-widget-include ISOLATION-REFUSED cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_restore_now
gate_patch_append core/src/parser.rs 'fn zz_seed() { unsafe { } }'
gate_expect_red isolation-unsafe-outside-ffi ISOLATION-REFUSED cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_restore_now
empty_root=$(mktemp -d)
gate_expect_exit isolation-empty-scan 2 ISOLATION-REFUSED cmake -DPV_ROOT="$empty_root" -P "$gate"
rmdir "$empty_root"
gate_expect_green isolation-restored cmake -DPV_ROOT="$gate_root" -P "$gate"
echo "PROOF-OK isolation"
