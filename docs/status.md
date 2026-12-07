# Status

Checked 2026-12-07 against decomp `082c841` and PsyZ `00fb42e`. `make check` with `BOF3_DISC` set
reproduces the measured lines.

## Definition of done

"A fully working port end to end: all features, native, faithful, with improved rendering." Each
line has the test that decides it; a line passes only when its test runs in `make check` or CI.

State: **pass**, **partial** (the test exists and passes on part of the scope), **fail** (the test
exists and fails), **not started** (no test yet).

### 1. End to end

Acceptance: scripted input routes under lockstep at 1x, one per area of the game.

| line                                                | test                                                   | state       |
| --------------------------------------------------- | ------------------------------------------------------ | ----------- |
| boot to title                                       | `make slice`: title VRAM against psx-machine, CUE+tree | partial     |
| new game to the first field map                     | lockstep route `new-game`                              | not started |
| field, towns, world map                             | lockstep routes per chapter                            | not started |
| random and boss battles                             | lockstep route `battle`                                | not started |
| menus, shop, camp                                   | lockstep route `menus`                                 | not started |
| fishing and other minigames                         | lockstep route per minigame                            | not started |
| fairy village, masters and skills, dragon forms     | lockstep routes                                        | not started |
| cutscenes, movies (MDEC)                            | lockstep route with a movie                            | not started |
| XA and SEQ music, sound effects                     | SPU write stream against psx-machine                   | not started |
| save and load on memory cards                       | route saves, reloads, card bytes compared              | not started |
| every EMI loads with no disc swap                   | load each EMI entry, image installed                   | not started |
| game over, credits                                  | lockstep routes                                        | not started |
| editor and observe routes as extra coverage         | the decomp's routes replayed under lockstep            | not started |
| coverage: images exercised under lockstep (of 428)  | `tools/lockstep --coverage`                            | not started |
| coverage: functions executed natively at least once | `--coverage` counter per function                      | not started |

### 2. Native

| line                                        | test                                               | state                  |
| ------------------------------------------- | -------------------------------------------------- | ---------------------- |
| every game function has a native body       | `bof3 --list-missing` prints nothing               | fail: 23 (see numbers) |
| the bridge list is empty in a release build | release build refuses `--bridge`; bridge log empty | not started            |
| zero faults on the hot path                 | fault counter at exit is 0 on every route          | partial: 1 low read    |
| no original EMI code executed               | thunk-only pages; trap and fallback counters are 0 | pass to the title      |

### 3. Faithful

| line                                                    | test                                               | state       |
| ------------------------------------------------------- | -------------------------------------------------- | ----------- |
| frame pacing per video mode, the VSync counts waited on | `--bench` frame log against psx-machine's VSyncs   | not started |
| CD and XA timing the game depends on                    | sector delivery per VSync against the drive's rate | partial     |
| SPU reverb, ADSR, pitch as PsyZ gives them; gaps listed | SPU write stream, then a short waveform check      | not started |
| digital and analog pad, vibration if the game uses it   | input route under lockstep                         | not started |
| saves byte-compatible with .mcr/.mcd card images        | import, save, export, compare blocks               | not started |

### 4. Improved rendering

| line                                                           | test                                              | state       |
| -------------------------------------------------------------- | ------------------------------------------------- | ----------- |
| presentation: integer and aspect scaling, hi-DPI, vsync, sharp | options test plus a screenshot at each scale      | not started |
| VRAM reads and copies correct at 1x (transitions, captures)    | capture test per call site against reference VRAM | not started |
| the same effects correct at 2x and 4x, or fall back to 1x      | the capture tests at 2x and 4x, downsampled       | not started |
| internal resolution and enhancements, off by default           | screenshots at each setting; lockstep stays at 1x | not started |

### 5. Quality of life

Optional and off by default, except the presentation basics. See "PC quality of life" below.

## The three numbers

