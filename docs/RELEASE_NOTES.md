# Experimental OrcaSlicer Nonplanar build

This branch updates the non-planar integration to upstream Orca main cefc5e474e0f6a90adfe49a62d57ee474d8e55f9 (2.6.0-dev). It carries forward the included fixes below and preserves the earlier branch as a fallback.

Standard OrcaSlicer 2.6.0-dev interface with optional PancakeSlicer non-planar slicing, grouped settings, per-feature tool assignments, mapped mixed-nozzle widths and selected-head preview. Includes curved path optimization, prime tower scheduling, clearance-worker cancellation, extrusion priming/flow and multi-extruder process-copy fixes.

Download the package for your platform and verify SHA256SUMS.txt. The matching source archive and source tag include the build instructions and original notices. See README.md, CHANGELOG.md and CREDITS.md for details and upstream attribution.

These are experimental unsigned packages; macOS packages are not notarized. Review toolpaths and head clearance before printing. Hardware printing and firmware behavior are not qualified by CI tests. Release creation leaves this build as a draft prerelease for maintainer review.
