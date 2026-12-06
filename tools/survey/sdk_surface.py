#!/usr/bin/env python3
"""The PsyQ surface the game calls, with counts, against what PsyZ provides today.

Names come from the decomp's PsyQ 3.7 headers (prototypes and function-like macros),
the game-only SDK declarations in `include/psx/psyq.h` and the SDK units the retail
executables link (`config/sdk/library-units.jsonl`). Uses are counted in the game's
source text (`src/`, and `include/` outside `include/psyq`), comments and strings
removed, declarations not counted. PsyZ coverage: a function is provided when the
built `libpsyz.a` defines it, a stub when its PsyZ body logs NOT_IMPLEMENTED; a macro
is provided when a PsyZ header defines it.

    tools/survey/sdk_surface.py --decomp ../bof3/decomp --psyz third_party/psyz \
        --psyz-lib build/third_party/psyz/libpsyz.a --out build/survey
"""

from __future__ import annotations

import argparse
import collections
import json
import re
import subprocess
from pathlib import Path

LIB_OF_HEADER = {
    "libgpu.h": "libgpu", "libgte.h": "libgte", "inline_c.h": "libgte (inline GTE)",
    "inline_a.h": "libgte (inline GTE)", "inline_o.h": "libgte (inline GTE)", "gtemac.h": "libgte (inline GTE)",
    "gtenom.h": "libgte (inline GTE)", "gtereg.h": "libgte (inline GTE)",
    "libspu.h": "libspu", "libsnd.h": "libsnd", "libcd.h": "libcd", "libetc.h": "libetc",
    "kernel.h": "libapi", "libapi.h": "libapi", "libpress.h": "libpress", "libgs.h": "libgs",
    "libmath.h": "libmath", "libsn.h": "libsn", "libcomb.h": "libcomb", "libsio.h": "libsio",
    "libtap.h": "libtap", "libgun.h": "libgun", "romio.h": "libapi",
    "stdio.h": "libc", "string.h": "libc", "strings.h": "libc", "stdlib.h": "libc", "memory.h": "libc",
    "rand.h": "libc", "abs.h": "libc", "ctype.h": "libc", "malloc.h": "libc", "qsort.h": "libc",
    "convert.h": "libc", "setjmp.h": "libc", "fs.h": "libapi", "psyq.h": "game-only SDK declarations",
}

PROTO = re.compile(r"^\s*(?:extern\s+)?[A-Za-z_][\w\s\*]*?[\s\*]\(?\*?\s*([A-Za-z_]\w*)\s*\)?\s*\([^;{]*\)\s*;", re.M)
MACRO = re.compile(r"^\s*#\s*define\s+([A-Za-z_]\w*)\(", re.M)
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "do", "else", "case", "void", "callback",
            "func", "int", "char", "long", "short", "unsigned"}
# Standard C names: the host C library serves them on PsyZ.
HOST_LIBC = {"abs", "labs", "sprintf", "printf", "memcpy", "memset", "memmove", "memcmp", "memchr", "strlen",
             "strcpy", "strncpy", "strcmp", "strncmp", "strcat", "strncat", "strchr", "strrchr", "strstr", "rand",
             "srand", "atoi", "atol", "strtol", "malloc", "free", "calloc", "realloc", "qsort", "bcopy", "bzero",
             "bcmp", "toupper", "tolower", "isdigit", "isalpha", "isspace", "setjmp", "longjmp"}
RENAME = re.compile(r"^\s*#\s*define\s+([A-Za-z_]\w*)\s+([A-Za-z_]\w*)\s*$", re.M)


