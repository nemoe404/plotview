#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
clippy=(cargo clippy --manifest-path core/Cargo.toml --all-targets -- -D warnings)
gate_expect_green clippy-control "${clippy[@]}"
gate_patch_append core/src/parser.rs 'pub fn zz_seed(v: &Vec<u8>) -> usize { v.len() }'
gate_expect_red clippy-seed 'could not compile' "${clippy[@]}"
gate_restore_now
gate_expect_green clippy-restored "${clippy[@]}"
echo "PROOF-OK clippy"
