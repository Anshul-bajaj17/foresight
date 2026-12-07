#!/bin/bash
# Copy the target programs and the on-target test scripts to the running VM.
# Everything lands flat in one directory (default /tmp/fs, override with
# FS_TARGET_DIR). Prints the VM's address on success.
# Copied from Trimaran's scripts/deploy.sh (bcfe765, MIT) and renamed.
#
# Needs the VM to be running (scripts/vm-run.sh in another terminal) and the
# programs to be built (make).
#
# The files are copied into a staging directory and then moved into place, so
# that no program is written over while a process of an earlier run may still
# be running it.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/env.sh"
fs_lock_vm "make deploy${FS_REPORT_TAG:+ ($FS_REPORT_TAG)} $*" || exit 1

DEST="${FS_TARGET_DIR:-/tmp/fs}"
ip=$(fs_vm_ip) || { echo "VM not reachable (is scripts/vm-run.sh running?)" >&2; exit 1; }

mapfile -t files < <(fs_target_files "$ROOT")
if [ ${#files[@]} -eq 0 ]; then
    echo "nothing to deploy; run make first" >&2
    exit 1
fi

fs_ssh "$ip" "mkdir -p $DEST/.new && rm -f $DEST/.new/*"
fs_scp "$ip" "${files[@]}" "$DEST/.new/"
# Move each file into place; if mv fails, wait and try again.
fs_ssh "$ip" "cd $DEST/.new || exit 1
    for f in *; do
        n=0
        until mv -f \"\$f\" \"../\$f\" 2>/dev/null; do
            n=\$((n + 1))
            if [ \$n -ge 20 ]; then
                echo \"cannot replace $DEST/\$f\" >&2
                exit 1
            fi
            sleep 0.25
        done
    done"
echo "$ip"
