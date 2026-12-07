#!/bin/sh
# No number in the stream's texts is made by the C library's printf with a fixed count of decimals
# (viewer/DESIGN.md 3.7, PLAN.md decisions 42 and 50): every such number is made by feed_fixed, so that the
# stream is the same whatever C library a build has. The stream's texts come from src/sim/scene.c and
# src/sim/scene_text.h (fs_scene on the host, fs_rec on the target: src/rec/). This check reads those files and
# src/rec/*.[ch] for a printf conversion with a precision of floating point ("%.3f", "%.*f", "%8.2e", "%.1g",
# "%.2a"). A line that writes to standard error (fs_scene's transcript, not the stream) is allowed one, and so
# is src/sim/feed.c, not read here: feed_fixed's own fallback for more than 3 decimals or |x| >= 2^53, which no
# text asks for.
#   tests/host/test_stream_formats.sh          (make host-test runs it)
# Prints each line found, then "test_stream_formats: PASS" or "test_stream_formats: FAIL".
cd "$(dirname "$0")/../.." || exit 2
pat='%[-+ #0]*[0-9*]*\.[0-9*]*[fFeEgGaA]'
found=0
for f in src/sim/scene.c src/sim/scene.h src/sim/scene_text.h src/rec/*.c src/rec/*.h; do
    [ -f "$f" ] || continue
    hits=$(grep -n -e "$pat" "$f" | grep -v 'stderr')
    if [ -n "$hits" ]; then
        echo "$hits" | sed "s|^|  FAIL: $f:|"
        found=1
    fi
done
for f in src/sim/scene.c src/sim/scene_text.h; do
    [ -f "$f" ] || { echo "  FAIL: $f is not there"; found=1; }
done
if [ "$found" = 0 ]; then
    echo "  ok:   no fixed-decimal printf conversion in the stream's texts (scene.c, scene.h, scene_text.h, src/rec)"
    echo "test_stream_formats: PASS"
    exit 0
fi
echo "test_stream_formats: FAIL"
exit 1
