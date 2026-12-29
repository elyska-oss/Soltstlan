# Security policy

Soltstlan is in development. Reports against current `master` are most useful. No stable release or long-term support branch has been designated.

## Reporting privately

Use [GitHub private vulnerability reporting](https://github.com/elyska-oss/Soltstlan/security/advisories/new) if available. If disabled, contact a maintainer privately through a contact method listed on their GitHub profile, or request a private channel without disclosing technical details if this repository has Issues enabled. No dedicated security mailbox is currently documented.

Include the affected revision, Windows and client versions, required access, expected and observed behavior, impact and a minimal reproduction on systems you control. Remove private keys, cookies, state files, pairing PINs, passwords, machine identifiers and unrelated log data. Coordinate disclosure with maintainers before publishing details.

## Supported deployment

- Run on a trusted private LAN. Keep management on the host, LAN and WAN encryption mandatory, UPnP disabled and router ports closed. For remote access use a trusted VPN with restricted peer routes. Check the [upgrade and firewall guide](docs/security-hardening.md) before updating an existing installation.
- Use a unique administrator password and a password manager. Log out of the Web UI when finished. After upgrading from an alpha, [clear old browser data and review retained logs](docs/security-hardening.md#administrator-privacy).
- Confirm the pairing address. All new clients start with listing and viewing. Review input, clipboard, application and command permissions individually. Disable pairing when unused. Remove obsolete devices and verify that revocation persisted after restart.
- The Windows service starts the host as SYSTEM in the interactive session. Protect the installation tree, configuration, browser session, application definitions and all hooks. Never copy a host private key or import an unverified driver certificate.

## Security update process

1. Triage private reports against the latest source and any distributed builds. Record the revision, platform, access required and evidence. Confirm the affected boundary in isolation and coordinate privately with upstream maintainers where needed.
2. Track the [Sunshine advisory feed](https://github.com/SunshineStream/Sunshine/security), [Apollo changes](https://github.com/ClassicOldSong/Apollo/commits/master/) and dependency alerts. Check ancestry and current code before adapting patches. Keep unconfirmed applicability separate from confirmed issues. Follow [upstream review](docs/upstream.md).
3. Prepare a minimal fix and regression tests privately for embargoed issues. Review privileges, protocol compatibility, dependency pins and migration effects. Rebuild on Windows x64, run isolated installation and client tests and retain [build records, checksums and the SBOM](docs/third-party.md).
4. Coordinate the disclosure date, advisory and any CVE with reporters and affected upstreams. Publish only after maintainer approval. Identify affected and fixed revisions, required user action, workarounds and unverified platforms. Monitor regressions and update this policy when the supported release line changes.

Users should obtain reviewed updates from [Soltstlan releases](https://github.com/elyska-oss/Soltstlan/releases), verify provenance and checksums and follow the migration notes. An empty release feed does not establish that a build is current. If an update is unavailable, isolate the service or stop it until the relevant fix has been verified.
