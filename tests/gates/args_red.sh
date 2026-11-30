#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate_expect_exit args-refused 2 'check: takes no arguments' scripts/check.sh bogus
echo "PROOF-OK args"
