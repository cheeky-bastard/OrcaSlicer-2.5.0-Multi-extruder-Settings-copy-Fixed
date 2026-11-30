# OrcaSlicer Nonplanar

Experimental **OrcaSlicer 2.6.0-dev** fork that brings [PancakeSlicer](https://github.com/ZimengXiong/PancakeSlicer)'s non-planar slicing into Orca's standard interface. Maintained by [cheeky-bastard](https://github.com/cheeky-bastard).

This is an independent community fork. OrcaSlicer, PancakeSlicer and their contributors retain credit for their work; see [CREDITS](CREDITS.md), [NOTICE](NOTICE.md) and the [original Orca README](README.upstream.md).

This work lives on **feature/nonplanar-current**, based on upstream Orca main at [cefc5e474e0f](https://github.com/OrcaSlicer/OrcaSlicer/commit/cefc5e474e0f6a90adfe49a62d57ee474d8e55f9). It retains the settings-copy and earlier non-planar histories. Upstream main identifies itself as 2.6.0-dev; the repository name reflects its earlier version. The [2.5.2 branch](https://github.com/cheeky-bastard/OrcaSlicer-2.5.0-Multi-extruder-Settings-copy-Fixed/tree/feature/nonplanar-2.5.2) remains available as the release-based fallback.

## Features and included fixes

| Change | Result |
| --- | --- |
| Optional non-planar slicing | Enable it in **Process → Others → Special mode**. A dedicated **Non-planar** tab appears with settings grouped by purpose. The feature defaults to off. |
| Non-planar region painting | Circle/Sphere brushes, horizontal height bands and angle-controlled Fill. A separate surface-angle highlight previews upward-facing slopes; Include/Exclude highlighted paints the matching patches across the selected model. See [painting behavior](docs/HLSD/nonplanar-region-painting.md). |
| Non-planar test models | Right-click the bed, plate or an object in Prepare and choose **Non Planar Test models**. Includes five Pancake model families and 22 angle variants, loaded using your current printer and process settings. |
| Planar half-height outer walls | Optional under **Quality → Layer height**. Eligible outer walls print at half height while inner walls and infill retain normal layers. Full Spectrum takes priority; the saved choice resumes when mixing is off. See [behavior and limits](docs/HLSD/half-height-walls.md). |
| Feature colors and tools | Assign separate filaments to outer/inner walls, sparse/internal solid infill and top/bottom surfaces on supported independent toolchangers. |
| Mixed nozzle diameters | Percentage line widths resolve through the filament-to-nozzle map, including 0.2/0.4/0.6/0.8 mm combinations. Curved finishing widths use the assigned nozzle. |
| Curved path optimization fix | Preserves curved walls and infill through Orca's native optimizer; corrects a distance-unit mismatch that removed walls and produced long straight chords. |
| Bugfix Case 0001: curved patch identity | Keeps distinct curved patches with identical bounds, preventing missing-facet projection errors. Existing deposition-order checks and planar fallback remain active. |
| Prime tower scheduling fix | Prevents height-band fragmentation from producing thousands of logical passes and an oversized tower falsely reported outside the bed. Printable-area checks remain active. |
| Clearance-repair hang fix | Prevents the background slicing worker waiting for itself during repair or planar fallback. External edits and user cancellation retain normal handling. |
| Custom tool-change lifts | Tracks relative Z moves from the cached position and keeps explicit position restores through cooling, so extrusion resumes at the planned printing height after a custom lift. |
| Custom print-head editor | A pencil beside the Print head selector opens a component editor with a live geometry preview. Start an empty toolhead or edit an existing copy, bulk-select and remove components, and adjust margins and nozzle allowances; custom head geometry travels with saved 3MF projects. Import separate STL components, place and rotate them, and assign nozzle/body/duct roles. Import/export self-contained JSON profiles to share measured definitions. Mesh clearance uses conservative cells rather than exact triangle intersection. |
| Selected-head preview | Optional print-head display in Preview, with shaded imported STLs, an opacity slider and outlines for box components; changing the head profile refreshes its geometry and label. A reslice updates the actual clearance checks. |
| Bugfix Case 0002: head selection | Commits the Print head dropdown to the actual configuration, so slicing, preview and saved projects use the selected profile. The preview also honours "Use printer head profile". |
| Process/tool settings copy fixes | Copies saved/default process differences across compatible active tools, respecting mapped process columns and destination selection. |
| Existing Orca presets | Automatically copies existing Orca user presets and enabled printer/material choices into this installation. Existing fork presets and selections take priority; a fresh setup retains the stock selections. |
| Pancake extrusion fixes | Includes [PR104](https://github.com/ZimengXiong/PancakeSlicer/pull/104) for stationary Klipper conformal priming and [PR120](https://github.com/ZimengXiong/PancakeSlicer/pull/120) for volumetric limits on moving prime segments. |

The imported methods include Auto, Manual, Curved tops, Smooth morph, Slant, Conformal layers and advanced rotary/field/routing options. Advanced route-search performance and rotary hardware operation remain unqualified.

Feature-color non-planar slicing currently targets **independent fixed-XYZ toolchangers**, one unpainted print region and no support or raft. This path excludes single-nozzle multi-material, painted material regions, spiral vase, belt and rotary feature-color jobs. Validation rejects unsupported combinations. Software regression profiles include **Snapmaker U1** and **Flashforge Creator 5**.

Use a layer height suitable for every active nozzle; the mixed-nozzle tests use 0.1 mm. Curved bead geometry and solid-fill fitting can adjust the generated width around its nominal value. Head clearance can legitimately trigger planar fallback.

## Downloads and builds

Download published packages from [Releases](https://github.com/cheeky-bastard/OrcaSlicer-2.5.0-Multi-extruder-Settings-copy-Fixed/releases). Development packages are available under **Actions → Build Windows / Build Linux / Build macOS → Artifacts** as each build succeeds.

| Platform | Packages prepared by GitHub Actions |
| --- | --- |
| Windows x64 | NSIS installer and portable ZIP |
| macOS Apple Silicon and Intel | Native DMGs; universal DMG when both architectures succeed |
| Linux x86_64 and aarch64 | AppImage |

Windows, Linux and macOS run independently for pushes to feature/nonplanar-current or main, pull requests and manual runs. Successful packages are available without waiting for another platform. Tags such as **v2.6.0-dev-nonplanar.1** add each successful platform's assets and its own SHA-256 manifest to a **draft prerelease**. Source preparation runs separately. Publishing the draft is a maintainer action.

Actions run titles use the commit title followed by the platform, so labels such as **Bugfix Case 0002** and **Feature addition Case 0004 — NP painting + half-height walls** identify each patch across all three runs. Manual runs also accept an optional `build_label` for case tracking.

Packages are unsigned and macOS packages are not notarized. This fork does not use upstream signing credentials. Its Windows install directory/registry identity, macOS bundle identifier and application data key are separate from stock Orca. The Windows portable ZIP includes a data_dir folder.

On first use, the fork imports presets from the normal Orca user-data location, including the active account's presets and local/subscribed preset bundles. This is a one-time copy into the fork's own settings, so both applications can be used side by side. Cloud sessions, device databases and executable plugins are not imported. For stock portable data stored elsewhere, use a normal preset-bundle import or set `ORCA_PRESET_IMPORT_SOURCE` to that portable data directory before starting the fork. See [preset import behavior](docs/HLSD/orca-preset-import.md).

See [Build and release instructions](docs/BUILDING_NONPLANAR.md) for source builds, workflow details and supported targets.

## Validation status

The current upstream port has been built and tested on **Windows x64**. Native suites passed 4,417,164 core assertions, 63,636 upstream FFF assertions and 338,147 non-planar assertions. The feature/nozzle matrix passed **112 configurations and 3,378 assertions**, covering both printer profiles, uniform and mixed nozzles, remapped tools, percentage widths, preview colors, repeat slicing and prime towers. Custom tool-change height restoration is covered by regression tests. The conditional settings tab, selected-head outline and preview toggle were checked in the application.

The configured feature-color project retained curved walls and infill, with model feature path lengths within 0.25% of the matching single-color slice. That comparison used clearance overrides and does not qualify physical printer clearance. Stricter head settings can produce planar fallback. The broad matrix uses a synthetic head. Hosted Cases 0001 and 0002 packages passed for Windows, both Linux architectures and native/universal macOS. Feature addition Case 0003 packages passed on Windows, both Linux architectures and native/universal macOS. Case 0004 packages passed on Windows, both Linux architectures and native/universal macOS. Physical printing and firmware operation remain unqualified. Full local clang-tidy analysis did not complete; no passing result is claimed.

The local planar half-height wall feature passed 4,640 assertions in 12 pipeline tests, plus 106 assertions in 18 existing mixed-filament and non-planar-off regressions. Expert-mode Snapmaker U1 checks covered the checkbox, Full Spectrum priority, 3MF save/reopen and automatic restoration. The tests cover feature tools, mapped 0.2/0.4/0.6/0.8 mm nozzles, percentage widths, flow, Z positioning and repeat slicing. Physical printing remains unqualified.

The Case 0003 additions passed 4,242,468 head-envelope/preview assertions, 264 model-catalog assertions and 6,637 preset-bundle assertions, including 12 embedded-head regression assertions. Expert-mode interface checks covered all 22 model imports, head editing, JSON sharing, 3MF portability and a slice using an embedded custom head absent from the local library. The editor supports rotation, zoom and right-drag panning; automated checks covered its views and reset behavior, while the drag gesture itself remains manually qualified.

The workflows gate builds on secret scanning, source-boundary checks, workflow validation and workflow security auditing. Passing those tools is not a complete security assessment of this large upstream codebase. See [SECURITY](SECURITY.md) and [validation scope](docs/VALIDATION_NONPLANAR.md).

## Reporting problems

Report fork-specific issues in [this repository](https://github.com/cheeky-bastard/OrcaSlicer-2.5.0-Multi-extruder-Settings-copy-Fixed/issues), with the build commit, OS, slicing method, nozzle sizes and a sanitized reproduction. Remove printer credentials, access codes, private network details and personal information before attaching files. Check whether the behavior reproduces in unmodified Orca before filing an upstream report.

## License

Distributed under **GNU Affero General Public License version 3**, with the existing component licenses and notices retained. See [LICENSE.txt](LICENSE.txt), [CREDITS.md](CREDITS.md) and [NOTICE.md](NOTICE.md). Source for released binaries is provided from the matching release tag.
