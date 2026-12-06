# bof3-decomp-port: feasibility (Phase 0)

Measured 2026-12-06 on the decomp at `0942800` (all game functions match) and PsyZ at
`00fb42e` (2026-11-21). Every number below comes from a script in the port repo
(`tools/survey/*.py`, `tools/units.py`), run against the decomp's own Meson build
(`build/meson/compile_commands.json` and the 428 linked image ELFs). Raw outputs:
`bof3-decomp-port/build/survey/`.

## Owner rules this plan follows

- The game stays C and as original as possible: the decompiled sources compile unmodified
  from the decomp checkout. C++ (C++20) lives only around the game: platform, loader, shim,
  tooling glue, behind `extern "C"`.
- A portability problem is solved in the layer around the game first: headers the port puts
  first on the include path, the shim and PsyZ side, the loader and address space, a
  generated table. A game-side change, when unavoidable, is the smallest macro-level change
  in the decomp, bytes unchanged there, and is listed for the decomp lanes.
- Nothing the port adds is C that C++ rejects, so a later move of game code to C++ stays open.

## 1. The game as the port sees it

| What | Count |
| --- | --- |
| program images (exe, logo exe, EMI overlays) | 428 (414 with C) |
| game C translation units (matching build, `src+` objects) | 1,651 |
| units in `exe/slus_004_22` / `emi/etc/game/00` / `exe/logo` | 181 / 188 / 9 |
| function symbols in the image ELFs | 12,519 |
| distinct load addresses | 13; seven windows are shared: `0x801F2C00` by 200 images, `0x801EEC00` by 128, `0x800C1800` by 35, `0x801F6C00` by 20, `0x801CE400` by 19, `0x801D0C00` by 18 |
| `bin` rows (asset blobs linked back from the disc) | 1,100 rows, 1,898,706 bytes |
| SDK units the retail exes link (PsyQ 3.7 objects) | 732 (492 exe, 236 logo; 4 still assembly) |

## 2. SDK surface (`tools/survey/sdk_surface.py`)

The game's C (and the non-PsyQ headers) uses 241 distinct PsyQ names (198 functions, 43
macros) at 9,252 sites. PsyZ today (built for i686, `nm libpsyz.a`, stub = body logs
`NOT_IMPLEMENTED`):

| library | names | uses | PsyZ provides | stub | missing |
| --- | ---: | ---: | ---: | ---: | ---: |
| libgpu | 71 | 5,259 | 71 | 0 | 0 |
| libgte | 36 | 3,111 | 33 | 0 | 3 |
| libc (host C library) | 10 | 484 | 9 | 0 | 1 (`ABS` macro) |
| libsnd | 37 | 96 | 31 | 0 | 6 |
| libapi (kernel) | 27 | 81 | 20 | 1 | 6 |
| libcd | 25 | 63 | 24 | 1 (`StCdInterrupt`) | 0 |
| libgte inline GTE macros | 8 | 59 | 8 | 0 | 0 |
| game-only SDK declarations (`psx/psyq.h`) | 7 | 53 | 2 | 1 | 4 |
| libetc | 7 | 22 | 6 | 1 (`PadStop`) | 0 |
| libspu | 8 | 15 | 7 | 0 | 1 |
| libpress | 5 | 9 | 5 | 0 | 0 |

The gap is the shim's own work, 20 functions and one macro, plus four PsyZ stubs the game
calls (`PadStop`, `StCdInterrupt`, `SeAutoPan`, `_bu_init`):

- kernel threads: `OpenTh`, `ChangeTh`, `CloseTh` (the game's 4-slot cooperative scheduler in
  `SYS_ThreadRun`), `GetSp`/`SetSp` (`Area_SceneDraw` moves the stack into the 1 KB
  scratchpad: a no-op on the host), `Exec` (runs the logo executable).
- libgte: `MulMatrix2` (14 uses), `ApplyMatrixSV` (4), `csqrt` (1). PsyZ has them in its
  PsyQ decomp but does not build them.