| number                                                              | before |                         now |
| ------------------------------------------------------------------- | -----: | --------------------------: |
| game functions with no native body (12,309 total; 112 logo SDK out) |  2,890 |                          23 |
| frames in lockstep on the route (boot, title, new game, field map)  |      0 |                           0 |
| hacks (the table below)                                             |      — | 60 shimmed units, 1 dropped |

The 23 are the 21 functions of `scena07/00/scenario_triggers.c`, the one unit no port-side shim can
build (a block-scope `static` function declaration), and 2 in the executable. `bof3 --list-missing`
lists them (135 with the logo's SDK copies).

## Hacks

Every mechanism the port needs beyond compiling the game and linking PsyZ. A new one lands only with
a row here and a way to zero. `make hacks` regenerates the table from the build and the last slice
log; `make shims CHECK=1` (in `make check`) fails when `cmake/unit_fixes.toml` holds an entry the
current decomp no longer needs.

<!-- hacks:begin (tools/hacks.py writes this table) -->

| kind                                              |       count | why it exists                                                                                                                                                                          | how it goes to zero                                                          |
| ------------------------------------------------- | ----------: | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------- |
| unit shim: `includes`                             |          11 | a header forced in first so a hidden name keeps its prototype                                                                                                                          | goes with its `hide`                                                         |
| unit shim: `hide_in`                              |           1 | two headers disagree (a matching-only `volatile` view against the plain one)                                                                                                           | the decomp keeps the matching view under `#if defined(MATCHING)`             |
| unit shim: `declare_first`                        |           1 | a header's inline body calls a `static` the unit defines later                                                                                                                         | the decomp declares it in that header                                        |
| unit shim: `declare`                              |          79 | a call before the unit's `static` definition (an implicit `int f()` in C89)                                                                                                            | the decomp's linkage work: a prototype ahead of first use                    |
| unit shim: `hide`                                 |           9 | the unit redeclares a header's name with another type or qualifier                                                                                                                     | one declaration in the decomp                                                |
| unit shim: `lvalue`                               |           9 | a cast view macro assigned through (cast as lvalue, a gcc 2.7 extension)                                                                                                               | the decomp's macro gives a dereferenced pointer: `(*(T*)&(X))`               |
| hand-written unit shim header                     |           1 | `party_cursor_view.h`: a unit-local view the generator cannot express                                                                                                                  | the decomp gives the name one declaration per byte width                     |
| PsyZ names renamed in its archive                 |          42 | PsyZ's GPU records are wider than PsyQ 3.7's; its versions move to `psyz_*`                                                                                                            | PsyZ serves PsyQ 3.7 layouts (upstream, with the owner's go)                 |
| SDK entry on retail layouts (struct-width bridge) |          36 | packets, ordering tables and DRAWENV in the game's 32-bit layout                                                                                                                       | as above; then these files go                                                |
| SDK entry PsyZ lacks, served by the port          |          13 | `ApplyMatrixSV`, `CdSearchFile`, `ChangeTh`, `CloseTh`, `EnterCriticalSection`, `ExitCriticalSection`, `GetSp`, `MulMatrix2`, `OpenTh`, `SetSp`, `SsSepPause`, `SsSepReplay`, `__main` | upstream each to PsyZ                                                        |
| stub: `Exec (logo movie skipped)`                 |           1 | should run LOGO.EXE (the logo movie) as a native module, then return; logs once when hit                                                                                               | implement it                                                                 |
| stub: `SsSepSetDecrescendo`                       |           1 | should fade one SEP sequence's volume down over a number of ticks; logs once when hit                                                                                                  | implement it                                                                 |
| stub: `SsSetRVol`                                 |           1 | should set the SPU reverb depth (left, right); logs once when hit                                                                                                                      | implement it                                                                 |
| stub: `SeAutoVol`                                 |           1 | should ramp a sound effect's volume over time; logs once when hit                                                                                                                      | implement it                                                                 |
| fault handler: low read                           |           1 | `EMI_NextEntry` (emi.c:329) reads 0x00000000; the host cannot map page 0                                                                                                               | a port-side shim of that read, or the decomp's fix                           |
| unit the port cannot build                        |           1 | `src/overlays/scenario/scena07/00/scenario_triggers.c`: scenario_triggers.c:13: invalid storage class for function ‘func_801FD610’                                                     | the decomp change in DECOMP-FIXES.md                                         |
| fault handler: call before refresh                | 1 mechanism | the game loads overlays itself; a call can arrive before the VSync refresh                                                                                                             | the EMI seam (`PORT_EMI_ARCHIVE_LOADED`) refreshes when a load ends          |
| thunk traps (`int3` after each entry thunk)       | 1 mechanism | stops a jump into the middle of a function or a call with no native body, by name                                                                                                      | stays as a diagnostic; never hit on a passing route                          |
| fixed-address memory (RAM, scratchpad)            |  2 mappings | retail data holds absolute PS1 pointers                                                                                                                                                | inherent to the 32-bit host form; `docs/architecture.md` has the later forms |
| prelude macro (`KERNEL_RAM` to KSEG0)             |           1 | the kernel block's physical address is in the host's unmappable first 64 KB                                                                                                            | the decomp's `KERNEL_RAM` uses KSEG0                                         |
| kernel RAM seeded (TCB table pointer)             |           1 | the game reads the BIOS's thread table pointer                                                                                                                                         | stays: it is BIOS state, not game code                                       |
| overlay statics globalised (objcopy prefix)       | 1 mechanism | a retail table may point at a `static`; overlays share names                                                                                                                           | stays: it is how one binary holds 412 overlays                               |
| patches to third-party code                       |           0 | PsyZ, SDL3, toml++ and minicoro are used at their pinned commits                                                                                                                       |                                                                              |
| environment                                       |           3 | i686 multilib toolchain with 32-bit OpenSSL; uv for the pinned formatters; a decomp checkout built at the same commit (its `build/meson` ELFs)                                         | `make doctor` checks them; static OpenSSL drops the 32-bit library           |

<!-- hacks:end -->

## Owner criteria

### Simple

| measure                             | target            | now                                                           |
| ----------------------------------- | ----------------- | ------------------------------------------------------------- |
| lines per layer                     | about 600 or less | os 94, core 547, disc 571, dev 437, sdk 820, game 31, app 233 |
| mechanisms with two implementations | 0                 | 0 (threads: minicoro only)                                    |
| files over 300 lines                | 0 in `src/`       | 0 in `src/`; `tools/gen_image.py` 327                         |
| clang-tidy findings                 | 0                 | 0 (191 before the quality pass)                               |

`sdk` is over: it is one file per PsyQ library the port serves, and the GPU's 36 retail-layout entry
points alone are 367 lines.

### Performant

`--bench` reports these; not started.

- frame CPU time (mean, 99th percentile);
- time from start-up to the title;
- overlay install time (per Refresh that installs);
- faults on the hot path (0 once the EMI seam lands);
- release flags (`-O2`, no debug diagnostics).

### Just works

| item                                                                                                                    | state                             |
| ----------------------------------------------------------------------------------------------------------------------- | --------------------------------- |
| one clear message (SDL message box and log) for a wrong disc, a missing GPU feature, an unserved function, a bad config | log only                          |
| gamepad hot-plug                                                                                                        | PsyZ default                      |
| window resize, fullscreen, hi-DPI                                                                                       | not started                       |
| saves in the per-user folder                                                                                            | not started                       |
| `bof3 --doctor`                                                                                                         | not started                       |
| drop-in: one static executable beside an extracted tree or a .cue/.bin                                                  | partial: dynamic SDL3 and OpenSSL |
| an extracted tree in any case, with or without `;1`                                                                     | pass (`make test`)                |
| never writes into the disc folder; read-only locations work                                                             | pass (nothing writes there)       |

### Easy to work on

- one command per job: `make setup`, `build`, `run DISC=…`, `check`, `test`, `lint`, `format`,
  `missing`, `shims`, `survey`;
- formatting and lint by tool, checked in CI;
- layers as CMake targets: a layer sees only the headers of what it links.

## How far the game runs from source

- **Reached: the title screen**, from the disc image and from the extracted folder. Its VRAM matches
  psx-machine running the retail code at the PS1's 5-bit colour depth.
- **Then:** with no input the game leaves the title for its attract scene and faults in
  `Area_FindOverlappingActor` (`area_scene_record.c:65`). The bridge and the per-function
  differential test are the planned way to find the first wrong function.
- **Stubs hit on the way to the title:** `Exec` (the logo movie is skipped) and `SsSetRVol`.

## Backlog, in order

1. The 4 units that do not build, port-side.
1. Resident statics: the `static` functions of the executable and GAME.EMI #0 in the image table,
   with a test.
1. Bridge (`--bridge`, never in a release): an interpreter runs functions with no native body and
   logs them.
1. The attract-scene crash, with the bridge and the per-function differential test.
1. Lockstep: `tools/lockstep`, psx-machine and the port on one input script, RAM compared per frame.
1. The route: new game to the first field map.
1. Input and quality of life; presentation; sound.
1. VRAM transition audit, in parallel once lockstep captures exist.

## Quality of life

The owner's product brief: the order is runs, then just works, then faithful, then quality of life,
which never delays "runs". Every item is optional, and none changes game logic or memory: the game's
C is untouched and QOL lives in the adapters.

| tier                           | QOL                                                                                                                                                                                                                                                                                                                         | where it lives             | state                              |
| ------------------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------- | ---------------------------------- |
| A (with "just works")          | keyboard and any SDL gamepad, hot-plug, a sensible default map, rebinding in bof3.toml and an in-window overlay; Alt+Enter and borderless fullscreen; integer and aspect-correct scaling; hi-DPI; vsync; pause on focus loss; quit and reset hotkeys                                                                        | app and SDL3/PsyZ settings | PsyZ default map; rest not started |
| B (after the first field map)  | internal resolution 2x to 8x (effects that read VRAM stay correct or fall back to 1x); dithering toggle; fast-forward (hold or toggle) and frame limiter; skip logo and movies; per-user or portable saves; memory-card import and export; screenshots                                                                      | video and timing adapters  | `--internal-res` only              |
| C (after the story route runs) | save states (the mapped RAM and adapter state) with optional rewind; analog stick to d-pad options and vibration if the game uses it; texture filtering, perspective-correct texturing, sub-pixel precision; widescreen only if culling allows; turbo text and battle speed by frame skipping only, never by patching logic | tested per feature         | not started                        |

## PsyZ notes (upstreamable, not filed)

- libcd raises no per-sector DataReady interrupt for `CdlReadN`; the port delivers them from its
  VSync hook at the drive's rate.
- XA and CD-DA read the CUE's track file directly; only data sectors go through `Psyz_CdSetReadCB`,
  so a host serving sectors itself (the extracted folder) gets no XA audio.
- `Psyz_CdSetReadCB`'s documentation says a negative return falls back to emulation; `CD_ready`
  treats it as a disk error.
- GPU and ordering-table records use PsyZ's widened layouts, not PsyQ 3.7's; the SDK layer carries
  the retail-layout entry points.

## What the decomp must keep stable for the port

- `build/meson/compile_commands.json` lists every unit with its include folders.
- `build/meson/<image>.elf` exists for every image, with typed function symbols (sizes) and the
  retail bytes.
- `config/sdk/library-units.jsonl` marks SDK code ranges; `config/disc.toml` lists the disc files
  with LBA, size and SHA-1.
- `BOF3_PORT` selects the plain path (HAND_ASM models, no `INCLUDE_ASM`); MATCHING helpers stay
  under `#if defined(MATCHING)`.
- Names may change freely: the port generates every name it uses.
