#!/usr/bin/env bash
set -euo pipefail
target=${1:-universal}
case "$target" in
  universal)
    for arch in arm64 x86_64; do
        mkdir -p "build/$arch"
        tar -xzf "mac-bundles/mac-bundle-$arch.tar.gz" -C "build/$arch"
    done
    ./build_release_macos.sh -u -x -a universal -t 12.0
    ;;
  arm64|x86_64) ;;
  *) echo 'Expected arm64, x86_64, or universal' >&2; exit 1 ;;
esac
app="build/$target/OrcaSlicer/OrcaSlicer.app"
if [ "$target" = universal ]; then
    lipo "$app/Contents/MacOS/OrcaSlicer" -verify_arch arm64 x86_64
else
    lipo "$app/Contents/MacOS/OrcaSlicer" -verify_arch "$target"
fi
dmg_root="build/dmg-root-$target"
mkdir -p "$dmg_root" dist
ditto "$app" "$dmg_root/OrcaSlicer Nonplanar.app"
cp CREDITS.md NOTICE.md LICENSE.txt "$dmg_root/"
if [ ! -L "$dmg_root/Applications" ]; then ln -s /Applications "$dmg_root/Applications"; fi
version=$(sed -n 's/^set(SoftFever_VERSION "\([^"]*\)")/\1/p' version.inc)
short_sha=$(printf '%.8s' "$GITHUB_SHA")
hdiutil create -volname 'OrcaSlicer Nonplanar' -srcfolder "$dmg_root" -ov -format UDZO "dist/OrcaSlicer-Nonplanar-$version-$short_sha-macOS-$target.dmg"
