# Experimental OrcaSlicer Nonplanar build

This branch updates the non-planar integration to upstream Orca main cefc5e474e0f6a90adfe49a62d57ee474d8e55f9 (2.6.0-dev). It carries forward the included fixes below and preserves the earlier branch as a fallback.

Standard OrcaSlicer 2.6.0-dev interface with optional PancakeSlicer non-planar slicing, grouped settings, per-feature tool assignments, mapped mixed-nozzle widths and selected-head preview. Includes curved path optimization, prime tower scheduling, clearance-worker cancellation, extrusion priming/flow and multi-extruder process-copy fixes.

Existing Orca presets and enabled printer/material choices are imported into the fork's independent settings on first use. Existing fork edits take priority. Stock configuration files remain unchanged.

Packages arrive independently as platform builds pass. Download your platform's package and verify its SHA256SUMS-<platform>.txt manifest. Native Mac DMGs can be available before the optional universal DMG. Source preparation runs separately; the matching source archive and source tag include build instructions and original notices. See README.md, CHANGELOG.md and CREDITS.md for attribution.

These are experimental unsigned packages; macOS packages are not notarized. Review toolpaths and head clearance before printing. Hardware printing and firmware behavior are not qualified by CI tests. Release creation leaves this build as a draft prerelease for maintainer review.