- libsnd: `SsSepPause`, `SsSepReplay`, `SsSepSetDecrescendo`, `SsSetRVol`; `SsSetAutoKeyOffMode`
  and `SsUtAutoVol` the game defines itself (`src/engine/sdk/`), with `SpuInit`, `SsUtAutoPan`,
  `SsUtReverbOff`, `stup2`, `__main` and the logo's `DecDCTvlcSize`: those seven must not also
  come from PsyZ.
- libspu macro `SPU_KEYCH`; game-only `SeAutoVol`, `SeAutoPan` (stub), `_bu_init` (stub).
- `ABS` (PsyQ 3.7 `abs.h` macro, 51 uses): a one-line shim define.

Beyond the calls the game makes itself, the retail executables link 526 SDK functions; PsyZ
provides 399, stubs 8, lacks 119. Those are SDK internals the port does not call.

### Layouts: which SDK headers the game should see (`tools/survey/sdk_layouts.py`)

PsyZ, built as the library (`__psyz`), widens every GPU packet header to two words
(`O_TAG` = `tag` + `len`). On a 32-bit host, 28 of 50 SDK records change size, all of them GPU
packets: `DR_ENV` 64→68, `DRAWENV` 92→96, `DR_MODE` 12→16, `POLY_FT4` 40→44, `SPRT` 20→24 and
the rest of the `POLY_*`/`LINE_*`/`SPRT*`/`TILE*`/`DR_*` family. Every other record the game
passes (RECT, DISPENV, MATRIX, VECTOR, SVECTOR, CVECTOR, CdlLOC, CdlFILE, CdlFILTER,
SpuCommonAttr, SpuVoiceAttr, VabHdr, ProgAtr, VagAtr, TIM_IMAGE ...) is identical.

Compiling all 1,651 units (`tools/survey/compile_survey.py`, `-fsyntax-only`, unmodified
sources, `-DBOF3_PORT`, no `-DMATCHING`):

| mode | units failing | unique error sites | what fails |
| --- | ---: | ---: | --- |
| gcc -m32 gnu89, PsyZ headers (`__psyz`) | 1,539 | 244 | 3 layout asserts in shared headers (`GfxFrame` holds a `DRAWENV`, `PanelQuadPrim` a `POLY_FT4`) fail every unit that includes them, plus the game-side list below |
| gcc -m32 gnu89, the decomp's PsyQ 3.7 headers + port shim | **145** | 239 | only the game-side list below |
| gcc -m64 gnu89, PsyQ 3.7 headers | 1,651 | 908 | 262 layout asserts in 27 headers, 209 int→pointer and 169 pointer→int casts, 29 pointer-in-integer initialisers, plus the list below |
| g++ -m32 gnu++20, PsyQ 3.7 headers | 1,651 | 1,827 | see "C++ cost" |

So the game keeps PsyQ 3.7 headers and retail layouts, and PsyZ stays built as itself. The
boundary between them is a link: functions whose records are identical call PsyZ directly;
the ~35 functions that take a GPU packet, an ordering table or a `DRAWENV`
(`ClearOTag[R]`, `DrawOTag`, `CatPrim`, `AddPrims`, `PutDrawEnv`, `SetDefDrawEnv`,
`SetDrawMode/Area/Move/TexWindow`, `SetPoly*`, `SetLine*`, `SetSprt*`, `SetTile*`,
`SetSemiTrans`, `SetShadeTex`) are implemented in the shim on retail layouts. The shim's
`DrawOTag` walks the retail ordering table (24-bit links, `| 0x80000000`, valid as is because
RAM sits at its PS1 address, see 3) and feeds each packet's words to PsyZ's GPU through
`Psyz_GpuWriteGP0`, which is what the PS1's DMA does. The PsyZ names the shim replaces are
renamed in a copy of `libpsyz.a` (`objcopy --redefine-syms`) so both link.

