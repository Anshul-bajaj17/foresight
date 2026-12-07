#!/bin/sh
# The scenes recorded on QNX (decision 37; scripts/record_scenes_qnx.sh on the host runs it, with the scenes'
# scenarios as cls:seed): fs_sim in step mode, recording (-K -T), then fs_rec, which takes the truth object's records
# and writes the scenes' streams, then the AIs, the loops and fs_fault under fs_slm (lib.sh, fs_slm.sh). Not a test by
# itself: the host compares what it fetches with the reference and the host build.
#
# Writes rec-out.txt (fs_sim's lines), rec-streams.jsonl (fs_rec's streams, one scene after another in the order of the
# runs) and rec-streams.txt (fs_rec's transcript). Nothing of an earlier recording can be taken for this one's: they are
# removed first, and rec-out.txt ends with "# rec_scenes.sh REC_NONCE: fs_sim exit status N, fs_rec exit status M",
# with the nonce the host gave.
rm -f rec-out.txt rec-out.txt.* rec-streams.jsonl rec-streams.txt
FS_TEST_LIMIT=${FS_TEST_LIMIT:-3600}
. ./lib.sh
STEP_LIMIT=$((FS_TEST_LIMIT * 10))
kill_leftovers
./fs_sim -s scenarios-equiv.txt -V 0123 -K -T "$@" > rec-out.txt 2> rec-out.txt.err &
sim=$!
rc_sim=1
rc_rec=1
if ! wait_until 200 test -e /dev/name/local/fs-sim; then
    echo "fs_sim did not attach its name"
else
    # fs_rec as soon as fs_sim's objects are there; fs_sim waits for it only when the truth object's ring is full
    ./fs_rec -s scenarios-equiv.txt -r reference-equiv.txt > rec-streams.jsonl 2> rec-streams.txt &
    rec=$!
    if ! fs_slm_start 0123 rec-out.txt.slm.log; then
        echo "fs_slm did not start the AIs, the loops and fs_fault"
    else
        wait_pid "$sim" "$STEP_LIMIT"
        rc_sim=$?
        # fs_rec ends once it has taken the batch's last record (or 60 s after the last one came)
        wait_pid "$rec" 900
        rc_rec=$?
    fi
fi
kill_leftovers
cat rec-out.txt.err rec-out.txt.slm.log 2>/dev/null
echo "fs_sim exit status $rc_sim, fs_rec exit status $rc_rec"
echo "# rec_scenes.sh ${REC_NONCE:-none}: fs_sim exit status $rc_sim, fs_rec exit status $rc_rec" >> rec-out.txt
[ "$rc_sim" -eq 0 ] && [ "$rc_rec" -eq 0 ]
