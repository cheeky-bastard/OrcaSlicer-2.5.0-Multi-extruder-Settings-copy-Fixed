# Build and release

The repository root is the complete modified source checkout. It contains the same dependency recipes and platform build scripts as the pinned Orca base, plus this fork's packaging and security configuration. Local runtime data, compiled binaries and personal test projects are not part of the source.

## GitHub Actions

**Build Windows**, **Build Linux** and **Build macOS** are independent workflow runs for pushes to feature/nonplanar-current or main, pull requests and manual dispatch. Each runs the reusable **Source and workflow security** checks before compiling. Windows x64, Linux x86_64/aarch64 and macOS arm64/x86_64 build their dependencies and application from source. Native test executables cover slicing, process-copy, SVG and preset-import regressions.

Each Linux architecture and each native macOS DMG can finish and publish independently. The additional universal macOS DMG needs both Mac app bundles. A failed platform or architecture does not block successful packages from the others.

Each successful platform uploads a nonplanar-* artifact, retained for 14 days. Native test summaries are retained separately for seven days. Download artifacts from the completed Actions run. The initial setup uses fresh dependency builds rather than shared dependency caches; cold builds can take several hours.

Create non-planar release tags from feature/nonplanar-current. A tag such as v2.6.0-dev-nonplanar.1 starts the platform builds and **Prepare release source**. The source workflow adds the matching archive and SHA256SUMS-source.txt to a draft prerelease. Each successful platform then adds its own assets and SHA256SUMS-<platform>.txt. There is no cross-platform release gate. Draft creation handles simultaneous publishers; a publisher updates only its own uniquely named assets. Review the available packages and publish the draft in GitHub Releases when ready. GitHub also provides source downloads for the tag.

Build jobs have read-only repository permissions. Only the separate source/package publishing jobs use contents-write permission, and publishing runs only for pushed release tags.

The workflows need the repository's ordinary GITHUB_TOKEN; no signing or upstream deployment secrets are required. GitHub may require Actions to be enabled for a new repository. Protect main and require the security/build checks once the first run establishes their names. Enable secret scanning, push protection and private vulnerability reporting where available in repository settings.

## Windows source build

Install Visual Studio 2022 C++ tools, CMake, Git, Strawberry Perl and NSIS. From the repository root, run build_win.bat -ds -i --tests --installer --msvc --msbuild --arch x64 --vs 2022. The upstream build script has a help command and options for alternate toolchains and build directories.

Run scripts/ci/test-windows.ps1 to execute the fork's selected regression groups. Set GITHUB_SHA to the source commit before invoking scripts/ci/package-windows.ps1 outside Actions. The portable package includes an empty data_dir and the license/credit notices. The installer uses its own product name, installation directory and uninstall registry key.

## Linux source build

On Ubuntu 24.04, run ./build_linux.sh -ur to install system prerequisites, then ./build_linux.sh -drlL -j 3 and ./build_linux.sh -istrlL -j 3. Run ./scripts/ci/test-unix.sh build. Set GITHUB_SHA to the source commit and run ./scripts/ci/package-linux.sh to collect the audited AppImage.

The AppImage uses the fork's data key and desktop identity. Its application payload retains the upstream executable name orca-slicer. The AppImage package helper deliberately reuses the existing Orca icon asset.

## macOS source build

Install Xcode command-line tools and Homebrew build prerequisites automake, texinfo, libtool, pkgconf, yasm, nasm, ninja and gettext. Build dependencies using ./build_release_macos.sh -d -x -j 3 -a arm64 -t 12.0, then the application with ./build_release_macos.sh -s -n -x -T -j 3 -a arm64 -t 12.0. Repeat for x86_64 to prepare both architectures. Run native-architecture regressions with scripts/ci/test-unix.sh and the corresponding build directory.

Run scripts/ci/package-macos.sh arm64 or x86_64 for a native DMG. The universal packaging job consumes both preserved app-bundle artifacts and invokes the same script without an architecture argument. Every DMG contains OrcaSlicer Nonplanar.app. The inner executable retains its upstream name; the bundle identifier is fork-specific. Windows packages are unsigned and macOS packages are not notarized. Maintainer-owned signing would be a separate setup.

## Reproducing the audit

On Linux with Python 3.11 or newer, run python3 scripts/ci/install-audit-tools.py build/audit-tools. Its checked-in manifest pins release binaries by SHA-256. Then run the publication guard, Gitleaks, actionlint and zizmor commands from .github/workflows/security.yml. Audit tools and reports belong under ignored build directories.

Retain all copyright and dependency notices when redistributing packages. Use the matching source tag for a binary release; CREDITS.md records pinned engine provenance.
