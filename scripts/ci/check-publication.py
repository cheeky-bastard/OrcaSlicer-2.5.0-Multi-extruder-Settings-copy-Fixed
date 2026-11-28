#!/usr/bin/env python3
"""Reject local runtime data, credentials and build products in tracked source."""
import pathlib
import re
import subprocess

root = pathlib.Path(__file__).resolve().parents[2]
tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=root).decode().split("\0")
forbidden_roots = {"runtime-data", "publish", "upstream", "work", "source", "test 3mf", "out", ".aws", ".ssh", ".codex"}
forbidden_names = {"CMakeCache.txt", "project.json", "VALIDATION.txt", "credentials", "credentials.json"}
failures = []
for name in filter(None, tracked):
    relative = pathlib.PurePosixPath(name)
    if relative.parts[0].lower() in forbidden_roots or len(relative.parts) > 1 and re.fullmatch(r"build(?:[-_].*)?", relative.parts[0], re.I):
        failures.append(name)
    elif relative.name in forbidden_names or relative.name == ".env" or relative.name.startswith(".env.") and relative.suffix != ".example":
        failures.append(name)
    elif "__pycache__" in relative.parts or relative.name.endswith((".pfx", ".p12", ".log", ".pyc", ".pyo")):
        failures.append(name)
if failures:
    raise SystemExit("Disallowed publication files:\n" + "\n".join(sorted(failures)))
print(f"Publication boundary check passed for {len(tracked) - 1} tracked files")
