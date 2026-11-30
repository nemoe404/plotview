#!/usr/bin/env bash
# Harness for the seeded-defect proofs. A proof applies one deliberate defect, runs the gate's own
# command, requires a non-zero exit plus the gate's own token in the output, and restores the tree.
# Sourced by every proof script. Nothing here stages or commits anything.
set -euo pipefail

gate_root=$(git rev-parse --show-toplevel)
cd "$gate_root"

# A private build id keeps the proofs away from any build directory a developer uses.
export PV_BUILD_ID=gate-seed
gate_logs="$gate_root/build/$PV_BUILD_ID/proof-logs"
mkdir -p "$gate_logs"

gate_backup=""
declare -A gate_hash=()
gate_created=()

# Refuses to start on leftovers from an earlier seed, and arms the restore on every way out.
gate_begin() {
    local leftovers
    leftovers=$(find app tests core -name 'zz_seed_*' -not -path '*/target/*' 2>/dev/null || true)
    if [[ -n $leftovers || -e CMakeUserPresets.json ]]; then
        echo "gate: leftovers from an earlier seed: $leftovers" >&2
        exit 2
    fi
    gate_backup=$(mktemp -d)
    trap gate_restore_now EXIT
    trap 'gate_restore_now; exit 130' INT TERM
}

# Remembers the original content of a file before the first change to it.
gate_track() {
    local file=$1
    if [[ -n ${gate_hash[$file]+x} ]]; then
        return 0
    fi
    mkdir -p "$gate_backup/$(dirname "$file")"
    cp "$file" "$gate_backup/$file"
    gate_hash[$file]=$(sha256sum "$file" | cut -d' ' -f1)
}

# Replaces text that must occur exactly once; anything else is a broken seed, not a proof.
gate_patch_replace() {
    local file=$1 old=$2 new=$3
    gate_track "$file"
    python3 - "$file" "$old" "$new" <<'PY'
import sys
path, old, new = sys.argv[1:4]
text = open(path, encoding="utf-8").read()
if text.count(old) != 1:
    print(f"gate: expected exactly one occurrence of {old!r} in {path}, found {text.count(old)}", file=sys.stderr)
    sys.exit(2)
open(path, "w", encoding="utf-8").write(text.replace(old, new))
PY
}

gate_patch_append() {
    gate_track "$1"
    printf '%s\n' "$2" >>"$1"
}

gate_write() {
    local file=$1
    if [[ -e $file ]]; then
        gate_track "$file"
    else
        gate_created+=("$file")
    fi
    mkdir -p "$(dirname "$file")"
    printf '%s\n' "$2" >"$file"
}

gate_insert() {
    gate_created+=("$2")
    cp "$1" "$2"
}

# Puts every touched file back and removes every created one. Copies get a fresh modification time on
# purpose: an older time could make a build tool reuse an artifact built from the seeded text.
gate_restore_now() {
    local file now status=0
    for file in "${!gate_hash[@]}"; do
        cp "$gate_backup/$file" "$file"
        now=$(sha256sum "$file" | cut -d' ' -f1)
        if [[ $now != "${gate_hash[$file]}" ]]; then
            echo "RESTORE-FAIL $file"
            status=1
        fi
    done
    for file in "${gate_created[@]}"; do
        rm -f "$file"
    done
    gate_hash=()
    gate_created=()
    return "$status"
}

# Runs a command into a log; prints the exit status through the variable named by the third argument.
gate_run() {
    local label=$1 out=$2
    shift 2
    local gate_run_rc=0
    "$@" >"$gate_logs/$label.log" 2>&1 || gate_run_rc=$?
    printf -v "$out" '%s' "$gate_run_rc"
}

gate_has_token() {
    local label=$1 token=$2 status=0
    grep -F -- "$token" "$gate_logs/$label.log" >/dev/null || status=$?
    return "$status"
}

# The gate must fail (not exit 0, not 127) and print its own token.
gate_expect_red() {
    local label=$1 token=$2
    shift 2
    local status=0
    gate_run "$label" status "$@"
    if ((status == 0 || status == 127)); then
        echo "RED-FAIL $label (exit $status)"
        exit 1
    fi
    if ! gate_has_token "$label" "$token"; then
        echo "RED-FAIL $label (token '$token' missing)"
        exit 1
    fi
    echo "RED-OK $label"
}

# Like gate_expect_red, but the exit status must be exactly the given one.
gate_expect_exit() {
    local label=$1 want=$2 token=$3
    shift 3
    local status=0
    gate_run "$label" status "$@"
    if ((status != want)); then
        echo "RED-FAIL $label (exit $status, expected $want)"
        exit 1
    fi
    if ! gate_has_token "$label" "$token"; then
        echo "RED-FAIL $label (token '$token' missing)"
        exit 1
    fi
    echo "RED-OK $label"
}

gate_expect_green() {
    local label=$1
    shift
    local status=0
    gate_run "$label" status "$@"
    if ((status != 0)); then
        echo "GREEN-FAIL $label (exit $status)"
        exit 1
    fi
}

# The analysers read the compile database of the private build id; make sure it exists.
gate_prepare_database() {
    local db="build/$PV_BUILD_ID/asan-ubsan/compile_commands.json" status=0
    if [[ -f $db ]]; then
        return 0
    fi
    gate_run prepare-database status bash -c 'cmake --preset asan-ubsan && cmake --build --preset asan-ubsan'
    if ((status != 0)); then
        echo "GREEN-FAIL prepare-database (exit $status)"
        exit 1
    fi
}
