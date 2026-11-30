# Changelog

## Feature addition Case 0005 — STL toolheads + editor tools

- Select component ranges with Shift and individual components with Ctrl/Cmd, then remove the selection together.
- Create an empty toolhead draft for STL imports or new box components; saving requires valid geometry.

- Import separate STL toolhead components with live placement, rotation and scale; choose shared CAD coordinates or a local component origin.
- Show imported STL toolheads as shaded meshes in slice preview, with an opacity slider below the head-preview toggle.
- Assign nozzle, heater-block and cooling-duct roles to imported parts; Ignore cooling duct excludes the tagged mesh from clearance checks.
- Share self-contained mesh profiles through JSON and 3MF snapshots, with conservative clearance cells and matching mesh placement in both previews.
- Preserve full mesh components in saved 3MF head snapshots instead of flattening them into clearance cells.

## Feature addition Case 0004 — NP painting + half-height walls

- Add planar Half-height outer walls under Quality → Layer height. Preserve feature tools and mapped nozzle widths; Full Spectrum takes priority without stacking height reductions or clearing the saved choice.
- Rebuild half-wall geometry after infill edits and position the nozzle before each raised pass; retain first-layer adhesion settings and guard region tool transitions.

- Add Include highlighted and Exclude highlighted actions to apply the surface-angle preview to non-planar painting in one undoable operation.

- Add height-range and angle-controlled Fill tools to non-planar region painting, retaining include/exclude, erase, undo and 3MF annotations.
- Add an independent upward-surface-angle preview with a configurable maximum slope; leave seam painting controls unchanged.

## Feature addition Case 0003 — Toolhead editor + test models

- Keep model-catalog regression tests compatible with C++17 compilers on every platform.

- Pan the head-editor preview with a right-button drag in any projection; Fit restores its position, zoom and orientation.
- Match the editor's default isometric orientation to Orca's camera from above, correcting the reversed-looking editor view while retaining actual head coordinates.
- Add a compact print-head editor action beside the head selector, opening component dimensions, flags, clearance parameters and an orbitable preview in a separate window.
- Save custom head copies in the application data directory, refresh the live selector and retain native 3MF snapshot portability.
- Preserve embedded custom-head geometry when a receiving machine already has the project's printer preset; keep the saved local printer unchanged.
- Add JSON import/export inside the head editor for sharing geometry, component flags, clearance parameters and measurement notes; imports remain drafts until Save as.
- Correct sidebar inline-action creation and positioning for custom option controls.
- Add the Non Planar Test models context submenu with Pancake's five starter-model families and 22 angle variants, retaining source provenance and licensing.
- Load example geometry without replacing the current printer/process settings. A resource catalog supports additional contributed models.

## Bugfix Case 0002

- Commit print-head dropdown selections using the UTF-8 string type expected by the current Orca settings layer. A displayed head choice previously could leave the prior head active for slicing and preview.
- Resolve the preview's inherited printer head and embedded snapshot when the process uses the printer profile.
- Check actual Generic/U1 dropdown edits, preview outlines, 3MF save/reopen and printer-profile inheritance in the Windows interface.

## Bugfix Case 0001

- Preserve distinct curved patches with matching bounds by deduplicating their stable identities, preventing missing-facet projection errors.
- Add a synthetic projection regression that fails with the old bounding-box deduplication.
- Label platform build runs with the commit title or an optional manual tracking label.

## Current upstream integration — experimental

- Update the actual source base to Orca main cefc5e474e0f (2.6.0-dev), preserving upstream and prior fork history.
- Adapt non-planar project painting, cooling, G-code processing, collision checks and preview integration to the updated code.
- Retain upstream painted modifiers, outer-wall retraction and newer prime-tower behavior alongside the non-planar fixes.
- Use current upstream dependency recipes, including OpenSSL 3.5.9, curl 8.23.0 and the Python audit-hook correction.
- Keep the automation client on the fork's configuration and session paths.
- Fix the imported math helper's Clang conversion diagnostic and Windows CI path-length failures.
- Include updated dependency notices in the platform packages.
- Track custom-script Z moves from the current position, including relative tool-change lifts, units and coordinate resets.
- Keep explicit post-toolchange position restores through cooling; track relative XYZ so a real descent is not removed as a zero-length move.
- Record the actual build revision in non-planar G-code metadata.
- Include upstream co-extruded color-picker support and the Bambu H3C connection-crash correction.
- Extend slicing regressions to cover the updated upstream behavior; retain the 2.5.2 branch as a fallback.
- Link one shared NanoSVG implementation through the core library so headless cache/profile tools and every test suite resolve the SVG parser without GUI definitions.
- Avoid the Windows SDK's `small` macro in the CAD radius regression test.
- Import existing Orca presets and installed printer/material choices automatically, keeping independent installation/settings identities and preserving fork edits.
- Make read-only configuration recovery leave the original configuration and its backup unchanged.
- Include the fork desktop launcher referenced by Linux installation and packaging.
- Build Windows, Linux and macOS in independent runs, with per-architecture package publishing and checksum files; add native Mac DMGs alongside the optional universal DMG.
- Match case-sensitive printer-profile paths and discover native macOS test executables inside app bundles.
- Correct Mac architecture-verification arguments, validate native DMG packaging before compilation, and preserve app-bundle artifacts before DMG creation.
- Correct the Linux AppStream identity and stop the build when AppImage creation fails; validate metadata before compilation.
- Keep platform-only packaging fixes from restarting other platforms, and cache Mac dependencies by architecture, compiler, runner image and dependency inputs.
- Measure the ZAA extrusion regression against rounded-bead volume at both endpoint heights. Retain its 1% tolerance in both G-code precision modes; a deliberate 3D-length extrusion mutation is rejected.

## 2.5.2 non-planar integration — experimental

- Port PancakeSlicer non-planar slicing to the standard Orca interface, disabled by default.
- Add a conditional Non-planar tab with grouped, mode-dependent parameters.
- Support per-feature filament assignments on independent fixed-XYZ toolchangers.
- Resolve percentage widths and curved finishing widths using the mapped nozzle.
- Correct curved simplification units to preserve walls, infill and bead metadata.
- Correct height-band/prime-tower scheduling and retain printable-area validation.
- Correct worker-thread self-cancellation during clearance repair and fallback.
- Add a selectable-head clearance outline and preview toggle with live profile refresh.
- Carry over multi-extruder process comparison/copy fixes.
- Include PancakeSlicer PR104 and PR120 extrusion corrections; use PR123 as a design reference.
- Add fork-specific packaging identities, platform build/test workflows, draft releases and source/checksum assets.

See README.md for scope, validation limits and links to original contributions.
