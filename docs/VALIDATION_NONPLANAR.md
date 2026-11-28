# Validation scope

The current port is based on Orca main at cefc5e474e0f6a90adfe49a62d57ee474d8e55f9 (2.6.0-dev). Windows x64 Release application, core and FFF targets built successfully with refreshed dependencies.

| Check | Result |
| --- | --- |
| Core configuration, presets and non-planar geometry | 4,417,164 assertions / 176 cases |
| Upstream FFF, cooling, G-code processing and multi-filament regressions | 63,636 assertions / 346 cases |
| Non-planar FFF integration | 338,147 assertions / 30 cases |
| U1 and Creator 5 feature/nozzle matrix | 112 configurations, 3,378 assertions / two cases |
| Rotary flat controls | Nine assertions / one case |
| Configured feature-color project | 17 assertions / one case |
| Matching single-color project | 14 assertions / one case |
| U1 clearance fallback control | 16 assertions / one case |
| Targeted custom-tool-change height restoration and parser checks | 14,912 assertions / two cases; also included in the upstream suite |
| Color-picker JavaScript tests | 16 passed |
| Preset import and configuration recovery | 304 assertions / 25 Windows cases |
| Fresh-start U1 import | Printer, process and filament selected; source and copied files match; percentage widths retained |
| Independent release publisher | Nine mocked API contract tests; no release created by these tests |
| ZAA / contour regression group | 4,512 assertions / five cases; both G-code precision modes retain the 1% volume tolerance |

The matrix uses public printer profiles, uniform 0.4 mm and mixed 0.2/0.4/0.6/0.8 mm nozzles, identity/remapped tools and percentage widths. It checks emitted G-code and native preview role colors, nominal widths, repeated application, reassignments and towers. All 112 configurations completed; none of the Slant cases in this run needed planar fallback.

The configured-project comparison retains curved inner/outer walls and infill, with model feature path lengths within 0.25% of a matching single-color slice. Its clearance overrides were chosen for geometry reproduction; this does not qualify real printer clearance. The stricter U1 control exercises legitimate fallback. The original project was unchanged. Older zero-contact reports made before the geometry correction are not used as clearance evidence.

The conditional tab, grouped settings, native slicing, selected-head outline and its on/off toggle were checked in the Windows interface. The profile label and outline changed from generic to U1 after reslicing. External G-code and rotary head animation are outside the overlay's scope.

The ZAA volume reference integrates the rectangular road and semicircular caps over the start/end heights instead of using an endpoint-only linear height multiplier. A local mutation that restored 3D-length charging failed the unchanged 1% check in both precision modes, reporting approximately 6% excess extrusion. Production code was restored byte-for-byte and the corrected group passed again. This change corrects the regression reference; it does not change emitted extrusion.

Source/secret/workflow audits are run before publication and in GitHub Actions. Full local clang-tidy analysis did not complete, so no passing static-analysis result is claimed. Cloud installer/package builds have passed for Windows x64, Linux x86_64/aarch64 and Intel macOS. Intel Mac tests were cross-compiled on an ARM runner and were not executed there; native ARM Mac validation and universal packaging remain under qualification. Physical printing, firmware behavior, advanced curved route-search performance and rotary operation remain unqualified. A passing software test does not establish physical print safety or absence of vulnerabilities in every bundled dependency.

Only aggregate results are included here. Personal models, configured projects, logs, profiles, local paths and raw security reports are excluded from publication.
