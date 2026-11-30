#!/usr/bin/env bash
# Skip counting for ctest logs. A skipped test still lets ctest exit 0, so the verdict comes from the
# fixed marker ctest prints for a skipped test. Sourced by check.sh and the proof scripts.

# Prints the number of skipped tests in the log. Returns 2 when the log cannot be read, so a failed
# read is never mistaken for zero skips.
pv_count_skips() {
    local count status=0
    count=$(grep -c -F '***Skipped' -- "$1") || status=$?
    case "$status" in
        0) printf '%s\n' "$count" ;;
        1) printf '0\n' ;;
        *)
            echo "a skip is never a pass: log unreadable: $1" >&2
            return 2
            ;;
    esac
}

# Returns 0 when one line of the log holds both the marker text and the given test name, 1 when none
# does, 2 when the log cannot be read. awk reads the file itself, so no pipe feeds a quiet grep.
pv_has_skip_marker() {
    local log=$1 name=$2
    if [[ ! -r $log ]]; then
        echo "a skip is never a pass: log unreadable: $log" >&2
        return 2
    fi
    awk -v name="$name" 'index($0, "***Skipped") && index($0, name) { found = 1 } END { exit found ? 0 : 1 }' "$log"
}
