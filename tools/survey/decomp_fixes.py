#!/usr/bin/env python3
"""Write the decomp-side fix list: every error of the 32-bit C compile, with a byte-neutral fix.

Reads the c32/psyq37 compile survey (`compile_survey.py --mode c32 --headers psyq37`) and,
for each unique error site, finds the declaration it conflicts with (the compiler's note,
or the first use when the earlier declaration was implicit) and proposes the smallest
declaration-level change. GCC 2.7.2 accepted every one of these; none changes code bytes.

    tools/survey/decomp_fixes.py --decomp ../bof3/decomp --survey build/survey/c32-psyq37-all.jsonl \
        --blocked build/i686/gen/dropped_units.txt --out DECOMP-FIXES.md
"""

from __future__ import annotations

import argparse
import collections
import json
import re
from pathlib import Path

NAME_IN_QUOTES = re.compile(r"‘([^’]+)’")


def rel(decomp: Path, path: str) -> str:
    try:
        return str(Path(path).resolve().relative_to(decomp))
    except ValueError:
        return path


def source_line(path: str, line: int) -> str:
    try:
        return Path(path).read_text(errors="replace").splitlines()[line - 1].strip()
    except (OSError, IndexError):
        return ""


def first_use(path: str, name: str, before: int) -> int | None:
    pat = re.compile(r"\b" + re.escape(name) + r"\b")
    for no, text in enumerate(Path(path).read_text(errors="replace").splitlines()[: before - 1], 1):
        if pat.search(text) and not text.lstrip().startswith(("/*", "*", "//")):
            return no
    return None


def view_macro(decomp: Path, unit: str, lvalue: str) -> str | None:
    """`#define NAME (... NAME)` views that make NAME an rvalue: the unit's folder first."""
    roots = [Path(unit).parent, decomp / "src" / "engine", decomp / "include", decomp / "src"]
    for root in roots:
        for p in sorted(root.rglob("*.h")) if root != Path(unit).parent else sorted(root.glob("*.h")):
            for no, text in enumerate(p.read_text(errors="replace").splitlines(), 1):
                if re.match(r"\s*#\s*define\s+" + re.escape(lvalue) + r"\s+\(\(", text):
                    return f"{p.relative_to(decomp)}:{no} `{text.strip()}`"
    return None


def propose(decomp: Path, d: dict, unit: str) -> tuple[str, str]:
    """(what is wrong, the fix) for one error site."""
    msg, cls = d["msg"], d["class"]
    names = NAME_IN_QUOTES.findall(msg)
    name = names[0] if names else ""
    note = (d.get("notes") or [None])[0]
    text = source_line(d["file"], d["line"])

    if cls == "static-after-extern":
        if note and "implicit" not in note["msg"]:
            where = f"{rel(decomp, note['file'])}:{note['line']}"
            if note["file"] == d["file"]:
                return (f"`{name}` is defined `static` after a non-static prototype at line {note['line']}",
                        f"add `static` to the prototype at line {note['line']}")
            return (f"`{name}` is defined `static`, prototyped non-static in {where}",
                    f"drop the prototype from {where} (or make it `static` there when only this image includes it)")
        use = first_use(d["file"], name, d["line"])
        at = f"line {use}" if use else "its first use"
        if not use and d["file"] != unit:
            use = first_use(unit, name, 10**9)
            at = f"{rel(decomp, unit)}:{use}" if use else "its first use"
        return (f"`{name}` is called at {at} with no prototype in scope (implicit `extern int()`), then defined `static`",
                f"add a `static` prototype of `{name}` above {at}")

    if cls == "conflicting-declaration" and note and "implicit" in note["msg"]:
        return (f"`{name}` is called at line {note['line']} with no prototype in scope (implicit `int()`), then defined with another type",
                f"add a prototype of `{name}` above line {note['line']}")
    if cls == "conflicting-declaration" and note and "default promotion" in note["msg"]:
        return (f"`{name}` is declared with `()` but takes a parameter that default promotion changes",
                "write the full prototype in that declaration")
    if note and ("qualifiers" in msg or cls == "conflicting-declaration"):
        where = f"{rel(decomp, note['file'])}:{note['line']}"
        if "const" in msg:
            return (f"`{name}` is defined `const` (in .rodata) but declared non-const in {where}",
                    f"add `const` to the declaration in {where} (keeps the object in .rodata)")
        if "volatile" in text:
            return (f"`{name}` is redeclared `volatile` here but plain in {where}",
                    f"replace the redeclaration with a view macro, `#define {name} (*(volatile T*)&{name})`, "
                    "so this code keeps its volatile accesses and every other unit keeps plain ones")
        return (f"`{name}` is declared with two types: here (`{text}`) and in {where}",
                "one declaration; where one unit reads it as another type, a view macro in that unit")

    if cls == "int-assigned-to-union" or "FishingBounce" in msg:
        union = "Coord" if "Coord" in msg else "FishingBounce"
        member = "fixed" if union == "Coord" else "unk_3C"
        return (f"an integer is assigned to the union `{union}` (a GCC 2 extension)",
                f"assign the union's integer member: `.{member} = ...`")

    if cls.startswith("cast-as-lvalue"):
        m = re.match(r"\(?\s*(SELF\(\w+\))\s*\)?\s*=", text)
        if m:
            return ("assignment to `SELF(type)`, a cast (a GCC 2 extension)",
                    "use `SELF_SET(value)` (`include/psx/mem.h`)")
        lhs = re.match(r"(\w+)\s*=", text)
        macro = view_macro(decomp, unit, lhs.group(1)) if lhs else None
        if macro:
            name = lhs.group(1)
            return (f"assignment through the view macro {macro}: a cast is not an lvalue (a GCC 2 extension)",
                    f"define the view as an lvalue, e.g. `#define {name} (*(T*)&{name})` with T the view's type; "
                    "same loads and stores")
        return ("a cast used as an lvalue (a GCC 2 extension)", "assign through a pointer cast: `*(T*)&x = ...`")

    if "has no member named" in msg:
        return (f"the HAND_ASM model is out of date: {msg}", "rename the field in the model (`BOF3_PORT` builds it)")
    if "undeclared" in msg:
        return (f"the HAND_ASM model is out of date: {msg}", "declare the symbol for the model (`BOF3_PORT` builds it)")
    return (msg, "")


