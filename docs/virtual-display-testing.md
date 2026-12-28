# Virtual desktops on Windows 11 x64

This private evaluation kit targets Windows 11 x64 build 22621 or newer. Use a disposable, unlocked Windows console with a known GPU driver, a clean snapshot and a separate management path. Keep the VM console available. The host and installer are development binaries. The driver uses a self-signed code signing certificate. No public release signature or Microsoft hardware certification is claimed.

## Try the private installer

1. Check the installer SHA-256 against a value you received independently from the builder. Look for the filename ending in `-vda-test-Windows-x64.exe`. Ordinary installers do not contain this driver.
2. Use the default protected Program Files destination. Select **Virtual desktop (private test driver)**. **Launch on Startup** is selected by default on a fresh installation. Clear it to start the service manually. Check the requested firewall scope before continuing.
3. Review the machine-wide trust prompt. Approving it allows other code signed by this key to benefit from the same trust. Check the certificate details below. Decline for ordinary streaming without adding trust. Never disable Windows signature enforcement to proceed. To test virtual desktops by default on a new configuration, also accept the separate prompt for virtual desktops.
4. If you chose manual startup, start **Soltstlan** from the Start menu. The service runs the host in the interactive session and can open the protected driver interface. Visit [the local management page](https://localhost:47990), set a unique administrator login and check the video status on the home page. The host's HTTPS certificate is separate from the driver certificate.
5. Add the host in Moonlight or Artemis. On **PIN**, verify the request, approve the client PIN and grant Launch. Input is a separate permission. Launch **Desktop**. In the management UI, compare the virtual display and capture display names, render and capture GPUs, active encoder and codec. A successful startup probe alone does not establish the live capture path.
6. Quit Desktop from the client and verify that the virtual monitor disappears. A disconnected session can keep the app and screen open for resume.

Approving both prompts creates `soltstlan-config/soltstlan.conf` with `headless_mode = enabled` only if no configuration exists. On an existing host, enable **Headless Mode** for all applications or request a virtual display per app or client. Leave adapter and encoder preferences empty for automatic selection. If the driver is unavailable, disable Headless Mode for ordinary desktop capture. A failed virtual request must never silently stream the console.

## Trust and maintenance

| Item | Expected value |
| --- | --- |
| Kit | SoltstlanVDA 0.1.0.2, private evaluation |
| Hardware ID | `Root\Soltstlan\SoltstlanVDA` |
| Subject | `CN=Soltstlan Virtual Display (Test Only)` |
| SHA-256 of DER | `7540e713c10dd84d0fa8b5bdc89d237245e8f22bb0e7ad4f42ffc2b75ec58fc8` |
| Expiration | 2031-12-27 05:28:37 UTC, no trusted timestamp |
| Machine stores | Root and TrustedPublisher |
| Receipt keys | `HKLM\SOFTWARE\Soltstlan\VirtualDisplayTrust` and `VirtualDisplayInstaller` under the same parent |

The private package carries the public certificate, CAT, INF, DLL, notices, management script and native helper in the required component. This allows repair and removal after a previous selection changes. Extraction does not grant trust. Setup checks the [manifest](../scripts/virtual-display/package.sha256) and signer identities before modifying the stores. Windows must then accept both signatures. There is no WDK dependency on the target computer.

Check ownership with 64-bit PowerShell from the installation directory.

```powershell
.\virtual-display\manage.ps1 -Action Status
```

| Result | Action |
| --- | --- |
| absent | Select virtual desktop in the private installer to add a device. |
| ready | The managed device has the expected package and an active interface. Verify a real session. |
| repair | Close streams and rerun the same private installer with approval. Review disabled devices with the administrator first. |
| external | Setup leaves a compatible, already functioning installation under its original ownership. |
| conflict | Review duplicate adapters, other compatible drivers and ownership records. Do not delete another host's device or certificates. |

A new version requires a reviewed package, new content pins, explicit support for previously owned INF hashes and a tested upgrade. Do not replace only the DLL. Re-running the same package exercises maintenance and repair, not a version migration.

Close streams before maintenance. The private uninstaller offers to remove owned resources after stopping the service. Choose removal when retiring a test guest if no other software needs them. Conflicting resources are retained. A reboot request requires another check after reboot. For an interrupted install, check status and the setup details. Failed private operations can leave a diagnostic in `soltstlan-config/virtual-display-setup.log`. If the payload is damaged, rerun the same verified installer without selecting the driver to refresh files, then retry the approved operation. Configuration and pairing state survive uninstallation. Restore the clean snapshot after testing.

Unattended setup defaults to **no consent**. A lab administrator may explicitly supply `/S /ACCEPTVDA=<full-DER-SHA256>` to install or repair and `/S /REMOVEVDA=<full-DER-SHA256>` to the uninstaller to remove owned resources. Add `/HEADLESS=1` alongside `/ACCEPTVDA` to select virtual desktops for a new configuration. Driver approval alone keeps physical capture as the default. Use `/AUTOSTART=0` to opt out of automatic startup. Never pass the fingerprint automatically based on a file found beside an installer.

## Build the private variant

Use the [Windows build prerequisites](building-windows.md) and a separate empty build directory. Unpack the reviewed [standalone driver kit](../scripts/virtual-display/README.md) outside the repository. Pass the parent of `driver/` and `notices/`. A freshly signed kit will have different hashes and requires a new review. No signing key is needed for packaging.

```bash
cmake -S . -B cmake-build-vda -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON \
  -DSOLTSTLAN_VDA_PACKAGE=C:/private/SoltstlanVDA-0.1.0.2
cmake --build cmake-build-vda --parallel 2
ctest --test-dir cmake-build-vda -LE hardware --no-tests=error --output-on-failure
cmake --install cmake-build-vda --prefix cmake-build-vda/stage
(cd cmake-build-vda && cpack -G NSIS --config CPackConfig.cmake)
pacman -Q > cmake-build-vda/packages.txt
npm sbom --package-lock-only --sbom-format cyclonedx | node scripts/windows-sbom.mjs \
  cmake-build-vda/stage cmake-build-vda/packages.txt cmake-build-vda/cpack_artifacts
(cd cmake-build-vda/cpack_artifacts && sha256sum --check --strict SHA256SUMS)
```

For an uncommitted build, preserve a reviewed source overlay and set `SOLTSTLAN_SOURCE_OVERLAY_SHA256` to its SHA-256 when generating the inventory. The source commit is the base revision. Only the executable and file records from the actual NSIS tree describe the shipped binaries. Keep test builds separate from public artifacts.

## Repeatable validation

Run the [offline transaction tests](../tests/security/virtual-display-policy.ps1) without administrator privileges. Run the following system checks only on an authorized disposable QEMU guest. Save reports outside the install folder. Use a new path for every report.

1. Start with no existing host registration, managed firewall group, driver, receipt or test certificate. In elevated PowerShell 7, supply the exact guest name and the independently verified fingerprint.

   ```powershell
   ./tests/security/windows-display-lifecycle.ps1 -DisposableVm $env:COMPUTERNAME `
     -PackageDirectory ./cmake-build-vda/cpack_artifacts -AcceptCertificateSHA256 $approvedFingerprint `
     -Cycles 10 -Report ./lifecycle.jsonl
   ```

   Each cycle checks rejection of a wrong pin, app-only install, tampered INF refusal, first install, repeat installation, missing-device repair, default retention, explicit removal and protection of settings and synthetic pairing state. The fixture restricts managed firewall rules to 192.0.2.18/32. It stops at the first failure. These are same-guest cycles. Independent clean-image trials require restoring the snapshot between runs.
2. Install a fresh copy with explicit consent and start the service in the console. Follow the [Windows acceptance checklist](building-windows.md#windows-acceptance-checklist) with a trusted client. Launch Desktop with a virtual display and verify the capture source and encoder in the management UI. On Intel hardware, confirm Quick Sync is active when requested.
3. Run a numeric-ID launch, a UUID launch with live permission revocation, and a forced receiver exit with resume. Check traffic encryption, changing decoded markers on the newly attached screen, restoration of the previous topology and cleanup of test identities. Warm up before comparing memory and handle counts.
4. Run 100 connect and teardown cycles. Repeat with interruptions. Measure 720p, 1080p, 1440p and 2160p at 30, 60 and 120 fps for at least five minutes per supported H.264, HEVC or AV1 mode. Treat unsupported codecs and modes as unverified. Record actual delivery rate and latency separately from requested settings.
5. Use the 8-hour 1080p60 profile for overnight testing. Reserve the mixed 24–72 hour run for release qualification. Review trends and event logs even if endpoint deltas pass. Loopback frame sequence gaps cannot measure physical LAN packet loss.

Use separate snapshots for power interruption, Windows reboots, lock and resume, loss of GPU or driver, in-session updates and coexistence with Apollo. Check startup settings, recovery without credential changes, driver watchdog cleanup and continuity of the other host. A real LAN client, sound device, controller, additional GPU vendors, HDR and a fully headless boot require suitable hardware or a second guest.
