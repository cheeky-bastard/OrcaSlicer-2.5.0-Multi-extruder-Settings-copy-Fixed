#!/usr/bin/env python3
"""Install the pinned Linux audit binaries after SHA-256 verification."""
import hashlib
import io
import json
import pathlib
import sys
import tarfile
import urllib.request

pins = json.loads(pathlib.Path(__file__).with_name("audit-tools.json").read_text())
destination = pathlib.Path(sys.argv[1]).resolve()
destination.mkdir(parents=True, exist_ok=True)
for name, pin in pins.items():
    with urllib.request.urlopen(pin["url"], timeout=120) as response:
        archive = response.read()
    if hashlib.sha256(archive).hexdigest() != pin["sha256"]:
        raise SystemExit(f"SHA-256 mismatch for {name}")
    with tarfile.open(fileobj=io.BytesIO(archive), mode="r:gz") as package:
        binaries = [member for member in package.getmembers() if pathlib.PurePosixPath(member.name).name == name and member.isfile()]
        if len(binaries) != 1:
            raise SystemExit(f"Expected one {name} binary")
        # Write only the binary, never arbitrary paths or symlinks from an archive.
        binary = destination / name
        binary.write_bytes(package.extractfile(binaries[0]).read())
        binary.chmod(0o755)
    print(f"Verified {name} {pin['version']}")
