#!/usr/bin/env python3
"""Attach one successful platform's assets without waiting for other builds."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def ensure_release(repository, tag, commit):
    view = ("gh", "release", "view", tag, "--repo", repository, "--json", "tagName")
    try:
        run(*view)
    except subprocess.CalledProcessError:
        try:
            run("gh", "release", "create", tag, "--repo", repository, "--verify-tag", "--draft", "--prerelease",
                "--target", commit, "--title", "OrcaSlicer Nonplanar " + tag,
                "--notes-file", "docs/RELEASE_NOTES.md")
        except subprocess.CalledProcessError:
            # Another platform may have created the same draft in the meantime.
            # Only accept the failure when that release can now be read.
            run(*view)


def publish(folder, label):
    repository = os.environ["GITHUB_REPOSITORY"]
    tag = os.environ["GITHUB_REF_NAME"]
    commit = os.environ["GITHUB_SHA"]
    if not os.environ.get("GH_TOKEN"):
        raise ValueError("GH_TOKEN is required")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repository):
        raise ValueError("Invalid repository")
    if not re.fullmatch(r"v[0-9][A-Za-z0-9._+-]*-nonplanar\.[A-Za-z0-9._-]+", tag):
        raise ValueError("A non-planar release tag is required")
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Invalid build revision")
    head = run("git", "rev-parse", "HEAD").strip()
    if head != run("git", "rev-parse", commit + "^{commit}").strip():
        raise ValueError("Publisher checkout does not match the built commit")
    markers = {
        "windows-x64": ("-Windows-x64-", (".exe", ".zip")),
        "linux-x86_64": ("-Linux-x86_64", (".AppImage",)),
        "linux-aarch64": ("-Linux-aarch64", (".AppImage",)),
        "macos-arm64": ("-macOS-arm64", (".dmg",)),
        "macos-x64": ("-macOS-x86_64", (".dmg",)),
        "macos-universal": ("-macOS-universal", (".dmg",)),
    }
    if label not in markers and label != "source":
        raise ValueError("Unknown package label")
    files = []
    for path in sorted(Path(folder).iterdir()):
        if path.name.startswith("SHA256SUMS-"):
            continue
        if path.is_symlink() or not path.is_file():
            raise ValueError("Release assets must be regular files")
        if label == "source":
            valid = path.name == "OrcaSlicer-Nonplanar-source.tar.gz"
        else:
            marker, suffixes = markers[label]
            valid = (path.name.startswith("OrcaSlicer-Nonplanar-") and
                     "-" + commit[:8] + marker in path.name and path.name.endswith(suffixes))
        if not valid:
            raise ValueError("Asset does not match this platform and commit: " + path.name)
        files.append(path)
    if not files:
        raise ValueError("No release assets found")
    checksums = Path(folder) / ("SHA256SUMS-" + label + ".txt")
    checksums.write_text("".join(hashlib.sha256(path.read_bytes()).hexdigest() + "  " + path.name + "\n"
                                 for path in files), encoding="utf-8", newline="\n")
    ensure_release(repository, tag, head)
    run("gh", "release", "upload", tag, *(str(path) for path in files), str(checksums),
        "--repo", repository, "--clobber")
    print("Uploaded " + label + " assets and checksums")


if __name__ == "__main__":
    try:
        publish(Path(sys.argv[1]), sys.argv[2])
    except (ValueError, KeyError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from error
