#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
gate_begin
gate=scripts/threads-gate.cmake
gate_expect_green threads-control cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_write app/core/zz_seed_threads.hpp '#include <mutex>
#include <thread>
inline std::recursive_mutex zz_seed_mutex;
inline void zz_seed_run() { std::thread worker([] {}); worker.join(); }'
gate_expect_red threads-seed THREADS-REFUSED cmake -DPV_ROOT="$gate_root" -P "$gate"
gate_restore_now
gate_expect_green threads-restored cmake -DPV_ROOT="$gate_root" -P "$gate"
echo "PROOF-OK threads"
