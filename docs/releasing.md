# Releasing Soltstlan for Windows x64

Prepare a draft using [GitHub Actions](#build-with-github-actions) or a [reviewed local Windows build](#build-locally). Both paths use the same version format and three release files. Publication requires a separate review.

## Prepare a version

1. Move the relevant [changelog](../CHANGELOG.md) entries into a dated version section. Review and merge changes into `master`. Select the release commit and confirm that the [Windows checks](building-windows.md#tests) pass for it.
2. Choose a new tag such as `v0.1.0` or `v0.1.0-rc.1`. The optional suffix is `-alpha.N`, `-beta.N` or `-rc.N` with a positive sequence number. Each Windows version field must fit in 0–65535. Inherited Apollo tags can overlap with Soltstlan versions. Leave existing tags and releases intact.

## Build with GitHub Actions

The Windows x64 workflow is restricted to [elyska-oss/Soltstlan](https://github.com/elyska-oss/Soltstlan). Branch builds and pull requests use read-only permissions. Pushing a tag cannot start a release. The [manual trigger](https://docs.github.com/en/actions/how-tos/manage-workflow-runs/manually-run-a-workflow) becomes available once `.github/workflows/windows.yml` is on the default branch.

Open [Actions → Windows x64](https://github.com/elyska-oss/Soltstlan/actions), choose **Run workflow** on **master**, and enter the new tag in **release_tag**. Leave it empty for an installation test with no draft. Both manual modes install, upgrade and remove the package on a disposable GitHub-hosted Windows runner.

To request the same draft with GitHub CLI, run the following command after choosing an unused tag.

```bash
gh workflow run windows.yml --repo elyska-oss/Soltstlan --ref master -f release_tag=v0.1.0-rc.1
```

The build passes the tag without `v` to `BUILD_VERSION` and checks the host and service version resources. A successful manual run retains three files for 14 days. Only the separate draft job has write access. It verifies the checksums, package version and source revision before [creating a draft](https://cli.github.com/manual/gh_release_create) targeting the exact build commit. Preview tags select **Pre-release**.

## Build locally

Use a clean checkout of the reviewed commit on Windows x64, a fresh build directory and the [MSYS2 UCRT64 prerequisites](building-windows.md#prepare-the-build-machine). Keep the standard build options. Omit private driver packages, local source overlays and legacy gamepad support. Choose an unused tag and run the following commands from the repository root.

```bash
set -euo pipefail
repo=elyska-oss/Soltstlan
tag=v0.1.0-rc.1
BUILD_VERSION=$(bash scripts/windows-release-version.sh "$tag")
COMMIT=$(git rev-parse HEAD)
export BUILD_VERSION COMMIT
test -z "$(git status --porcelain)"
test ! -e cmake-build-windows
```

In the same shell, follow [Build, test and package](building-windows.md#build-test-and-package), then generate [the release records](third-party.md#windows-release-records). Run the [disposable installation test](building-windows.md#disposable-windows-installation-test) on the exact package. Check the inventory's version and source commit against `BUILD_VERSION` and `COMMIT`. Verify the installer, host and service versions. Review the files before uploading.

From the repository root in the same shell, sign in to [GitHub CLI](https://cli.github.com/) with release access to Soltstlan. The following command uploads the three files to a new **draft**. It requires a commit already present on the repository's `master` branch and refuses a name already in use.

```bash
git fetch --no-tags "https://github.com/$repo.git" refs/heads/master
git merge-base --is-ancestor "$COMMIT" FETCH_HEAD
existing=$(git ls-remote --refs --tags "https://github.com/$repo.git" "refs/tags/$tag")
test -z "$existing"
releases=$(gh api --paginate "repos/$repo/releases" --jq '.[].tag_name')
if grep -Fxq "$tag" <<< "$releases"; then
  echo 'Release or draft already exists.' >&2
  exit 1
fi
flags=()
if [[ "$tag" == *-* ]]; then flags+=(--prerelease); fi
cd cmake-build-windows/cpack_artifacts
sha256sum --check --strict SHA256SUMS
gh release create "$tag" --repo "$repo" --target "$COMMIT" --draft "${flags[@]}" \
  --title "Soltstlan $tag" --notes "Unsigned Windows x64 build from $COMMIT." \
  "Soltstlan-$BUILD_VERSION-Windows-x64.exe" SHA256SUMS Soltstlan.cdx.json
```

## Review the draft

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
