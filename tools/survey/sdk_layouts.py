#!/usr/bin/env python3
"""Compare SDK record sizes between the game's PsyQ 3.7 headers and PsyZ's headers (32-bit host).

A record whose size differs cannot cross the game/PsyZ boundary as is: the call
needs a bridge in `src/shim/`. Both probes compile with `gcc -m32`; the PsyZ side
defines `__psyz` as the PsyZ library does.

    tools/survey/sdk_layouts.py --decomp ../bof3/decomp --psyz third_party/psyz --out build/survey
"""

from __future__ import annotations

import argparse
import json
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

TYPES = [
    "RECT", "DISPENV", "DRAWENV", "DR_ENV", "DR_MODE", "DR_TPAGE", "DR_AREA", "DR_OFFSET", "DR_TWIN", "DR_MOVE",
    "DR_LOAD", "POLY_F3", "POLY_F4", "POLY_FT3", "POLY_FT4", "POLY_G3", "POLY_G4", "POLY_GT3", "POLY_GT4",
    "LINE_F2", "LINE_G2", "LINE_F3", "LINE_F4", "SPRT", "SPRT_8", "SPRT_16", "TILE", "TILE_1", "TILE_8",
    "TILE_16", "TIM_IMAGE", "MATRIX", "VECTOR", "SVECTOR", "CVECTOR", "DVECTOR", "CdlLOC", "CdlFILE",
    "CdlFILTER", "SpuCommonAttr", "SpuVoiceAttr", "SpuReverbAttr", "SpuVolume", "SndVolume", "VabHdr",
    "ProgAtr", "VagAtr", "struct EXEC", "struct DIRENTRY", "DECDCTENV",
]


def probe(headers: str, cflags: list[str]) -> dict[str, int]:
    body = headers + "\n#include <stdio.h>\nint main(void){\n"
    for t in TYPES:
        body += f'#ifdef PROBE_SKIP_{t.replace(" ", "_")}\n#else\nprintf("%s=%u\\n", "{t}", (unsigned)sizeof({t}));\n#endif\n'
    body += "return 0;}\n"
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "probe.c"
        exe = Path(tmp) / "probe"
        sizes = {}
        missing = []
        # Drop the names a header set does not define, one compile at a time.
        skip: list[str] = []
        for _ in range(len(TYPES) + 1):
            src.write_text("".join(f"#define PROBE_SKIP_{s.replace(' ', '_')}\n" for s in skip) + body)
            proc = subprocess.run(["gcc", "-m32", "-w", *cflags, str(src), "-o", str(exe)], capture_output=True, text=True)
            if proc.returncode == 0:
                break
            bad = next((t for t in TYPES if t not in skip and (f"‘{t}’" in proc.stderr or f"‘{t.split()[-1]}’" in proc.stderr)), None)
            if bad is None:
                raise SystemExit(proc.stderr[:2000])
            skip.append(bad)
            missing.append(bad)
        out = subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout
        for line in out.splitlines():
            k, v = line.split("=")
            sizes[k] = int(v)
        for m in missing:
            sizes[m] = None
    return sizes


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--decomp", type=Path, required=True)
    ap.add_argument("--psyz", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()
    psyq = probe("#include <sys/types.h>\n#include <libgte.h>\n#include <libgpu.h>\n#include <libcd.h>\n"
                 "#include <libspu.h>\n#include <libsnd.h>\n#include <kernel.h>\n#include <libpress.h>\n",
                 ["-I", str(ROOT / "src" / "shim" / "psyq37"), "-I", str(args.decomp.resolve() / "include" / "psyq")])
    psyz = probe("#include <psyz.h>\n#include <libgte.h>\n#include <libgpu.h>\n#include <libcd.h>\n#include <libspu.h>\n"
                 "#include <libsnd.h>\n#include <kernel.h>\n#include <libpress.h>\n",
                 ["-D__psyz", "-I", str(args.psyz.resolve() / "psyz" / "include")])
    rows = [{"type": t, "psyq37": psyq.get(t), "psyz": psyz.get(t)} for t in TYPES]
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "sdk_layouts.json").write_text(json.dumps(rows, indent=1) + "\n")
    diff = [r for r in rows if r["psyq37"] != r["psyz"]]
    print(f"{len(rows)} records, {len(diff)} differ:")
    for r in diff:
        print(f"  {r['type']:18} psyq37={r['psyq37']} psyz={r['psyz']}")


if __name__ == "__main__":
    main()
