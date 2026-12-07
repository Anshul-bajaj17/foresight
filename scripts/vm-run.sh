#!/bin/bash
# Start the QEMU VM in the foreground, with mkqnximage --run in this
# terminal. Leave it running and use a second terminal for everything else.
# Copied from Trimaran's scripts/vm-run.sh (bcfe765, MIT) and renamed.
# To stop it, run "mkqnximage --stop" in the VM directory.
#
# It runs in the foreground on purpose: under WSL a background QEMU is ended
# when the terminal session that started it closes.
set -euo pipefail
. "$(dirname "$0")/env.sh"

if [ ! -f "$FS_VM_DIR/output/ifs.bin" ]; then
    echo "no image in $FS_VM_DIR; run scripts/vm-create.sh first" >&2
    exit 1
fi

# One VM per image: this script starts no second one on the same disk file.
PIDFILE="$FS_VM_DIR/output/qemu.pid"
if [ -f "$PIDFILE" ] && kill -0 "$(cat "$PIDFILE")" 2>/dev/null; then
    echo "the VM is already running (QEMU pid $(cat "$PIDFILE"))." >&2
    echo "Use it as it is, or stop it first: (cd $FS_VM_DIR && mkqnximage --stop)" >&2
    exit 1
fi

REPAIR="wsl.exe -d ${WSL_DISTRO_NAME:-<this distro>} -u root -- $(cd "$(dirname "$0")" && pwd)/host-repair.sh"

# This project runs the VM with KVM only. So refuse, and say how to get KVM
# back.
if [ ! -w /dev/kvm ] && [ "${FS_ALLOW_TCG:-0}" != 1 ]; then
    {
        echo "/dev/kvm is not writable by user $(id -un); not booting without KVM."
        ls -l /dev/kvm 2>&1 || true
        echo "Under WSL2 every distro shares /dev, and another distro can leave /dev/kvm"
        echo "with a group id that means something else in this one. Repair it with:"
        echo "    $REPAIR"
        echo "On a native Linux host, add yourself to the kvm group and log in again."
        echo "Set FS_ALLOW_TCG=1 to boot with software emulation anyway."
    } >&2
    exit 1
fi

# The VM gets its address from the DHCP server libvirt runs on virbr0. If the
# bridge is there but that server is not, the VM boots and is never reachable.
if ip link show virbr0 >/dev/null 2>&1 && ! pgrep -f 'dnsmasq.*libvirt/dnsmasq/default\.conf' >/dev/null; then
    {
        echo "virbr0 exists but libvirt's DHCP server is not running on it; the VM would"
        echo "get no address. Under WSL2 this happens after this distro has been restarted"
        echo "while another one kept running. Repair it with:"
        echo "    $REPAIR"
    } >&2
    exit 1
fi

cd "$FS_VM_DIR"
exec mkqnximage --run --noprompt
