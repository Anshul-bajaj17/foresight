#!/bin/bash
# Build the QNX 8.0 x86_64 QEMU image with mkqnximage. Does not start it.
# Creates the ssh key the image is to trust for root login (--ssh-ident) if it does not exist.
#
# Copied from Trimaran's scripts/vm-create.sh (bcfe765, MIT) and renamed.
#
# --slm=yes asks for slm on the image; fs_slm is a copy of it under its own
# name (PLAN.md 2.1), so nothing here ever stops the system's slm.
set -euo pipefail
. "$(dirname "$0")/env.sh"

if [ ! -f "$FS_SSH_KEY.pub" ]; then
    mkdir -p "$(dirname "$FS_SSH_KEY")"
    ssh-keygen -q -t ed25519 -N '' -f "$FS_SSH_KEY"
    echo "created $FS_SSH_KEY"
fi

mkdir -p "$FS_VM_DIR"
cd "$FS_VM_DIR"
# FS_IMAGE_OPTS (scripts/env.sh) holds the options; scripts/image.sh builds with the same ones.
mkqnximage "${FS_IMAGE_OPTS[@]}" --noprompt
