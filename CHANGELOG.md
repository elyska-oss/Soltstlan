# Changelog

## Unreleased

## 0.1.1-beta.2 (2027-01-02)

- Add automatic Windows per-monitor DPI scaling while streaming (`dd_dpi_scale`, default disabled, supporting standard Windows CCD steps `100%`–`500%`) with independent per-client overrides (`dpi_scale`: follow global, disabled, or `100%`–`500%`) on the PIN pairing page:
  - Runs Windows CCD DPI queries and changes under the active console user's non-elevated security context (`run_as_console_user`) when `soltstlan.exe` runs as `NT AUTHORITY\SYSTEM`, clamping cleanly to the display's driver-reported maximum scale.
  - Persists original DPI safely to `dpi_scale.state` (rejecting symlinks and Windows reparse points) and restores it automatically on stream end, display re-plug or host restart after an unexpected exit.
  - Works across standard `display_device` sessions, standalone streaming (`dd_configuration_option = disabled`), TV ↔ dummy plug physical display profiles, and ephemeral virtual displays (without writing persistence for virtual displays).
- Add host-side relative mouse sensitivity scaling (`mouse_sensitivity`, `0.1`–`10.0`, default `1.0`) with independent per-client overrides (`mouse_sensitivity`) on the PIN pairing page:
  - Applies exclusively to relative mouse movement packets (desktop relative movement and 3D games) without altering absolute pointer coordinates, using sub-pixel fractional remainder accumulation so slow motion is never dropped.

The Windows x64 installer remains unsigned. Existing security defaults, local-only privileged settings and pairing boundaries are preserved.

## 0.1.1-beta.1 (2027-01-01)

- Upgrade Windows x64 prebuilt FFmpeg encoder libraries to **FFmpeg 8.1** (`LizardByte/build-deps` `v2026.1207.15500`, SHA-256 pinned with filtered `ffnvcodec` headers and unified bundled Opus 1.6.1).
- Bound encrypted video UDP batches strictly under 64 KiB (`65507` bytes including the 32-byte encryption prefix) and remove the C99 VLA buffer in Windows `platf::send_batch()`.
- Remove the Artemis-only OTP pairing endpoint (`/api/otp`) and UI while rejecting `otpauth` requests with HTTP `403` before pairing session queueing.
- Enable `install_steam_audio_drivers` by default so Steam Streaming Speakers is available out of the box for host muting and client audio streaming.
- Port selected upstream Sunshine improvements (without ViGEm or `libvirtualhid`):
  - **Video, AMD AMF & Windows Display**: H.264 CAVLC AMF profile selection, `amd_max_au_size`, probed 10-bit/HDR capability gating with automatic SDR fallback, FP16 SDR gamma option (`fp16_sdr_gamma_encoded`) and diagnostics, fractional refresh rate support (`framerateX100`), WGC capture pacing improvements, timed capture event pop and teardown fixes, and preserved saved display layout recovery (`libdisplaydevice` updated to `a2afc043`).
  - **Stream, RTSP, NVHTTP & Audio**: UDP ping endpoint isolation, ENet peer timeout hardening, `dscp_tagging`, `packetsize`, `max_stream_resolution`, `fec_percentage` range `0-100`, RTSP accept retry without dropping active streams, retried pairing session replacement (preserving `request_id` and peer validation), waking display encoder probe retries, continuous audio keepalive with Windows WASAPI silence pacing, and direct capture of a configured audio sink without changing the Windows default device.
  - **Input & Logging**: Per-stream serialized input dispatch, mouse X2 button tracking, extended keyboard modifier handling, Right-Alt-to-Win remap, native Windows relative mouse retargeting to the streamed display, KVM cursor recovery (`enable_mouse_keys`), bounded `util::from_hex`, and 5-generation log rotation (`.1` through `.5`) with symlink/reparse-point refusal and handle-verified private ACL checks in `soltstlansvc.exe`.
  - **Web UI**: Authenticated device dropdown menus (`GET /api/audio-sinks` and `GET /api/displays`) for Audio Sink, Virtual Sink and Display Id with automatic detection and manual entry fallback.

The Windows x64 installer remains unsigned. Existing security defaults, local-only privileged settings and pairing boundaries are preserved.

## 0.1.0-beta.3 (2027-01-01)

