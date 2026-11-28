#!/usr/bin/env bash
set -euo pipefail
for arch in arm64 x86_64; do
    mkdir -p "build/$arch"
    tar -xzf "mac-bundles/mac-bundle-$arch.tar.gz" -C "build/$arch"
done
./build_release_macos.sh -u -x -a universal -t 12.0
app=build/universal/OrcaSlicer/OrcaSlicer.app
lipo -verify_arch arm64 x86_64 "$app/Contents/MacOS/OrcaSlicer"
mkdir -p build/dmg-root dist
cp -R "$app" 'build/dmg-root/OrcaSlicer Nonplanar.app'
cp CREDITS.md NOTICE.md LICENSE.txt build/dmg-root/
ln -s /Applications build/dmg-root/Applications
version=$(sed -n 's/^set(SoftFever_VERSION "\([^"]*\)")/\1/p' version.inc)
short_sha=$(printf '%.8s' "$GITHUB_SHA")
hdiutil create -volname 'OrcaSlicer Nonplanar' -srcfolder build/dmg-root -ov -format UDZO "dist/OrcaSlicer-Nonplanar-$version-$short_sha-macOS-universal.dmg"
