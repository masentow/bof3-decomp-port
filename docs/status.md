# Status

Checked 2026-12-07 against decomp `8262f1a` and PsyZ `00fb42e`. `make check` with `BOF3_DISC` set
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

| line                                        | test                                               | state                   |
| ------------------------------------------- | -------------------------------------------------- | ----------------------- |
| every game function has a native body       | `bof3 --list-missing` prints nothing               | fail: 342 (see numbers) |
| the bridge list is empty in a release build | release build refuses `--bridge`; bridge log empty | not started             |
| zero faults on the hot path                 | fault counter at exit is 0 on every route          | partial: 1 low read     |
| no original EMI code executed               | thunk-only pages; trap and fallback counters are 0 | pass to the title       |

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

| number                                                              | before |                  now |
| ------------------------------------------------------------------- | -----: | -------------------: |
| game functions with no native body (12,309 total; 112 logo SDK out) |  2,890 |                  342 |
| frames in lockstep on the route (boot, title, new game, field map)  |      0 |                    0 |
| port-side shims                                                     |      — | 256 (by kind, below) |

The 342 are in the 4 units that do not build yet: `area030/04` (237), `menu/start/08` (72),
`scena03/00` (31) and 2 in the executable. `bof3 --list-missing` lists them (454 with the logo's SDK
copies).

## Port-side shims by kind

The game's C is compiled as is; a shim changes how a unit is compiled or what an SDK name resolves
to, never the unit's text.

| kind                                                     | count | where                      |
| -------------------------------------------------------- | ----: | -------------------------- |
| unit shim: `declare` (a prototype before its first use)  |   176 | `cmake/unit_fixes.toml`    |
| unit shim: `hide` (a header's clashing declaration)      |     8 | `cmake/unit_fixes.toml`    |
| unit shim: `includes` (a header forced in)               |     9 | `cmake/unit_fixes.toml`    |
| unit shim: `lvalue` (a cast macro used as an lvalue)     |     7 | `cmake/unit_fixes.toml`    |
| hand-written unit shim header                            |     1 | `cmake/unit_fixes/`        |
| SDK entry on PsyQ 3.7 layouts (GPU packets, OT, DRAWENV) |    36 | `src/sdk/gpu*.cpp`         |
| SDK entry: CD (`CdSearchFile` over the disc layer)       |     1 | `src/sdk/cd.cpp`           |
| SDK entry: kernel threads and critical sections          |     7 | `src/sdk/kernel.cpp`       |
| SDK entry implemented from its documented behaviour      |     5 | `src/sdk/missing.cpp`      |
| SDK stub (counted at exit)                               |     4 | `src/sdk/missing.cpp`      |
| PsyZ names renamed so the retail-layout entries win      |     — | `src/sdk/psyz_renames.txt` |

The 200 unit-shim entries cover 128 units. The build applies an entry only when its unit fails
without it and warns when one is unused, so the count falls as the decomp lands fixes.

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

## Low reads the fault handler still rebases

1. `EMI_NextEntry` (`src/engine/emi/loader/emi.c:329`): `*D_80146848 < slot` reads address 0 once at
   boot, before the TOC pointer is set.
1. `Area_DrawGridActors` (`src/engine/area/map/area_scene_draw.c:175`): reads 0x32 on the
   attract-scene crash path; probably a symptom of the crash, not a retail read.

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

## PC quality of life

Port layer only; each keeps the original look and timing by default.

| item                                                                                | state                   |
| ----------------------------------------------------------------------------------- | ----------------------- |
| first-run and wrong-disc message                                                    | log only                |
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
