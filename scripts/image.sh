#!/bin/bash
# make image: build the Foresight VM's QNX 8.0 image with this project's programs and its security policy in it
# (PLAN.md 5.2, 11). Copied from Trimaran's scripts/image.sh (bcfe765, MIT) and renamed: FS_* variables,
# ~/qnx-vm-foresight, local/fs_files and local/fs_policy, image/fs.secpol, the "foresight" marker lines.
#
# The image is the one scripts/vm-create.sh builds, with additions that this script writes into
# the snippets in <VM directory>/local/snippets:
#
#   data_files.custom   every program and script that scripts/deploy.sh copies (scripts/env.sh fs_target_files), at
#                       /tmp/fs on the target, with a file BUILD that names the commit, and the boot check's
#                       scenario (PLAN.md S11): boot-scenario.txt, one scenario of tests/data/scenarios-equiv.txt
#                       (FS_BOOT_SCENARIO=cls:seed, default kill:3050013); boot-reference.txt, the reference's
#                       outcomes for it from tests/data/reference-equiv.txt; boot-host.txt, the host build's runs of
#                       it (build/host/fs_equiv, which make image builds), with their digests;
#   post_start.custom   image/post_start.custom, which our image asks to run at the end of every boot: it pushes the security policy
#                       and runs /tmp/fs/boot_check.sh (image/boot_check.sh), which prints its verdict;
#   options.foresight   procnto's option -P <FS_PRIO_UNPRIV_MAX + 1> (-P 21), written as PROC_OPTIONS: one above
#                       FS_PRIO_UNPRIV_MAX, 20, the highest priority our programs use without the PRIORITY ability
#                       (the AIs', and every pulse between our processes; src/common/shm.h; PLAN.md 5.1, decision
#                       32). At every boot the boot check asks for 20 and for 21 as the AI (image/boot_check.sh).
#                       With or without the policy;
#   ifs_files.custom    unless --no-policy: the security policy image/fs.secpol, compiled, as
#                       /proc/boot/secpol.bin, with secpolpush and secpol from the SDP. FS_IMAGE_OPTS
#                       (scripts/env.sh) asks mkqnximage for no policy of its own: the policy names this project's processes
#                       and, copied from Trimaran's for the image's ssh logins, a type for the image's sshd
#                       child (sshd_privsep_t), and names no other process.
#
# Each addition is written between two marker lines, so whatever else those files hold is kept, and running this
# again replaces the block and nothing else.
#
# The VM must not be running: this script has mkqnximage build its disk file again. Afterwards: scripts/vm-run.sh. A change of
# image/fs.secpol goes into the image with this and is pushed at the next boot (image/post_start.custom). Needs the programs to be built (make image does that first).
# No root is needed here.
#
#   scripts/image.sh              build the image
#   scripts/image.sh --no-policy  build it without the security policy (PLAN.md 5.2: built and checked once so)
#   scripts/image.sh --plain      take the additions out again and build the image without them
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/env.sh"

PLAIN=0
POLICY=1
[ "${1:-}" = --plain ] && PLAIN=1
[ "${1:-}" = --no-policy ] && POLICY=0

PIDFILE="$FS_VM_DIR/output/qemu.pid"
if [ -f "$PIDFILE" ] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
    echo "the VM is running (QEMU pid $(cat "$PIDFILE")); this script does not build its disk again under it." >&2
    echo "Stop it first: (cd $FS_VM_DIR && mkqnximage --stop)." >&2
    exit 1
fi

mapfile -t files < <(fs_target_files "$ROOT")
if [ $PLAIN -eq 0 ] && [ ! -f "$ROOT/build/x86_64/fs_sim" ]; then
    echo "nothing to put into the image; run make first (make image does)" >&2
    exit 1
fi

# Without <VM directory>/local/snippets, scripts/vm-create.sh builds the VM first.
if [ ! -d "$FS_VM_DIR/local/snippets" ]; then
    "$ROOT/scripts/vm-create.sh"
fi
SNIP="$FS_VM_DIR/local/snippets"
BEGIN='# >>> foresight (written by scripts/image.sh; do not edit between these two lines)'
END='# <<< foresight'

# put_block <snippet file> <file with the new block, or empty for none>
put_block() {
    local file="$1" block="$2" tmp
    tmp=$(mktemp)
    if [ -f "$file" ]; then
        awk -v b="$BEGIN" -v e="$END" '$0 == b {skip = 1; next} $0 == e {skip = 0; next} !skip' "$file" >"$tmp"
    fi
    if [ -n "$block" ]; then
        { echo "$BEGIN"; cat "$block"; echo "$END"; } >>"$tmp"
    fi
    cat "$tmp" >"$file"
    rm -f "$tmp"
}

if [ $PLAIN -eq 1 ]; then
    put_block "$SNIP/data_files.custom" ""
    put_block "$SNIP/post_start.custom" ""
    put_block "$SNIP/ifs_files.custom" ""
    put_block "$SNIP/options.foresight" ""
    echo "image: the project's additions are taken out"
