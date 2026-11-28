# Security policy

Report sensitive vulnerabilities through [GitHub private vulnerability reporting](https://github.com/cheeky-bastard/OrcaSlicer-2.5.0-Multi-extruder-Settings-copy-Fixed/security/advisories/new) when available. Do not post access tokens, printer access codes, credentials or private project files in public issues. The maintainer should enable private vulnerability reporting in the repository settings.

Ordinary slicing/UI bugs belong in this fork's issue tracker. If a security issue also affects an upstream project, coordinate disclosure with the respective maintainers.

## Automated checks

The build workflow runs Gitleaks against introduced non-planar history excluding inherited upstream Orca main at cefc5e474e0f6a90adfe49a62d57ee474d8e55f9 and the preserved settings-copy baseline f24b741b89b4a01d1b1c8c5480ec2efd5c411788, checks source-publication boundaries, validates workflow syntax with actionlint and audits workflows with zizmor. Actions are pinned to full commit hashes, audit binaries are SHA-256 verified, checkout credentials are not persisted, and only the tagged-release job receives contents-write permission. Dependencies are rebuilt from source without shared dependency caches in this initial workflow.

Gitleaks exceptions are limited to verified upstream source symbols and the exact public TLS test-key fixture prefix. An expired signed publisher URL in an upstream comment is replaced with its canonical article link. Test credentials must never be used in production.

Only reviewed source belongs in Git. Runtime profiles, logs, local build products, access codes, private network details and personal test projects must remain outside it. The checked-in guard and .gitignore enforce common boundaries; they supplement human review and secret scanning.

These checks are not a full vulnerability audit, dependency certification or guarantee of printer safety. Signing and notarization require maintainer-owned credentials; none are included in this repository.