The port's shim folder ahead of `include/psyq` supplies what a host compiler needs from the
3.7 headers: `asm.h` (the MIPS register macros collide with member names; only `NREGS` is
kept), `-DLANGUAGE_C` (the MIPS compiler predefined it; `kernel.h` hides its records
without it), and, still to write, `inline_c.h`/`gtemac.h` (the 3.7 GTE macros are MIPS
assembly; the shim maps the 59 uses of 8 `gte_*` macros onto PsyZ's GTE register API
`Psyz_GteDataWrite/CtrlWrite/Command`).

### Game-side compile errors (gcc -m32 gnu89, 145 units): for the decomp lanes

None of these changes bytes when fixed at declaration level; GCC 2.7.2 accepted all of them.

| class | sites | units | example | smallest decomp-side fix |
| --- | ---: | ---: | --- | --- |
| static definition after an `extern` prototype | 192 | 107 | `batl_ovr_00.h:10` declares `func_801EF3B4` extern, the unit defines it `static` | drop the header prototype (or the `static`) |
| int assigned to a union (`Coord`, `FishingBounce`) | 15 | 5 | `SELF(Actor)->pos.x = 7012352;` | assign `.fixed` |
| conflicting prototypes / qualifiers between header and body | 17 | 13 | `g_CharSlot` `u8[12]` vs `const u8[12]`; `g_GameAreaId` volatile in one header only; `PlChar_FollowerInReach` s32(u8) vs header | one declaration |
| cast as lvalue (GCC 2 extension) | 13 | 9 | `#define g_CurrentActor ((u8*)g_CurrentActor)` then `g_CurrentActor = rec;` | `(*(u8**)&g_CurrentActor)` view macro |
| HAND_ASM model bit-rot (not built by the matching build) | 2 | 2 | `lz77_decode_begin.c` uses `unk0C` (now `unk_0C`); logo `DecDCTvlcSize.c` uses `D_801D7544`, undeclared | update the model |

Exe and `game/00`, the first slice: 5 of 369 units fail (`area_party_update.c` cast-as-lvalue,
`actor_owner_run_data_3.c` `g_CharSlot`, `lz77_decode_begin.c` model, `script_ops_stage.c`
`Coord`, `actor_spawn_from_def_row.c` via the `game_00.h` `g_GameAreaId` qualifier).

Port-side, no decomp change: `#include "psyq/libgte.h"` and `"psyq/abs.h"` in
`include/common/{geometry,util}.h` resolve through the shim folder.

### C++ cost (for a later migration; nothing now depends on it)

g++ -m32 -std=gnu++20 over the unmodified units: all 1,651 fail, 1,827 unique error sites.
Two header lines reach every unit: PsyQ 3.7 `stddef.h` redeclares `wchar_t`, and
`kernel.h` hides `NREGS`-sized records (both shim-fixable). After those, the classes:

| class | sites | units |
| --- | ---: | ---: |
| undeclared names: calls with no prototype (K&R style), e.g. `area.h:252 func_801576FC` reaches 458 units | 546 | 202 |
| pointer type mismatch without a cast | 392 | 125 |
| narrowing in table initialisers (`s8` tables holding 128..255) | 346 | 16 |
| other (string initialiser exactly fills the array, no NUL: 149; `void()` vs `void(void)`) | 300 | 141 |
| too many/few arguments (unprototyped `()` declarations) | 86 | 58 |
| implicit `void*` → `T*` (`SELF_SET` in `psx/mem.h` alone reaches 778 units) | 65 | 37 |
| integer/pointer conversion | 52 | 29 |
| conflicting declarations, enum/int mixing, cast-as-lvalue, const, goto over init | 33 | 27 |

No reserved C++ word is used as a name and no `register asm` survives outside `MATCHING`.

## 3. Hardware and address assumptions (`tools/survey/address_survey.py`)

Game C never touches an I/O register: the 252 register names of `include/psx/hw.h` have zero
uses outside the header. All hardware access sits inside the SDK, which PsyZ replaces.

