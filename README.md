# Soltstlan

English · [简体中文](README.zh-CN.md)

Soltstlan streams games and the Windows desktop to [Moonlight](https://moonlight-stream.org/) and [Artemis](https://github.com/ClassicOldSong/moonlight-android) over a trusted local network. It builds on Apollo and Sunshine. You can play on the same screen you use at the PC, or keep a TV for local play and switch to a dedicated display output when a stream starts.

[Releases](https://github.com/elyska-oss/Soltstlan/releases) · [Windows build guide](docs/building-windows.md) · [Configuration](docs/configuration.md) · [Changelog](CHANGELOG.md)

**Development status** — Windows x64 is the primary target. The first stable Soltstlan release is pending. Check the release notes for tested client and hardware combinations. Inherited Apollo tags are part of the project history. Only use installers attached to a Soltstlan release.

## Get started on Windows

You need a Windows x64 PC with an active display, a working graphics driver and a compatible client on the same private network. Sound requires an available audio output. Hardware encoding depends on your GPU and driver. Software encoding is also available.

1. Download the Windows x64 installer from [Soltstlan Releases](https://github.com/elyska-oss/Soltstlan/releases). If no installer is available, [build from source](docs/building-windows.md). Stop any other streaming host using the same ports.
2. Install in the default **Soltstlan** folder. **Launch on Startup** starts the service immediately and at boot on a new installation. Clear it for manual startup. Sign in to Windows and open **Soltstlan** from Start if needed.
3. On the host, open [https://127.0.0.1:47990](https://127.0.0.1:47990) and create a unique administrator login. Soltstlan generates a local certificate on first start.
4. Add the PC in Moonlight or Artemis. On the host's **PIN** page, verify the requesting device's address and enter the PIN shown on that device.
5. Grant **Launch** to start and stop apps. Grant the keyboard, mouse or other inputs you want to use. Open **Desktop** in the client to test video, sound and controls.

**Pair only trusted devices.** New clients can list apps and view an existing session. Review each device's [permissions](docs/security-hardening.md#permission-matrix) before granting clipboard access or server commands. Keep management local, leave UPnP off and avoid public port forwarding. Streaming requires encryption by default.

## Choose a display and controls

| Setup | How it works |
| --- | --- |
| One monitor | Stream the active Windows desktop. The local screen and remote viewer share a session. |
| TV and HDMI or DisplayPort dummy plug | Connect both outputs and set Windows to show the desktop only on the TV. Open **Home → TV and dummy plug → Set up displays**. Test the switch and confirm within 15 seconds after the TV picture returns. Read the [setup and recovery guide](docs/physical-display-switching.md) first, especially if the TV provides sound. |
| Keyboard, mouse, touch or pen | Enable the corresponding permissions for each client. Controllers connected directly to the PC remain available. |
| Remote gamepad or virtual desktop | The standard installer omits virtual gamepad and display drivers. See [optional components](docs/building-windows.md#drivers-and-other-binary-inputs) for requirements and limitations. |

## Upgrade and maintain the host

The Windows service is named `SoltstlanService`. Settings and pairing data live in `%ProgramFiles%\Soltstlan\soltstlan-config`. Upgrades preserve the service startup mode by default. Uninstalling leaves configuration, credentials and shared drivers in place.

After upgrading from an alpha, revisit each management address you used to clear old saved credentials. [Review browser data and log copies](docs/security-hardening.md#administrator-privacy) before sharing diagnostics or transferring a computer.

Back up the configuration before upgrading. Review the [LAN and firewall settings](docs/security-hardening.md) and [migration checklist](docs/building-windows.md#optional-migration) when moving from another host. Soltstlan does not import credentials automatically.

## Development

- [Architecture](docs/architecture.md) and [build and test instructions](docs/building-windows.md)
- [Contributing](CONTRIBUTING.md), [security reporting](SECURITY.md) and [upstream maintenance](docs/upstream.md)
- [Release process](docs/releasing.md) and [third-party inputs](docs/third-party.md)

## License and acknowledgements

[Sunshine](https://github.com/SunshineStream/Sunshine) → [Apollo](https://github.com/ClassicOldSong/Apollo) → [Soltstlan](https://github.com/elyska-oss/Soltstlan)

Thanks to LizardByte, ClassicOldSong, the Sunshine and Apollo contributors and the maintainers of the bundled dependencies. Soltstlan is distributed under [GPL-3.0-only](LICENSE). See [NOTICE](NOTICE) for third-party notices. Original attribution is preserved in the source and Git history.
