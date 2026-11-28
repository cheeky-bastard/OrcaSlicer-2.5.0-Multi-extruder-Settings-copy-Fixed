#!/usr/bin/env python3
"""Require every platform package and hash the exact release assets."""
import hashlib
import pathlib
import sys

folder = pathlib.Path(sys.argv[1])
required = ["*-Windows-x64-installer.exe", "*-Windows-x64-portable.zip", "*-Linux-x86_64.AppImage", "*-Linux-aarch64.AppImage", "*-macOS-universal.dmg", "OrcaSlicer-Nonplanar-source.tar.gz"]
for pattern in required:
    if len(list(folder.glob(pattern))) != 1:
        raise SystemExit(f"Expected exactly one asset matching {pattern}")
assets = sorted(path for path in folder.iterdir() if path.is_file() and path.name != "SHA256SUMS.txt")
lines = []
for asset in assets:
    with asset.open("rb") as binary:
        digest = hashlib.file_digest(binary, "sha256").hexdigest()
    lines.append(f"{digest}  {asset.name}\n")
(folder / "SHA256SUMS.txt").write_text("".join(lines), encoding="utf-8")
print(f"Verified {len(assets)} release assets")