| assumption | measure |
| --- | --- |
| RAM address literals `0x80000000-0x801FFFFF` in game C | 153 sites in 63 files: fixed work buffers below the executable (`0x80010000` ×12, `0x80033800`/`0x80033A08` ×16, `0x8003B800`, `0x800E4000`-`0x800E40CF` ×20, the logo slot `0x801FF000`, thread stacks `0x801FF400`) |
| scratchpad | `g_Self` at `0x1F800044` (21,802 `SELF()` reads, 551 `g_Self`, 290 `SELF_SET`); `SP_REF`/`SP_PTR`/`SP` 76; the LZ77 window and decoder context |
| other address views | `MEM_PTR` 232 sites, `MEM` 60, `FIELD` 268, `FIELD_PTR` 3, `KERNEL_RAM` 1 (`SYS_ThreadInit` reads the BIOS TCB pointer at `0x110`) |
| neighbour globals reached through an offset | ≥42 sites in 25 files (`&g_EmiStreamState + 0x2E4` is a `CdlLOC`, `(u8*)&g_EmiRingBase + 0x53`) |
| symbol aliases by name | 3 (`__asm__("D_801490BA")` byte views, one `.set` alias) |
| pointer/int casts that a 64-bit host truncates | 209 int→pointer, 169 pointer→int sites (gcc -m64 warnings) |
| records whose size depends on pointer width | 262 `ASSERT_SIZE`/`ASSERT_OFFSET` fail on -m64 (27 headers) |
| pointer words in retail data (outside function bodies, all 428 images) | function entries: 5,017 in C-owned data + 3,366 in `bin` rows; data addresses: 3,008 in C data + 7,380 in `bin` rows; code labels (switch tables) 6,136, compiler-owned |
| function names used as values in C (handler tables, callbacks) | ≈3,181; compared by name: 0 |
| hand-written assembly | 9 routines (`asm/*/hand`: LZ77 decoder ×4, `UI_IconDrawCell`, `func_80178764`, `stup2`, logo `__SN_ENTRY_POINT`, `DecDCTvlcSize`); every one has a `HAND_ASM_MODEL` C body, which `BOF3_PORT` selects |
| SDK pieces still assembly | 4 (`stup2`/2MBYTE.OBJ, the SquareRoot0 tail + InvSquareRoot, logo NONE3.OBJ ×2): startup and a GTE helper, replaced by the platform and PsyZ |
| overlay loading | the game's own EMI loader reads archive sectors by LBA (`g_EmiSlotLbas`), LZ77-decodes through the scratchpad and copies each image into its window; the executable then calls into the window through absolute PS1 addresses (the leading `OverlayHeader` word and the handler tables). 428 images, 13 windows, names reused across images |
| threads | 4 BIOS threads with 0x200-byte stacks at `0x801FF600..` driven by `OpenTh`/`ChangeTh` (cooperative) |

## 4. Architecture decision

**Decision: a 32-bit host build that reproduces the PS1 address space. Game data lives at its
retail addresses, loaded from the user's own disc; game code is native.**

1. **Address space.** The platform maps 2 MB at `0x80000000` and the 1 KB scratchpad at
   `0x1F800000` (`mmap MAP_FIXED_NOREPLACE`; `VirtualAlloc` with `/LARGEADDRESSAWARE` on
   Windows). A 32-bit process on a 64-bit kernel owns the whole 4 GB, so both ranges are free
   (checked: the mapping succeeds on this host).
2. **Data at retail addresses.** The executable and every overlay image are loaded as the
   retail bytes, exactly as the PS1 does: the platform copies `SLUS_004.22` to `0x80096800`
   and clears its BSS; the game's own EMI loader copies overlays into their windows. Every
   global the game names resolves to its PS1 address through a generated linker script: a
   linker-script assignment overrides the object's own definition (checked:
   `g_x = 0x80001000;` beats `int g_x = 5;`, and the defining unit reads RAM). So the 10,388
   data pointers and 8,383 code pointers in retail data, the 153 RAM literals, the overlapping
   byte views, the neighbour-offset accesses and the 3 `__asm__` aliases all hold without one
   game edit. Native `.data` keeps only what the compiler makes (string literals, switch
   tables) and file-scope statics.
