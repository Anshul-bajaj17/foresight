#!/bin/sh
# S10: a stall request of fs_fault (SIGSTOP, later SIGCONT; fs_fault -S, real-time mode) must be carried out and
# counted in done at once. Only a SIGKILL request waits for the AI to be gone: a stopped AI is not ended and its
# pid stays in its object, so waiting for it as for a killed one runs out after 5 s, ends fs_fault with
# status 1 and leaves fs_sim without its answer. The run is a kill scenario of the equivalence set made as a stall.
FS_TEST_LIMIT=${FS_TEST_LIMIT:-900}
. ./lib.sh
echo "== S10: fs_fault stalls the AIs and does not wait for them to be gone =="
FS_SEEDS=${S10_SEEDS:-"kill:3050013"}
FS_FAULT_OPTS="-S"
export FS_FAULT_OPTS
rt_run_slm s10-out.txt 0123 $FS_SEEDS
rc=$?
unset FS_FAULT_OPTS
grep '^#' s10-out.txt
[ "$rc" -eq 0 ] && ok "fs_sim ended normally (every stall request was answered)" || bad "fs_sim ended with status $rc"
if grep -q 'still there' s10-out.txt.slm.log s10-out.txt 2>/dev/null; then
    bad "fs_fault waited for a stopped AI to be gone, as for a killed one"
    grep 'still there' s10-out.txt.slm.log s10-out.txt 2>/dev/null
else
    ok "fs_fault did not wait for a stopped AI to be gone"
fi
finish
