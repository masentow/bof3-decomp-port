#!/usr/bin/env bash
# Headless soak: runs the game from boot for FRAMES frames with random pad input, one seed after
# another, and keeps the log of every run that does not exit cleanly.
#   tools/soak.sh DISC [FIRST_SEED] [FRAMES] [OUT_DIR]
set -u
disc=$1
seed=${2:-1}
frames=${3:-6000}
out=${4:-build/soak}
mkdir -p "$out"
export SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy
while :; do
    log="$out/seed-$seed.log"
    timeout $((frames / 20 + 120)) build/i686/bof3 --disc "$disc" --soak "$seed" \
        --dump-vram "$frames" "$out/last.ppm" >"$log" 2>&1
    status=$?
    if [ "$status" -eq 0 ]; then
        rm -f "$log"
    else
        echo "seed $seed: exit $status" | tee -a "$out/crashes.txt"
    fi
    seed=$((seed + 1))
done
