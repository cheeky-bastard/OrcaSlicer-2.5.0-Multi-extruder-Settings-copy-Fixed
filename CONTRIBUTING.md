# Contributing to OrcaSlicer Nonplanar

Report this port's bugs and propose changes in this repository. Include the affected build commit, platform, method, feature-tool mapping and nozzle sizes. Attach a minimal sanitized reproduction when needed. Never attach credentials, access codes or private network information.

Keep changes focused, preserve existing licenses and credit borrowed work. New non-planar behavior should remain opt-in. Maintain profile/project compatibility and the stock interface. Read AGENTS.md and tests/AGENTS.md for code and test conventions.

Build the affected target and run meaningful regressions. Check both the enabled behavior and the disabled planar case. For tool scheduling, verify geometry and extrusion as well as tool labels. State any untested platforms or physical-print limitations.

Run the source/workflow security checks before publication. Use the matching source tag for distributed binaries. Changes originally developed elsewhere should link the original commit/PR and identify any adaptation.

For contributions intended for OrcaSlicer itself, read its [upstream contribution guide](https://github.com/OrcaSlicer/OrcaSlicer/blob/cefc5e474e0f6a90adfe49a62d57ee474d8e55f9/CONTRIBUTING.md) and confirm the behavior on unmodified upstream source first.