else
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    if [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports' 2>/dev/null)" ]; then
        dirty=" with uncommitted changes"
    else
        dirty=""
    fi
    # The image keeps its own copy of the files as they are now, so that a later build of the image does not
    # depend on what the tree holds then.
    stage="$FS_VM_DIR/local/fs_files"
    rm -rf "$stage"
    mkdir -p "$stage"
    echo "foresight commit $(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo unknown)$dirty, image built $(date -u +'%Y-%m-%d %H:%M UTC')" >"$stage/BUILD"
    cp "${files[@]}" "$stage/"
    # The boot check's scenario (image/boot_check.sh, PLAN.md S11): one short scenario of the equivalence set, the
    # reference's outcomes for it, and the host build's four runs of it, whose digests the target's must equal.
    boot_scn="${FS_BOOT_SCENARIO:-kill:3050013}"
    boot_cls="${boot_scn%%:*}"
    boot_seed="${boot_scn#*:}"
    awk -v c="$boot_cls" -v s="$boot_seed" 'NR == 1 && /^#/ { print; next } /^scenario / { on = ($2 == c && $3 == s) } on' \
        "$ROOT/tests/data/scenarios-equiv.txt" >"$stage/boot-scenario.txt"
    if [ "$(grep -c '^scenario ' "$stage/boot-scenario.txt")" != 1 ] || ! grep -q '^end$' "$stage/boot-scenario.txt"; then
        echo "image: the boot check's scenario $boot_scn is not in tests/data/scenarios-equiv.txt" >&2
        exit 1
    fi
    { grep '^#' "$ROOT/tests/data/reference-equiv.txt"; grep "^$boot_cls $boot_seed " "$ROOT/tests/data/reference-equiv.txt" || true; } \
        >"$stage/boot-reference.txt"
    if [ "$(grep -vc '^#' "$stage/boot-reference.txt")" != 4 ]; then
        echo "image: tests/data/reference-equiv.txt does not hold the four outcomes of $boot_scn" >&2
        exit 1
    fi
    if [ ! -x "$ROOT/build/host/fs_equiv" ]; then
        echo "image: build/host/fs_equiv is missing, for the boot check's digests (make image builds it)" >&2
        exit 1
    fi
    "$ROOT/build/host/fs_equiv" "$stage/boot-scenario.txt" "$stage/boot-reference.txt" >"$stage/boot-host.txt"
    if [ "$(grep -c '^run .* same .* digest=' "$stage/boot-host.txt")" != 4 ]; then
        echo "image: the host build does not give the reference's outcome on all four runs of $boot_scn:" >&2
        cat "$stage/boot-host.txt" >&2
        exit 1
    fi
    echo "image: the boot check's scenario: $boot_cls $boot_seed (the host build's runs: $(grep -c '^run ' "$stage/boot-host.txt"), each with the reference's outcome)"
    {
        # our files go to var/tmp/fs in the data snippet
        echo "[uid=0 gid=0 dperms=755 type=dir] var/tmp/fs"
        for f in "$stage"/*; do
            if [ -x "$f" ]; then
                echo "[uid=0 gid=0 perms=755] var/tmp/fs/$(basename "$f") = $f"
            else
                echo "[uid=0 gid=0 perms=644] var/tmp/fs/$(basename "$f") = $f"
            fi
        done
    } >"$work/data"
    put_block "$SNIP/data_files.custom" "$work/data"
    put_block "$SNIP/post_start.custom" "$ROOT/image/post_start.custom"
    echo "image: $(($(wc -l <"$work/data") - 1)) files for /tmp/fs, and the boot check in post_start"
    # procnto's option -P in our image (PLAN.md 5.1, decision 32): one above the programs' own number FS_PRIO_UNPRIV_MAX,
    # the highest priority they use without the PRIORITY ability.
    top=$(sed -n 's/^#define FS_PRIO_UNPRIV_MAX \([0-9][0-9]*\)$/\1/p' "$ROOT/src/common/shm.h")
    if [ -z "$top" ]; then
        echo "image: src/common/shm.h has no FS_PRIO_UNPRIV_MAX <number>" >&2
        exit 1
    fi
    {
        echo "# procnto -P $((top + 1)): one above $top, the highest priority our programs use without the PRIORITY ability"
        echo "# (src/common/shm.h, FS_PRIO_UNPRIV_MAX; PLAN.md 5.1, decision 32)"
        echo "PROC_OPTIONS=\"-P $((top + 1))\""
    } >"$work/options"
    put_block "$SNIP/options.foresight" "$work/options"
    echo "image: procnto -P $((top + 1)) (one above FS_PRIO_UNPRIV_MAX, $top)"
    if [ $POLICY -eq 1 ]; then
        # Compiled here, from the file as it is now, and kept beside the image like the programs.
        pol="$FS_VM_DIR/local/fs_policy"
        rm -rf "$pol"
        mkdir -p "$pol"
        secpolcompile -o "$pol/secpol.bin" "$ROOT/image/fs.secpol"
        {
            echo "secpol.bin=$pol/secpol.bin"
            echo "bin/secpolpush"
            echo "bin/secpol"
        } >"$work/ifs"
        put_block "$SNIP/ifs_files.custom" "$work/ifs"
        echo "image: the security policy image/fs.secpol as /proc/boot/secpol.bin, pushed at every boot"
    else
        put_block "$SNIP/ifs_files.custom" ""
        echo "image: no security policy (--no-policy)"
    fi
fi

# The options of scripts/vm-create.sh, and --build: this script asks mkqnximage to build the image every time.
cd "$FS_VM_DIR"
mkqnximage "${FS_IMAGE_OPTS[@]}" --noprompt --build
echo "image: built in $FS_VM_DIR. Boot it with scripts/vm-run.sh; the boot check prints its verdict at the end of the boot."
