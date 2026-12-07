# Handoff

State on 2026-12-07 at port `0725196`, built against decomp `a3f3144`. `docs/status.md` holds the
full numbers and the hack table; this page is how to pick the work up.

## State in numbers

| number                                                    | value                                                                                        |
| --------------------------------------------------------- | -------------------------------------------------------------------------------------------- |
| game functions with no native body                        | 0 of 12,352 (112 SDK copies in the skipped logo aside)                                       |
| furthest point reached                                    | first field map (Dauna Mine, area 24), random input                                          |
| frames in lockstep                                        | 0                                                                                            |
| units built through a shim / port patches / dropped units | 60 / 2 / 0                                                                                   |
| shims by kind                                             | declare 85, includes 11, hide 9, lvalue 9, hide_in 1, declare_first 1, 1 hand-written header |
| stubs hit on the route                                    | `Exec` (logo skipped), `SsSetRVol`, `SsSepSetDecrescendo`                                    |
| hazard sites (`tools/survey.py hazards`)                  | array bounds 327, return-type 86, cast-function-type 157                                     |

## Build, run, soak, diff

The decomp checkout is the workspace member `/home/rcorreia/projects/bof3/decomp` (the default
`BOF3_DECOMP_DIR`, `../bof3/decomp`). Other lanes move it; rebuild its ELFs before configuring.

```
cd /home/rcorreia/projects/bof3/decomp && make build JOBS=16      # refresh build/meson ELFs
cd /home/rcorreia/projects/bof3-decomp-port
make doctor                                                       # flags stale decomp ELFs
cmake --preset linux-x86 -DBOF3_DECOMP_DIR=/home/rcorreia/projects/bof3/decomp
ninja -j16 -C build/i686
python3 tools/shim_units.py --build build/i686                     # when units drop

export BOF3_DISC="/home/rcorreia/projects/bof3/decomp/inputs/external/Breath of Fire III (USA).cue"
export BOF3_TREE=/home/rcorreia/projects/bof3/decomp/build/disc
make check                                                        # format, build, lint, test, shims, slice
build/i686/bof3 --disc "$BOF3_DISC" --headless --out build/observe/run --seed 1001 \
    --frames 6000 --shot 1500,3000                                # report.json, log, PNGs
make soak DISC="$BOF3_DISC"                                       # failures: build/observe/soak/failures.tsv
make diff DISC="$BOF3_DISC" FUNC=Area_RunSetupIfNot SEED=1001 FRAMES=1200
```

`docs/observe.md` documents the options, exit codes (0 reached, 2 timeout or hang, 3 unserved, 4
fault) and the report schema.

## Divergence workflow: the area-24 case

1. Soak: every seed stopped with exit 2. The report's `stack`, put through
   `addr2line -f -i -e build/i686/bof3`, showed `Area_RunSetupChainBody` looping under
   `Game_EnterArea(24)`.
1. `make diff FUNC=Area_RunSetupStream SEED=1001`: retail MIPS returned and native code did not, so
   the fault lies below that call.
1. Going down the callees (`Area_RunSetupChainBody`, `Area_RunSetupRecord`, `Area_RunSetupIfNot`):
   `Area_RunSetupIfNot` returned 0x801F4579 natively and 0x801F457A on the PS1.
1. Cause: a `void` function called through a `u8* (*)(u8*)` cast. The PS1's v0 kept the cursor, but
   natively eax did not.
1. Fix: `patches/0002`, listed for the decomp in `DECOMP-FIXES.md` (`tools/survey.py fixes`).
   `tools/survey.py hazards` lists the class (return-type, cast-function-type).

## Mechanisms a newcomer would not guess

- **Patched copies:** `patches/*.patch` are applied at configure time to copies under
  `build/i686/gen/patched`. A patched header shadows the decomp's for every unit (the patched tree
  leads each unit's include path). A patch that no longer applies stops the configure.
- **Shim generator:** `tools/shim_units.py` writes `cmake/unit_fixes.toml` from compiler errors.
  `gen_image.py` probes each unit and applies an entry only when the unit fails without it.
- **Static aliases:** a static function that a retail table points at gets a global
  `bof3_static_<ADDR>` alias, through a generated forced include (`tools/resident_statics.py`).
- **Install on the EMI hook:** `PORT_EMI_ARCHIVE_LOADED()` calls `Port_EmiArchiveLoaded`, which runs
  `OverlayRegistry::Refresh`. The late-install fault fallback stays as a counter (`fallback_hits`)
  until lockstep routes show it never fires.
- **Watchdog:** with `--out` or `--headless`, 20 s without a frame samples the game thread (pc and
  code words on its stack) and exits 2.
- **Retail-code shadow:** `WriteHook` keeps the bytes it replaces; `--diff` snapshots put them back.

## Known traps

- Stale decomp ELFs: symbols go missing or `--list-missing` jumps (for example 171). Run
  `make build` in the decomp, then reconfigure.
- The decomp moves under you: units drop after renames. Run `shim_units.py`, then check
  `gen_image`'s "0 dropped".
- `--diff` counts no nested calls while a capture is armed; the Nth call means the Nth outermost
  one. Arguments that point to the host stack (`&cursor`) cannot be replayed in MIPS.
- GTE state is not in the snapshot, so a function that uses the GTE needs that state seeded first.
- zsh `noclobber`: redirect with `>|`.
- SDL ignores SIGTERM in a busy game; `timeout -s KILL` is what stops a hung run.

## Next steps, in order

1. A scripted `--input` route `new-game` (`routes/new-game/{input.txt,expect.toml}`), and lockstep
   boot → title → attract against psx-machine.
1. Triage the return-type and cast-function-type lists against the route
   (`/home/rcorreia/.cache/bof3-swarm/port-1206/RETURN-TYPE.txt`, `CAST-FUNCTION-TYPE.txt`).
1. Install from the `EMIModuleId` word at each window base instead of hash and scan.
1. Prune shims as the decomp's prototype PRs land; make an unused entry an error.
1. The rest of the observe surface: `tools/compare`, `make progress`, `routes/`, no-render-progress
   detector, named `--until` events.
1. Then: logging (SDL log, ring buffer, crash file), the Disc and Saves interfaces, the drop-in
   test, the bench.

## Open decisions

- PsyZ one-word-tag build option (PsyZ notes in `status.md`): needs the owner's go. Third-party
  patches stay at 0 until then. The PsyZ-header measurement is in `status.md`.
- Default dialect stays `gnu89` until the decomp's prototypes land. `gnu17` needs `-fpermissive`
  today (673 units otherwise).

## Briefs

- `/home/rcorreia/.cache/bof3-swarm/briefs/port-product.md`, `port-architecture.md`, `port-qol.md`
- `/home/rcorreia/.cache/bof3-swarm/port-study-1207/REPORT.md`
- Lane outputs: `/home/rcorreia/.cache/bof3-swarm/port-1206/` (`DECOMP-FIXES.md`, `BOUNDS.tsv`,
  hazard lists)
