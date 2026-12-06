#!/usr/bin/env python3
"""Compile the decomp's game C natively, unmodified, and classify every diagnostic.

Each unit compiles with `-fsyntax-only` against the PsyZ headers, with the port's
shim include folder first, `-DBOF3_PORT` and no `-DMATCHING`. Modes:

  c32    gcc -m32 -std=gnu89        the planned port build
  c64    gcc -m64 -std=gnu89        what a 64-bit host breaks (pointer width)
  cxx32  g++ -m32 -std=gnu++20      what compiling the game as C++ breaks

    tools/survey/compile_survey.py --decomp ../bof3/decomp --psyz third_party/psyz \
        --mode c32 --image exe/slus_004_22 --out build/survey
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

MODES = {
    "c32": ["gcc", "-m32", "-std=gnu89"],
    "c64": ["gcc", "-m64", "-std=gnu89", "-Wpointer-to-int-cast", "-Wint-to-pointer-cast"],
    "cxx32": ["g++", "-m32", "-std=gnu++20", "-x", "c++"],
}

COMMON = ["-fsyntax-only", "-fdiagnostics-plain-output", "-fno-diagnostics-show-caret",
          "-funsigned-char", "-DBOF3_PORT"]
# Which SDK headers the game sees: PsyZ's (its __psyz layouts, the port shim first) or
# the decomp's own PsyQ 3.7 headers (retail layouts).
HEADERS = {
    "psyz": ["-D__psyz", "-include", "psyz.h"],
    "psyq37": ["-DLANGUAGE_C", "-D_LANGUAGE_C"],  # the MIPS compiler predefines both
}

# First match wins; the class names are the backlog's rows.
CLASSES = [
    ("missing-header", r"No such file or directory"),
    ("static-after-extern", r"static declaration of .* follows non-static"),
    ("int-assigned-to-union", r"incompatible types when assigning to type .Coord."),
    ("cast-as-lvalue (GCC 2 extension)", r"lvalue required as (left operand|increment|decrement)|using rvalue as lvalue|lvalue required"),
    ("undeclared-name", r"undeclared|was not declared in this scope|unknown type name|has not been declared|does not name a type"),
    ("incomplete-type", r"invalid use of undefined type|incomplete type|has no member named"),
    ("layout-assert", r"static_assertion_|size of array .static_assertion"),
    ("ptr-to-int-cast", r"cast from pointer to integer of different size|-Wpointer-to-int-cast"),
    ("int-to-ptr-cast", r"cast to pointer from integer of different size|-Wint-to-pointer-cast"),
    ("void*-conversion", r"invalid conversion from .void\*"),
    ("int/pointer-conversion", r"invalid conversion from .(u?(int|long|s32|u32|char|short)|unsigned int|long unsigned int|long int). to .*\*|invalid conversion from .*\*. to .(int|long|unsigned|u32|s32)|makes (pointer from integer|integer from pointer)|-Wint-conversion"),
    ("pointer-type-mismatch", r"invalid conversion from .[^']*\*. to .[^']*\*|incompatible pointer type|-Wincompatible-pointer-types|cannot convert"),
    ("enum/int-mixing", r"invalid conversion from .int. to .*(enum|Id|Mode|State|Type)|enum"),
    ("implicit-declaration", r"implicit declaration|was not declared in this scope|-Wimplicit-function-declaration"),
    ("too-many/few-args (K&R calls)", r"too (many|few) arguments"),
    ("conflicting-declaration", r"conflicting types|conflicting declaration|redeclared|redefinition|previous declaration|ambiguating new declaration"),
    ("reserved-word", r"expected unqualified-id|expected identifier before .(new|delete|class|this|template|typename|operator|private|public|namespace|virtual|bool|true|false)"),
    ("register-asm", r"asm|register"),
    ("narrowing/initialiser", r"narrowing|designator|initializ"),
    ("goto/jump-over-init", r"jump to label|crosses initialization"),
    ("const-correctness", r"discards .const|const"),
    ("other", r"."),
]


def classify(msg: str) -> str:
    for name, pat in CLASSES:
        if re.search(pat, msg):
            return name
    return "other"


DIAG = re.compile(r"^(?P<file>[^:]+):(?P<line>\d+):(?P<col>\d+): (?P<kind>fatal error|error|warning|note): (?P<msg>.*)$")


def compile_unit(mode: str, headers: str, unit: dict, sdk_inc: Path) -> dict:
    cmd = list(MODES[mode]) + COMMON + HEADERS[headers]
    if headers == "psyz":
        cmd += ["-I", str(ROOT / "src" / "shim" / "include")]
    else:
        cmd += ["-I", str(ROOT / "src" / "shim" / "psyq37")]
    for inc in unit["includes"]:
        cmd += ["-I", inc]
    cmd += ["-I", str(sdk_inc), unit["file"]]
    if mode == "c32":
        cmd.insert(3, "-w")  # errors only: the warnings of the planned build are a later pass
    proc = subprocess.run(cmd, capture_output=True, text=True)
    diags = []
    for line in proc.stderr.splitlines():
        m = DIAG.match(line)
        if not m:
            continue
        if m["kind"] == "note":  # where the earlier declaration is: kept with its error
            if diags:
                diags[-1].setdefault("notes", []).append({"file": m["file"], "line": int(m["line"]), "msg": m["msg"]})
            continue
        if m["kind"] == "warning" and mode == "c64" and not re.search(r"pointer-to-int|int-to-pointer", m["msg"]):
            continue
        if m["kind"] == "warning" and mode != "c64":
            continue
        diags.append({"file": m["file"], "line": int(m["line"]), "kind": m["kind"].replace("fatal ", ""),
                      "msg": m["msg"], "class": classify(m["msg"])})
    return {"image": unit["image"], "unit": unit["file"], "ok": proc.returncode == 0, "diags": diags}


def norm(msg: str) -> str:
    return re.sub(r"[‘'][^’']*[’']", "‘X’", msg)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--decomp", type=Path, required=True)
    ap.add_argument("--psyz", type=Path, required=True, help="the PsyZ checkout")
    ap.add_argument("--mode", choices=MODES, required=True)
    ap.add_argument("--headers", choices=HEADERS, default="psyz")
    ap.add_argument("--image", action="append", help="limit to these image ids (default: all)")
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()

    units = load_units(args.decomp.resolve())
    if args.image:
        units = [u for u in units if u["image"] in args.image]
    if args.headers == "psyz":
        sdk_inc = (args.psyz / "psyz" / "include").resolve()
    else:
        sdk_inc = (args.decomp / "include" / "psyq").resolve()
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        results = list(pool.map(lambda u: compile_unit(args.mode, args.headers, u, sdk_inc), units))

    args.out.mkdir(parents=True, exist_ok=True)
    tag = args.mode + "-" + args.headers + ("-" + "+".join(i.replace("/", "_") for i in args.image) if args.image else "-all")
    with open(args.out / f"{tag}.jsonl", "w") as fh:
        for r in results:
            fh.write(json.dumps(r) + "\n")

    failed = sum(not r["ok"] for r in results)
    by_class = collections.Counter()
    by_class_units = collections.defaultdict(set)
    by_msg = collections.Counter()
    sites = set()
    for r in results:
        for d in r["diags"]:
            key = (d["file"], d["line"], d["msg"])
            if key in sites:  # a header diagnostic repeats in every unit that includes it
                continue
            sites.add(key)
            by_class[(d["kind"], d["class"])] += 1
            by_class_units[(d["kind"], d["class"])].add(r["unit"])
            by_msg[(d["kind"], norm(d["msg"]))] += 1
    summary = {
        "mode": args.mode, "headers": args.headers, "units": len(results), "units_failed": failed,
        "unique_diagnostics": len(sites),
        "by_class": [{"kind": k, "class": c, "sites": n, "units": len(by_class_units[(k, c)])}
                     for (k, c), n in by_class.most_common()],
        "top_messages": [{"kind": k, "msg": m, "sites": n} for (k, m), n in by_msg.most_common(40)],
    }
    (args.out / f"{tag}.summary.json").write_text(json.dumps(summary, indent=1) + "\n")
    print(json.dumps({k: summary[k] for k in ("mode", "headers", "units", "units_failed", "unique_diagnostics")}))
    for row in summary["by_class"]:
        print(f"  {row['kind']:7} {row['class']:32} sites={row['sites']:6} units={row['units']}")


if __name__ == "__main__":
    main()
