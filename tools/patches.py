"""Port-owned patches to game units: patches/*.patch, applied to build-directory copies.

Each patch is one problem: a header (why, the decomp site, how it can be dropped), then a unified
diff with a/ and b/ paths relative to the decomp. The patched copies live under gen/patched; the
decomp checkout is never written. A patch that no longer applies stops the build. A patched
header shadows the original for every unit: their include paths start at the patched tree.
"""

from __future__ import annotations

import re
import shutil
import subprocess
import sys
from pathlib import Path

TARGET = re.compile(r"^\+\+\+ b/(\S+)", re.M)


def apply(decomp: Path, patch_dir: Path, out_dir: Path) -> dict[str, str]:
    """Applies every patch; returns original unit path -> its patched copy."""
    patched: dict[str, str] = {}
    if out_dir.exists():
        shutil.rmtree(out_dir)
    for patch in sorted(patch_dir.glob("*.patch")):
        for rel in TARGET.findall(patch.read_text()):
            copy = out_dir / rel
            if not copy.exists():
                copy.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(decomp / rel, copy)
            patched[str(decomp / rel)] = str(copy)
        result = subprocess.run(
            [
                "patch",
                "-p1",
                "--batch",
                "--forward",
                "--silent",
                "-d",
                str(out_dir),
                "-i",
                str(patch),
            ],
            capture_output=True,
            text=True,
        )
        if result.returncode != 0:
            sys.exit(
                f"patches: {patch.name} no longer applies to {decomp}; the decomp moved: drop or "
                f"redo it\n{result.stdout}{result.stderr}"
            )
    return patched


def redirect(units: list[dict], patched: dict[str, str], out_dir: Path) -> None:
    """Points each patched unit at its copy, its own folder first for quoted includes. When a
    header is patched, every unit's include path starts at the patched tree."""
    shadows = [str(out_dir / "src"), str(out_dir / "include")]
    headers = any(not original.endswith(".c") for original in patched)
    for u in units:
        copy = patched.get(u["file"])
        if copy:
            u["compile"] = copy
            u["includes"] = [str(Path(u["file"]).parent), *u["includes"]]
        if headers:
            u["includes"] = [*shadows, *u["includes"]]
