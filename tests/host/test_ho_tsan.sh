#!/bin/bash
# The reflex handover under ThreadSanitizer (PLAN.md decision 68): runs test_ho_tsan (built with -fsanitize=thread,
# make tsan-test) and passes only if ThreadSanitizer reports no data race and the test itself passes (every reflex
# the reader adopted whole). ThreadSanitizer needs the address space laid out without randomisation on this host's
# kernel, so the test runs under setarch -R.
#
#   tests/host/test_ho_tsan.sh BIN [-n publications]
set -u
[ $# -ge 1 ] || { echo "usage: $0 BIN [-n publications]" >&2; exit 2; }
bin=$1
shift
[ -x "$bin" ] || { echo "test_ho_tsan: $bin is not built (make tsan-test)" >&2; exit 2; }
out=$(TSAN_OPTIONS="halt_on_error=0 exitcode=66" setarch "$(uname -m)" -R "$bin" "$@" 2>&1)
rc=$?
# ThreadSanitizer's first reports (without their stack frames), then the test's own lines
printf '%s\n' "$out" | grep -v '^test_ho_tsan:' | grep -v '^    #[0-9]' | head -40
printf '%s\n' "$out" | grep '^test_ho_tsan:'
races=$(printf '%s\n' "$out" | grep -c 'WARNING: ThreadSanitizer: data race')
other=$(printf '%s\n' "$out" | grep 'WARNING: ThreadSanitizer' | grep -vc 'data race')
if [ "$races" -eq 0 ] && [ "$other" -eq 0 ] && [ "$rc" -eq 0 ]; then
    echo "test_ho_tsan: ThreadSanitizer reported no data race; PASS"
    exit 0
fi
echo "test_ho_tsan: ThreadSanitizer reported $races data race(s) and $other other warning(s); the test's status $rc; FAIL"
exit 1
