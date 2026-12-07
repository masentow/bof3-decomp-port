# bof3-decomp-port

A native PC port of Breath of Fire III (PlayStation, USA, SLUS-00422) built from the matching
decompilation, with [PsyZ](https://github.com/Xeeynamo/psyz) standing in for the PlayStation SDK and
hardware.

**Scope.** The minimum that runs the faithful game from source, start to finish: boot, overlays,
picture, input, CD reads and streams, sound and music, memory card as files. Out for now: enhanced
resolution, filters, widescreen, remapping UI, fast-forward, screenshots, mods, performance work
beyond full speed. How far it runs today: [docs/status.md](docs/status.md). Why it is built this
way: [docs/architecture.md](docs/architecture.md).

## Owner rules

- **The game stays C and as original as possible.** The decompiled sources compile unmodified,
  straight from the decomp checkout. C++20 lives only around the game, behind `extern "C"`.
- **Portability is solved around the game.** A change in the game is the last resort: the smallest
  macro-level change in the decomp, bytes unchanged, proposed to the decomp lanes, never made here.
- **Nothing blocks a later C++ move.** The port adds no C that C++ rejects.
- **MVP first.** The faithful game, nothing removed. Quality of life lives in the port layer and is
  off by default wherever it changes look or timing.

## Run it

No install step and no configuration: point `bof3` at your own copy of the game.

```sh
bof3 "Breath of Fire III (USA).cue"   # the disc image (or drop the .cue on bof3)
bof3 --disc /path/to/extracted        # a folder with SYSTEM.CNF, SLUS_004.22 and BIN/
bof3                                  # looks beside bof3, then in the current folder
```

The disc is searched in that order, then at `disc = "..."` in `bof3.toml` in the user's config
folder (or beside `bof3` when a `portable.txt` marker is there). On start the port checks the size
and SHA-1 of `SYSTEM.CNF` and `SLUS_004.22`; a wrong disc or region gets one line saying so. This
repository holds no game data and never will.

## Build

```sh
make setup     # PsyZ, SDL3, toml++ and minicoro at their pinned commits
make build     # build/i686/bof3 (with BOF3_DECOMP_DIR=<built decomp>); the port core alone otherwise
make check     # format check, build, tests; the slice too when BOF3_DISC is set
make doctor    # what is missing
BOF3_DISC=game.cue BOF3_TREE=extracted/ make slice   # run the game from source and check it
```

Linux needs a 32-bit toolchain (`gcc -m32`, 32-bit OpenSSL and the X11 or Wayland, Vulkan and ALSA
or PipeWire development libraries), CMake 3.21 or newer, Ninja, Python 3.11 or newer and `uv` (for
the pinned formatters).

## Operating systems

The port reproduces the PS1 memory map, so it runs as a 32-bit x86 process with memory at
0x80000000.

- **Linux i686**: works today (an x86_64 machine with multilib).
- **Windows x86**: a 32-bit process, linked large-address-aware so 0x80000000 is user space.
  `src/platform/os_windows.cpp` maps it with `VirtualAlloc`, makes installed code executable with
  `VirtualProtect` and reports traps through a vectored exception handler; the call path itself
  needs no exception handling (see the architecture). CI builds the port core with MinGW-w64; the
  game build on Windows is not tried yet.
- **macOS**: no 32-bit processes since 10.15, so this form cannot run there. Another route (wasm, or
  ILP32 work in the decomp) is in the architecture's "Later".

## Architecture

The game is the decomp's C, compiled as is. It calls PsyQ by name; each name resolves to PsyZ or to
a bridge in `src/shim`, nothing in between. Around it, a thin core with one file pair per job:

- `address_space`: PS1 RAM at 0x80000000 and the scratchpad at 0x1F800000, the only memory the game
  addresses directly.
- `overlay_registry` + `call_hooks`: which native module backs which program image in RAM. When an
  image's retail code is in RAM (every function checked by hash), each function entry gets a jump to
  its native body and the rest a trap, so calls through retail function pointers land in native
  code. Original code never runs.
- `call_redirect`: what is left for faults: a call into a window loaded since the last refresh,
  reads through low pointers, and one clear line for anything unserved.
- `disc_source`: one interface, two back ends (the CUE/BIN image, the extracted folder).
- `psx_exe`: the PS-X EXE loader. `config`: the settings file and the disc search.
- `os`: the only OS-specific code (fixed mapping, page protection, the fault hook, fibers).
- `main`: start-up, then the game's own `SYS_Main`.
- `src/shim`: `cd` (sector interrupts, the disc source as PsyZ's sector reader), `gpu` (the PsyQ 3.7
  packet and ordering-table layouts), `kernel` (threads as fibers), `missing` (SDK calls PsyZ lacks,
  and the counted stubs).

Generated tables (program images and functions, the disc layout) are written under `build/*/gen`
from the decomp at build time, never committed.

## What the port reads from the decomp

The contract: `build/meson/compile_commands.json` (the units and their include folders),
`build/meson/*.elf` (each image's symbols, sizes and retail bytes for the hashes), `src/` and
`include/` (compiled as is, with `include/psyq` and `include/psx/mem.h`),
`config/sdk/library-units.jsonl` (which code is SDK), `config/symbols/*.toml` (SDK provenance) and
`config/disc.toml` (the disc layout and identity hashes). Names are generated from these, never
written into the port.

## Licence

Not chosen yet; the owner decides. PsyZ's terms apply to what it contributes: MPL-2.0 for the
library sources (`psyz/src/psyz`, `psyz/src/platform`), MIT for its PsyQ decompilation and tools,
and no licence for `psyz/include`. toml++ is MIT; minicoro is public domain (Unlicense) or MIT-0.
