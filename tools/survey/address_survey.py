#!/usr/bin/env python3
"""Hardware and address assumptions in the decomp, measured.

Source side (game C and headers, comments removed): fixed-address literals by range,
the address macros of `include/psx/mem.h` and `include/psx/hw.h`, symbol aliases
through `__asm__("name")`. Image side (the decomp's linked ELFs under
`build/meson`, which hold the retail bytes): every 4-byte word outside a function
body that holds a RAM address, split into function entries, code labels (jump
tables) and data, and whether it sits in a `bin` row. Load windows: how many images
share each load address.

    tools/survey/address_survey.py --decomp ../bof3/decomp --out build/survey
"""

from __future__ import annotations

import argparse
import bisect
import collections
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from elf32 import Elf32  # noqa: E402

RAM_LO, RAM_HI = 0x80000000, 0x80200000

LITERAL_RANGES = [
    ("main RAM (KSEG0 0x80000000-0x801FFFFF)", 0x80000000, 0x80200000),
    ("scratchpad (0x1F800000-0x1F8003FF)", 0x1F800000, 0x1F800400),
    ("I/O registers (0x1F801000-0x1F802FFF)", 0x1F801000, 0x1F803000),
    ("KSEG1 RAM / BIOS (0xA0000000-0xBFFFFFFF)", 0xA0000000, 0xC0000000),
]

MACROS = ["MEM_PTR", "MEM", "FIELD_PTR", "FIELD", "KERNEL_RAM", "SP", "SP_PTR", "SP_REF", "SCRATCH_PAD",
          "SELF", "SELF_BYTES", "SELF_SET", "g_Self"]


