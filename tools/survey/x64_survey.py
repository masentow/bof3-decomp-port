#!/usr/bin/env python3
"""Enumerate what ties the game's C to 32-bit pointers, for the x64 design.

Compiles every unit with clang for i386 and x86_64 (`-fdump-record-layouts-complete`,
syntax only, the port's flags) and compares each game record: its size on both, its
pointer members (data and function pointers), and unions that overlay a pointer with an
integer. Adds the counts the other surveys own: pointer/integer casts on x86_64
(`compile_survey.py --mode c64`) and the address forms (`address_survey.py`).

    tools/survey/x64_survey.py --decomp ../bof3/decomp --out build/survey
"""

from __future__ import annotations

import argparse
import collections
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from units import load_units  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
HEADER = re.compile(r"^\s*\d+ \| (struct|union) (.+)$")
FIELD = re.compile(r"^\s*(\d+)(?::\d+-\d+)? \|( +)(.+?)\s*$")
SIZE = re.compile(r"\[sizeof=(\d+),")
UNNAMED = re.compile(r"\(unnamed at ([^:]+):(\d+):\d+\)")


def flags(decomp: Path, unit: dict, target: str) -> list[str]:
    cmd = ["clang", "-target", target, "-std=gnu89", "-w", "-fsyntax-only", "-ferror-limit=0", "-funsigned-char",
           "-DBOF3_PORT", "-DLANGUAGE_C", "-D_LANGUAGE_C",
           "-include", str(ROOT / "src" / "shim" / "psyq37" / "bof3_port.h"), "-I", str(ROOT / "src" / "shim" / "psyq37")]
    cmd += [f"-I{i}" for i in unit["includes"]]
    cmd += [f"-I{decomp / 'src'}", f"-I{decomp / 'include'}", f"-I{decomp / 'include' / 'psyq'}"]
    return cmd + ["-Xclang", "-fdump-record-layouts-complete", "-Xclang", "-fdump-record-layouts-canonical",
                  unit["file"]]


def parse(text: str) -> dict[str, dict]:
    """record name -> {size, fields: [(offset, depth, decl)]}, top-level records only."""
    out = {}
    for block in text.split("*** Dumping AST Record Layout")[1:]:
        lines = block.strip().splitlines()
        m = HEADER.match(lines[0]) if lines else None
        s = SIZE.search(block)
        if not m or not s:
            continue
        name = m[1] + " " + m[2]
        fields = []
        for line in lines[1:]:
            f = FIELD.match(line)
            if f:
                fields.append((int(f[1]), len(f[2]) // 2, f[3]))
        out[name] = {"size": int(s[1]), "fields": fields}
    return out


def is_pointer(decl: str) -> bool:
    return "*" in decl.rsplit(" ", 1)[0] if " " in decl else False


def is_long(decl: str) -> bool:
    """`long` is 8 bytes on LP64 hosts (Linux, macOS) and 4 on Windows x64 (LLP64)."""
    kind = decl.rsplit(" ", 1)[0] if " " in decl else ""
    return bool(re.search(r"\blong\b", kind)) and "long long" not in kind and "*" not in kind


def survey_unit(decomp: Path, unit: dict) -> tuple[dict, dict]:
    res = []
    for target in ("i386-linux-gnu", "x86_64-linux-gnu"):
        p = subprocess.run(flags(decomp, unit, target), capture_output=True, text=True)
        res.append(parse(p.stdout))
    return res[0], res[1]


def where(name: str, index: dict[str, str]) -> str:
    m = UNNAMED.search(name)
    if m:
        return m[1]
    tag = name.split(" ", 1)[1].split("::")[0]
    return index.get(tag, "")


def definition_index(decomp: Path) -> dict[str, str]:
    """struct/union tag -> the file that defines it."""
    pat = re.compile(r"\b(?:struct|union)\s+(\w+)\s*\{")
    idx = {}
    for root in (decomp / "include", decomp / "src"):
        for p in root.rglob("*.h"):
            for m in pat.finditer(p.read_text(errors="replace")):
                idx.setdefault(m[1], str(p))
    return idx


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--decomp", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    decomp = args.decomp.resolve()
    units = load_units(decomp)
    index = definition_index(decomp)

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(lambda u: survey_unit(decomp, u), units))

    records: dict[tuple, dict] = {}
    for (r32, r64) in results:
        for name, lay32 in r32.items():
            lay64 = r64.get(name)
            if not lay64:
                continue
            path = where(name, index)
            if not path.startswith(str(decomp)) or "/include/psyq/" in path:
                continue  # host or SDK record
            key = (name, path, lay32["size"])
            if key in records:
                continue
            direct = [(o, d) for o, depth, d in lay32["fields"] if depth == 1]
            ptrs = [(o, d) for o, d in direct if is_pointer(d)]
            overlay = name.startswith("union") and bool(ptrs) and len(ptrs) < len(direct)
            records[key] = {"record": name, "file": str(Path(path).relative_to(decomp)), "size32": lay32["size"],
                            "size64": lay64["size"], "pointer_members": len(ptrs),
                            "function_pointer_members": sum(1 for _, d in ptrs if "(*" in d),
                            "long_members": sum(1 for _, d in direct if is_long(d)),
                            "pointer_int_union": overlay, "pointers": [d for _, d in ptrs]}

    rows = sorted(records.values(), key=lambda r: (r["file"], r["record"]))
    changed = [r for r in rows if r["size32"] != r["size64"]]
    with_ptr = [r for r in rows if r["pointer_members"]]
    files = collections.Counter(r["file"] for r in with_ptr)
    summary = {
        "game_records": len(rows),
        "records_changing_size_on_x64": len(changed),
        "records_with_pointer_members": len(with_ptr),
        "pointer_members": sum(r["pointer_members"] for r in rows),
        "function_pointer_members": sum(r["function_pointer_members"] for r in rows),
        "records_with_long_members": sum(1 for r in rows if r["long_members"]),
        "long_members": sum(r["long_members"] for r in rows),
        "records_changing_size_with_neither": sum(1 for r in changed if not r["pointer_members"] and not r["long_members"]),
        "unions_overlaying_pointer_and_integer": sum(1 for r in rows if r["pointer_int_union"]),
        "files_declaring_pointer_records": len(files),
        "top_files": files.most_common(25),
    }
    c64 = args.out / "c64-psyq37-all.jsonl"
    if c64.exists():
        casts = collections.Counter()
        cast_files = collections.defaultdict(set)
        seen = set()
        for line in c64.read_text().splitlines():
            for d in json.loads(line)["diags"]:
                if d["class"] in ("ptr-to-int-cast", "int-to-ptr-cast") and (d["file"], d["line"]) not in seen:
                    seen.add((d["file"], d["line"]))
                    casts[d["class"]] += 1
                    cast_files[d["class"]].add(str(Path(d["file"]).resolve().relative_to(decomp))
                                               if d["file"].startswith(str(decomp)) else d["file"])
        summary["casts"] = {k: {"sites": v, "files": len(cast_files[k])} for k, v in casts.items()}
    addr = args.out / "address_survey.json"
    if addr.exists():
        summary["addresses"] = json.loads(addr.read_text())["source"]
    (args.out / "x64_survey.json").write_text(json.dumps({"summary": summary, "records": rows}, indent=1) + "\n")
    print(json.dumps({k: v for k, v in summary.items() if k not in ("top_files", "addresses")}, indent=1))


if __name__ == "__main__":
    main()
