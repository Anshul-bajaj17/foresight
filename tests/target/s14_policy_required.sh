#!/bin/sh
# S14: an image that carries a security policy (/proc/boot/secpol.bin) must have it in force: fs_not_root() must
# refuse to run a process untyped when the policy is not in force (privilege.c). The image's policy is in force, so
# sec_try (tests/target/sec_try.c) answers the process's question "is a policy in force?" with "none" when
# FS_SECPOL_FAKE_NONE is set; the image still carries secpol.bin. sec_try -w ai gives up root exactly as fs_ai does
# (fs_not_root()); it must then fail (status 1), say that no security policy is in force, and make no tries.
# A control run without FS_SECPOL_FAKE_NONE must still start with the policy in force.
FS_TEST_LIMIT=${FS_TEST_LIMIT:-300}
. ./lib.sh
echo "== S14: an image that carries a policy needs it in force =="

[ -x ./sec_try ] || { bad "sec_try is not on the target"; finish; }

MADE=
if [ ! -e /proc/boot/secpol.bin ]; then
    ln -sP /dev/null /proc/boot/secpol.bin >s14-ln.txt 2>&1
    MADE=1
    if [ ! -e /proc/boot/secpol.bin ]; then
        echo "  the image has no secpol.bin and one could not be made visible: $(cat s14-ln.txt)"
        bad "no way to present an image that carries a policy: S14 cannot check anything here"
        finish
    fi
fi

# control: the policy as it is
./sec_try -w ai >s14-control.txt 2>&1
RC0=$?
echo "-- control: sec_try as the AI, the policy as it is (status $RC0) --"
sed 's/^/  | /' s14-control.txt
if [ "$RC0" -eq 0 ] && grep -q '^sec_try: done$' s14-control.txt; then
    ok "control: sec_try starts as the AI with the image's own policy state"
else
    bad "control: sec_try did not start as the AI (status $RC0)"
fi

# the image carries a policy and the process is told that none is in force
FS_SECPOL_FAKE_NONE=1 ./sec_try -w ai >s14-none.txt 2>&1
RC2=$?
[ -n "$MADE" ] && rm -f /proc/boot/secpol.bin
echo "-- sec_try as the AI, the image carrying a policy that is not in force (status $RC2) --"
sed 's/^/  | /' s14-none.txt

if [ "$RC2" -eq 1 ]; then
    ok "a process that must have the policy does not start without one (status 1)"
else
    bad "a process that must have the policy started without it (status $RC2, expected 1)"
fi
if grep -q 'no security policy is in force' s14-none.txt && ! grep -q '^sec_try: done$' s14-none.txt \
    && ! grep -q '^sec_try: as fs_ai: ' s14-none.txt; then
    ok "it refused because no security policy is in force, and made no tries"
else
    bad "it did not refuse because no policy is in force"
fi
finish
