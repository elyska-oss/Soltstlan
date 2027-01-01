# Building Soltstlan for Windows x64

## Build machine and target

Use a Windows x64 development machine or Windows CI runner with **MSYS2 UCRT64**, GCC with C++23 support, CMake, Ninja, NSIS and native Windows Node.js. The Windows target runs the staged host and its runtime files. It does not require MSYS2, Node.js or a compiler. A desktop with a display, an audio endpoint and a suitable graphics driver is needed for end-to-end validation.

A Linux or macOS development machine can build the frontend and check project metadata. A native Windows build, service lifecycle and hardware tests require independent evidence.

## Prepare the build machine

Install [MSYS2](https://www.msys2.org/) and native x64 [Node.js](https://nodejs.org/) with npm. The workflow selects Node 22.23.5. Avoid the MSYS2 Node package. Open **MSYS2 UCRT64** and update the development environment with `pacman -Syu`. If asked to close the shell, reopen UCRT64 and repeat the update. Install Git with `pacman -S --needed git` if missing.

Use a short local path with adequate free space for FFmpeg and Boost. Run the following in UCRT64. For an existing checkout start at the repository root and skip the clone. When building a development branch or release, switch to that revision before running the setup scripts.

```bash
git clone https://github.com/elyska-oss/Soltstlan.git
cd Soltstlan
bash scripts/windows-deps.sh
bash scripts/windows-submodules.sh
echo "$MSYSTEM"
gcc -dumpmachine
node --version
npm --version
cmake --version
```

Expect `UCRT64` and `x86_64-w64-mingw32`. If Node is missing, put its Windows installation on the shell PATH before configuring, for example with `export PATH="/c/Program Files/nodejs:$PATH"`. From PowerShell, individual commands can also be invoked with `C:\msys64\msys2_shell.cmd -defterm -here -no-start -ucrt64 -c "node --version"`.

The dependency script installs the UCRT64 packages listed in [windows-deps.sh](../scripts/windows-deps.sh). The [submodule script](../scripts/windows-submodules.sh) checks out recorded Git commits recursively. No Linux, macOS or top-level Doxygen-only checkout is needed. Network access is required for the first checkout, configure and dependency installation. MSYS2 is rolling, so keep `pacman -Q` with a build record. Fresh build directories avoid stale CMake publisher and compiler caches.

The standard Windows build omits virtual gamepads, ViGEmClient and the ViGEmBus installer. Mouse, keyboard, touch and pen input remain available. For a legacy build, run `bash scripts/windows-submodules.sh --with-vigem` and add `-DSOLTSTLAN_ENABLE_VIGEM=ON` to the configure command. Use separate build and staging directories for the two variants.

## Build, test and package

```bash
cmake -S . -B cmake-build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON
cmake --build cmake-build-windows --parallel 2
npm test
node --test tests/stream/host-package.test.mjs
ctest --test-dir cmake-build-windows -LE hardware --no-tests=error --output-on-failure
cmake --install cmake-build-windows --prefix cmake-build-windows/stage
(cd cmake-build-windows && cpack -G NSIS --config CPackConfig.cmake)
```

The default build includes `web-ui`, which runs `npm ci` from the lockfile and builds into `cmake-build-windows/assets/web`. Use `cmake --build cmake-build-windows --target web-ui` for a frontend-only rebuild. Use `-DNPM_OFFLINE=ON` only with a populated npm cache. CMake also creates a shader directory junction in the build tree. Keep source and build trees on a filesystem supporting junctions.

| Target or step | Result under `cmake-build-windows/` |
| --- | --- |
| `sunshine` | `soltstlan.exe` |
| `sunshinesvc` | `tools/soltstlansvc.exe` |
| `test_sunshine` | `tests/test_sunshine.exe` and copied fixtures |
| Local staging | `stage/` with runtime assets and tools |
| NSIS | `cpack_artifacts/Soltstlan-0.1.0-dev-Windows-x64.exe` |

Staging and packaging do not install the service. Run the installer only on a test machine where administrator changes are intended. CMake defaults to `0.1.0-dev`. An explicit `BUILD_VERSION` environment value such as `0.1.0-rc.1` overrides the version at configure time. The Windows numeric resource fields use the three numeric components. The commit is recorded separately.

On a fresh installation, **Launch on Startup** starts Soltstlan Service immediately and at boot. The service runs the host in the active interactive session. Clear the checkbox or pass `/S /AUTOSTART=0` to leave it stopped in manual mode. The Start menu shortcut can start a manual service. On upgrade, setup reads the service's actual startup mode. A stopped service stays stopped unless you enable automatic startup. Use `/AUTOSTART=1` to select automatic startup explicitly.

The [Windows workflow](https://github.com/elyska-oss/Soltstlan/actions) builds on Windows, checks the staged payload and PE metadata, packages with NSIS and runs CTest. Branch and pull request builds have read-only access. Successful manual runs retain the installer, SHA-256 checksums and CycloneDX inventory. See [the release guide](releasing.md) for the separate draft job.

### Planning a signed Windows release

Current Windows builds are unsigned. The steps below describe a future signing process.

1. Obtain a publicly trusted Authenticode signing identity. Check [Microsoft Artifact Signing eligibility](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart), a commercial certificate authority or the [SignPath Foundation conditions for forks](https://signpath.org/terms.html). Verify which publisher name users will see. Keep private keys and signing permissions out of pull requests, build logs and test guests.
2. Approve a reviewed source revision and its build in a separate protected release job. Sign the final project executables (`soltstlan.exe`, `soltstlansvc.exe`, `dxgi-info.exe` and `audio-info.exe`) with SHA-256 and an RFC 3161 timestamp after CPack strips symbols and before NSIS reads its component tree. Preserve third-party files and their original signatures. Signing only the separate `stage/` copy leaves the packaged input unsigned.
3. Integrate [NSIS uninstaller signing](https://nsis.sourceforge.io/Signing_an_Uninstaller) during packaging, then sign the finished installer. Verify each signature with [SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/signtool) using `signtool verify /pa /all /tw /v <file>`. Require exit code zero and check the publisher against the approved identity. Check the installed files and uninstaller again in the disposable VM.
4. Finalize the installer signature within NSIS so that the CPack output and distributed installer match. Regenerate the [SBOM and SHA256SUMS](third-party.md#windows-release-records) from the signed files and final installer. Check the installed copies against the packaged file hashes. Repeat installation, upgrade and removal checks before approving publication.

The application signature does not cover a Windows driver catalog. For SudoVDA, request the matching source revision, redistribution terms and release-signed driver package from the maintainer. If maintaining a driver fork, review the [PnP catalog requirements](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/pnp-device-installation-signing-requirements--windows-vista-and-later-) and applicable HLK tests with the driver publisher. Prefer the [Windows Hardware Compatibility Program](https://learn.microsoft.com/en-us/windows-hardware/drivers/dashboard/driver-signing-offerings) for production. Microsoft describes attestation signing as a testing option. Any change of driver provider requires a separate review of the [SudoVDA packaging policy](#optional-sudovda-inventory-and-driver-policy) and [virtual display acceptance checks](virtual-display-testing.md#repeatable-validation).

### Tests

CTest runs GoogleTest in the build's `tests/` directory so relative configuration and localization fixtures resolve. The Windows unit test wrapper serves the HTTP fixtures on an ephemeral loopback port. The integration group covers configuration, locale consistency and external commands. Inspect XML output for platform skips and the inherited Windows external-command expected failure.

After building the Web UI, run `SOLTSTLAN_TEST_WEB_DIR=cmake-build-windows/assets/web npm run test:security-ui` in UCRT64. This separate browser suite uses [the installed Edge browser](https://playwright.dev/docs/browsers) on Windows. The [Windows 2025 runner image](https://github.com/actions/runner-images/blob/main/images/windows/Windows2025-Readme.md) includes Edge. On other hosts with a matching Playwright Chromium cache, run `npm run test:security-ui` after `npm run build`. Each page has an isolated browser context. The fixture intercepts requests, serves the built assets and simulates API responses without starting a host.

On an interactive Windows machine run the capture and encoder group as well.

```bash
ctest --test-dir cmake-build-windows -L hardware --no-tests=error --output-on-failure
(cd cmake-build-windows/tests && ./test_sunshine.exe --gtest_filter='*PairingTest*')
```

Use the [Windows acceptance checklist](#windows-acceptance-checklist) on an isolated host with no personal data. Verify encrypted playback with a trusted client and revoke its permissions during a stream. Confirm the session ends and the device cannot reconnect without authorization.

On a non-Windows development machine the following checks work independently of Windows packaging.

```bash
npm ci
npm test
node --test tests/stream/host-package.test.mjs
npm run build
cmake -S . -B cmake-build-metadata -DSUNSHINE_CONFIGURE_ONLY=ON
```

The standalone Web UI output is `build/assets/web/`. The live UI needs the host's HTTPS API.

### Disposable Windows installation test

The [lifecycle test](../tests/security/windows-lifecycle.ps1) installs, upgrades and uninstalls the NSIS package. It changes Windows services, firewall rules and test configuration. Use a clean, isolated QEMU guest with a restorable snapshot. Never use a development workstation or a shared host.

After packaging, check the guest name with `hostname`. In elevated x64 PowerShell 7 inside the guest, replace `TEST-VM` with that exact name and run from the source root.

```powershell
./tests/security/windows-lifecycle.ps1 -DisposableVm TEST-VM -PackageDirectory cmake-build-windows/cpack_artifacts
```

The script checks the QEMU manufacturer and computer name and refuses the local option in CI. These checks cannot establish isolation or snapshot availability. With the service stopped, the test runs the installed host with `--version` and checks console output, the host log and its backup for synthetic configuration values. Save test results and restore the snapshot after success or failure. The separate `-DisposableRunner` option requires manual dispatch on a GitHub-hosted Windows runner.

For an interactive disposable guest without SudoVDA, append `-CheckServiceStop` to the VM command. The regular test opts out of autostart. The additional check tests the default automatic launch with discovery, the tray and Steam audio installation disabled. It also checks manual and disabled modes across upgrades. It limits the managed rules to a test address, confirms that the management port listens on loopback and checks the child process exit code after stopping the service. A service timeout that kills the host fails the test.

## Drivers and other binary inputs

| Input | Source and verification |
| --- | --- |
| FFmpeg and encoders | `third-party/build-deps/dist/Windows-AMD64` from [LizardByte/build-deps](https://github.com/LizardByte/build-deps) at the Git link recorded in this checkout. Check the submodule status and the expected static archives in `lib/`. |
| Boost and JSON | CMake looks for exact Boost 1.89.0 and otherwise checks a SHA-256-pinned Boost source archive. Use the MSYS2 nlohmann-json package. See `cmake/dependencies/` for source URLs and fallback checks. |
| ViGEmBus | Only the legacy build downloads the [official v1.21.442.0 package](https://github.com/nefarius/ViGEmBus/releases/tag/v1.21.442.0) with TLS verification and checks SHA-256 `155c50f1eec07bdc28d2f61a3e3c2c6c132fee7328412de224695f89143316bc`. Verify again with `sha256sum cmake-build-windows/vigembus_installer.exe`. The legacy host compiles ViGEmClient. Driver installation requires selecting **Virtual Gamepad** during interactive setup. Silent setup skips the driver. |
| Steam audio | Enabled by default when a local Steam installation is present. Set `install_steam_audio_drivers = disabled` to opt out of installing Steam Streaming Speakers. |
| SudoVDA | See the incomplete payload and verification requirements below. |

### Optional SudoVDA inventory and driver policy

Core streaming installs independently. Keep the optional **Virtual display (SudoVDA inventory)** component unchecked for physical displays. It provides a management script only. Soltstlan neither bundles nor installs a virtual display driver in this build.

For private development, the [standalone SoltstlanVDA build and test signer](../scripts/virtual-display/README.md) produces a separate Windows 11 x64 driver package from pinned sources. Both disposable and reusable certificates are self-signed and do not establish Windows trust. Standard builds exclude this package. The [private NSIS variant and its acceptance tests](virtual-display-testing.md) use a separate, pinned kit. Keep it out of release jobs.

The [Apollo snapshot](https://github.com/ClassicOldSong/Apollo/tree/adc5c5a0bd80831ce495434bb16aee2cd4175fb8/src_assets/windows/drivers/sudovda) contains a SudoMaker INF for AMD64 version **1.10.9.289**, a catalog and a self-issued certificate with subject and issuer `CN=sudovda@su.mk`. The referenced **SudoVDA.dll** and **nefconc.exe** are missing. The [SudoMaker source repository](https://github.com/SudoMaker/SudoVDA) is public, but the exact source revision and a matching production-signed binary have not been established. Its [release page](https://github.com/SudoMaker/SudoVDA/releases) listed no release at review. The interface headers in `third-party/sudovda/` suffice to use an existing verified installation.

The inherited trust and device removal scripts have been removed. Importing into LocalMachine Root adds a machine-wide trust anchor. [TrustedPublisher](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/trusted-publishers-certificate-store) can suppress prompts for other drivers signed by the same certificate. Soltstlan never imports the archived SudoMaker certificate into either store, requests test signing, changes execution policy or removes shared devices. The archived certificate SHA-256 is `6accdcd519f6179d967db4eaa20ecf25a732ba30e87f4cffebc768b2c13c9007`. The historical INF, catalog and certificate hashes in `tests/web/sudovda.test.js` identify the snapshot only.

#### Reviewing an existing installation

On a disposable Windows x64 test host, run from the protected Soltstlan installation directory in elevated 64-bit Windows PowerShell. Keep the resulting report private.

```powershell
.\scripts\manage-sudovda.ps1 -Action Inspect
```

Inspection lists matching certificate digests in both machine stores, staged driver packages and device status. Treat existing resources as shared, including resources whose original installer is unknown. Review the original software inventory and dependencies before considering any manual remediation of legacy trust. Uninstalling Soltstlan leaves such resources unchanged.

#### Approving a future release

1. Require a self-contained official SudoMaker release with redistribution rights, a verified source revision, independent SHA-256 confirmation and a pinned Authenticode publisher. Inspect its contents for the intended hardware IDs, catalog, INF and DLL. Reject downloads at installation time, certificate import, policy changes and replacement of shared resources.
2. Validate production driver signing on each target Windows version under normal enforcement. Use Windows SDK [SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/signtool) to check the installer signature and catalog membership of both the INF and DLL. Record signer identity, provenance, hashes and disposable VM results in the review.
3. Only then, in a reviewed change, pin the upstream release tag, installer SHA-256 and signer certificate SHA-256 in the script, add only that checked installer as `scripts/SudoVDASetup.exe` to the optional component and update the packaging tests. No local override, alternate mirror or supplied hash is accepted. The current empty approval list blocks `-Action Install`.
4. After approval, installation requires a separate explicit install action. The script checks digest, publisher and Windows Authenticode status, refuses existing resources, and saves a pre-install inventory to `soltstlan-config/sudovda-receipt.json` before launch. It records the result and post-install state. An old receipt blocks overwriting the baseline. Failed or interrupted installation requires manual review.
5. Even a newly installed driver may later be used by another program. Keep the receipt until dependencies have been checked. Use the verified vendor maintenance procedure only after establishing exclusive use. To delete only the project receipt before uninstalling, run `.\scripts\manage-sudovda.ps1 -Action RemoveReceipt` and confirm. The SudoVDA inventory script never deletes certificates or driver packages during cleanup.

`pwsh -NoProfile -File tests/security/sudovda.ps1` exercises isolated mock inventories, signature and hash decisions, the empty approval list, install refusal, receipts and cleanup. Real Windows certificate, driver and installer lifecycle testing remains a separate release gate.

## Optional migration

Start with a fresh Soltstlan configuration. There is no automatic import. To migrate selected settings deliberately, back up the source and destination separately, then re-enter reviewed values in the new UI. Recreate apps only after reviewing executable paths, preparation, undo and elevated commands. Leave the source configuration, host UUID, state, device certificates, private keys and password data untouched. Pair clients again. Avoid pointing any file setting at a previous installation.

### Upgrading Soltstlan in place

Close running sessions and any standalone host. Run the new installer in the registered Soltstlan directory. It stops the Soltstlan service before replacing files. It refuses a conflicting registration and skips the previous uninstaller, which may delete firewall rules by display name. Setup preserves the service startup mode and resumes a previously running service. It leaves any existing ViGEmBus driver installed. The upgrade preserves the settings directory. Review any legacy unmanaged rules separately. Files no longer shipped by the new version may remain in the old folder.

## Windows acceptance checklist

1. On a disposable machine record existing host services, firewall rules and configuration. Install to the default directory. Check the Start shortcut, Apps entry and `Get-Service SoltstlanService`.
2. With other hosts stopped or using non-overlapping ports, start Soltstlan, create credentials, pair two trusted clients and verify limited permissions on both. Grant Launch and individual inputs deliberately. Test Moonlight and Artemis separately.
3. Launch Desktop and a game. Check video, audio, input, disconnect, resume and shutdown. Test a virtual display only if the driver has been verified. Confirm display restoration.
4. Upgrade and uninstall. Confirm the Soltstlan service and its firewall rules are removed, its configuration remains and the recorded Apollo and Sunshine installations, certificates and drivers are unchanged.