# Places where the game source makes a native build awkward, each with a small byte-neutral
# change that makes it seamless for any port. Counts measured on decomp 19ac47e (the workspace
# pin) with tools/survey; written by hand, kept with the generator so a rerun keeps it.
SEAMS = """## Seams

Where the game source makes a native build awkward, and the small byte-neutral change that would
make it seamless for any port. Priority order. Counts are from decomp 19ac47e; item 1 is
shrinking as the decomp lane lands this list.

1. **GCC 2 leniencies in plain C.** 107 of the 142 units the port drops fail only on a `static`
   definition after a non-static prototype (192 sites); 38 view macros in 34 files are casts used
   as lvalues (7 units); 22 units have conflicting declarations. *Form:* the fixes listed above,
   plus a gate that compiles every unit as `gcc -m32 -std=gnu89 -fsyntax-only -DBOF3_PORT`.
   *Removes from the port:* cmake/unit_fixes.toml and the probe's dropped list (today 2,890 of
   11,543 game functions have no native body because of it).
2. **"An EMI archive finished loading" notification (approved in principle).** Program overlays
   reach RAM through the game's own streaming steps, so the port cannot tell when a window's code
   changed. Every wait for a load polls `EMI_IsReady()`, which turns true at one assignment:
   `src/engine/emi/loader/emi.c` in `EMI_UpdateStream`, `*read_progress = 3;`. *Form,* the only
   such hook, one line after that assignment:

   ```c
   PORT_EMI_ARCHIVE_LOADED();
   ```

   defined once in `include/match/match.h` beside `HAND_ASM_MODEL`:

   ```c
   #if defined(BOF3_PORT)
   void Port_EmiArchiveLoaded(void);
   #define PORT_EMI_ARCHIVE_LOADED() Port_EmiArchiveLoaded()
   #else
   #define PORT_EMI_ARCHIVE_LOADED() ((void)0)
   #endif
   ```

   It expands to nothing in the matching build, so the bytes are unchanged. *Removes:* the window
   between a load finishing and the port's next refresh, and with it the fault fallback for
   overlay calls; the port installs the native module the moment the game can use it.
3. **Scratchpad through one accessor family.** 299 raw `0x1F80xxxx` literals in 13 files beside
   `SCRATCH_PAD` (13 uses), `SELF()` (21,802), `g_Self` (551), `SELF_SET` (290) and `SP_*` (76).
   *Form:* every scratchpad access through `SCRATCH_PAD`-based views in one header. *Removes:* the
   fixed mapping at 0x1F800000, so a host that cannot map that page (64-bit, wasm) can move it.
4. **Hardware and kernel addresses behind named macros.** `KERNEL_RAM` (2 uses) needs the KSEG0
   form above; 7 casts of RAM literals to pointers in 6 files. *Form:* names in `include/psx/mem.h`
   that the port redefines in one header. *Removes:* the port's forced-include prelude.
5. **One typedef for pointers stored in game memory.** 136 pointer members in 73 records, 64 of
   them function pointers; 169 pointer-to-integer and 158 integer-to-pointer casts. *Form:* a
   `typedef u32 PsxPtr;`-style name (a plain pointer under MATCHING and on 32-bit hosts) for every
   pointer word that lives in retail data. *Removes:* the 32-bit host requirement, for later.
6. **SDK calls only through the SDK headers.** 20 private prototypes of SDK functions in game
   sources (ratan2, GetGraphType, checkRECT, _SpuInit, SeAutoPan, SetAutoPan, SeAutoVol, SetAutoVol,
   _SsVmSetSeqVol, SsVabOpenHeadWithMode, ...). *Form:* declare them once in `include/psyq`.
   *Removes:* signature mismatches between the game's view and PsyZ's (a wasm link reported 3).
7. **Statics the dispatch table must reach.** 44 local functions in the resident images (2 in the
   exe, 42 in GAME.EMI #0) and 6,030 in overlays. Overlays are covered (the port globalises them
   per image); resident ones are not yet. *Form:* none needed if the port globalises the resident
   objects the same way; otherwise drop `static` from functions whose address is stored in data.
8. **HAND_ASM models in the plain build.** All 10 hand-assembly units have C models under
   `HAND_ASM_MODEL`; one was stale (`unk0C`) because nothing compiled it. *Form:* the gate in 1.
   *Removes:* port copies of hand-written routines.
9. **Compile-time switches.** MATCHING (8), NON_MATCHING (3), HAND_ASM_MODEL (10), BOF3_PORT (via
   match.h), ENGINE_LOCAL_DECLS (22) and one `BOF3_ASM_MATCH` (2). *Form:* fold `BOF3_ASM_MATCH`
   into MATCHING. *Removes:* one more switch a port has to know.
10. **Platform calls.** Already narrow: VSync 11 calls in 6 files, pad 6 in 4, Cd* 55 in 12, card 8
    in 2, GetSp/SetSp 3 in 1, Exec 1. They go through PsyQ names the port serves. *Form:* none.

The port builds against decomp main (f2fb58c at this writing).
"""


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--decomp", type=Path, required=True)
    ap.add_argument("--survey", type=Path, required=True)
    ap.add_argument("--blocked", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    decomp = args.decomp.resolve()

    blocked = set()
    if args.blocked and args.blocked.exists():
        for line in args.blocked.read_text().splitlines():
            line = line.split("#", 1)[0].strip()
            if line:
                blocked.add(line)

    rows = []
    units_by_site = collections.defaultdict(set)
    failed_units = set()
    seen = {}
    for line in args.survey.read_text().splitlines():
        r = json.loads(line)
        if r["ok"]:
            continue
        failed_units.add(rel(decomp, r["unit"]))
        for d in r["diags"]:
            if d["kind"] != "error":
                continue
            key = (d["file"], d["line"], d["msg"])
            units_by_site[key].add(rel(decomp, r["unit"]))
            if key in seen:
                continue
            what, fix = propose(decomp, d, r["unit"])
            seen[key] = len(rows)
            rows.append({"file": rel(decomp, d["file"]), "line": d["line"], "class": d["class"],
                         "image": r["image"], "what": what, "fix": fix, "key": key})

    by_class = collections.Counter(r["class"] for r in rows)
    out = [
        "# Decomp-side fixes for the native port",
        "",
        "Generated by `bof3-decomp-port/tools/survey/decomp_fixes.py` from the 32-bit C compile survey",
        "(`gcc -m32 -std=gnu89 -fsyntax-only -w`, the decomp's PsyQ 3.7 headers, `-DBOF3_PORT`, no",
        "`-DMATCHING`). Every unit compiles unmodified; these are the errors a modern compiler raises",
        "where GCC 2.7.2 accepted the code. Each fix is at declaration or macro level and changes no",
        "code bytes: check with the decomp's matching build before landing.",
        "",
        f"{len(failed_units)} units fail, at {len(rows)} unique sites:",
        "",
        "| class | sites |",
        "| --- | ---: |",
    ]
    out += [f"| {c} | {n} |" for c, n in by_class.most_common()]
    first = [r for r in rows if units_by_site[r["key"]] & blocked]
    out += ["", "## Blocking the port today", "",
            f"These {len(first)} sites keep units the port drops (--blocked) out of its link; land them first.", ""]
    for r in first:
        out.append(f"- `{r['file']}:{r['line']}`: {r['what']}. **Fix:** {r['fix']}.")
    out += ["", "## All sites, by image", ""]
    for image in sorted({r["image"] for r in rows}):
        out += [f"### {image}", "", "| site | problem | byte-neutral fix |", "| --- | --- | --- |"]
        for r in sorted((r for r in rows if r["image"] == image), key=lambda r: (r["file"], r["line"])):
            out.append(f"| `{r['file']}:{r['line']}` | {r['what']} | {r['fix']} |")
        out.append("")
    out += ["## Macro changes the port asks for", "",
            "- `include/psx/mem.h` `KERNEL_RAM`: physical `0x100` lies in the host's unmappable first 64 KB. "
            "Under `BOF3_PORT`, base it on the KSEG0 mirror `0x80000100u`; the matching build is unchanged. "
            "The port redefines it in a forced-include prelude until then.", ""]
    out += SEAMS.splitlines()
    args.out.write_text("\n".join(out) + "\n")
    print(f"{len(failed_units)} units, {len(rows)} sites -> {args.out}")


if __name__ == "__main__":
    main()