3. **Native code, PS1 addresses for calls through data.** Game C compiles natively (gcc
   -m32, gnu89). A call through a pointer loaded from retail data lands on a PS1 code
   address: RAM is mapped without execute, the fault handler looks the address up in a
   generated table (image, PS1 address, size, hash of the retail function bytes → native
   function) and resumes at the native function. With cdecl the arguments and return address
   are already on the stack, so the redirect is exact. The hash check picks the right image
   when several overlays share a window, which is what the PS1 does: it runs whatever is
   loaded. A later optimisation can patch call sites or cache trampolines; MVP takes the fault.
4. **Overlays.** The exe and `game/00` (resident) link into the host executable. Each other
   image builds as a PsyZ module (`psyz_add_module`, a shared object), one namespace each,
   its globals resolved to its window by its own generated script. The dispatcher opens the
   module the first time one of its addresses is called.
5. **SDK.** PsyQ 3.7 headers on the game side, PsyZ built as itself, the shim bridging the
   ~35 GPU-packet functions, the 20 missing calls, threads (fibers: `ucontext` on POSIX,
   Win32 fibers on Windows, native stacks, the PS1 stack addresses ignored), `Exec` of the
   logo executable as a module, `KERNEL_RAM` reads served from a fake TCB.
   Found by the slice: PsyZ serves `CdlReadN` data by polling and raises no per-sector
   DataReady interrupt, which the game's EMI streamer is built on; the shim delivers them
   from the VSync hook at the drive's 150 sectors/s.
6. **Disc.** PsyZ's CD layer reads the user's own CUE/BIN (`Psyz_CdSetDiskPath`), so LBA
   reads, XA audio and the CD-DA track behave as on the console. An extracted-tree mode can
   come later through `Psyz_CdSetReadCB` and the LBA list in the dump's XML.
7. **Languages.** The game: C, gnu89, compiled unmodified from the decomp checkout
   (`-funsigned-char -fno-strict-aliasing -fwrapv -DBOF3_PORT`, warnings off for game units).
   Around it: C++20, `extern "C"` at every function the game or PsyZ calls, no exceptions or
   RTTI across the boundary. Generators: Python 3.
8. **Build.** CMake: PsyZ integrates with `add_subdirectory` + `psyz_add_module`, and its
   SDL3 is a CMake subproject; Meson would wrap all of it. The decomp is consumed by path
   (`BOF3_DECOMP_DIR`, default `../bof3/decomp`), its unit list and symbol addresses read from
   its configured build. No game data in the repo.

### Alternatives rejected

- **(b) 64-bit host, every pointer in data converted.** Needs the 262 pointer-width layouts,
  378 cast sites and 29 initialisers changed in game code, plus 10,388 + 8,383 pointer words
  in retail data relocated: every `bin` row parsed into typed records (the data track is not
  finished) or relocated by a pointer map. That is a rewrite of the data side, not a port.
  It is the long-term form for macOS/ARM64 and mobile, reached image by image once the data
  is typed; the 32-bit build gives the reference behaviour to diff against.
- **PsyZ headers on the game side** (`__psyz` layouts). 1,539 units fail on three shared
  asserts, and silencing them would desynchronise every record that embeds a packet from the
  retail bytes in RAM.
- **`-mx32` / 32-bit pointers in a 64-bit process.** Linux only, and GCC/glibc support is
  fading; no gain over -m32 for an MVP.
- **Static recompilation of the MIPS images.** The goal is the matching C, which already
  exists for every function.
- **Writing x86 trampolines over the loaded MIPS text.** Fast, but a stale call after another
  overlay loads executes MIPS bytes as x86 silently. The fault dispatcher fails loudly.

"Minimum faithful game" now: the 32-bit build. Long-term form: 64-bit with typed data, game
by image, when the decomp's data track has typed the `bin` rows.

## 5. Risks

