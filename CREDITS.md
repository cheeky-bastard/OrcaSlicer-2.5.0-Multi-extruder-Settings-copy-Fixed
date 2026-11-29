# Credits and source provenance

OrcaSlicer Nonplanar is maintained by [cheeky-bastard](https://github.com/cheeky-bastard). The integration and fixes build on substantial work from the projects and contributors below. Copyright ownership remains with the respective authors.

| Source | Contribution and pinned reference |
| --- | --- |
| [OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer), SoftFever and contributors | Standard interface, slicing infrastructure, profiles and packaging. Current base: [main / cefc5e474e0f6a90adfe49a62d57ee474d8e55f9](https://github.com/OrcaSlicer/OrcaSlicer/commit/cefc5e474e0f6a90adfe49a62d57ee474d8e55f9). The original integration used the 2.5.2 release commit f92a7c065c5718b8ef1baac1cd704df2911238f4. |
| [PancakeSlicer](https://github.com/ZimengXiong/PancakeSlicer), ZimengXiong and contributors | Non-planar engine, surface/field processing, bead extrusion, head clearance and related algorithms; the component-profile workflow also informed the native head editor; also the five starter-model families (22 angle variants) in [resources/nonplanar/test_models](resources/nonplanar/test_models/README.md), retaining the donor license and per-file provenance. Donor: [4b1599d0e48d002e68f4a09c141dabab8e7ca6d8](https://github.com/ZimengXiong/PancakeSlicer/commit/4b1599d0e48d002e68f4a09c141dabab8e7ca6d8). |
| PancakeSlicer [PR104](https://github.com/ZimengXiong/PancakeSlicer/pull/104) and its contributors | Klipper stationary conformal priming; requested head commit fa0ed7cb98a8a576706b00e5585ca7a5da50c67e. |
| PancakeSlicer [PR120](https://github.com/ZimengXiong/PancakeSlicer/pull/120) and its contributors | Volumetric limit for moving conformal prime segments; requested head commit 376b32eb7789400aaefd4991eadda16d160327da. |
| PancakeSlicer [PR123](https://github.com/ZimengXiong/PancakeSlicer/pull/123) | Design reference for material sequencing. This fork's per-feature scheduling uses Orca's native tool planner; PR123 was not applied verbatim. |
| [Multi-extruder process-copy branch](https://github.com/cheeky-bastard/OrcaSlicer-2.5.0-Multi-extruder-Settings-copy-Fixed/tree/fix/multi-extruder-process-copy) | Existing process/tool settings comparison and copy fixes carried into this port. |
| Xavier Chermain and Inria | Atomizer-related code; [BSD-style license](src/libslic3r/Nonplanar/LICENSE-Atomizer.txt). |
| Giovanni Cocco and Inria | Atom component; [MIT license](src/libslic3r/Nonplanar/Atom/LICENSE.txt). |

OrcaSlicer acknowledges its heritage in [Bambu Studio](https://github.com/bambulab/BambuStudio), [PrusaSlicer](https://github.com/prusa3d/PrusaSlicer), [Slic3r](https://github.com/Slic3r/Slic3r) by Alessandro Ranellucci and the RepRap community, and work/ideas from [SuperSlicer](https://github.com/supermerill/SuperSlicer) and [Cura](https://github.com/Ultimaker/Cura). The pressure-advance calibration heritage includes Andrew Ellis and Sineos. The OrcaSlicer logo is credited to [Justin Levine](https://github.com/jal-co).

The original upstream overview and acknowledgments remain in [README.upstream.md](README.upstream.md). Existing source-file copyright headers, dependency licenses and bundled asset notices remain in place. A link or name here does not imply endorsement by an upstream project or printer manufacturer.

## Branch history

The current branch starts from upstream Orca main and merges the previous non-planar branch as a second parent. The result contains the upstream source plus the adapted non-planar integration. This preserves the actual current upstream ancestry, the original settings-copy lineage and the published non-planar snapshot history. The 2.5.2 branch retains the release-based implementation.
