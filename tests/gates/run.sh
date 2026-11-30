#!/usr/bin/env bash
# Seeded-defect proof entry point: runs every proof script in order, one at a time (they share files),
# and prints GATES-PROVEN only when all of them ran and held. check.sh does not call this.
set -euo pipefail

if (($# != 0)); then
    echo "run: takes no arguments" >&2
    exit 2
fi

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
proofs=(isolation threads portability toolchain format cargo_fmt clippy cppcheck tidy skip args)
expected=${#proofs[@]}

ran=0
for proof in "${proofs[@]}"; do
    script="$here/${proof}_red.sh"
    if [[ ! -x $script ]]; then
        echo "GATES-FAILED missing proof script: $script" >&2
        exit 1
    fi
    status=0
    "$script" || status=$?
    if ((status != 0)); then
        echo "GATES-FAILED proof $proof exited $status" >&2
        exit 1
    fi
    ran=$((ran + 1))
done

if ((ran != expected)); then
    echo "GATES-FAILED not-run=$((expected - ran))" >&2
    exit 1
fi
printf 'GATES-PROVEN scripts=%s not-run=0\n' "$ran"
