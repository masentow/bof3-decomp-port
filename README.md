# bof3-decomp-port

A native PC port of Breath of Fire III (PlayStation, USA, SLUS-00422) built from the
matching decompilation, with [PsyZ](https://github.com/Xeeynamo/psyz) standing in for the
PlayStation SDK and hardware.

## Owner rules

- **The game stays C and as original as possible.** The decompiled sources compile
  unmodified, straight from the decomp checkout, so the port follows the decomp's own
  cleanup and keeps upstream changes for free. C++ lives only around the game, behind
  `extern "C"`.
- **Portability is solved around the game.** In order: headers the port puts first on the
  include path, the shim and PsyZ side, the loader and address space, generated tables. A
  change in the game is the last resort: the smallest macro-level change in the decomp,
  bytes unchanged there, listed in [docs/status.md](docs/status.md) for the decomp lanes.
- **Nothing blocks a later C++ move, nothing depends on it.** The port adds no C that C++
  rejects.
- **MVP first, least invasive, pleasant on PC.** The MVP is the faithful game, start to finish,
  with nothing in its logic removed or altered. The code around it is plain modern C++
  (C++20: clear ownership, small modules, no exceptions or RTTI across the C boundary).
  Quality-of-life features live in the port layer only and default to off, or to the
  original behaviour, wherever they change look or timing.

## What you need

- **Your own disc image** of Breath of Fire III (USA), as a CUE sheet with its BIN tracks.
  This repository holds no game data and never will. Nothing derived from the retail
  bytes is committed.
- **The decomp checkout**, configured and built (its `build/meson` holds the unit list and
  the image ELFs the generators read). Default location `../bof3/decomp`; set
  `BOF3_DECOMP_DIR` to use another.
- Linux with a 32-bit toolchain: `gcc`/`g++` with `-m32` (gcc-multilib), 32-bit
  development libraries for X11 or Wayland, Vulkan and ALSA or PipeWire, CMake ≥ 3.21,
  Ninja and Python ≥ 3.11. The port builds for a 32-bit host because it reproduces the
  PS1 address space (see [docs/feasibility.md](docs/feasibility.md), section 4).

## Build and run

```sh
tools/bootstrap.sh          # PsyZ submodule at its pinned commit, plus its SDL3
make                        # configure (cmake/i686-linux.cmake) and build build/i686/bof3
build/i686/bof3 --disc "/path/to/Breath of Fire III (USA).cue"
BOF3_DISC=/path/to/game.cue make slice   # the scripted slice checks
```

The disc path can also come from `$BOF3_DISC` or a `disc = ...` line in
`~/.config/bof3-port/bof3.ini`. Without one, the program says how to set it.

How far it gets today, and what comes next: [docs/status.md](docs/status.md).

## Layout

| path | what |
| --- | --- |
| `src/platform/` | C++: entry, PS1 address space, disc (CUE + ISO 9660), PS-X EXE loader, config, call dispatcher |
| `src/shim/` | C++: the SDK calls PsyZ does not serve on retail layouts (GPU packets and ordering tables, threads, CD sector interrupts, missing calls) |
| `src/shim/psyq37/` | headers ahead of the decomp's PsyQ 3.7 headers on the game's include path, and the forced-include prelude |
| `src/shim/include/` | PsyZ-header mode, used only by the compile survey |
| `tools/` | generators (`gen_image.py`: unit list, address script, dispatch table) and the Phase 0 surveys |
| `config/blocked_units.txt` | game units that do not compile yet, each with the decomp-side fix |
| `third_party/psyz` | PsyZ, a submodule at a pinned commit |

## Licence

Not chosen yet; the owner decides. PsyZ's terms apply to what it contributes: MPL-2.0 for the
library sources (`psyz/src/psyz`, `psyz/src/platform`; file-level copyleft), MIT for its PsyQ
decompilation (`decomp/`) and for its tools and samples, and no licence for `psyz/include`
(its root LICENSE lists it as unlicensed).
