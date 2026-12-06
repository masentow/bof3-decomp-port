#!/usr/bin/env bash
# Builds the port and runs the first slice's checks against the user's disc ($BOF3_DISC).
# Exit status 0 when every step that is expected to work does.
set -uo pipefail
cd "$(dirname "$0")/.."
build=${BUILD_DIR:-build/i686}
exe=$build/bof3
: "${BOF3_DISC:?set BOF3_DISC to your Breath of Fire III (USA) .cue}"

cmake --build "$build" || exit 1

echo "== no disc: first-run message"
env -u BOF3_DISC XDG_CONFIG_HOME="$build/no-config" "$exe" >/dev/null 2>&1
[ $? -eq 2 ] || { echo "FAIL: expected exit 2 without a disc"; exit 1; }

echo "== load SLUS_004.22 from the disc"
"$exe" --load-only || { echo "FAIL: load"; exit 1; }

echo "== boot to the first overlay call (expected stop: Title_Update in GAME.EMI #1)"
SDL_VIDEO_DRIVER=${SDL_VIDEO_DRIVER:-offscreen} timeout 120 "$exe" --dump-vram 600 "$build/vram.ppm" >"$build/slice.log" 2>&1
grep -v '^\[I\]' "$build/slice.log" | tail -n 8
if grep -q "call to a PS1 address with no known function: 0x801D0C04" "$build/slice.log"; then
    echo "OK: the slice reaches the title overlay"
elif grep -q "VRAM .* written" "$build/slice.log"; then
    echo "OK: ran 600 frames; VRAM in $build/vram.ppm"
else
    echo "FAIL: stopped before the title overlay"; exit 1
fi
