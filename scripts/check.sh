#!/usr/bin/env bash
# The gate entry point. Stages in order: format, toolchain (presets), portability, structural text
# gates, Rust checks, then one leg per preset (configure, toolchain, build, ctest, skip count), then
# cppcheck and clang-tidy over the owned translation units. Takes no arguments: a leg name would
# silently narrow the sweep, so any argument is refused. Every exit status is read directly; no gate
# decision reads a pipe.
set -euo pipefail

if (($# != 0)); then
    echo "check: takes no arguments: run it bare so every stage runs" >&2
    exit 2
fi

root=$(git rev-parse --show-toplevel)
cd "$root"
# shellcheck source=scripts/lib/skips.sh
source "$root/scripts/lib/skips.sh"

export PV_BUILD_ID=${PV_BUILD_ID:-gate}
logs="build/$PV_BUILD_ID/logs"
mkdir -p "$logs"

stage_count=0

# Runs one command with its output in logs/<name>.log and stops the whole gate when it fails.
stage() {
    local name=$1
    shift
    local status=0
    printf '\n== %s\n' "$name"
    "$@" >"$logs/$name.log" 2>&1 || status=$?
    if ((status != 0)); then
        echo "check: $name failed (exit $status); see $logs/$name.log" >&2
        tail -n 20 "$logs/$name.log" >&2
        exit 1
    fi
    stage_count=$((stage_count + 1))
}

stage format scripts/format.sh

stage toolchain cmake -DPV_ROOT="$root" -P "$root/scripts/toolchain-gate.cmake"

stage portability cmake -DPV_ROOT="$root" -P "$root/scripts/cmake-portability-gate.cmake"

# Structural text gates: nothing needs a configured build, so they run before the Rust checks.
stage isolation cmake -DPV_ROOT="$root" -P "$root/scripts/core-isolation-gate.cmake"

stage threads cmake -DPV_ROOT="$root" -P "$root/scripts/threads-gate.cmake"

stage clippy cargo clippy --manifest-path core/Cargo.toml --all-targets -- -D warnings

stage cargo-test cargo test --manifest-path core/Cargo.toml

legs=(asan-ubsan tsan release)
for leg in "${legs[@]}"; do
    stage "configure-$leg" cmake --preset "$leg"
    stage "toolchain-$leg" cmake -DPV_ROOT="$root" -DPV_BUILD_DIR="$root/build/$PV_BUILD_ID/$leg" \
        -DPV_LEG="$leg" -P "$root/scripts/toolchain-gate.cmake"
    stage "build-$leg" cmake --build --preset "$leg"

    ctest_log="$logs/$leg.ctest.log"
    status=0
    printf '\n== ctest-%s\n' "$leg"
    ctest --preset "$leg" >"$ctest_log" 2>&1 || status=$?
    if ((status != 0)); then
        echo "check: ctest-$leg failed (exit $status); see $ctest_log" >&2
        tail -n 20 "$ctest_log" >&2
        exit 1
    fi
    skips=0
    skip_status=0
    skips=$(pv_count_skips "$ctest_log") || skip_status=$?
    if ((skip_status != 0)); then
        echo "check: $leg: unreadable ctest log: $ctest_log" >&2
        exit 1
    fi
    if ((skips > 0)); then
        echo "check: $leg: a skip is never a pass ($skips skipped; see $ctest_log)" >&2
        exit 1
    fi
    stage_count=$((stage_count + 1))
done

stage cppcheck scripts/cppcheck.sh

stage tidy scripts/tidy.sh --all

legs_joined=$(IFS=,; echo "${legs[*]}")
printf 'CHECK-OK stages=%s legs=%s\n' "$stage_count" "$legs_joined"
