# Upstream maintenance

[Sunshine](https://github.com/SunshineStream/Sunshine) → [Apollo](https://github.com/ClassicOldSong/Apollo) → [Soltstlan](https://github.com/elyska-oss/Soltstlan)

The bootstrap starts from Apollo commit `adc5c5a0bd80831ce495434bb16aee2cd4175fb8`. Keep the existing Git history, author attribution, GPL license, notices and third-party credits. The original Sunshine documentation and non-Windows packaging remain reference material. The Soltstlan README and [Windows guide](building-windows.md) describe this fork.

| Remote | Repository | Purpose |
| --- | --- | --- |
| `origin` | `https://github.com/elyska-oss/Soltstlan.git` | Soltstlan development on `master` |
| `upstream` | `https://github.com/ClassicOldSong/Apollo.git` | Immediate parent for reviewed imports |

A fresh clone normally has only `origin`. If needed, add the parent once with `git remote add upstream https://github.com/ClassicOldSong/Apollo.git`. Never repoint an existing remote as part of a build.

## Review an import

Use a clean worktree and a separate branch. Adjust the example branch name for each import.

```bash
git status --short --branch
git remote -v
git fetch --no-tags upstream master
git log --oneline master..upstream/master
git diff --stat master...upstream/master
git diff --submodule=log master...upstream/master -- .gitmodules third-party
git switch -c chore/sync-apollo master
git merge --no-ff --no-commit upstream/master
```

Review the pending merge and resolve conflicts deliberately. For an isolated fix, a separate branch with `git cherry-pick -x <commit>` can be easier to review. Record the source commit and local adaptations. Check changed submodule URLs and Git links before initializing them. Do not run `git submodule update --remote` during ordinary builds.

## Compatibility checklist

- Preserve `_nvstream._tcp`, server state strings such as `SUNSHINE_SERVER_FREE`, GameStream version fields, the inherited certificate subject, RTSP behavior and Apollo control message IDs. Verify Moonlight and Artemis independently.
- Preserve configuration keys such as `sunshine_name`, legacy app JSON, process environment variables and translated message keys. Keep the internal CMake target names to reduce build-system conflicts.
- Check the service launcher, controller, PE resources, paths, NVIDIA recovery state, firewall and NSIS scripts as a set. Reject automatic migration, removal of other hosts or implicit trust-store changes.
- Review privileged code, pairing, permissions, web endpoints, media negotiation, binary origins, action pins and workflow permissions. Avoid upstream release URLs in product update checks.
- Use fictional device IDs in examples. Check imported images for serial numbers and location data in EXIF, XMP and IPTC. Preserve the [source and copyright credits](third-party.md#documentation-images).
- Run [Windows validation](building-windows.md#build-test-and-package), check release discovery with an empty repository and test installation beside existing hosts. Document remaining platform gaps and user-facing changes before merging through review.

Keep branding, protocol fixes, dependency updates and local policy changes in focused commits. Preserve `master` history and the upstream authorship trail.
