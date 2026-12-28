# Third-party inputs and build records

## Windows x64 inventory

The versioned [Git links](../.gitmodules), [npm lock](../package-lock.json), [MSYS2 package list](../scripts/windows-deps.sh) and [binary digests](../scripts/windows-libraries.sha256) are the machine-readable inputs. Run `git submodule status --recursive` after [Windows setup](building-windows.md) to see the exact revisions, including ENet. A leading space indicates a checkout at the recorded commit. Review Git links and changes to nested origins before updating the digest manifest.

| Input | Source and verification |
| --- | --- |
| Media archives | [LizardByte/build-deps](https://github.com/LizardByte/build-deps) supplies FFmpeg libraries, CBS, SVT-AV1, x264, x265 and HDR10+. The Windows submodule script checks all eight x64 archives against the SHA-256 manifest. Pins record the inherited snapshot. Rebuilding and independently reproducing vendor binaries remains separate work. |
| Streaming, transport and FEC | [ClassicOldSong/moonlight-common-c](https://github.com/ClassicOldSong/moonlight-common-c), nested [cgutman/enet](https://github.com/cgutman/enet), [ClassicOldSong/Simple-Web-Server](https://github.com/ClassicOldSong/Simple-Web-Server) and [sleepybishop/nanors](https://github.com/sleepybishop/nanors) use Git links. |
| Display, tray and vendor interfaces | [libdisplaydevice](https://github.com/LizardByte/libdisplaydevice), [tray](https://github.com/LizardByte/tray), [nv-codec-headers](https://github.com/FFmpeg/nv-codec-headers) and [NVAPI](https://github.com/LizardByte/nvapi-open-source-sdk) use Git links. The [SudoVDA interface](../third-party/sudovda/) and inherited [glad](../third-party/glad/) and [NvFBC](../third-party/nvfbc/) files come from the [Apollo snapshot](upstream.md). See [driver limits](building-windows.md#drivers-and-other-binary-inputs). |
| Legacy Windows gamepads | Only the `SOLTSTLAN_ENABLE_VIGEM=ON` build uses ViGEm. [ViGEmClient](https://github.com/LizardByte/Virtual-Gamepad-Emulation-Client) uses a Git link. The optional [ViGEmBus 1.21.442.0 installer](https://github.com/nefarius/ViGEmBus/releases/tag/v1.21.442.0) is checked during CMake download, SBOM generation and before invocation. |
| Build tools, tests, libraries | [GoogleTest](https://github.com/google/googletest) uses a Git link. [MSYS2 UCRT64](https://packages.msys2.org/) supplies the compiler, CMake, Ninja, NSIS, OpenSSL, curl, headers and runtime libraries through pacman. Leave package signature verification enabled. Record `pacman -Q` per build. These packages track a rolling distribution. |
| CMake fallbacks | [Boost](../cmake/dependencies/Boost_Sunshine.cmake) and [nlohmann/json](../cmake/dependencies/nlohmann_json.cmake) prefer system packages and pin upstream fallback archives with SHA-256. On Windows with CMake 4.5 or later, a [build-time patch](../cmake/dependencies/boost_locale_groups.cmake) applies the [Boost.Locale header grouping fix](https://github.com/boostorg/locale/commit/f51b58cd34a2) to the verified 1.89.0 source in the build tree. |
| Web UI | [Node.js](https://nodejs.org/) and npm build Vue, vue-i18n, semver and LizardByte shared-web with Vite. Check all registry URLs and SHA-512 fields before accepting a lockfile change. Run `npm ci`, `npm audit`, `npm test` and `npm run build`. Install scripts are disabled. Keep optional platform binaries in the lockfile. The build no longer uploads bundle data to Codecov. |
| Browser regression tests | [Playwright Core](https://github.com/microsoft/playwright) is a development dependency pinned in the npm lock. Tests use an existing browser and never download a browser binary. |
| CI | [Workflow](https://github.com/elyska-oss/Soltstlan/actions) actions are pinned by commit. [Dependabot](../.github/dependabot.yml) proposes npm, action and submodule updates for review. Review external archive releases manually and compare published hashes before rotating pins. |

For inherited Linux packaging the CUDA 12.9.1 runfile hashes match the [Flatpak manifest](../packaging/linux/flatpak/modules/cuda.json). The [build helper](../scripts/linux_build.sh) checks CMake, Doxygen and the Node.js fallback before use. Ubuntu 22.04 and 24.04 use a verified Node archive in the build tree instead of running a remote NVM installer. The optional [libevdev fallback](../cmake/dependencies/libevdev_Sunshine.cmake) uses HTTPS and a SHA-256 pin.

## Documentation images

Both copies of [Adobe Stock image 231616343](https://stock.adobe.com/231616343) in the site template retain the creator, copyright and source credits. The JPEG image data is unchanged. Removing camera identifiers and capture details changed the file covered by Adobe's C2PA signature. The signed original is available in the [Apollo snapshot](upstream.md) under `gh-pages-template/assets/img/banners/`.

## Windows release records

Run from the repository root in MSYS2 UCRT64 after staging and packaging with the Windows guide. The workflow runs equivalent commands. Successful manual runs retain the [release files](releasing.md#review-the-draft). Keep the raw package list with local build records.

```bash
set -euo pipefail
pacman -Q > msys2-packages.txt
npm sbom --package-lock-only --sbom-format cyclonedx | \
  node scripts/windows-sbom.mjs cmake-build-windows/stage msys2-packages.txt \
  cmake-build-windows/cpack_artifacts
cd cmake-build-windows/cpack_artifacts
sha256sum --check --strict SHA256SUMS
```

Use a clean artifact directory with exactly one x64 installer. Keep the same run's `_CPack_Packages/win64/NSIS` directory until the records are complete. The generator checks that the installer matches the NSIS output, rejects ambiguous builds and writes checksums for both the installer and the SBOM. Run `node --test tests/web/dependencies.test.js` for an offline rehearsal using mock staging files and a local Git fixture.

The CycloneDX build SBOM includes the CPack version, installer digest, source commit, npm graph (including development and platform-specific packages), initialized submodules, Boost, installed UCRT64 packages, media archives and packaged executables and DLL. CPack strips symbols during packaging. File components with an `nsis:` reference contain the SHA-256 of the bytes supplied to NSIS. Where the staging copy differs, its digest appears separately in `soltstlan:build:stage-sha256`. The [installed payload test](../tests/security/windows-payload.ps1) compares the five default files and the installer to the SBOM. For the legacy gamepad build, the generator checks the optional ViGEmBus installer hash in both trees. A standard build omits ViGEmBus and ViGEmClient from the SBOM even when the optional submodule is initialized.

Build inputs include optional and unused tools. The inventory does not reconstruct every transitive dependency inside vendor binaries or prove which code was linked. Check the workflow result, artifact origin and integrity before distribution. Checksums shipped alongside artifacts cannot authenticate their publisher.
