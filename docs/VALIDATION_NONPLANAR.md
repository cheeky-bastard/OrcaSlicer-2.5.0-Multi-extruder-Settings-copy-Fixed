# Validation scope

The most recent pre-publication Windows x64 integration checks passed:

| Check | Result |
| --- | --- |
| Native bead/curved geometry | 9,437 assertions across seven cases |
| U1 and Creator 5 feature/nozzle matrix | 112 configurations, 3,382 assertions |
| Configured feature-color project and external-edit cancellation | 21 assertions across two cases |
| Matching single-color project | 13 assertions |
| U1 clearance fallback control | 14 assertions |

The matrix uses public printer profiles, uniform 0.4 mm and mixed 0.2/0.4/0.6/0.8 mm nozzles, identity/remapped tools and percentage widths. It checks emitted G-code and native preview role colors, nominal widths, repeated application, reassignments and towers. Four Slant feature-color candidates take planar fallback because of synthetic-head clearance.

The configured-project comparison restores curved inner/outer walls and infill, with all feature path lengths within 0.3% of a matching single-color slice. Its clearance overrides were chosen for geometry reproduction; this does not qualify real printer clearance. Older zero-contact reports made before the geometry correction were incomplete and are not used as clearance evidence.

The grouped tab was reviewed in the Windows interface. Automated interactive verification of the revised print-head outline was unavailable. Physical printing, firmware behavior, advanced curved route-search performance and rotary operation remain unqualified.

The GitHub workflows add source/secret/workflow checks and native regression jobs. Their configuration is locally linted and audited; macOS/Linux package builds remain pending until their first successful cloud run. Packaging and metadata changes are separate from the previously exercised slicing engine. A passing build does not establish physical print safety or absence of vulnerabilities in every bundled dependency.

Only aggregate results are included here. Personal models, configured projects, logs, profiles, local paths and raw security reports are excluded from publication.
