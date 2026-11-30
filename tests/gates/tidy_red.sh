#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate_prepare_database
gate_expect_green tidy-control scripts/tidy.sh app/core/core_version.cpp
# An unbraced if is reported by the braces check, which the policy leaves enabled.
gate_patch_append app/core/core_version.cpp 'int zz_seed(int x) {
    if (x != 0)
        return 1;
    return 0;
}'
gate_expect_red tidy-seed 'tidy: findings' scripts/tidy.sh app/core/core_version.cpp
gate_restore_now
gate_expect_green tidy-restored scripts/tidy.sh app/core/core_version.cpp
echo "PROOF-OK tidy"
