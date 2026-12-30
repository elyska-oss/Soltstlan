# Soltstlan architecture

The Windows installer places the service launcher under `tools/` and the host at the installation root. The C++23 host owns the network listeners, capture pipeline and management UI. Moonlight and Artemis are external clients.

```mermaid
flowchart LR
  SCM[Windows service manager] --> Launcher[soltstlansvc.exe]
  Launcher --> Host[soltstlan.exe]
  Host --> Admin[confighttp]
  Browser[Browser] <-->|HTTPS| Admin
  Admin --> Settings[Configuration and clients]
  Host --> Control[nvhttp]
  Client[Moonlight or Artemis] <-->|GameStream HTTP and HTTPS| Control
  Control --> Settings
  Control --> Apps[process and display_device]
  Apps --> Desktop[Desktop or SudoVDA]
  Client <-->|RTSP| Session[rtsp]
  Control --> Session
  Session --> Stream[stream]
  Desktop --> Media[Video capture and encoding]
  Audio[WASAPI and Opus] --> Stream
  Media --> Stream
  Stream -->|UDP media| Client
  Client -->|Control and input| Stream
  Stream --> Input[input and Windows backends]
```

## Startup and state

- `src/config.cpp` resolves defaults, optional file and command-line settings. The Windows implementation of `platf::appdata()` in `src/platform/windows/misc.cpp` uses the executable's directory and `soltstlan-config`.
- `src/main.cpp` initializes logging, platform resources, displays, applications, input and HTTP state. It runs the GameStream, management and RTSP servers on separate threads. Shared mail queues, events and shutdown signals coordinate sessions and worker threads.
- `tools/sunshinesvc.cpp` registers `SoltstlanService` with Windows, starts the host as SYSTEM in the active console session and watches for session changes and shutdown. A job object ties the host lifetime to the launcher. The service redirects output to `soltstlan-service.log` in its temporary directory.
- The Start shortcut invokes `soltstlan.exe --shortcut`. The service controller in `src/entry_handler.cpp` can start the service and wait for the configured UI port. `src/system_tray.cpp` runs the Windows tray on another thread.

| Default path relative to the installation | Contents |
| --- | --- |
| `soltstlan-config/soltstlan.conf` | Host settings, including any configured commands |
| `soltstlan-config/apps.json` | App definitions initially copied from Windows assets |
| `soltstlan-config/soltstlan_state.json` | Host identity, paired clients and administrator credentials on legacy installations |
| `soltstlan-config/credentials/` | Host certificate, private key and, on new Windows installations, `credentials.json` for the administrator |
| `soltstlan-config/soltstlan.log` | Host log |
| `soltstlan-config/physical-display.json` | TV and dummy plug binding, recovery settings and local lock |
| `soltstlan-config/display_device.state` | Display restoration data |
| `assets/web/` | Compiled Vite pages, locales and tray icons |

Windows GPU recovery metadata lives separately under `%ProgramData%\Soltstlan`. A separate NVIDIA application profile targets `soltstlan.exe`. Global GPU preferences, the active desktop, controller drivers and ports still belong to the machine.

## Protocol and media

`src/network.cpp` maps offsets from the base port. Windows mDNS publishes `_nvstream._tcp` for client discovery. With default settings the GameStream endpoints use TCP 47989 and 47984, the administrator UI uses HTTPS on 47990 and RTSP uses TCP 48010. Changing the base port shifts the family. See [configuration](configuration.md#port).

`src/nvhttp.cpp` serves server information, pairing, app listing and launch or resume requests. `src/process.cpp` prepares the requested application and display. `src/rtsp.cpp` negotiates the stream. `src/stream.cpp` handles media packetization, forward error correction, control traffic and session lifetime. ENet, Moonlight headers and RTP/RTSP helpers come from pinned dependencies. Input travels back through `src/input.cpp` and platform code.

Windows capture paths in `src/platform/windows/display_*.cpp` include Desktop Duplication and Windows Graphics Capture. Frames move through GPU or system memory. `src/video.cpp`, `src/nvenc/` and FFmpeg coordinate colorspace conversion, hardware encoder probing and software fallback. DirectX shaders live in `src_assets/windows/assets/shaders/`. Windows audio capture uses WASAPI. `src/audio.cpp` encodes Opus and forwards packets for streaming.

## Pairing and permissions

Browser administration and client pairing have separate authentication paths. The management server keeps one in-memory session digest. Its `soltstlan_session` cookie uses Secure, HttpOnly and SameSite=Strict. The cookie and server session expire after 15 days at most. [Logging out](security-hardening.md#administrator-privacy) ends the administrator session without disconnecting streams.

The client presents a PIN for the operator to confirm in the UI. `nvhttp.cpp` handles the ordered pairing exchange and registers a named client certificate with a UUID and permission mask. See `crypto::PERM` in `src/permissions.h` and the [permission matrix](security-hardening.md#permission-matrix).

All clients start with app listing and viewing. Grant launch and each input permission deliberately. Review clipboard and command permissions on the PIN page. Disable pairing after enrollment if appropriate. Unpair a lost device and review active sessions. Saving client edits invalidates current and pending sessions for that device.

### Client commands

These are host-side commands configured per device. Execution depends on device and app settings. Review both the start and cleanup commands, paths and privileges before enabling them. Existing scripts can use `APOLLO_*` and legacy `SUNSHINE_*` variables.

### Server commands

The General settings define named commands that eligible clients can request during streaming. The server command permission controls access. Enable only commands whose effects are understood under the host's execution account.

### Display mode override

An override such as `1920x1080x60` replaces the client's display mode request. Leave it blank to follow the client. Sessions express refresh rates in millihertz. Display remapping converts whole rates to integer Hz while retaining fractional precision.

The Windows virtual display implementation in `src/platform/windows/virtual_display.cpp` talks to an existing SudoVDA device through the headers in `third-party/sudovda/`. `process.cpp` handles driver availability, watchdog, per-client or app identity and display lifetime. For [TV and dummy plug switching](physical-display-switching.md), `src/physical_display.cpp` coordinates the saved profile, trial, local takeover and reconnect timer. `src/platform/windows/physical_outputs.cpp` selects and verifies the active output. Driver provisioning is [separate from the host build](building-windows.md#drivers-and-other-binary-inputs).

## Web management and updates

`src/confighttp.cpp` serves the management pages and JSON endpoints for settings, apps, client permissions, diagnostics and lifecycle actions. Vue components, HTML, shared EJS header and locale JSON live in `src_assets/common/assets/web/`. Vite bundles eight entry pages. The browser reads the host version from `/api/config` and requests release metadata from GitHub. Previews are opt-in. Only links matching the Soltstlan repository and tag are shown. A failed or empty check leaves local diagnostics available.
