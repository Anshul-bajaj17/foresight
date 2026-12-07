# Source this file; do not execute it.
# Sets up the QNX SDP 8.0 environment and the paths the other scripts use.
# Copied from Trimaran's scripts/env.sh (bcfe765, MIT) and renamed for this project.
#
# Override any of these before sourcing:
#   QNX_SDP_DIR  where QNX SDP 8.0 is installed       (default ~/qnx800)
#   FS_VM_DIR    directory holding the mkqnximage VM  (default ~/qnx-vm-foresight)
#   FS_SSH_KEY   private key the VM accepts for root  (default ~/.ssh/id_ed25519)

QNX_SDP_DIR="${QNX_SDP_DIR:-$HOME/qnx800}"
if [ ! -f "$QNX_SDP_DIR/qnxsdp-env.sh" ]; then
    echo "QNX SDP 8.0 not found at $QNX_SDP_DIR (set QNX_SDP_DIR)" >&2
    return 1 2>/dev/null || exit 1
fi
# shellcheck disable=SC1091
. "$QNX_SDP_DIR/qnxsdp-env.sh" >/dev/null

export FS_VM_DIR="${FS_VM_DIR:-$HOME/qnx-vm-foresight}"
export FS_SSH_KEY="${FS_SSH_KEY:-$HOME/.ssh/id_ed25519}"

# The options the VM's image is built with (scripts/vm-create.sh, scripts/image.sh): QEMU x86_64,
# 4 CPUs, 1 GB of RAM, slm on the image (fs_slm is a copy of it, PLAN.md 2.1), the host name the
# transcripts show, and the key the image is to trust for root.
FS_IMAGE_OPTS=(--type=qemu --arch=x86_64 --cpu=4 --ram=1G --slm=yes --hostname=fs-qemu
               --ssh-ident="$FS_SSH_KEY.pub")

# The VM is a throwaway on a private bridge and is rebuilt often, so its
# host keys are not recorded.
FS_SSH_OPTS=(-i "$FS_SSH_KEY" -o BatchMode=yes -o ConnectTimeout=5
             -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR)

# Print the VM's IP address (mkqnximage --getip); the callers take a failure for a VM that is not reachable.
fs_vm_ip() {
    (cd "$FS_VM_DIR" && mkqnximage --getip)
}

# fs_ssh <ip> <command...>
fs_ssh() {
    local ip="$1"
    shift
    ssh "${FS_SSH_OPTS[@]}" "root@$ip" "$@"
}

# fs_scp <ip> <local file...> <remote dir>
fs_scp() {
    local ip="$1"
    shift
    local dest="${*: -1}"
    scp "${FS_SSH_OPTS[@]}" "${@:1:$#-1}" "root@$ip:$dest"
}

# fs_scp_from <ip> <remote file> <local file>
fs_scp_from() {
    scp "${FS_SSH_OPTS[@]}" "root@$1:$2" "$3"
}

# fs_target_files: prints, one a line, every file that belongs on the target: the programs that were built and
# the scripts of the tests and the image. scripts/deploy.sh copies them to the running VM.
fs_target_files() {
    local root="$1" f
    for f in "$root"/build/x86_64/* "$root"/tests/target/*.sh "$root"/image/*.sh; do
        if [ -f "$f" ] && [ "${f%.a}" = "$f" ]; then
            printf '%s\n' "$f"
        fi
    done
}

# One run at a time on the VM (as in Trimaran). Every run stops this project's programs on the target and
# they share one directory there, so two runs at once would stop each other. A run therefore holds the VM's lock, a directory made with
# mkdir (which either makes it or fails) on the target, /tmp/fs-lock, with one line in it:
#   <host>:<pid>:<seconds since 1970> <what the run is>
# fs_lock_vm <what>: takes the lock for this script and gives it back when the script ends. A script that
# is started by one that holds it (FS_LOCK_TOKEN in its environment) runs under its parent's lock. A lock
# whose holder is on this host and no longer exists (fs_lock_holder_alive) is taken over, with a note that
# names the owner line it found. Any other lock is a
# refusal: "the VM is in use by ..." and status 1, and nothing on the target is touched.
# fs_lock_holder_alive <pid> <seconds since 1970 at which the lock was taken>: is the process that took
# the lock still there? It is not if no process has that number, and not if the process that has it now
# started after the lock was taken: the number was given out again. A run takes the lock after it has
# started, so its own start is never later; two seconds are allowed for clocks read at different moments.
fs_lock_holder_alive() {
    local pid="$1" since="$2" age
    kill -0 "$pid" 2>/dev/null || return 1
    age=$(ps -o etimes= -p "$pid" 2>/dev/null | tr -d ' ')
    case "$age:$since" in *[!0-9:]* | :* | *:) return 0 ;; esac   # cannot tell: take it for alive
    [ $(($(date +%s) - age)) -le $((since + 2)) ]
}

fs_lock_vm() {
    local what="$1" ip token owner host rest pid since try old
    [ -n "${FS_LOCK_TOKEN:-}" ] && return 0
    ip=$(fs_vm_ip) || { echo "VM not reachable (is scripts/vm-run.sh running?)" >&2; return 1; }
    token="$(hostname):$$:$(date +%s)"
    for try in 1 2 3; do
        if fs_ssh "$ip" "mkdir /tmp/fs-lock 2>/dev/null && echo '$token $what' >/tmp/fs-lock/owner"; then
            export FS_LOCK_TOKEN="$token" FS_LOCK_IP="$ip"
            old=$(trap -p EXIT | sed "s/^trap -- '\(.*\)' EXIT\$/\1/")
            # shellcheck disable=SC2064
            trap "fs_unlock_vm; $old" EXIT
            trap 'exit 130' INT
            trap 'exit 143' TERM
            return 0
        fi
        owner=$(fs_ssh "$ip" "cat /tmp/fs-lock/owner 2>/dev/null")
        if [ -z "$owner" ]; then
            # The holder makes the directory and writes the line in one command; give it a moment.
            sleep 1
            owner=$(fs_ssh "$ip" "cat /tmp/fs-lock/owner 2>/dev/null")
        fi
        host=${owner%%:*}
        rest=${owner#*:}
        pid=${rest%%:*}
        since=${rest#*:}
        since=${since%% *}
        if [ -z "$owner" ] || { [ "$host" = "$(hostname)" ] && ! fs_lock_holder_alive "$pid" "$since"; }; then
            echo "note: the VM's lock was left by a run that is gone (${owner:-no owner line}); taking it over" >&2
            fs_ssh "$ip" "rm -rf /tmp/fs-lock"
            continue
        fi
        [ "$host" = "$(hostname)" ] && host="this host"
        echo "the VM is in use by: ${owner#* } (process $pid on $host, since $(date -u -d "@$since" +%H:%M:%S 2>/dev/null || echo "$since") UTC)." >&2
        echo "Nothing was started. Wait for that run to end, or stop it, and start this one again." >&2
        return 1
    done
    echo "could not take the VM's lock" >&2
    return 1
}

# Gives the lock back, if this script holds it.
fs_unlock_vm() {
    [ -n "${FS_LOCK_TOKEN:-}" ] && [ -n "${FS_LOCK_IP:-}" ] || return 0
    fs_ssh "$FS_LOCK_IP" "read t rest </tmp/fs-lock/owner 2>/dev/null && [ \"\$t\" = '$FS_LOCK_TOKEN' ] && rm -rf /tmp/fs-lock" || true
}
