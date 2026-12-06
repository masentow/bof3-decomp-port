# Status

Checked 2026-12-06 against decomp `0942800` and PsyZ `00fb42e`; `make slice` reproduces it.

## Works

- **Build.** `make` configures CMake for i686, builds PsyZ and its SDL3, generates the unit
  list, the address script and the dispatch table from the decomp, and links `bof3`. The
  executable and `game/00` link: 364 of 369 game units, compiled unmodified as gnu89; 2,019
  globals pinned at their PS1 addresses; 1,356 functions in the dispatch table.
- **First run.** Without a disc, the program explains how to point at one (flag, environment
  or config file) and exits with status 2.
- **Load.** `SLUS_004.22` is read from the user's CUE/BIN and placed at `0x80096800` in mapped
  PS1 RAM.
- **Boot.** `stup2` and `SYS_Main` run natively: runtime init, `ResetGraph`, the SDL3 window
  (Vulkan; headless with `SDL_VIDEO_DRIVER=offscreen`), the four cooperative game threads on
  fibers, the main loop's `VSync`/`DrawOTag`/`ClearOTagR` through the shim, the frontend
  thread.
- **Disc streaming.** The game's own EMI loader and CD state machine stream the frontend
  archives through PsyZ's CD emulation, with per-sector interrupts from the shim. Calls
  through retail handler tables (MIPS addresses) reach native code through the fault
  dispatcher.
- **Stops at** the first call into an overlay: `0x801D0C04`, `Title_Update` in GAME.EMI #1
  (the title screen). Nothing is drawn yet: VRAM is empty at that point.

## Stubbed or skipped

| what | where | effect |
| --- | --- | --- |
| `Exec` | `src/shim/missing.cpp` | the logo movie (LOGO executable) is skipped |
| `SsSepSetDecrescendo`, `SsSetRVol`, `SeAutoVol` | `src/shim/missing.cpp` | log once, do nothing |
| `GetSp`/`SetSp` | `src/shim/kernel.cpp` | the scratchpad stack switch is a no-op (the host stack stays) |
| thread stacks and `gp` | `src/shim/kernel.cpp` | the PS1 stack addresses are ignored; fibers use native stacks |
| PsyZ stubs the game calls | PsyZ | `PadStop`, `StCdInterrupt`, `SeAutoPan`, `_bu_init` |
| the dispatcher on Windows | `src/platform/dispatch.cpp` | Linux only so far |
| 5 game units | `config/blocked_units.txt` | not compiled; their functions are missing until the decomp fixes below land |

## Backlog, in order

Sizes: S ≈ a day, M ≈ a week, L ≈ several weeks.

1. **Overlays (L).** The next step, and it blocks everything after the title.
   - Globalise each image's static functions under an image-unique name (`objcopy` on the
     image's objects), so the dispatch table can name them (S).
   - Build every overlay image as a PsyZ module with its own address script.
   - When an address in a shared window is called, find the image by hashing the loaded
     MIPS bytes against the image's functions, open its module and dispatch.
   - Start with `game/01` (title), then `game/02+`, `etc/start`, field and battle.
2. **GPU first frame (M).** Check the shim's packet walk against what PsyZ draws: the title's
   `LoadImage` uploads and sprites, `PutDispEnv`, and the double-buffer swap. The test is a
   VRAM dump that matches the console.
3. **Static or stack GPU packets (S).** Packets outside PS1 RAM lose their upper address bits
   in a 24-bit link. Scan local prim variables, and if any exist, map a host arena for them
   or keep their address bits.
4. **Logo (M).** Build the LOGO executable as a module and run it through `Exec`, MDEC movie
   included.
5. **Sound (M).** Implement the four libsnd calls (`SsSepSetDecrescendo`, `SsSetRVol`,
   `SeAutoVol`, `SeAutoPan`) and check the SEQ/VAB path against PsyZ's SPU.
6. **The 5 blocked units (S, decomp side).** See the decomp list below.
7. **Memory card (M).** `_bu_init` and libcard through PsyZ, with saves as card images in the
   user's data folder.
8. **Windows (M).** A vectored exception handler for the dispatcher, Win32 fibers,
   `VirtualAlloc` at fixed addresses (`/LARGEADDRESSAWARE`), and an MSVC or MinGW i686 build.
9. **Dispatch cost (S, measure first).** Count faults per frame in field and battle; if they
   cost frame time, cache a patched call site or build a trampoline table.
10. **Start to finish (L).** Play through. Each crash or divergence becomes a shim fix or a
    decomp-lane item.
11. **64-bit form (L, long term).** Waits on the decomp's typed data track. See feasibility
    section 4, "Alternatives rejected".

## PC quality of life

Port layer only. Each item is off, or keeps the original behaviour, by default wherever it
changes look or timing. Ordered by value for cost.

| # | item | size | state |
| --- | --- | --- | --- |
| 1 | clear first-run message when the disc is missing | S | done |
| 2 | config file (`bof3.ini` in the user's config folder) | S | done (disc path only) |
| 3 | window from PsyZ/SDL3; fullscreen toggle | S | window done; toggle to do |
| 4 | keyboard and any SDL3 gamepad (PsyZ input); remapping in the config | S | PsyZ default mapping; remapping to do |
| 5 | clean exit (window close, `Psyz_QuitRequested`) and pause on focus loss | S | to do |
| 6 | frame pacing at the original rate: NTSC 59.94 Hz fields, `VSync(2)` → 29.97 fps game logic | S | PsyZ paces VSync to the monitor; check NTSC timing |
| 7 | integer scaling and aspect options, 4:3 kept | S | to do (PsyZ video options) |
| 8 | saves as plain files: memory-card images on disk | M | with backlog 7 |
| 9 | fast startup (skip the logo by option; disc read rate option) | S | logo skipped for now by necessity |
| 10 | internal resolution (`Psyz_VideoSetInternalResolution`) | S | to do |
| 11 | screenshots (`Psyz_VideoAllocVramDump`; display area) | S | full-VRAM dump exists as `--dump-vram` |
| 12 | optional fast-forward (unlocked VSync and CD rate) | S | to do |

## For the decomp lanes

Each fix is at the declaration or macro level, with bytes unchanged. Until a fix lands, the
port works around it as the "Port" column says.

| file | problem | smallest fix | port today |
| --- | --- | --- | --- |
| `include/psx/mem.h` `KERNEL_RAM` | physical `0x100` is unmappable on a host | under `BOF3_PORT`, use the KSEG0 mirror `0x80000100` | forced-include prelude redefines it |
| `src/engine/slus/slus.h` `g_CurrentActor` view | cast as lvalue (GCC 2 extension) in `area_party_update.c` | `(*(u8**)&g_CurrentActor)` | unit blocked |
| `src/engine/cd/lz77/lz77_decode_begin.c` | the HAND_ASM model uses `unk0C`, now `unk_0C` | update the model | unit blocked |
| `include/slus/data.h` `g_CharSlot` (`actor_owner_run_data_3.c`) | `const` in the definition, not in the header | one declaration | unit blocked |
| `src/engine/actor/ops/script_ops_stage.c` | int assigned to union `Coord` | assign the union's integer member | unit blocked |
| `src/engine/game/00/game_00.h` `g_GameAreaId` (`actor_spawn_from_def_row.c`) | `volatile` in one header only | one declaration | unit blocked |
| everywhere else | 192 static-after-extern sites in 107 units, and the rest of the 145-unit list | feasibility section 2, "Game-side compile errors" | overlays not built yet |
