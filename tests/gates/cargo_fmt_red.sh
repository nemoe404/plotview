#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate_expect_green cargo-fmt-control cargo fmt --manifest-path core/Cargo.toml --check
gate_patch_append core/src/parser.rs 'pub fn zz_seed( ) -> u32 { 1 }'
gate_expect_red cargo-fmt-seed 'Diff in' cargo fmt --manifest-path core/Cargo.toml --check
gate_restore_now
gate_expect_green cargo-fmt-restored cargo fmt --manifest-path core/Cargo.toml --check
echo "PROOF-OK cargo-fmt"
