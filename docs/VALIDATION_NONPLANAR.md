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
| Matching-bounds curved patch projection | Ten assertions / one case; fails with bounding-box deduplication and passes with stable-identity deduplication |
| Head-envelope and preview geometry after Case 0002 | 4,242,468 assertions / 19 cases |

The matrix uses public printer profiles, uniform 0.4 mm and mixed 0.2/0.4/0.6/0.8 mm nozzles, identity/remapped tools and percentage widths. It checks emitted G-code and native preview role colors, nominal widths, repeated application, reassignments and towers. All 112 configurations completed; none of the Slant cases in this run needed planar fallback.

The configured-project comparison retains curved inner/outer walls and infill, with model feature path lengths within 0.25% of a matching single-color slice. Its clearance overrides were chosen for geometry reproduction; this does not qualify real printer clearance. The stricter U1 control exercises legitimate fallback. The original project was unchanged. Older zero-contact reports made before the geometry correction are not used as clearance evidence.

The conditional tab, grouped settings, native slicing, selected-head outline and its on/off toggle were checked in the Windows interface. The profile label and outline changed from generic to U1 after reslicing. External G-code and rotary head animation are outside the overlay's scope.

The ZAA volume reference integrates the rectangular road and semicircular caps over the start/end heights instead of using an endpoint-only linear height multiplier. A local mutation that restored 3D-length charging failed the unchanged 1% check in both precision modes, reporting approximately 6% excess extrusion. Production code was restored byte-for-byte and the corrected group passed again. This change corrects the regression reference; it does not change emitted extrusion.

Source/secret/workflow audits are run before publication and in GitHub Actions. Full local clang-tidy analysis did not complete, so no passing static-analysis result is claimed. Hosted Case 0001 installer/package builds passed for Windows x64, Linux x86_64/aarch64 and native/universal macOS. Windows suites passed 4,417,493 core assertions / 205 cases and 406,633 FFF assertions / 338 cases. Native ARM Mac suites passed 4,417,467 core assertions / 202 cases and 406,621 FFF assertions / 338 cases. Intel Mac tests were cross-compiled on an ARM runner and were not executed there. These hosted packages predate Bugfix Case 0002. Physical printing, firmware behavior, advanced curved route-search performance and rotary operation remain unqualified. A passing software test does not establish physical print safety or absence of vulnerabilities in every bundled dependency.

Only aggregate results are included here. Personal models, configured projects, logs, profiles, local paths and raw security reports are excluded from publication.

Bugfix Case 0001 passed 343,496 non-planar assertions / 34 cases, including the 112 feature/nozzle configurations, and 4,414,226 targeted core assertions / 68 cases. A private configured project that previously stopped with a missing-facet error exported curved G-code after the patch. Its deposition-order checks retained planar fallback for conflicting patches; export took approximately eight minutes. Two geometry-coverage assertions in the reused project harness were not satisfied, so this is evidence of a completed export rather than a fully qualified project result. Auto mode has not yet been rechecked for that project. The patched Windows portable passed an isolated launch check. Its runtime and matching source were packaged for local sharing, with personal data excluded. The Case 0001 hosted builds subsequently passed on all packaged platforms.

Case 0002 was reproduced through the visible Print head dropdown: its displayed value changed while a separate settings read retained the prior ID, and reslicing retained the prior preview head. After the correction, actual dropdown edits committed Generic and U1 IDs, and both the preview name and visible outline changed after reslicing. A selected U1 profile survived a 3MF save/reopen, with matching head IDs in the saved configuration and embedded head. Choosing the printer profile inherited U1 correctly, without a stale-clearance warning after reslicing. These are Windows GUI checks through the application's MCP interface, separate from the native geometry test count. The source archive and portable are experimental local snapshots; Case 0002 hosted packages require separate qualification.
