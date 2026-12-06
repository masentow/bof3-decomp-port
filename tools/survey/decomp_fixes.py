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
    out += ["", "## Blocked in the port's first slice (exe and GAME.EMI #0)", "",
            "These five keep units out of the port's link today; land them first.", ""]
    first = [r for r in rows if units_by_site[r["key"]] & blocked]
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
    args.out.write_text("\n".join(out) + "\n")
    print(f"{len(failed_units)} units, {len(rows)} sites -> {args.out}")


if __name__ == "__main__":
    main()
