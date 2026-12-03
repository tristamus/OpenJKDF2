#!/usr/bin/env python3
"""Reproducible Sith GOB v0x14 packager and verifier for the OpenJKDF2 Roleplay Mod.

Packs custom Roleplay `.KEY` animations (`3do/key/rp_*.key`), Roleplay Toolkit
COGs (`cog/rp_*.cog`), and any optional resource files (`3do/`, `mat/`, `sound/`,
`misc/`) into a deterministic `rp_mod.gob` matching OpenJKDF2's `stdGob.c` and
LucasArts `Res2.gob` v0x14 format.

Usage:
    python3 build_rp_gob.py                     # Pack mod/ -> mod/rp_mod.gob
    python3 build_rp_gob.py --allow-missing-keys # Pack even before .key files exist
    python3 build_rp_gob.py --verify-only mod/rp_mod.gob
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

GOB_MAGIC = b"GOB "
GOB_VERSION = 0x14
HEADER_SIZE = 12
COUNT_SIZE = 4
ENTRY_SIZE = 136
MAX_NAME_LEN = 127

EXPECTED_KEYS = [
    "3do\\key\\rp_sit.key",
    "3do\\key\\rp_sit_armed.key",
    "3do\\key\\rp_sitground.key",
    "3do\\key\\rp_sleep.key",
    "3do\\key\\rp_meditate.key",
    "3do\\key\\rp_kneel.key",
    "3do\\key\\rp_lean.key",
    "3do\\key\\rp_dance.key",
    "3do\\key\\rp_surrender.key",
    "3do\\key\\rp_bow.key",
    "3do\\key\\rp_wave.key",
    "3do\\key\\rp_salute.key",
    "3do\\key\\rp_drink.key",
    "3do\\key\\rp_smoke.key",
    "3do\\key\\rp_cheer.key",
    "3do\\key\\rp_clap.key",
]

EXPECTED_COGS = [
    "cog\\rp_bartender.cog",
    "cog\\rp_furniture.cog",
    "cog\\rp_hotel_door.cog",
    "cog\\rp_jukebox.cog",
    "cog\\rp_safezone.cog",
    "cog\\rp_wardrobe.cog",
]

SITH_RESOURCE_ROOTS = ("3do", "cog", "mat", "misc", "sound")
ALLOWED_EXTENSIONS = {
    ".key",
    ".cog",
    ".3do",
    ".mat",
    ".wav",
    ".snd",
    ".pup",
    ".dat",
    ".cmp",
    ".spr",
    ".par",
    ".uni",
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def canonical_gob_name(rel_posix: str) -> str:
    parts = [p for p in rel_posix.replace("\\", "/").split("/") if p]
    if not parts or any(p in (".", "..") for p in parts):
        raise ValueError(f"Unsafe GOB entry path: {rel_posix!r}")
    name = "\\".join(parts).lower()
    raw = name.encode("ascii")
    if len(raw) > MAX_NAME_LEN:
        raise ValueError(f"GOB entry path exceeds {MAX_NAME_LEN} bytes: {name!r}")
    return name


def discover_entries(mod_dir: Path) -> List[Tuple[str, Path]]:
    entries: Dict[str, Path] = {}
    for subdir in SITH_RESOURCE_ROOTS:
        root = mod_dir / subdir
        if not root.is_dir():
            continue
        for file_path in sorted(root.rglob("*")):
            if not file_path.is_file():
                continue
            if file_path.suffix.lower() not in ALLOWED_EXTENSIONS:
                continue
            rel = file_path.relative_to(mod_dir).as_posix()
            gob_name = canonical_gob_name(rel)
            if gob_name in entries:
                raise ValueError(
                    f"Case-insensitive duplicate GOB entry {gob_name!r}: "
                    f"{entries[gob_name]} vs {file_path}"
                )
            entries[gob_name] = file_path
    return sorted(entries.items(), key=lambda item: item[0])


def pack_gob(entries: List[Tuple[str, Path]], output_path: Path) -> Dict[str, object]:
    if not entries:
        raise ValueError("Refusing to create an empty GOB archive.")

    payloads: List[Tuple[str, Path, bytes, str]] = []
    for gob_name, src_path in entries:
        data = src_path.read_bytes()
        payloads.append((gob_name, src_path, data, sha256_bytes(data)))

    num_files = len(payloads)
    table_offset = HEADER_SIZE
    data_cursor = HEADER_SIZE + COUNT_SIZE + (num_files * ENTRY_SIZE)

    directory_blob = bytearray()
    manifest_entries: List[Dict[str, object]] = []

    for gob_name, src_path, data, digest in payloads:
        name_bytes = gob_name.encode("ascii")
        padded_name = name_bytes + b"\x00" * (128 - len(name_bytes))
        size = len(data)
        directory_blob.extend(struct.pack("<Ii128s", data_cursor, size, padded_name))
        manifest_entries.append(
            {
                "name": gob_name,
                "source": str(src_path),
                "offset": data_cursor,
                "size": size,
                "sha256": digest,
            }
        )
        data_cursor += size

    output_path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path = output_path.with_suffix(output_path.suffix + ".tmp")
    with tmp_path.open("wb") as f:
        f.write(struct.pack("<4sII", GOB_MAGIC, GOB_VERSION, table_offset))
        f.write(struct.pack("<I", num_files))
        f.write(directory_blob)
        for _, _, data, _ in payloads:
            f.write(data)
    os.replace(tmp_path, output_path)

    gob_bytes = output_path.read_bytes()
    return {
        "format": "GOB",
        "version": GOB_VERSION,
        "output": str(output_path),
        "size": len(gob_bytes),
        "sha256": sha256_bytes(gob_bytes),
        "entryCount": num_files,
        "entries": manifest_entries,
    }


def verify_gob(
    gob_path: Path,
    expected_sources: Optional[Dict[str, Path]] = None,
) -> Dict[str, object]:
    raw = gob_path.read_bytes()
    total_size = len(raw)
    if total_size < HEADER_SIZE + COUNT_SIZE:
        raise ValueError(f"GOB file too small ({total_size} bytes)")

    magic, version, table_offset = struct.unpack_from("<4sII", raw, 0)
    if magic != GOB_MAGIC:
        raise ValueError(f"Bad GOB magic: {magic!r} (expected {GOB_MAGIC!r})")
    if version != GOB_VERSION:
        raise ValueError(f"Bad GOB version: {version:#x} (expected {GOB_VERSION:#x})")
    if table_offset < HEADER_SIZE or table_offset + COUNT_SIZE > total_size:
        raise ValueError(f"Out-of-bounds entry table offset: {table_offset}")

    (num_files,) = struct.unpack_from("<I", raw, table_offset)
    table_end = table_offset + COUNT_SIZE + (num_files * ENTRY_SIZE)
    if table_end > total_size:
        raise ValueError(
            f"Entry table extends past EOF ({table_end} > {total_size})"
        )

    seen_names = set()
    spans: List[Tuple[int, int, str]] = []
    verified_entries: List[Dict[str, object]] = []

    for idx in range(num_files):
        entry_off = table_offset + COUNT_SIZE + (idx * ENTRY_SIZE)
        file_offset, file_size, raw_name = struct.unpack_from(
            "<Ii128s", raw, entry_off
        )
        nul_pos = raw_name.find(b"\x00")
        if nul_pos <= 0:
            raise ValueError(f"Entry {idx} has empty or unterminated filename")
        name_bytes = raw_name[:nul_pos]
        if any(b != 0 for b in raw_name[nul_pos:]):
            raise ValueError(f"Entry {idx} has non-zero padding after NUL terminator")
        name = name_bytes.decode("ascii")
        if "/" in name or name != name.lower():
            raise ValueError(
                f"Entry {idx} name is not lowercase backslash canonical: {name!r}"
            )
        if name in seen_names:
            raise ValueError(f"Duplicate entry in GOB: {name!r}")
        seen_names.add(name)

        if file_size < 0:
            raise ValueError(f"Entry {name!r} has negative size {file_size}")
        if file_offset < HEADER_SIZE or (file_offset + file_size) > total_size:
            raise ValueError(
                f"Entry {name!r} span [{file_offset}, {file_offset + file_size}) out of bounds"
            )
        # Ensure payload does not overlap the directory table itself.
        if not (file_offset + file_size <= table_offset or file_offset >= table_end):
            raise ValueError(f"Entry {name!r} overlaps directory table")

        payload = raw[file_offset : file_offset + file_size]
        digest = sha256_bytes(payload)
        if expected_sources and name in expected_sources:
            src_bytes = expected_sources[name].read_bytes()
            if payload != src_bytes:
                raise ValueError(
                    f"Byte mismatch for {name!r} vs {expected_sources[name]}"
                )

        spans.append((file_offset, file_offset + file_size, name))
        verified_entries.append(
            {
                "name": name,
                "offset": file_offset,
                "size": file_size,
                "sha256": digest,
            }
        )

    spans.sort()
    for i in range(1, len(spans)):
        prev_start, prev_end, prev_name = spans[i - 1]
        cur_start, cur_end, cur_name = spans[i]
        if cur_start < prev_end:
            raise ValueError(
                f"Overlapping spans: {prev_name!r} [{prev_start},{prev_end}) "
                f"vs {cur_name!r} [{cur_start},{cur_end})"
            )

    return {
        "ok": True,
        "gob": str(gob_path),
        "magic": magic.decode("ascii"),
        "version": f"0x{version:02x}",
        "tableOffset": table_offset,
        "entryCount": num_files,
        "size": total_size,
        "sha256": sha256_bytes(raw),
        "entries": verified_entries,
    }


def verify_with_red_agent(gob_path: Path, red_agent: Path) -> Dict[str, object]:
    proc = subprocess.run(
        [str(red_agent), "archive", str(gob_path)],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"red-agent archive failed (exit {proc.returncode}): {proc.stdout} {proc.stderr}"
        )
    data = json.loads(proc.stdout)
    if not data.get("ok"):
        raise RuntimeError(f"red-agent archive reported not ok: {data}")
    return data


def main(argv: Optional[List[str]] = None) -> int:
    script_dir = Path(__file__).resolve().parent
    default_red = (
        script_dir.parent
        / "tools"
        / "red-0.9.0-linux"
        / "RED-0.9.0-linux-x86_64"
        / "usr"
        / "bin"
        / "red-agent"
    )

    parser = argparse.ArgumentParser(
        description="Build and verify rp_mod.gob for OpenJKDF2 Roleplay Mod."
    )
    parser.add_argument(
        "--mod-dir",
        type=Path,
        default=script_dir,
        help="Root mod directory containing 3do/ and cog/ (default: script dir)",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=None,
        help="Output .gob path (default: <mod-dir>/rp_mod.gob)",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=None,
        help="Optional JSON manifest output path",
    )
    parser.add_argument(
        "--allow-missing-keys",
        action="store_true",
        help="Allow packing even if some expected 3do\\key\\rp_*.key files are not yet present",
    )
    parser.add_argument(
        "--verify-only",
        type=Path,
        default=None,
        help="Verify an existing .gob file without rebuilding",
    )
    parser.add_argument(
        "--red-agent",
        type=Path,
        default=default_red if default_red.is_file() else None,
        help="Optional path to red-agent binary for cross-verification",
    )
    args = parser.parse_args(argv)

    if args.verify_only is not None:
        report = verify_gob(args.verify_only)
        if args.red_agent and args.red_agent.is_file():
            red_report = verify_with_red_agent(args.verify_only, args.red_agent)
            report["redAgentVerified"] = True
            report["redAgentEntryCount"] = red_report.get("count")
        print(json.dumps(report, indent=2))
        return 0

    mod_dir = args.mod_dir.resolve()
    output_path = (args.output or (mod_dir / "rp_mod.gob")).resolve()
    entries = discover_entries(mod_dir)
    entry_names = {name for name, _ in entries}

    missing_keys = [k for k in EXPECTED_KEYS if k not in entry_names]
    missing_cogs = [c for c in EXPECTED_COGS if c not in entry_names]

    if missing_cogs:
        print(
            f"ERROR: Missing expected RP COG files: {', '.join(missing_cogs)}",
            file=sys.stderr,
        )
        return 2

    if missing_keys and not args.allow_missing_keys:
        print(
            f"ERROR: Missing {len(missing_keys)} expected RP .KEY animations "
            f"(pass --allow-missing-keys for a partial build): {', '.join(missing_keys)}",
            file=sys.stderr,
        )
        return 2

    manifest = pack_gob(entries, output_path)
    verify_report = verify_gob(output_path, expected_sources=dict(entries))

    red_verified = False
    if args.red_agent and args.red_agent.is_file():
        red_report = verify_with_red_agent(output_path, args.red_agent)
        red_entries = [e["name"] for e in red_report.get("entries", [])]
        our_entries = [e["name"] for e in verify_report["entries"]]
        if red_entries != our_entries:
            raise RuntimeError(
                f"red-agent entry mismatch: {red_entries} != {our_entries}"
            )
        red_verified = True

    result = {
        "ok": True,
        "output": str(output_path),
        "size": manifest["size"],
        "sha256": manifest["sha256"],
        "entryCount": manifest["entryCount"],
        "keyCount": sum(1 for n, _ in entries if n.endswith(".key")),
        "cogCount": sum(1 for n, _ in entries if n.endswith(".cog")),
        "missingExpectedKeys": missing_keys,
        "binaryVerified": verify_report["ok"],
        "redAgentVerified": red_verified,
        "entries": [e["name"] for e in verify_report["entries"]],
    }

    if args.manifest:
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        args.manifest.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