- Fix an AMD AMF encoder startup and teardown hang on Windows where `~avcodec_encode_session_t()` invoked the FFmpeg 8.0 flush loop against the pinned FFmpeg 7.1 `build-deps` (`libavcodec 61`), causing `h264_amf` to busy-spin one CPU core during `video::probe_encoders()` and block Web UI and system tray initialization (upstream Apollo #1588). Gate the destructor flush and AMF `async_depth` option on `LIBAVCODEC_VERSION_MAJOR >= 62`.

The Windows x64 installer remains unsigned. Streaming protocols, security boundaries and driver support are unchanged from beta.2.

## 0.1.0-beta.2 (2026-12-30)

- Upgrade Web UI administrator password hashes to salted PBKDF2-HMAC-SHA256 (600,000 iterations) with constant-time verification and automatic in-place migration on first successful login. Store new Windows administrator credentials in `credentials/credentials.json` inside a directory restricted to `SYSTEM` and `Administrators`, while preserving existing `soltstlan_state.json` credentials on upgrades and unelevated `--shortcut` launches.
- Add per-IP and global exponential backoff (`HTTP 429` with `Retry-After`) to `/api/login`, require `Content-Type: application/json` for `/api/quit`, enforce HTTPS `images.igdb.com` binary writes and bounded timeouts and 20 MiB limits for cover downloads, and reject configuration line or list injection and Web UI edits to local-only paths (`log_path`, `file_apps`, `credentials_file`, `file_state`, `pkey`, `cert`) and `allow_elevated_commands`.
- Disable silent Windows UAC elevation (`TokenLinkedToken`) by default behind local opt-in `allow_elevated_commands = enabled`, open application `output` logs under user impersonation instead of `SYSTEM`, replace the stack VLA Windows environment block with a sanitized heap builder and serialized `PATH` updates, and harden `soltstlansvc.exe` to launch `soltstlan.exe` by absolute path with a private, non-reparse-point `soltstlan-config\soltstlan-service.log`.
- Harden streaming protocol and pairing parsing: validate control packet lengths and endian-safe headers before decryption or dispatch, enforce full GCM authentication tags and negative cipher-init error returns, bound encrypted and plaintext RTSP reads, prevent zero-FPS division, sanitize `surroundParams` at ingress, validate pairing requests before storing sessions, and fix duplicate responses in `setClipboard`.

Existing hosts keep using their previous `soltstlan_state.json` credentials until changed and upgrade their password hash in place on the first successful login. Installations that rely on `elevated: true` applications, hooks or server commands must explicitly set `allow_elevated_commands = enabled` locally in `soltstlan.conf` and restart the service. Review [security hardening](docs/security-hardening.md) before enabling elevated commands or LAN Web UI access.

The Windows x64 installer remains unsigned. Streaming protocols and driver support are unchanged from beta.1.

## 0.1.0-beta.1 (2026-12-30)

- Remove the Web UI's **Remember password** option. Opening the updated UI removes the old `soltstlan.login` entry for that browser profile and address when storage is available.
- Add **Log out** to revoke the administrator session on the host. Mark the session cookie HttpOnly and align its lifetime with the existing 15-day server limit. Signing out leaves streams and pairings intact.
- Stop printing configuration values, launch commands, working directories and hook commands in host diagnostics. Move routine device and network details to debug logging.
- Explain which files remain after an interactive Windows uninstall. Settings, credentials and pairings are still preserved for reinstallation.

After upgrading, revisit each management address used in each browser profile or clear its site data. Review older logs separately and rotate any exposed credentials. See [administrator privacy and host retirement](docs/security-hardening.md#administrator-privacy).

The Windows x64 installer remains unsigned. Streaming protocols and driver support are unchanged from alpha.3.

## 0.1.0-alpha.3 (2026-12-29)

- Use fictional Windows display IDs and an example monitor name in the management UI and configuration guide. Existing display selections are unchanged.
- Remove camera identifiers and capture details from two documentation images while preserving creator and copyright credits.
- Omit Vite's debug configuration from standard Web UI build logs.

Streaming, pairing and driver support are unchanged from alpha.2. The Windows x64 installer remains unsigned.

## 0.1.0-alpha.2 (2026-12-28)

Soltstlan targets Windows x64 hosts on trusted local networks. The initial development series starts from [Apollo `adc5c5a0`](https://github.com/ClassicOldSong/Apollo/commit/adc5c5a0bd80831ce495434bb16aee2cd4175fb8).

### Windows host

- Separate the host, service, installer, configuration, firewall rules and GPU recovery state from other installations. Preserve the startup mode across upgrades.
- Add a TV and dummy plug profile with a timed switching test, reconnect window, local takeover and display and audio recovery.
- Show the requested stream, desktop mode, display signal, capture source and encoder in the management UI.
- Keep virtual display and remote gamepad drivers out of the standard installer. Require opt-in for Steam audio driver installation.

### Pairing and networking

- Default to local administration, encrypted streaming and Private network firewall rules scoped to the local subnet.
- Bind PIN approval to one pending device and address. Limit newly paired clients to listing and viewing. Disconnect existing streams when device permissions change.
- Validate control and input packet lengths, handle repeated pairing cleanup and improve matching between whole and fractional refresh rates.

### Distribution

- Check for updates only in Soltstlan Releases. Preserve local version information when GitHub is offline or no release exists.
- Add Windows build and packaging checks, dependency verification, checksums and CycloneDX inventories. Support [manually requested release drafts](docs/releasing.md).

See [upgrade guidance](docs/security-hardening.md#upgrading-an-existing-host) before installing over an existing configuration.

### Alpha limitations

- The Windows x64 installer is unsigned. Use the published checksums to check the download.
- Test TV standby, HDR, color settings and HDMI audio on your own hardware before relying on automatic switching. Keep a local way to recover the display.
