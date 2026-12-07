#!/bin/bash
# Runs the host tests one after another, each whatever the one before it gave, and prints which failed.
#   scripts/host_tests.sh <test> [args...] [-- <test> [args...]]...
# Exit status: 0 if every test passed, 1 otherwise.
set -u
failed=()
cmd=()
run_one() {
    [ ${#cmd[@]} -gt 0 ] || return 0
    echo "== ${cmd[*]}"
    if ! "${cmd[@]}"; then
        failed+=("$(basename "${cmd[0]}")")
    fi
    cmd=()
}
for a in "$@"; do
    if [ "$a" = "--" ]; then
        run_one
    else
        cmd+=("$a")
    fi
done
run_one
if [ ${#failed[@]} -gt 0 ]; then
    echo "host tests FAILED: ${failed[*]}"
    exit 1
fi
echo "host tests: all passed"
