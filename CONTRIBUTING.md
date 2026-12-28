# Contributing to Soltstlan

Soltstlan focuses on low-latency streaming from Windows x64 hosts to Moonlight and Artemis on trusted local networks. Keep fork-specific reports and pull requests in [elyska-oss/Soltstlan](https://github.com/elyska-oss/Soltstlan). GitHub may offer Apollo as the default pull request destination. Check the base repository and choose **elyska-oss/Soltstlan → master**.

## Report a problem

For security concerns, follow [the private reporting policy](SECURITY.md). For other problems use this repository's Issues tab when available, or include a minimal reproduction with a proposed fix. Provide the host revision, Windows build, GPU and driver, encoder, client version, display setup, network type and steps to reproduce. Remove addresses, device identifiers, credentials and unrelated log data.

## Submit a change

1. Branch from `master` and follow the [Windows build guide](docs/building-windows.md). Read the [architecture](docs/architecture.md) before changing a session or permission boundary.
2. Keep commits focused and follow [Conventional Commits](https://www.conventionalcommits.org/). Review dependency and submodule changes separately. See the [upstream guide](docs/upstream.md) for imports.
3. Follow C++23, `.clang-format` and the existing Vue and CMake conventions. Preserve protocol identifiers, configuration keys and upstream credits. Update the lockfile for intentional npm dependency changes.
4. For new settings, update the host, web UI, English messages and [configuration reference](docs/configuration.md). Document user-facing changes under Unreleased in [CHANGELOG.md](CHANGELOG.md).
5. Run the affected tests. Describe the user impact, compatibility implications, results and remaining gaps in the pull request. For streaming changes, include the client, resolution, frame rate and observed result. Redact screenshots before sharing.

Keep working notes, conversations, local reports and temporary exports under `.local/`. Use `build/` or `cmake-build-*/` for generated files. Review `git diff --cached` and the commits you plan to push. Ignore rules cannot remove files already in Git history. Keep signing identities outside the checkout.

For maintainers, the [release guide](docs/releasing.md) covers draft preparation and review.
