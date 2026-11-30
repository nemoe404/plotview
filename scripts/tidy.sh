#!/usr/bin/env bash
# clang-tidy gate over the repo-owned translation units of the asan-ubsan compile database.
#
#   scripts/tidy.sh <file>...        check the given files (cheap, run after every edit)
#   scripts/tidy.sh --all            check every owned translation unit (the gate)
#
# Owned means: inside the repository and not under build/. Generated moc sources live under build/
# and are not ours to gate.
#
# Exit: 0 clean; 1 findings; 2 usage, no compile database, or an empty sweep; 3 a named file is not
# an owned translation unit; 4 clang-tidy did not analyse a file (not a pass: nothing was checked).
set -euo pipefail

root=$(git rev-parse --show-toplevel)
cd "$root"

id=${PV_BUILD_ID:-gate}
build_dir="build/$id/asan-ubsan"
db="$build_dir/compile_commands.json"
tidy=${CLANG_TIDY:-clang-tidy-21}
logs="build/$id/logs"

usage() {
    echo "usage: scripts/tidy.sh (--all | <file>...)" >&2
    exit 2
}

(($# >= 1)) || usage

[[ -f $db ]] || {
    echo "tidy: no $db; configure and build the asan-ubsan preset first (PV_BUILD_ID=$id)" >&2
    exit 2
}

owned_files() {
    python3 - "$db" "$root" <<'PY'
import json, os, sys
db, root = sys.argv[1], sys.argv[2]
seen = set()
for entry in json.load(open(db, encoding="utf-8")):
    rel = os.path.relpath(entry["file"], root)
    if rel.split(os.sep, 1)[0] in {"build", ".."}:
        continue
    if rel not in seen:
        seen.add(rel)
        print(rel)
PY
}

mapfile -t known < <(owned_files)
if ((${#known[@]} == 0)); then
    echo "tidy: no owned translation unit in $db: the sweep would be empty" >&2
    exit 2
fi

targets=()
if [[ $1 == --all ]]; then
    targets=("${known[@]}")
else
    for arg in "$@"; do
        norm=$(realpath --relative-to="$root" -m "$arg")
        found=0
        for candidate in "${known[@]}"; do
            if [[ $candidate == "$norm" ]]; then
                found=1
            fi
        done
        if ((found == 0)); then
            echo "tidy: $arg is not an owned translation unit in $db; it would not be analysed" >&2
            exit 3
        fi
        targets+=("$norm")
    done
fi

mkdir -p "$logs"
findings=0
not_analysed=0
for file in "${targets[@]}"; do
    log="$logs/tidy-$(tr / _ <<<"$file").log"
    status=0
    "$tidy" -p "$build_dir" --quiet "$file" >"$log" 2>&1 || status=$?
    if grep -qE 'Error while processing|Error reading configuration|unable to handle compilation' "$log"; then
        echo "tidy: NOT ANALYSED $file" >&2
        awk '/Error/ && n++ < 3' "$log" >&2
        not_analysed=$((not_analysed + 1))
    elif ((status != 0)); then
        awk '/^[^ ].*:[0-9]+:[0-9]+: (warning|error): / && n++ < 30' "$log"
        findings=$((findings + 1))
    fi
done

if ((not_analysed > 0)); then
    echo "tidy: $not_analysed of ${#targets[@]} file(s) not analysed" >&2
    exit 4
fi
if ((findings > 0)); then
    echo "tidy: findings in $findings of ${#targets[@]} file(s)" >&2
    exit 1
fi
echo "tidy: ok files=${#targets[@]}"
