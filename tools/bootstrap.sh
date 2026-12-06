#!/usr/bin/env bash
# Fetches PsyZ at its pinned commit and the SDL3 it builds against.
set -euo pipefail
cd "$(dirname "$0")/.."
git submodule update --init third_party/psyz
git -C third_party/psyz submodule update --init external/SDL
