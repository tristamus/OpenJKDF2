#!/usr/bin/env python3
"""Compile and run the OpenJKDF2 roleplay host tests under ASan + UBSan."""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def find_compiler(preferred: str | None = None) -> str:
    candidates = [preferred] if preferred else ["cc", "gcc", "clang"]
    for cand in candidates:
        if cand and shutil.which(cand):
            return cand
    raise RuntimeError("No C compiler found in PATH")


def main() -> int:
    parser = argparse.ArgumentParser(description="Run Roleplay Mod host unit tests (ASan + UBSan)")
    parser.add_argument("--cc", default=None, help="C compiler to use")
    args = parser.parse_args()

    cc = find_compiler(args.cc)
    with tempfile.TemporaryDirectory(prefix="openjk-rp-tests-") as tmpdir:
        # Use the real command routing functions with a recording chat transport.
        sources = {
            "General/stdString.c": ["stdString_CharToWchar"],
            "Gameplay/jkRoleplay.c": [
                "rp_cmd_whisper", "jkRoleplay_TrySlashChat", "jkRoleplay_StartupCvars",
                "jkRoleplay_StartupCommands", "rp_release_overrides",
            ],
        }
        functions = []
        for path, names in sources.items():
            source = (ROOT / "src" / path).read_text(encoding="utf-8")
            for name in names:
                match = re.search(rf"^(?:static )?(?:int|void) {name}\([^\n]*\)\n\{{[\s\S]*?^\}}", source, re.M)
                if not match:
                    raise ValueError(f"Cannot find {name} in {path}")
                functions.append(match.group())
        (Path(tmpdir) / "roleplay_routing.inc").write_text("\n\n".join(functions), encoding="utf-8")

        compile_cmd = [
            cc,
            "-std=c11",
            "-O1",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer",
            f"-I{ROOT / 'src'}",
            f"-I{tmpdir}",
            str(ROOT / "src/Gameplay/jkRoleplayPure.c"),
        ]
        for suite in ("test_roleplay_host", "test_roleplay_routing"):
            binary = Path(tmpdir) / suite
            cmd = compile_cmd + [str(ROOT / f"src/Tests/{suite}.c"), "-lm", "-o", str(binary)]
            print("$", " ".join(cmd), flush=True)
            subprocess.run(cmd, check=True)
            subprocess.run([str(binary)], check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
