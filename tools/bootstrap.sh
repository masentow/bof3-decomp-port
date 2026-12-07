#!/usr/bin/env bash
# Fetches PsyZ and toml++ at their pinned commits, and the SDL3 PsyZ builds against.
set -euo pipefail
cd "$(dirname "$0")/.."
git submodule update --init third_party/psyz third_party/tomlplusplus third_party/minicoro
git -C third_party/psyz submodule update --init external/SDL
