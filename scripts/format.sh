#!/usr/bin/env bash
# Format gate: clang-format over every C++ source the tree owns (tracked files plus untracked files
# that git does not ignore), then rustfmt over the Rust crate. Nothing is ever staged.
#
# Exit: 0 clean; 1 something is not formatted; 2 misuse, or an empty or broken sweep (never a pass).
set -euo pipefail

if (($# != 0)); then
    echo "format: takes no arguments" >&2
    exit 2
fi

root=$(git rev-parse --show-toplevel)
cd "$root"

clang_format=${CLANG_FORMAT:-}
if [[ -z $clang_format ]]; then
    clang_format=$(command -v clang-format-21 || command -v clang-format || true)
fi
if [[ -z $clang_format ]]; then
    echo "format: no clang-format found" >&2
    exit 2
fi

mapfile -t listed < <(git ls-files --cached --others --exclude-standard -- '*.cpp' '*.hpp' '*.h')
sources=()
for path in "${listed[@]}"; do
    case "$path" in
        build/* | tests/gates/seeds/* | *.seed) continue ;;
    esac
    sources+=("$path")
done

if ((${#sources[@]} == 0)); then
    echo "format: no C++ files; refusing to pass an empty sweep" >&2
    exit 2
fi

unformatted=()
for path in "${sources[@]}"; do
    if [[ ! -f $path ]]; then
        echo "format: listed path does not exist: $path" >&2
        exit 2
    fi
    status=0
    "$clang_format" --dry-run -Werror "$path" >/dev/null 2>&1 || status=$?
    case "$status" in
        0) ;;
        1) unformatted+=("$path") ;;
        *)
            echo "format: $clang_format failed on $path (exit $status); not a formatting verdict" >&2
            exit 2
            ;;
    esac
done

if ((${#unformatted[@]} > 0)); then
    for path in "${unformatted[@]}"; do
        echo "format: not clang-formatted: $path"
    done
    echo "$clang_format -i ${unformatted[*]}"
    exit 1
fi

status=0
cargo fmt --manifest-path core/Cargo.toml --check >/dev/null 2>&1 || status=$?
if ((status != 0)); then
    echo "format: cargo fmt differs (run: cargo fmt --manifest-path core/Cargo.toml)"
    exit 1
fi

echo "format: ok files=${#sources[@]}"
