#!/bin/sh
# S20: fs_fault in real-time mode arms its timer for the scenario's kill. A kill scenario is run with fs_sim -R (lib.sh rt_run_slm)
# under fs_slm; fs_fault must kill the four AIs at the kill time on its own timer, and fs_slm must start each of them again, so that
# each AI has at least two start lines in the batch's log (the first process and its restart before the batch's end line).
FS_TEST_LIMIT=${FS_TEST_LIMIT:-900}
. ./lib.sh
echo "== S20: the real-time kill by fs_fault =="
SEED=${S20_SEED:-kill:3050013}
rt_run_slm s20-out.txt 0123 $SEED
rc=$?
grep '^#' s20-out.txt 2>/dev/null
echo "  information: fs_sim -R ended with status $rc"
for v in 0 1 2 3; do
    set -- $(awk -v v="$v" '{
            line = $0
            while ((i = index(line, "fs_ai " v ": ")) > 0) {
                line = substr(line, i + length("fs_ai " v ": "))
                if (index(line, "started (pid ") == 1) { if (ends) after++; else n++ }
                else if (index(line, "ends: the batch is over") == 1) ends++
            }
        } END { print n + 0, ends + 0, after + 0 }' s20-out.txt.slm.log 2>/dev/null)
    ns=${1:-0}
    if [ "$ns" -ge 2 ]; then
        ok "vehicle $v's AI: $ns processes started: killed by fs_fault in real-time mode and started again"
    else
        bad "vehicle $v's AI: $ns processes started, the real-time kill never happened (at least 2 expected)"
    fi
done
finish
