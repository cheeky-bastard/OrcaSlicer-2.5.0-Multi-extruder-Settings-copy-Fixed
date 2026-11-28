#!/usr/bin/env bash
set -euo pipefail
version=$(sed -n 's/^set(SoftFever_VERSION "\([^"]*\)")/\1/p' version.inc)
short_sha=$(printf '%.8s' "$GITHUB_SHA")
mkdir -p dist
./scripts/check_appimage_libs.sh ./build/package ./build/package/bin/orca-slicer
image=build/OrcaSlicerNonplanar_Linux_V"$version".AppImage
if [ ! -s "$image" ]; then
    printf 'Expected AppImage was not created: %s\n' "$image" >&2
    exit 1
fi
cp "$image" "dist/OrcaSlicer-Nonplanar-$version-$short_sha-Linux-$(uname -m).AppImage"