def strip_c(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return re.sub(r'"(?:\\.|[^"\\\n])*"', '""', text)


def source_side(decomp: Path) -> dict:
    files = [p for p in (decomp / "src").rglob("*") if p.suffix in (".c", ".h")]
    files += [p for p in (decomp / "include").rglob("*.h") if "psyq" not in p.parts]
    hw_names = set()
    for hdr in ("hw.h", "hw_extra.h"):
        hw_names |= set(re.findall(r"^\s*#\s*define\s+([A-Za-z_]\w*)", (decomp / "include" / "psx" / hdr).read_text(), re.M))
    lit = collections.Counter()
    lit_files = collections.defaultdict(set)
    lit_sites = collections.defaultdict(list)
    mac = collections.Counter()
    mac_files = collections.defaultdict(set)
    hw = collections.Counter()
    alias = []
    hexlit = re.compile(r"\b0[xX]([0-9A-Fa-f]{8})[uUlL]*\b")
    ident = re.compile(r"\b([A-Za-z_]\w*)\b")
    for p in files:
        rel = str(p.relative_to(decomp))
        raw = p.read_text(errors="replace")
        text = strip_c(raw)
        in_hw_header = p.name in ("hw.h", "hw_extra.h", "mem.h")
        for m in hexlit.finditer("" if in_hw_header else text):
            v = int(m[1], 16)
            for name, lo, hi in LITERAL_RANGES:
                if lo <= v < hi:
                    lit[name] += 1
                    lit_files[name].add(rel)
                    lit_sites[name].append(f"{rel}: 0x{m[1].upper()}")
        for m in ident.finditer(text):
            if m[1] in MACROS and not in_hw_header:
                mac[m[1]] += 1
                mac_files[m[1]].add(rel)
            elif m[1] in hw_names and not in_hw_header:
                hw[m[1]] += 1
        for m in re.finditer(r'__asm__\s*\(\s*"(\w+)"\s*\)', re.sub(r"/\*.*?\*/", " ", raw, flags=re.S)):
            alias.append((rel, m[1]))
    return {
        "literals": {k: {"sites": v, "files": len(lit_files[k])} for k, v in lit.items()},
        "literal_sites": lit_sites,
        "macros": {k: {"sites": v, "files": len(mac_files[k])} for k, v in mac.most_common()},
        "hw_register_names": dict(hw.most_common()),
        "asm_name_aliases": alias,
    }


def image_id(elf: Path) -> str:
    return elf.stem.replace("+", "/")


def entry_addresses(e: Elf32) -> tuple[set[int], list[tuple[int, int]]]:
    entries, bodies = set(), []
    for s in e.functions():
        entries.add(s.value)
        if s.size:
            bodies.append((s.value, s.value + s.size))
    for s in e.symbols:  # assembly-defined globals in code (hand-written routines, SDK pieces)
        if s.type == 0 and s.bind == 1 and 0 < s.shndx < len(e.sections) and e.sections[s.shndx].exec \
                and not s.name.startswith(("_binary_", ".")) and not s.name.endswith(("_VRAM", "_START", "_END")):
            entries.add(s.value)
    bodies.sort()
    return entries, bodies


def bin_ranges(e: Elf32) -> list[tuple[int, int]]:
    starts = {s.name[:-6]: s.value for s in e.symbols if s.name.startswith("_binary_") and s.name.endswith("_start")}
    ends = {s.name[:-4]: s.value for s in e.symbols if s.name.startswith("_binary_") and s.name.endswith("_end")}
    return sorted((v, ends[k]) for k, v in starts.items() if k in ends)


def inside(ranges: list[tuple[int, int]], addr: int) -> bool:
    i = bisect.bisect_right(ranges, (addr, 0xFFFFFFFF)) - 1
    return i >= 0 and ranges[i][0] <= addr < ranges[i][1]


def image_side(decomp: Path) -> dict:
    elfs = sorted((decomp / "build" / "meson").glob("*.elf"))
    if not elfs:
        sys.exit("no image ELFs under build/meson: build the decomp first")
    loaded = {}
    for p in elfs:
        e = Elf32(p)
        loaded[image_id(p)] = e
    resident = ["exe/slus_004_22", "emi/etc/game/00"]
    res_entries = set()
    res_bodies = []
    for r in resident:
        en, bo = entry_addresses(loaded[r])
        res_entries |= en
        res_bodies += bo
    totals = collections.Counter()
    per_image = {}
    windows = collections.defaultdict(list)
    for img, e in loaded.items():
        entries, bodies = entry_addresses(e)
        all_entries = entries | (res_entries if img not in resident else res_entries)
        all_bodies = sorted(bodies + res_bodies)
        bins = bin_ranges(e)
        alloc = [s for s in e.sections if s.alloc and s.size and s.name != ".psx_exe_header"]
        if alloc:
            windows[min(s.addr for s in alloc)].append(img)
        c = collections.Counter()
        for sec in alloc:
            blob = e.section_bytes(sec)
            for off in range(0, len(blob) - 3, 4):
                addr = sec.addr + off
                if inside(bodies, addr):
                    continue
                (w,) = struct.unpack_from("<I", blob, off)
                if not (RAM_LO <= w < RAM_HI):
                    continue
                where = "bin" if inside(bins, addr) else "c"
                if w in all_entries:
                    kind = "function entry"
                elif inside(all_bodies, w):
                    kind = "code label"
                else:
                    kind = "data address"
                c[(kind, where)] += 1
        per_image[img] = {f"{k} in {w}": n for (k, w), n in c.items()}
        totals.update({f"{k} in {w}": n for (k, w), n in c.items()})
        totals["images"] += 1
        totals["bin rows"] += len(bins)
        totals["bin bytes"] += sum(b - a for a, b in bins)
        totals["function entries"] += len(entries)
    shared = {f"0x{a:08X}": len(v) for a, v in sorted(windows.items()) if len(v) > 1}
    return {"totals": dict(totals), "per_image": per_image, "shared_load_addresses": shared,
            "distinct_load_addresses": len(windows)}


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--decomp", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    decomp = args.decomp.resolve()
    result = {"source": source_side(decomp), "images": image_side(decomp)}
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "address_survey.json").write_text(json.dumps(result, indent=1) + "\n")
    src = result["source"]
    print("fixed-address literals:", json.dumps(src["literals"], indent=1))
    print("address macros:", json.dumps(src["macros"]))
    print("hardware register names used:", sum(src["hw_register_names"].values()), "sites,",
          len(src["hw_register_names"]), "names")
    print("__asm__ name aliases:", len(src["asm_name_aliases"]))
    im = result["images"]
    print("images:", json.dumps(im["totals"], indent=1))
    print("distinct load addresses:", im["distinct_load_addresses"])
    print("shared load addresses:", json.dumps(im["shared_load_addresses"]))


if __name__ == "__main__":
    main()
