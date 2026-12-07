#!/bin/sh
# E3 on the target (PLAN.md 6.2, 2.4): the scenarios given (default: all of scenarios-equiv.txt), the vehicles
# of E3_VEHICLES (default all four), in step mode, kill scenarios included: fs_sim -K first, then fs_slm with
# the AIs, the loops and fs_fault (lib.sh step_run_slm). fs_sim's lines go to step-out.txt; scripts/run_step.sh
# on the host compares them with the reference's outcomes and the host build's digests. Not a test by itself.
#
# Nothing of an earlier batch can be taken for this one's: step-out.txt (and what lies beside it) is removed
# first, and once fs_sim has ended its last line is written here, "# e3_step.sh E3_NONCE: fs_sim exit status N",
# with the nonce run_step.sh gave this batch. run_step.sh grades only a file that ends with its own nonce and 0.
rm -f step-out.txt step-out.txt.*
FS_TEST_LIMIT=${FS_TEST_LIMIT:-10800}
. ./lib.sh
STEP_LIMIT=$((FS_TEST_LIMIT * 10))
step_run_slm step-out.txt "${E3_VEHICLES:-0123}" "$@"
rc=$?
echo "fs_sim exit status $rc"
echo "# e3_step.sh ${E3_NONCE:-none}: fs_sim exit status $rc" >> step-out.txt
exit "$rc"
