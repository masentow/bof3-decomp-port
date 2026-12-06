# Architecture decision

Decided 2026-12-07. The measurements are reproducible with the commands named beside them.

## Decision

- **Host form.** A 32-bit x86 process that reproduces the PS1 memory map: RAM at 0x80000000, the
  scratchpad at 0x1F800000. Retail data holds absolute 32-bit pointers everywhere (records, handler
  tables, overlay headers), and with the same map they need no translation.
- **The game.** The decomp's C, compiled unmodified as gnu89 with PS1 semantics (unsigned `char`,
  wrapping overflow, no strict aliasing, address 0 is memory). Globals are pinned at their PS1
  addresses by generated linker scripts, so the data the game loads from the disc is the data its
  code uses.
- **Program images.** One binary. Each image (the executable, GAME.EMI #0, 372 overlays) is its own
  statically linked module: its objects get an image-unique prefix and their `static` functions
  become reachable (objcopy), and its data symbols are pinned by its own script fragment. Measured:
  all 372 overlay modules link into one 7.1 MB stripped binary (6.6 MB of code; 44.9 MB with debug
  information), and a full relink takes 0.9 s, so per-overlay shared libraries would buy nothing. A
  partial link (`ld -r`) with the data pinned at that stage and every symbol localised also works on
  ELF (checked on scena08), but a generated registration function in its own file still cannot name
  another file's `static` without the objcopy step, so the prefix form stays.
- **Calls into retail code addresses: entry thunks, no fault handling on the call path.** When an
  image's retail code is complete in RAM (every function's size and FNV-1a hash), the overlay
  registry writes a 5-byte `jmp rel32` to the native body at each function's PS1 entry (the shortest
  PS1 function is 8 bytes) and fills the rest of the function with `int3`, then makes those pages
  executable. A call through a retail pointer lands in native code the same way on Linux and
  Windows; a jump into the middle of a function or a call to one with no native body stops on the
  trap with its name. Code bytes are dead; data in the same image is untouched. The registry
  refreshes after each frame's CD sectors, which is when loads finish.
- **Fault fallback.** Still needed for one case: a call into a window the game finished loading
  since the last refresh (the game writes overlays itself, through its EMI steps and the LZ77
  decoder, with no "loaded" call to hook). Such pages are not executable, the call faults, the
  handler refreshes and resumes. `make slice` requires zero such hits to the title; the decomp seam
  "EMI entry loaded" (DECOMP-FIXES.md) would remove the case. The same handler serves reads through
  low pointers (retail reads kernel RAM through null pointers; the host cannot map page 0), which
  needs the fault on every OS.
- **SDK.** PsyZ, as is, through its C API. A shim replaces the entry points whose records differ
  between PsyZ's layouts and PsyQ 3.7's (GPU packets, ordering tables, DRAWENV); PsyZ's own versions
  stay reachable under `psyz_` names.
- **Rendering.** PsyZ backend `sdl3_gpu` on SDL3 (Vulkan, Direct3D 12 or Metal). Fallback: PsyZ
  `sdl3_gl`, OpenGL 3.3 core or OpenGL ES 3.0 through SDL3 (`PSYZ_RENDERER`, `PSYZ_VIDEO_GLES`).
- **Disc.** One source interface, two back ends: the CUE/BIN image (sectors through PsyZ's own
  reader, which also streams XA) and the extracted folder (sectors composed from the files by LBA,
  from a layout generated from the decomp's `config/disc.toml`, through PsyZ's read hook).
- **OS.** `os_posix.cpp` and `os_windows.cpp` are the only OS code: fixed mapping, page protection,
  the fault and trap hook, fibers.

## Later: other architectures

Measured, not planned. Each needs the decomp's help, so they wait for its typed-data work.

- **64-bit (x86-64, arm64).** 531 game records; 113 change size on a 64-bit host (73 with pointer
  members: 136 pointers, 64 of them function pointers; 39 only through PsyQ `long` records such as
  VECTOR, fixable in the SDK headers; 3 unions overlay a pointer and an integer). About 5,364 named
  accesses to pointer members; 169 pointer-to-integer and 158 integer-to-pointer casts; 153 RAM
  literals and 7 KSEG1 literals. Retail images hold 8,383 function addresses and 10,388 data
  addresses as 32-bit words. (`tools/survey/x64_survey.py`)
- **`__ptr32` and ILP32.** `__ptr32` (Microsoft extension, also in clang with `-fms-extensions`)
  covers x86-64 only, so Windows and Linux on x86-64, not arm64. x32 runs on x86-64 Linux kernels
  built with it (most distributions no longer are); arm64_32 is watchOS only. Neither reaches macOS
  on Apple silicon.
- **wasm32 (one bounded spike, 2026-12-07).** With `clang --target=wasm32 -std=gnu89` and the errors
  recent clang adds downgraded to warnings (as GCC does), 1,497 of the 1,651 units compile; the 154
  failures are the native build's 145 less one, plus 10 wasm-only ones (stricter redeclarations).
  Without the downgrades, 329 fail. The resident images (364 objects) link with
  `wasm-ld --allow-undefined` into a module with 572 function imports (the SDK and the units not yet
  built) and 3 signature mismatches from calls without prototypes. wabt and wasm2c are not installed
  here, so neither was tried.
  - *What the boundary needs.* If PsyZ and SDL3 are compiled into the same module (SDL3 supports
    Emscripten), there is no SDK boundary: the 241 PsyQ entry points are ordinary calls. Linear
    memory must reach 0x80200000 (a 2 GB+ memory, which current engines allow) for retail pointers
    to work unchanged. The hard part is function pointers: wasm calls through a table index, not an
    address, so every indirect call on a retail code address needs a dispatch (a compiler pass, or
    the decomp seam that routes retail function pointers through one macro). The scratchpad accessor
    seam would let it live anywhere.
  - *Costs.* An indirect-call dispatch per retail function-pointer call (a table lookup), browser
    debugging, and a second toolchain (Emscripten). On top of the x86 line: the indirect-call
    dispatch and an `os` back end with no mapping and no faults (low-pointer reads would need the
    decomp's KERNEL_RAM and null-read fixes instead of the rebase).
  - *Shared code.* The shim, the disc sources, config and the registry's image identification carry
    over; the entry thunks and the fault fallback do not.
  - *Recommendation.* wasm32 is the only form that reaches every architecture and OS with no change
    to game C beyond the seams already proposed (retail function pointers through one macro, the
    scratchpad accessors). Do it after the x86 line plays start to finish.
