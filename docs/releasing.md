# Releasing Soltstlan for Windows x64

The [Windows x64 workflow](../.github/workflows/windows.yml) runs only in [elyska-oss/Soltstlan](https://github.com/elyska-oss/Soltstlan). Branch builds and pull requests have read-only repository permissions. They test and package the standard host without publishing files. Pushing a Git tag cannot start a release.

## Prepare a version

1. Review and merge changes into `master`. Check the Windows build for that revision. Move the relevant [changelog](../CHANGELOG.md) entries into a dated version section and set the next development version in CMake and npm as appropriate.
2. Choose a new tag such as `v0.1.0` or `v0.1.0-rc.1`. The optional suffix is `-alpha.N`, `-beta.N` or `-rc.N` with a positive sequence number. Each Windows version field must fit in 0–65535. Inherited Apollo tags can overlap with Soltstlan versions. Leave existing tags and releases intact.
3. Open [Actions → Windows x64](https://github.com/elyska-oss/Soltstlan/actions/workflows/windows.yml), choose **Run workflow** on **master**, and enter the new tag in **release_tag**. Leave it empty for an installation test with no draft. Both manual modes install, upgrade and remove the package on a disposable GitHub-hosted Windows runner.

The [manual trigger](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/manually-run-a-workflow) becomes available once the workflow is on the default branch. To request the same draft with GitHub CLI, run the following command after choosing an unused tag.

```bash
gh workflow run windows.yml --repo elyska-oss/Soltstlan --ref master -f release_tag=v0.1.0-rc.1
```

## Review the draft

The build passes the tag without `v` to `BUILD_VERSION` and checks the host and service version resources. A successful manual run retains three files for 14 days. Only the separate draft job has write access. It verifies the checksums, package version and source revision before [creating a draft](https://cli.github.com/manual/gh_release_create) targeting the exact build commit. Preview tags select **Pre-release**.

| File | Review |
| --- | --- |
| `Soltstlan-<version>-Windows-x64.exe` | Standard NSIS installer for Windows x64. The current build is **unsigned**. |
| `Soltstlan.cdx.json` | CycloneDX inventory with the installer hash, source revision, dependencies and packaged executable hashes. |
| `SHA256SUMS` | SHA-256 digests of the installer and inventory. Run `sha256sum --check --strict SHA256SUMS` in the download directory. |

1. Open [Releases](https://github.com/elyska-oss/Soltstlan/releases) and check the draft's tag, target commit, three assets and preview status. An interrupted upload can leave an incomplete draft. Inspect and resolve it before retrying. The workflow refuses existing tags and drafts.
2. Run the [hardware and client checks](building-windows.md#windows-acceptance-checklist) and test upgrading from a previous release when available. Record client versions, display and audio behavior, limitations and migration steps. Keep raw reports private.
3. Write release notes from the changelog. State the signing status. Checksums help detect corrupted downloads but cannot authenticate the publisher. See [signing plans](building-windows.md#planning-a-signed-windows-release) and [build records](third-party.md#windows-release-records).
4. After maintainer approval, confirm the tag is still unused and choose **Publish release**. Verify the public download and the host's update check. Stable clients use the latest stable release. Preview updates require opt-in.

Keep test-signed virtual display kits, private keys, local configuration, logs and test recordings out of release assets.