def strip_c(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = re.sub(r'"(?:\\.|[^"\\\n])*"', '""', text)
    return re.sub(r"'(?:\\.|[^'\\\n])*'", "''", text)


def sdk_names(decomp: Path) -> dict[str, dict]:
    names: dict[str, dict] = {}
    headers = sorted((decomp / "include" / "psyq").glob("*.h")) + [decomp / "include" / "psx" / "psyq.h"]
    for h in headers:
        lib = LIB_OF_HEADER.get(h.name, h.stem)
        text = strip_c(h.read_text(errors="replace"))
        for m in MACRO.finditer(text):
            names.setdefault(m[1], {"lib": lib, "kind": "macro", "header": h.name})
        for m in PROTO.finditer(text):
            if m[1] not in KEYWORDS:
                names.setdefault(m[1], {"lib": lib, "kind": "function", "header": h.name})
    for line in (decomp / "config" / "sdk" / "library-units.jsonl").read_text().splitlines():
        row = json.loads(line)
        if not row["symbol"]:
            continue
        parts = [x for x in (row["object"] or "").split("/") if x.startswith("lib")]
        lib = parts[0] if parts else "startup"
        names.setdefault(row["symbol"], {"lib": lib, "kind": "function", "header": None})
        names[row["symbol"]].setdefault("linked_in", []).append(row["id"].split("@")[0])
    return names


def game_sources(decomp: Path) -> list[Path]:
    files = [p for p in (decomp / "src").rglob("*") if p.suffix in (".c", ".h")]
    files += [p for p in (decomp / "include").rglob("*.h") if "psyq" not in p.parts]
    return files


def count_uses(decomp: Path, names: dict[str, dict]) -> tuple[collections.Counter, dict, set]:
    ident = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
    defined = set()
    uses: collections.Counter = collections.Counter()
    files_of: dict[str, set] = collections.defaultdict(set)
    for path in game_sources(decomp):
        text = strip_c(path.read_text(errors="replace"))
        rel = str(path.relative_to(decomp))
        for line in text.splitlines():
            if re.match(r"^\s*(extern\b|typedef\b)", line):
                continue
            if PROTO.match(line + ("" if line.rstrip().endswith(";") else ";")) and line.rstrip().endswith(";") \
                    and not re.search(r"[=]|\breturn\b", line):
                continue  # a prototype
            dm = re.match(r"^\s*(?:MATCH|HAND_ASM|static|inline|\s)*[A-Za-z_][\w\s\*]*?[\s\*]([A-Za-z_]\w*)\s*\([^;]*$", line)
            if dm and dm[1] in names and path.suffix == ".c":
                defined.add(dm[1])
                continue
            for m in ident.finditer(line):
                if m[1] in names:
                    uses[m[1]] += 1
                    files_of[m[1]].add(rel)
    return uses, files_of, defined


def psyz_functions(lib: Path) -> set[str]:
    out = subprocess.run(["nm", "--defined-only", str(lib)], capture_output=True, text=True, check=True).stdout
    return {parts[2] for parts in (l.split() for l in out.splitlines()) if len(parts) == 3 and parts[1] in "TW"}


def psyz_stubs(psyz: Path) -> set[str]:
    stubs = set()
    head = re.compile(r"^[A-Za-z_][\w\s\*]*?[\s\*]([A-Za-z_]\w*)\s*\(")
    for src in list((psyz / "psyz" / "src").rglob("*.c")) + list((psyz / "decomp" / "src").rglob("*.c")):
        text = strip_c(src.read_text(errors="replace"))
        current, depth = None, 0
        for line in text.splitlines():
            if depth == 0:
                m = head.match(line)
                if m:
                    current = m[1]
            opened = depth + line.count("{")
            if "NOT_IMPLEMENTED" in line and opened > 0 and current:
                stubs.add(current)
            depth += line.count("{") - line.count("}")
            if depth <= 0:
                depth = 0
    return stubs


def psyz_macros(psyz: Path) -> tuple[set[str], dict[str, str]]:
    found, renames = set(), {}
    for h in (psyz / "psyz" / "include").rglob("*.h"):
        text = h.read_text(errors="replace")
        found |= set(MACRO.findall(text))
        renames.update(RENAME.findall(text))
    return found, renames


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--decomp", type=Path, required=True)
    ap.add_argument("--psyz", type=Path, required=True)
    ap.add_argument("--psyz-lib", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    decomp = args.decomp.resolve()

    names = sdk_names(decomp)
    uses, files_of, defined = count_uses(decomp, names)
    funcs, stubs = psyz_functions(args.psyz_lib), psyz_stubs(args.psyz.resolve())
    macros, renames = psyz_macros(args.psyz.resolve())

    rows = []
    for name, info in names.items():
        used = uses.get(name, 0)
        if not used and not info.get("linked_in"):
            continue
        target = renames.get(name, name)
        if name in KEYWORDS:
            continue
        if name in HOST_LIBC:
            status = "provided"
        elif info["kind"] == "macro":
            status = "provided" if name in macros else ("provided" if name in funcs else "missing")
        elif target in funcs:
            status = "stub" if target in stubs else "provided"
        elif name in macros:
            status = "provided (macro)"
        else:
            status = "missing"
        rows.append({"name": name, "lib": info["lib"], "kind": info["kind"], "uses": used,
                     "files": len(files_of.get(name, ())), "status": status,
                     "game_defines": name in defined, "linked_in": sorted(set(info.get("linked_in", [])))})
    rows.sort(key=lambda r: (str(r["lib"]), -r["uses"], r["name"]))

    summary = collections.defaultdict(lambda: collections.Counter())
    for r in rows:
        if r["uses"]:
            summary[r["lib"]][r["status"]] += 1
            summary[r["lib"]]["uses"] += r["uses"]
            summary[r["lib"]]["names"] += 1
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "sdk_surface.json").write_text(json.dumps({"rows": rows, "by_lib": summary}, indent=1) + "\n")

    print(f"{'library':28} {'names':>5} {'uses':>6} {'provided':>8} {'stub':>5} {'missing':>7}")
    for lib, c in sorted(summary.items(), key=lambda kv: -kv[1]["uses"]):
        prov = c["provided"] + c["provided (macro)"]
        print(f"{lib:28} {c['names']:5} {c['uses']:6} {prov:8} {c['stub']:5} {c['missing']:7}")
    print("\nmissing or stubbed, by uses:")
    for r in sorted((r for r in rows if r["uses"] and r["status"] in ("missing", "stub")), key=lambda r: -r["uses"]):
        print(f"  {r['status']:8} {r['lib']:22} {r['name']:28} uses={r['uses']:4} files={r['files']}")
    print("\nSDK names the game defines itself:", sorted(r["name"] for r in rows if r["game_defines"]))
    linked_only = [r for r in rows if not r["uses"] and r["linked_in"]]
    lo = collections.Counter((r["lib"], r["status"]) for r in linked_only)
    print("\nlinked by retail but not called by game C (SDK-internal):", len(linked_only), dict(lo))


if __name__ == "__main__":
    main()