- **Function pointers written by native code into PS1 RAM** are host addresses. Calls through
  them work; code that masks them (`& 0x00FFFFFF`, `| 0x80000000`) or compares one against a
  retail pointer would not. Name comparisons: 0 found; field-to-field comparisons not yet
  measured.
- **GPU packets outside PS1 RAM** (a `POLY_*` on the native stack linked into the OT) lose
  their high address bits in the 24-bit link. Needs a scan of local prim variables.
- **File-scope statics** stay native; retail data that points at one would see a stale copy.
- **Fault-dispatch cost** per call through retail data (≈1-3 µs). Actor and effect handlers
  run this way every frame; measure before optimising.
- **Timing.** The game paces on `VSync(2)` and counts frames; PsyZ's VSync must hold NTSC
  59.94 Hz. Threads switch cooperatively, so no data races, but `CdReadCallback`/`DrawSync`
  callbacks run from PsyZ's emulated interrupts.
- **PsyZ licence.** Mixed: MPL-2.0 for the library (`psyz/src/psyz`, `psyz/src/platform`),
  MIT for its PsyQ decompilation (`decomp/`), tools and samples, and `psyz/include` listed
  as unlicensed. Redistribution of a binary is the owner's call.
- **Platforms.** -m32 covers Linux i686 and Windows x86 (on 64-bit Windows). macOS has no
  32-bit target: it waits for the 64-bit form.

## 6. First vertical slice

Boot the executable's entry to the first screen through PsyZ in an SDL3 window: map RAM,
load `SLUS_004.22` from the disc, clear BSS, run `SYS_Main` natively (`__main`,
`SYS_InitRuntime`, `SYS_StartLogo` → `Exec` of the logo module and its MDEC movie,
`SYS_ThreadRegister(0, SYS_StartFrontend)`), the main loop's `VSync`/`DrawOTag` through the
shim, pad input through PsyZ, CD reads from the CUE. Order: link the exe + `game/00` natively
(undefined symbols = backlog), boot to the main loop with the logo skipped, then the GPU
bridge to a first frame, then the frontend thread to the title overlay (`game/01`) as the
first module.

## 7. Slice result (Phase 1)

`cmake --build` links the executable and `game/00` natively: 364 of 369 units, 2,019 globals
pinned to their PS1 addresses, 1,356 functions in the dispatch table. Run against the user's
disc it:

1. prints the first-run message when no disc is configured;
2. reads `SLUS_004.22` from the CUE/BIN through its own ISO 9660 reader and loads it at
   `0x80096800` (1,443,840 bytes, entry `0x8014AA0C`);
3. runs `stup2` and `SYS_Main` natively: `SYS_InitRuntime`, `ResetGraph`, PsyZ's SDL3 window
   (Vulkan), the four cooperative threads, `SYS_StartLogo` (logo skipped: `Exec` stub), the
   frontend thread;
4. streams the frontend's archives from the disc through the game's own EMI loader and CD
   state machine (calls through `g_CDStateHandlers`, a retail table of MIPS addresses, go
   through the fault dispatcher);
5. stops at the first call into an overlay, `0x801D0C04` = `Title_Update` in GAME.EMI #1
   (the title screen), which is not built yet. VRAM is still empty at that point.

Three things the plan did not foresee, all solved around the game:

- **Low RAM.** `KERNEL_RAM` is physical `0x100`, and retail reads through a null
  `D_80146848` (the EMI table pointer before the first table loads) at address 0. Linux
  refuses to map below 64 KB. A forced-include prelude points `KERNEL_RAM` at the KSEG0
  mirror, and the fault handler moves the base register of any game access below 2 MB to the
  KSEG0 mirror and retries, which is what the PS1's mirrored RAM gives.
- **CD interrupts.** See 4.5.
- **Static functions in handler tables.** Overlay handlers are mostly `static`
  (`Title_Update`); the dispatch table can only name them once the build globalises each
  image's statics under an image-unique name (`objcopy --globalize-symbol` +
  `--redefine-sym` on the image's objects). That is the first step of the overlay work.
