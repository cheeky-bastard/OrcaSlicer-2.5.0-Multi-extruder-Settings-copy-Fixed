# Changelog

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
