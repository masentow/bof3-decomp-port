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

echo "== boot through the overlays to the title screen (900 frames)"
SDL_VIDEO_DRIVER=${SDL_VIDEO_DRIVER:-offscreen} timeout 180 "$exe" --dump-vram 900 "$build/vram.ppm" >"$build/slice.log" 2>&1
grep -v '^\[I\]' "$build/slice.log" | grep -v ResetGraph | tail -n 8
if grep -q "call to a\|memory fault" "$build/slice.log"; then
    echo "FAIL: a call or access the port cannot serve"; exit 1
fi
grep -q "VRAM .* written" "$build/slice.log" || { echo "FAIL: did not reach frame 900"; exit 1; }
python3 - "$build/vram.ppm" <<'PY' || exit 1
import sys
data = open(sys.argv[1], "rb").read()
pixels = data[data.index(b"255\n") + 4:]
lit = sum(1 for i in range(0, len(pixels), 3) if pixels[i] | pixels[i + 1] | pixels[i + 2])
print(f"VRAM pixels drawn or uploaded: {lit}")
sys.exit(0 if lit > 100000 else 1)
PY
echo "OK: overlays run and the title screen is in VRAM"

echo "== the title screen against the interpreter's (psx-machine) at 5-bit precision"
# The port skips the logo movie, so its frame 900 is the interpreter's settled title (frame 1920).
if ! command -v cargo >/dev/null; then
    echo "SKIP: cargo not found (the reference runs psx-machine)"; exit 0
fi
cargo build -q --release --manifest-path tools/reference/Cargo.toml --target-dir build/reference || exit 1
ref=build/reference/title_1920.ppm
[ -f "$ref" ] || build/reference/release/bof3-reference "$BOF3_DISC" 1920 "$ref" || exit 1
python3 tools/compare_vram.py "$build/vram.ppm" "$ref" --rect 320,0,704,512 --min 1.0 || { echo "FAIL: texture pages differ"; exit 1; }
python3 tools/compare_vram.py "$build/vram.ppm" "$ref" --rect 0,0,320,240 --min 0.98 || { echo "FAIL: the front buffer differs"; exit 1; }
python3 tools/compare_vram.py "$build/vram.ppm" "$ref" --rect 0,240,320,240 --min 0.98 || { echo "FAIL: the back buffer differs"; exit 1; }
echo "OK: the title screen matches the reference"
