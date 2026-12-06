# Status

Checked 2026-12-07 against decomp `19ac47e` (the workspace pin) and PsyZ `00fb42e`. `make slice`
reproduces it.

## How far the game runs from source

- **Reached: the title screen**, from the disc image and from the extracted folder. Its VRAM matches
  the workspace interpreter (psx-machine running the retail code) at the PS1's 5-bit colour depth:
  texture pages and the front buffer 100%, the back buffer 99.1% (the blinking prompt).
- **Then:** with no input the game leaves the title for its attract scene and stops at the first
  call into `emi/scenario/scena16/00`, whose only unit does not build yet (a `static` definition
  after a non-static prototype, which the decomp lane is fixing).
- **Native code only.** Every call through a retail code address lands in a native body through the
  entry thunks; no original code runs. Calls that reached an image before the registry installed it:
  0 on the way to the title.
- **Game functions with no native body:** 2,890 of 11,543 (`bof3 --list-missing`), nearly all in the
  142 units that do not build as plain C yet.
- **Stubs hit on the way to the title:** `Exec` (the logo movie is skipped) and `SsSetRVol`;
  `SsSepSetDecrescendo` after it. Counted and listed at exit.

## Acceptance

Faithfulness is measured, not judged by eye. Each check grows with the milestones.

| check        | how                                                                                                                                                                              | state                       |
| ------------ | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------- |
| picture      | VRAM against psx-machine at the same point, 5-bit exact for uploads, a stated tolerance for drawn frames                                                                         | title: done (`make slice`)  |
| launch forms | the slice boots from the CUE and from the extracted folder                                                                                                                       | done                        |
| native only  | zero fallback hits and zero trap hits on the route                                                                                                                               | done to the title           |
| core         | address space, program images (install, window reuse, the trap, a wrong image), disc sources, PS-X EXE; no game data                                                             | `make check`, CI            |
| lockstep     | the same input script drives psx-machine and the port; game RAM (globals, heap, scratchpad) compared at frame boundaries, first divergence reported as frame, address and symbol | to build (`tools/lockstep`) |
| sound        | SPU register writes and key-ons compared as a stream, then a short waveform check                                                                                                | after sound                 |
| timing       | frame pacing against NTSC 59.94 Hz and the game's frame skipping, jitter reported, the limiter held on high-refresh monitors                                                     | to do                       |
| saves        | a save from the port loads in an emulator's card image and back, byte-identical blocks                                                                                           | after the memory card       |

Routes for lockstep, in order: boot to title, new game to the first controllable frame, the first
field map, the first battle, a menu open and close, a save and a load.

## Port code by adapter

Lines including comments, `wc -l`:

| adapter                                             | lines |
| --------------------------------------------------- | ----: |
| `address_space`                                     |    50 |
| `overlay_registry` + `call_hooks`                   |   240 |
| `call_redirect` (fault fallback, low-pointer reads) |   159 |
| `disc_source`                                       |   306 |
| `psx_exe`                                           |    58 |
| `config`                                            |    92 |
| `os` (POSIX + Windows)                              |   213 |
| `main` + `generated.h`                              |   170 |
| shim: `cd`                                          |   126 |
| shim: `gpu`                                         |   211 |
| shim: `kernel`                                      |    80 |
| shim: `missing` + `stubs`                           |   112 |

## Backlog, in order

1. **Units that do not build (decomp side).** The decomp lane is landing DECOMP-FIXES.md; each
   landing shrinks `cmake/unit_fixes.toml` and the dropped list.
1. **Lockstep oracle.** `tools/lockstep`: psx-machine and the port on one input script, RAM compared
   per frame. Then a scripted route past the title (start pressed from frame 900).
1. **Resident statics.** The 44 `static` functions of the executable and GAME.EMI #0 are not in the
   image table yet; overlays' are.
1. **Input, CD streams, sound** (SPU, VAB, SEQ through PsyZ; XA from the extracted folder needs
   PsyZ's read hook for XA, see below), **memory card** as files.
1. **Logo.** Build the LOGO executable as a module and run it through `Exec`.
1. **Start to finish.** Each divergence becomes a shim fix or a decomp-lane item.

## PC quality of life

Port layer only; each keeps the original look and timing by default.

| item                                                                                | state                   |
| ----------------------------------------------------------------------------------- | ----------------------- |
| first-run and wrong-disc message, one line                                          | done                    |
| settings file `bof3.toml` in the user's folder, portable mode                       | done (disc path)        |
| drop-in: a .cue argument or the extracted folder beside `bof3`                      | done                    |
| stub counter at exit; unserved call named with its caller, exit status 3            | done                    |
| window, fullscreen toggle (Alt+Enter), integer scaling with 4:3                     | window done; rest to do |
| pad hot-plug, default gamepad and keyboard mapping                                  | PsyZ default mapping    |
| pause on focus loss, clean exit, `--log` level                                      | to do                   |
| optional and off: internal resolution, fast-forward, screenshot, frame-time overlay | later                   |

## PsyZ notes (upstreamable, not filed)

- libcd raises no per-sector DataReady interrupt for `CdlReadN`; the port delivers them from its
  VSync hook at the drive's rate.
- XA and CD-DA read the CUE's track file directly; only data sectors go through `Psyz_CdSetReadCB`,
  so a host serving sectors itself (the extracted folder) gets no XA audio.
- `Psyz_CdSetReadCB`'s documentation says a negative return falls back to emulation; `CD_ready`
  treats it as a disk error.
- GPU and ordering-table records use PsyZ's widened layouts, not PsyQ 3.7's; the shim carries the
  retail-layout entry points.

## What the decomp must keep stable for the port

- `build/meson/compile_commands.json` lists every unit with its include folders.
- `build/meson/<image>.elf` exists for every image, with typed function symbols (sizes) and the
  retail bytes.
- `config/sdk/library-units.jsonl` marks SDK code ranges; `config/disc.toml` lists the disc files
  with LBA, size and SHA-1.
- `BOF3_PORT` selects the plain path (HAND_ASM models, no `INCLUDE_ASM`); MATCHING helpers stay
  under `#if defined(MATCHING)`.
- Names may change freely: the port generates every name it uses.
