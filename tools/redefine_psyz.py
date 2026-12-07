#!/usr/bin/env python3
"""Builds libpsyz_port.a by renaming PsyZ symbols replaced by the port shim.

Each non-comment line of the renames file is either:
  old new          -- rename in every archive member (keeps PsyZ internal calls on `new`)
  old new defined  -- rename only in the member(s) defining `old`, so PsyZ's own callers
                      resolve to the port's replacement implementation instead of a stub
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import tempfile
from collections import Counter
from pathlib import Path


def parse_renames(
    path: Path, sym_prefix: str
) -> tuple[list[tuple[str, str]], list[tuple[str, str]]]:
    all_renames: list[tuple[str, str]] = []
    def_renames: list[tuple[str, str]] = []
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) == 2:
            all_renames.append((sym_prefix + parts[0], sym_prefix + parts[1]))
        elif len(parts) == 3 and parts[2] == "defined":
            def_renames.append((sym_prefix + parts[0], sym_prefix + parts[1]))
        else:
            raise SystemExit(f"{path}:{lineno}: invalid rename entry: {raw!r}")
    return all_renames, def_renames


def find_defining_members(nm: str, archive: Path, targets: set[str]) -> list[str]:
    if not targets:
        return []
    out = subprocess.check_output([nm, "--defined-only", "-A", str(archive)], text=True)
    members: list[str] = []
    seen: set[str] = set()
    for line in out.splitlines():
        cols = line.split()
        if len(cols) < 3 or cols[-1] not in targets:
            continue
        # `-A` prefixes `<archive>:<member>:`; split from the right to survive Windows drive letters.
        header = line.rsplit(":", 2)
        if len(header) < 3:
            continue
        member = header[1]
        if member not in seen:
            seen.add(member)
            members.append(member)
    return members


def write_sym_map(path: Path, pairs: list[tuple[str, str]]) -> None:
    path.write_text("".join(f"{old} {new}\n" for old, new in pairs), encoding="utf-8")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--input", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    ap.add_argument("--renames", type=Path, required=True)
    ap.add_argument("--sym-prefix", default="")
    ap.add_argument("--objcopy", required=True)
    ap.add_argument("--ar", required=True)
    ap.add_argument("--nm", required=True)
    args = ap.parse_args()

    all_renames, def_renames = parse_renames(args.renames, args.sym_prefix)
    args.output.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="psyz_port_") as tmp_name:
        tmp = Path(tmp_name)
        staged = tmp / args.output.name
        if all_renames:
            all_map = tmp / "all_renames.txt"
            write_sym_map(all_map, all_renames)
            subprocess.check_call(
                [args.objcopy, f"--redefine-syms={all_map}", str(args.input), str(staged)]
            )
        else:
            shutil.copy2(args.input, staged)

        if def_renames:
            members = find_defining_members(args.nm, staged, {old for old, _ in def_renames})
            if members:
                counts = Counter(
                    subprocess.check_output([args.ar, "t", str(staged)], text=True).splitlines()
                )
                for member in members:
                    if counts[member] != 1:
                        raise SystemExit(
                            f"cannot safely replace duplicate archive member {member!r}"
                        )
                def_map = tmp / "def_renames.txt"
                write_sym_map(def_map, def_renames)
                subprocess.check_call([args.ar, "x", str(staged), *members], cwd=tmp)
                for member in members:
                    obj = tmp / member
                    subprocess.check_call([args.objcopy, f"--redefine-syms={def_map}", str(obj)])
                subprocess.check_call([args.ar, "rs", str(staged), *members], cwd=tmp)

        shutil.copy2(staged, args.output)


if __name__ == "__main__":
    main()
